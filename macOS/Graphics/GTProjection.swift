import CoreMedia
import Metal
import QuartzCore
import os
import simd

struct GTPlane: Equatable {
    var yaw, pitch, width, distance, curve: Double
}

struct GTScene {
    var planes: [GTPlane]
    var fov, ipd: Double
    var prioritizeGT, independentCursor, latePose: Bool
}

struct GTGraphicsError: LocalizedError {
    var errorDescription: String?
    init(_ message: String) { errorDescription = message }
}

/// Keep the IOSurface and CVMetalTexture alive until the last GPU reader finishes.
struct GTTexture {
    let buffer: CVPixelBuffer
    let reference: CVMetalTexture
    let texture: MTLTexture
    let timestamp = CACurrentMediaTime()
    let heightOverWidth: Float

    init?(_ buffer: CVPixelBuffer, cache: CVMetalTextureCache) {
        var ref: CVMetalTexture?
        guard CVMetalTextureCacheCreateTextureFromImage(
            nil, cache, buffer, nil, .bgra8Unorm, CVPixelBufferGetWidth(buffer),
            CVPixelBufferGetHeight(buffer), 0, &ref
        ) == kCVReturnSuccess, let ref, let texture = CVMetalTextureGetTexture(ref) else { return nil }
        self.buffer = buffer
        self.reference = ref
        self.texture = texture
        heightOverWidth = Float(texture.height) / Float(texture.width)
    }
}

struct GTPointer {
    let texture: MTLTexture
    let size: CGSize
    let hotSpot: CGPoint
}

/// Snapshots outlive the render call until GPU completion. Four inline slots
/// avoid copying a shared array on every ScreenCaptureKit producer update.
private struct DesktopFrames {
    var a, b, c, d: GTTexture?

    subscript(index: Int) -> GTTexture? {
        get {
            switch index {
            case 0: return a
            case 1: return b
            case 2: return c
            default: return d
            }
        }
        set {
            switch index {
            case 0: a = newValue
            case 1: b = newValue
            case 2: c = newValue
            default: d = newValue
            }
        }
    }
}

private struct Surface {
    let model: simd_float4x4
    let arc: SIMD4<Float>
    let vertices: Int

    init(_ plane: GTPlane, ratio: Float) {
        let yaw = simd_quatf(angle: Float(plane.yaw) * .pi / 180, axis: [0, 1, 0])
        let pitch = simd_quatf(angle: -Float(plane.pitch) * .pi / 180, axis: [1, 0, 0])
        let w = Float(plane.width)
        var scale = simd_float4x4(diagonal: [w, w * ratio, w, 1])
        scale.columns.3.z = Float(plane.distance)
        model = simd_float4x4(yaw * pitch) * scale
        let angle = Float(min(180, max(0, plane.curve))) * .pi / 180
        let segments = angle > 0 ? 256 : 1
        arc = [angle, 1 / Float(segments), 0, 0]
        vertices = 2 * (segments + 1)
    }
}

struct GTWorld {
    var scene: GTScene {
        didSet {
            // A session keeps the same source count. Geometry is shared by
            // both eyes, the preview, screenshots and the movie encoder.
            for i in scene.planes.indices where scene.planes[i] != oldValue.planes[i] {
                surfaces[i] = Surface(scene.planes[i], ratio: frames[i]?.heightOverWidth ?? 1)
            }
        }
    }
    fileprivate private(set) var frames = DesktopFrames()
    fileprivate private(set) var surfaces: [Surface]
    var pointer: GTPointer?
    let displays: [CGDirectDisplayID]
    var bounds: [CGRect]

    init(scene: GTScene, latest: [GTTexture?], displays: [CGDirectDisplayID]) {
        self.scene = scene
        self.displays = displays
        bounds = displays.map(CGDisplayBounds)
        surfaces = scene.planes.indices.map { Surface(scene.planes[$0], ratio: latest[$0]?.heightOverWidth ?? 1) }
        for i in latest.indices { frames[i] = latest[i] }
    }

    mutating func replace(_ frame: GTTexture, at index: Int) {
        if frame.heightOverWidth != frames[index]?.heightOverWidth {
            surfaces[index] = Surface(scene.planes[index], ratio: frame.heightOverWidth)
        }
        frames[index] = frame
    }

    var ready: Bool { !surfaces.isEmpty && surfaces.indices.allSatisfy { frames[$0] != nil } }
}

enum GTEyes {
    case mono, left, right, both

    func offset(_ index: Int, ipd: Double) -> Float {
        switch self {
        case .mono: return 0
        case .left: return Float(ipd * 0.0005)
        case .right: return Float(ipd * -0.0005)
        case .both: return Float(ipd * (index == 0 ? 0.0005 : -0.0005))
        }
    }
}

