#import <Foundation/Foundation.h>
#include "../../src/AppLocale.h"

extern "C" void GTSetLanguage(int language) {
    i18n::set(static_cast<i18n::Language>(language));
}

extern "C" int GTCurrentLanguage(void) {
    return static_cast<int>(i18n::detail::active.load(std::memory_order_relaxed));
}

extern "C" NSString *GTTranslate(NSString *text) {
    if (GTCurrentLanguage() == static_cast<int>(i18n::Language::Simplified)) return text;
    // wchar_t on macOS is UTF-32. Keep the English and Traditional Chinese
    // phrase matching shared with the Windows console, including status lines.
    static_assert(sizeof(wchar_t) == 4);
    NSData *data = [text dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
    if (!data.length) return text;
    auto translated = i18n::tr(std::wstring(static_cast<const wchar_t *>(data.bytes),
                                            data.length / sizeof(wchar_t)));
    return [[NSString alloc] initWithBytes:translated.data()
                                    length:translated.size() * sizeof(wchar_t)
                                  encoding:NSUTF32LittleEndianStringEncoding] ?: text;
}
