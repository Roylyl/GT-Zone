#pragma once
#include <windows.h>
#include <chrono>
#include <memory>
#include <string>
#include <vector>
#include "FrameLatency.h"
#include "Stereo.h"
namespace gt_capture { class Control; }

struct Plane {
    float yaw, pitch;      // Degrees, right and up positive, relative to the anchor.
    float width, distance; // Metres, measured at the middle of the plane.
    float curve{};         // Horizontal arc in degrees; width is its unrolled length.
    float arcRadians() const noexcept {
        return curve>0.f ? std::min(curve,180.f)*.01745329252f : 0.f;
    }
};

struct RenderStats {
    static constexpr int maxScreens = 4;
    double fps{}, mirrorFps{};
    double captureFps[maxScreens]{};
    int widths[maxScreens]{}, heights[maxScreens]{};
    int outputWidth{}, outputHeight{};
    bool waitable{};
    bool mmcss{},cpuBoost{};
    int gpuPriority{};
    double dxgiFps{-1}, intervalMs{-1};
    unsigned stalls{}, mirrorDeferred{};
    bool presented{}, latePose{};
    unsigned skipped{};
    double waitMs{-1}, captureMs{-1}, presentCpuMs{-1};
    double desktopMs{-1}, cursorMs{-1}; // Fresh WGC frame A / sampled pointer to Present call.
    unsigned cursorMask{};
    std::chrono::steady_clock::time_point submittedAt{};
};

// Keep this object on the render thread in a WinRT MTA.
class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    bool start(HWND target, const std::vector<HMONITOR>& sources, std::wstring& error,
               unsigned outputHz=120, const std::vector<unsigned>& sourceHz={}, HWND mirror=nullptr,
               bool prioritizeGT=true, stereo::Config display={},bool fastCursor=false);
    // Call immediately before polling the IMU. draw() also supports callers
    // without this step, and reports any errors encountered preparing a frame.
    void waitForFrame() noexcept;
    void captureTo(gt_capture::Control& control,bool fullSbs,bool audio,unsigned videoHeight=2160,unsigned fps=60,unsigned eye=0);
    bool waitForVideo() noexcept;
    void drawVideo(float x,float y,float z,float w,float fov,const std::vector<Plane>& planes);
    // Optional late-pose path. Pass the same FOV and planes to draw().
    // It prepares scene geometry and GPU upload space before sampling the IMU.
    void waitForFrame(float horizontalFovDeg, const std::vector<Plane>& planes) noexcept;
    bool draw(float x, float y, float z, float w, float horizontalFovDeg,
              const std::vector<Plane>& planes, std::wstring& error);
    void stop();
    RenderStats stats() const;
#ifdef GT_ZONE_CAPTURE_TEST
    static void checkCaptureView(unsigned output,unsigned rate,unsigned eye,unsigned height);
#endif
#ifdef GT_ZONE_MOTION
    bool samplePixel(unsigned& rgb);
    static bool checkSoftwareRenderer(std::wstring& error);
#endif
#ifdef GT_ZONE_ACCEPTANCE
    // The shipping application contains no CPU readback or reduced-resolution path.
    bool readPixel(int x, int y, unsigned int& rgb);
    bool compareDetail(const wchar_t* nativeFile, const wchar_t* reducedFile, double& direct, double& reduced);
#endif
private:
    struct State;
    std::unique_ptr<State> state;
};