typealias GTPoseReader = () -> (rotation: simd_quatf, receivedAt: Double)

final class GTGPU {
    let device: MTLDevice
    let pipeline: MTLRenderPipelineState
    let depthState: MTLDepthStencilState
    let cache: CVMetalTextureCache

    init() throws {
        guard let device = MTLCreateSystemDefaultDevice() else { throw GTGraphicsError("需要支持Metal的GPU") }
        self.device = device
        let library = try device.makeLibrary(source: Self.shader, options: nil)
        let pipeline = MTLRenderPipelineDescriptor()
        pipeline.vertexFunction = library.makeFunction(name: "project")
        pipeline.fragmentFunction = library.makeFunction(name: "sampleDesktop")
        pipeline.colorAttachments[0].pixelFormat = .bgra8Unorm
        pipeline.depthAttachmentPixelFormat = .depth32Float
        self.pipeline = try device.makeRenderPipelineState(descriptor: pipeline)
        let depth = MTLDepthStencilDescriptor()
        depth.depthCompareFunction = .less
        depth.isDepthWriteEnabled = true
        var cache: CVMetalTextureCache?
        guard let depthState = device.makeDepthStencilState(descriptor: depth),
              CVMetalTextureCacheCreate(nil, nil, device, nil, &cache) == kCVReturnSuccess, let cache
        else { throw GTGraphicsError("无法初始化Metal纹理缓存") }
        self.depthState = depthState
        self.cache = cache
    }

    // Same unrolled arc, handedness and parallel-camera baseline as src/Renderer.cpp.
    // Interpolate UVs in perspective and sample the native desktop texture directly.
    private static let shader = """
    #include <metal_stdlib>
    using namespace metal;
    struct View { float4x4 clip; float4 arc; };
    struct Vertex { float4 position [[position]]; float2 uv; };
    vertex Vertex project(uint id [[vertex_id]], constant View& v [[buffer(0)]]) {
        float2 uv(float(id >> 1) * v.arc.y, 1.0 - float(id & 1));
        float3 local(uv.x - 0.5, 0.5 - uv.y, 0);
        if (v.arc.x > 0) {
            float angle = local.x * v.arc.x;
            float s = sin(0.5 * angle);
            local.x = sin(angle) / v.arc.x;
            local.z = -2 * s * s / v.arc.x;
        }
        return { v.clip * float4(local, 1), uv };
    }
    fragment float4 sampleDesktop(Vertex v [[stage_in]], constant float4& pointer [[buffer(0)]],
                                  texture2d<float> desktop [[texture(0)]],
                                  texture2d<float> cursor [[texture(1)]]) {
        constexpr sampler linearClamp(filter::linear, address::clamp_to_edge);
        float3 color = desktop.sample(linearClamp, v.uv).rgb;
        if (pointer.z > 0) {
            float2 p = (v.uv - pointer.xy) * pointer.zw;
            if (all(p >= 0) && all(p < 1)) {
                float4 c = cursor.sample(linearClamp, p, level(0));
                color = c.rgb + color * (1.0 - c.a);
            }
        }
        return float4(color, 1);
    }
    """
}

/// One private command queue and depth surface per output. A slow preview or
/// movie encoder cannot block the next GT drawable or exhaust its slots.
final class GTProjection {
    struct Timing {
        var receivedAt = 0.0, desktop = 0.0, cursor = 0.0, collect = 0.0
    }
    private struct Constants {
        var clip: simd_float4x4
        var arc: SIMD4<Float>
    }
    private struct Lens: Equatable {
        var width, height: Int
        var eyes: GTEyes
        var fov, ipd: Double

        func cameras() -> [(viewport: MTLViewport, projection: simd_float4x4)] {
            let count = eyes == .both ? 2 : 1
            let eyeWidth = width / count
            let x = 1 / tan(Float(fov) * .pi / 360)
            let y = x * Float(eyeWidth) / Float(height)
            let z: Float = 1000 / (1000 - 0.005)
            return (0..<count).map { eye in
                let viewport = MTLViewport(originX: Double(eye * eyeWidth), originY: 0,
                                           width: Double(eyeWidth), height: Double(height), znear: 0, zfar: 1)
                let offset = x * eyes.offset(eye, ipd: ipd)
                let projection = simd_float4x4(columns: (
                    [x, 0, 0, 0], [0, y, 0, 0], [0, 0, z, 1], [offset, 0, -0.005 * z, 0]
                ))
                return (viewport, projection)
            }
        }
    }

