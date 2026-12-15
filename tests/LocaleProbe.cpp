#include "AppLocale.h"
#include <cstdio>

int main() {
    using i18n::Language;
    using i18n::detail::systemLanguage;
    using i18n::tr;
    if (systemLanguage(0x0804) != Language::Simplified || systemLanguage(0x1004) != Language::Simplified ||
        systemLanguage(0x0404) != Language::Traditional || systemLanguage(0x0c04) != Language::Traditional ||
        systemLanguage(0x1404) != Language::Traditional || systemLanguage(0x7c04) != Language::Traditional ||
        systemLanguage(0x0409) != Language::English || systemLanguage(0x0411) != Language::English) return 1;
    i18n::set(Language::English);
    if (tr(L"GT-Zone控制台") != L"GT-Zone Console" ||
        tr(L"发现新版本V1.0.12") != L"Update available · V1.0.12" ||
        tr(L"简体中文") != L"简体中文" || tr(L"繁體中文") != L"繁體中文" ||
        tr(L"GT 3941:AF50") != L"GT 3941:AF50") return 2;
    if (tr(L"传感器校准")!=L"Calibration" || tr(L"阅读保持")!=L"Reading Hold" ||
        tr(L"软件耗时（ms）")!=L"Software timings (ms)" || tr(L"中")!=L"Medium")return 6;
    i18n::set(Language::Traditional);
    if (tr(L"打开GT-Zone控制台") != L"開啟GT-Zone控制台" || tr(L"语言") != L"語言" ||
        tr(L"关闭控制台？") != L"關閉控制台？" || tr(L"设置") != L"設定") return 3;
    if (tr(L"传感器校准")!=L"感測器校準" || tr(L"磁力计防漂移")!=L"磁力計防漂移" ||
        tr(L"阅读保持")!=L"閱讀保持")return 7;
    i18n::set(Language::Simplified);
    if (tr(L"GT全屏及实屏预览") != L"GT全屏及实屏预览") return 4;
    i18n::set(Language::System);
    if (i18n::detail::active.load() != systemLanguage()) return 5;
    std::puts("PASS system language mapping, language changes, tray, dialog and dynamic labels");
}
