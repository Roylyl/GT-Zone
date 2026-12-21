#include "UpdateCheck.h"
#include <cstdio>
#include <cwchar>

int wmain(int argc, wchar_t** argv) {
    winrt::init_apartment();
    using namespace gt_updates;
    int errors = 0;
    auto expect = [&](bool ok, const char* label) {
        if (!ok) { ++errors; std::printf("FAIL %s\n", label); }
    };
    UpdateCheck check;
    expect(!check.status().busy && !check.status().available, "initial state");
    Schedule timer;
    expect(timer.due(1000,true) && !timer.due(3600999,true) &&
           timer.due(3601000,true) && !timer.due(3601001,true), "startup and hourly checks");
    expect(timer.due(18001000,true) && !timer.due(18001001,true), "resume without catch-up burst");
    expect(!timer.due(18001002,false) && !timer.due(21601002,false) &&
           timer.due(21601003,true), "automatic checks disabled then re-enabled");
    auto newest = response(200, R"([
      {"tag_name":"V2.0.2","draft":false,"prerelease":false},
      {"tag_name":"v2.0.10","draft":false,"prerelease":false,"html_url":"https://example.org/"},
      {"tag_name":"V2.0.9","draft":false,"prerelease":false},
      {"tag_name":"V2.1.0","draft":false,"prerelease":true},
      {"tag_name":"V3.0.0","draft":true,"prerelease":false},
      {"tag_name":"V4.0.0-beta","draft":false,"prerelease":false},
      {"tag_name":"V5.0.0"},
      {"tag_name":"V6.0.0/../other","draft":false,"prerelease":false}
    ])");
    expect(newest.available && !newest.busy &&
        newest.url == L"https://github.com/Roylyl/GT-Zone/releases/tag/v2.0.10", "stable numeric maximum and fixed host");
    expect(response(200, R"([{"tag_name":"V2.0.1","draft":false,"prerelease":false}])").available, "V2.0.1");
    auto same = response(200, R"([{"tag_name":"2.0.0","draft":false,"prerelease":false}])");
    expect(!same.available && same.url.empty() && same.text == L"已是最新版本", "equal version");
    expect(!response(200, R"([{"tag_name":"V1.2.0","draft":false,"prerelease":false}])").available, "ignore previous major");
    expect(version(L"V1.2.0") > version(L"v1.1.99") && version(L"2.0.0") > version(L"V1.99.99"), "major and minor");
    for (auto s : {L"V", L"1.1", L"v1..0", L"1.0.0.0", L"01.2.1", L"1.2.3?x", L"1.2.4294967296", L"-1.0.0"})
        expect(!version(s), "reject invalid tags");
    for (auto bad : {response(200, "[]"), response(200, "{}"), response(200, "bad data"), response(404, ""),
                     response(403, ""), response(429, ""), response(302, ""), failed(ERROR_WINHTTP_TIMEOUT)})
        expect(!bad.available && !bad.busy && bad.url.empty() && !bad.text.empty() && bad.text != same.text,
               "absence and errors must not claim current");
    if (errors) return 1;
    std::printf("PASS schedule, release filtering, versions, fixed URLs and error states\n");
    if (argc == 2 && !std::wcscmp(argv[1], L"--live")) {
        check.start();
        for (int i = 0; i < 250 && check.status().busy; ++i) Sleep(100);
        auto result = check.status();
        std::printf("GitHub: %s\n", winrt::to_string(result.text).c_str());
        if (result.busy) return 2;
    }
    winrt::uninit_apartment();
    return 0;
}
