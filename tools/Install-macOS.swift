// Local install only. The build product stays locally signed and unchanged.
import AppKit

let fm = FileManager.default
let target = URL(fileURLWithPath: "/Applications/GT-Zone.app", isDirectory: true)
let bundleID = "top.roylyl.GT-Zone"

struct InstallError: LocalizedError {
    let errorDescription: String?
    init(_ message: String) { errorDescription = message }
}

func install() throws {
    guard CommandLine.arguments.count == 2 else { throw InstallError("缺少GT-Zone.app路径") }
    let source = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
    guard source != target, Bundle(url: source)?.bundleIdentifier == bundleID,
          fm.isExecutableFile(atPath: source.appendingPathComponent("Contents/MacOS/GT-Zone").path)
    else { throw InstallError("未找到可安装的GT-Zone构建") }
    let replacing = fm.fileExists(atPath: target.path)
    if replacing {
        guard try target.resourceValues(forKeys: [.isSymbolicLinkKey]).isSymbolicLink != true,
              Bundle(url: target)?.bundleIdentifier == bundleID else {
            throw InstallError("目标不是GT-Zone应用，已保留原文件")
        }
    }
    // Finish copying and any local signing before disturbing a live session.
    let folder = try fm.url(for: .itemReplacementDirectory, in: .userDomainMask,
                            appropriateFor: target, create: true)
    defer { try? fm.removeItem(at: folder) }
    let staged = folder.appendingPathComponent("GT-Zone.app", isDirectory: true)
    try fm.copyItem(at: source, to: staged)
    if let identity = ProcessInfo.processInfo.environment["GTZONE_SIGN_IDENTITY"], !identity.isEmpty {
        let sign = Process()
        sign.executableURL = URL(fileURLWithPath: "/usr/bin/codesign")
        sign.arguments = ["--force", "--options", "runtime", "--timestamp=none", "--sign", identity, staged.path]
        try sign.run()
        sign.waitUntilExit()
        guard sign.terminationStatus == 0 else { throw InstallError("本地签名失败，未替换旧版") }
    }
    for app in NSRunningApplication.runningApplications(withBundleIdentifier: bundleID)
        where app.bundleURL?.standardizedFileURL == target {
        // applicationShouldTerminate drains the movie writer and restores
        // windows and display topology before acknowledging termination.
        guard app.terminate() else { throw InstallError("无法正常退出旧版，已取消安装") }
        let timeout = Date().addingTimeInterval(30)
        while !app.isTerminated && Date() < timeout {
            RunLoop.current.run(until: Date().addingTimeInterval(0.1))
        }
        guard app.isTerminated else { throw InstallError("旧版仍在退出，已取消安装") }
    }
    if replacing {
        _ = try fm.replaceItemAt(target, withItemAt: staged, options: .usingNewMetadataOnly)
    } else {
        try fm.moveItem(at: staged, to: target)
    }
    print("已安装到\(target.path)")
}

do { try install() }
catch {
    FileHandle.standardError.write(Data((error.localizedDescription + "\n").utf8))
    exit(1)
}
