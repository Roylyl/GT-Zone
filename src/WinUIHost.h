#pragma once
#include <windows.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Microsoft.UI.h>
#include <winrt/Microsoft.UI.Interop.h>
#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Content.h>
#include <winrt/Microsoft.UI.Xaml.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Hosting.h>
#include <winrt/Microsoft.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Microsoft.UI.Xaml.Markup.h>
#include <winrt/Microsoft.UI.Xaml.XamlTypeInfo.h>
#include <MddBootstrap.h>

namespace gt_winui {
namespace xaml=winrt::Microsoft::UI::Xaml;
struct App : xaml::ApplicationT<App,xaml::Markup::IXamlMetadataProvider> {
    xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider controls;
    void initResources(){
        Resources().MergedDictionaries().Append(xaml::Controls::XamlControlsResources());
    }
    auto GetXamlType(winrt::Windows::UI::Xaml::Interop::TypeName const& type){ return controls.GetXamlType(type); }
    auto GetXamlType(winrt::hstring const& name){ return controls.GetXamlType(name); }
    auto GetXmlnsDefinitions(){ return controls.GetXmlnsDefinitions(); }
};
}

// One WinUI 3 island in the existing STA. No extra pump is needed; dispatch
// all child-window messages in the normal Win32 message loop.
struct WinUIHost {
    winrt::Microsoft::UI::Xaml::Controls::Grid root{nullptr};
    HRESULT error{S_OK};
    HWND frame{};
    winrt::Microsoft::UI::Dispatching::DispatcherQueueController controller{nullptr};
    winrt::Microsoft::UI::Xaml::Hosting::WindowsXamlManager manager{nullptr};
    winrt::Microsoft::UI::Xaml::Hosting::DesktopWindowXamlSource source{nullptr};
    bool bootstrapped{};
    winrt::com_ptr<gt_winui::App> application;

    WinUIHost() = default;
    WinUIHost(const WinUIHost&) = delete;
    WinUIHost& operator=(const WinUIHost&) = delete;
    ~WinUIHost() { stop(); }

    bool start(HWND hwnd) noexcept {
        using namespace winrt::Microsoft::UI;
        using namespace Xaml::Hosting;
        if(source)return true;
        error=MddBootstrapInitialize(0x00010008,nullptr,{});
        if(FAILED(error))return false;
        bootstrapped=true;
        try {
            frame=hwnd;
            auto queue=Dispatching::DispatcherQueue::GetForCurrentThread();
            if(!queue){
                controller=Dispatching::DispatcherQueueController::CreateOnCurrentThread();
                queue=controller.DispatcherQueue();
            }
            queue.EnsureSystemDispatcherQueue();
            application=winrt::make_self<gt_winui::App>();
            manager=WindowsXamlManager::InitializeForCurrentThread();
            application->initResources();
            source=DesktopWindowXamlSource();
            source.Initialize(GetWindowIdFromWindow(frame));
            root=Xaml::Controls::Grid();
            source.Content(root);
            source.TakeFocusRequested([](auto const& island,auto const& args) {
                using Reason=XamlSourceFocusNavigationReason;
                auto reason=args.Request().Reason();
                if(reason!=Reason::First && reason!=Reason::Last)return;
                static thread_local bool moving=false;
                if(moving)return;
                moving=true;
                try { island.NavigateFocus(XamlSourceFocusNavigationRequest(reason)); } catch(...) {}
                moving=false;
            });
            resize();
            source.SiteBridge().Show();
            return true;
        } catch(...) {
            error=winrt::to_hresult();
            stop();
            return false;
        }
    }
    void resize() noexcept {
        RECT rc{};
        if(!source || !GetClientRect(frame,&rc) || !rc.right || !rc.bottom)return;
        try { source.SiteBridge().MoveAndResize({0,0,rc.right,rc.bottom}); }
        catch(...) { error=winrt::to_hresult(); }
    }
    void focus() noexcept {
        using namespace winrt::Microsoft::UI::Xaml::Hosting;
        if(!source || !root)return;
        try { source.NavigateFocus(XamlSourceFocusNavigationRequest(XamlSourceFocusNavigationReason::Restore)); }
        catch(...) { error=winrt::to_hresult(); }
    }
    // Call after controls and their event handlers have been released.
    void stop() noexcept {
        frame=nullptr;
        root=nullptr;
        if(source){
            try { source.Close(); } catch(...) {}
            source=nullptr;
        }
        if(manager){
            try { manager.Close(); } catch(...) {}
            manager=nullptr;
        }
        application=nullptr;
        if(controller){
            try { controller.ShutdownQueue(); } catch(...) {}
            controller=nullptr;
        }
        if(bootstrapped){
            MddBootstrapShutdown();
            bootstrapped=false;
        }
    }
};