    let gpu: GTGPU
    let world: OSAllocatedUnfairLock<GTWorld>
    let pose: GTPoseReader
    private let queue: MTLCommandQueue
    // Confined to this output's serial queue. No mutable Metal descriptor
    // or depth attachment is shared with the other simultaneous outputs.
    private let pass = MTLRenderPassDescriptor()
    private var lens: Lens?
    private var cameras: [(viewport: MTLViewport, projection: simd_float4x4)] = []

    init(gpu: GTGPU, world: OSAllocatedUnfairLock<GTWorld>, pose: @escaping GTPoseReader) throws {
        guard let queue = gpu.device.makeCommandQueue(maxCommandBufferCount: 4) else {
            throw GTGraphicsError("无法创建Metal命令队列")
        }
        self.gpu = gpu
        self.world = world
        self.pose = pose
        self.queue = queue
        pass.colorAttachments[0].loadAction = .clear
        pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1)
        pass.colorAttachments[0].storeAction = .store
        pass.depthAttachment.loadAction = .clear
        pass.depthAttachment.clearDepth = 1
        pass.depthAttachment.storeAction = .dontCare
    }

    func render(to destination: MTLTexture, eyes: GTEyes) throws -> (MTLCommandBuffer, Timing) {
        let start = CACurrentMediaTime()
        let snapshot = world.withLock { $0 }
        var timing = Timing(desktop: snapshot.frames.a?.timestamp ?? 0,
                            collect: CACurrentMediaTime() - start)
        let scene = snapshot.scene
        // A WindowServer cursor query can block. As on Windows, do that
        // before either pose sampling path, never between the two eyes.
        var pointerIndex = -1
        var box = SIMD4<Float>.zero
        if scene.independentCursor, let pointer = snapshot.pointer, let location = CGEvent(source: nil)?.location {
            timing.cursor = CACurrentMediaTime()
            for (i, rect) in snapshot.bounds.enumerated() where rect.contains(location) {
                pointerIndex = i
                box = SIMD4(Float((location.x - rect.minX - pointer.hotSpot.x) / rect.width),
                            Float((location.y - rect.minY - pointer.hotSpot.y) / rect.height),
                            Float(rect.width / pointer.size.width), Float(rect.height / pointer.size.height))
                break
            }
        }
        let initialPose = scene.latePose ? nil : pose()
        let target = Lens(width: destination.width, height: destination.height,
                          eyes: eyes, fov: scene.fov, ipd: scene.ipd)
        if target != lens {
            if target.width != lens?.width || target.height != lens?.height {
                let desc = MTLTextureDescriptor.texture2DDescriptor(
                    pixelFormat: .depth32Float, width: target.width, height: target.height, mipmapped: false
                )
                // Depth is never sampled or stored. Apple GPUs can keep it on tile.
                desc.storageMode = gpu.device.supportsFamily(.apple1) ? .memoryless : .private
                desc.usage = .renderTarget
                guard let depth = gpu.device.makeTexture(descriptor: desc) else {
                    throw GTGraphicsError("无法创建深度纹理")
                }
                pass.depthAttachment.texture = depth
            }
            cameras = target.cameras()
            lens = target
        }
        pass.colorAttachments[0].texture = destination
        defer { pass.colorAttachments[0].texture = nil }
        guard let command = queue.makeCommandBuffer(), let first = snapshot.frames.a,
              let encoder = command.makeRenderCommandEncoder(descriptor: pass) else {
            throw GTGraphicsError("无法渲染视角")
        }
        encoder.setRenderPipelineState(gpu.pipeline)
        encoder.setDepthStencilState(gpu.depthState)
        encoder.setFragmentTexture(snapshot.pointer?.texture ?? first.texture, index: 1)
        let current = initialPose ?? pose()
        timing.receivedAt = current.receivedAt
        let view = simd_float4x4(current.rotation.normalized.inverse)
        var previousBox: SIMD4<Float>?
        for camera in cameras {
            encoder.setViewport(camera.viewport)
            let clipFromWorld = camera.projection * view
            for (i, surface) in snapshot.surfaces.enumerated() {
                guard let frame = snapshot.frames[i] else { continue }
                var c = Constants(clip: clipFromWorld * surface.model, arc: surface.arc)
                encoder.setVertexBytes(&c, length: MemoryLayout<Constants>.stride, index: 0)
                var pointer = pointerIndex == i ? box : .zero
                if pointer != previousBox {
                    encoder.setFragmentBytes(&pointer, length: MemoryLayout<SIMD4<Float>>.stride, index: 0)
                    previousBox = pointer
                }
                encoder.setFragmentTexture(frame.texture, index: 0)
                encoder.drawPrimitives(type: .triangleStrip, vertexStart: 0, vertexCount: surface.vertices)
            }
        }
        encoder.endEncoding()
        command.addCompletedHandler { [frames = snapshot.frames] _ in withExtendedLifetime(frames) {} }
        return (command, timing)
    }
}
