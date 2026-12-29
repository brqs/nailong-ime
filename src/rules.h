#pragma once
#include <cstdint>
#include <string_view>

inline constexpr std::wstring_view kReplacement = L"奶龙";
inline constexpr size_t kMaxCommitUnits = 256;

// An IME result can include Latin letters, e.g. "A股". Do not intercept
// Enter-to-commit pinyin, emoji, punctuation-only results or malformed UTF-16.
inline bool IsChineseCommit(std::wstring_view text) {
    if (text.empty() || text.size() > kMaxCommitUnits) return false;
    bool han = false;
    for (size_t i = 0; i < text.size(); ++i) {
        uint32_t c = text[i];
        if (c >= 0xd800 && c <= 0xdbff) {
            if (++i == text.size()) return false;
            const uint32_t low = text[i];
            if (low < 0xdc00 || low > 0xdfff) return false;
            c = 0x10000 + ((c - 0xd800) << 10) + low - 0xdc00;
        }
        if (c < 0x20 || (c >= 0xdc00 && c <= 0xdfff) || c > 0x10ffff) return false;
        if ((c >= 0x3400 && c <= 0x4dbf) || (c >= 0x4e00 && c <= 0x9fff) ||
            (c >= 0xf900 && c <= 0xfaff) || (c >= 0x20000 && c <= 0x2ee5f) ||
            (c >= 0x2f800 && c <= 0x2fa1f) || (c >= 0x30000 && c <= 0x3347f) ||
            c == 0x3007) han = true;
    }
    return han;
}
