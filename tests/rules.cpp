#include "changes.h"
#include <iostream>
#include <string>

int main() {
    int failed = 0;
    auto check = [&](bool passed, const char* name) {
        if (!passed) { ++failed; std::cerr << "Failed: " << name << '\n'; }
    };
    check(kReplacement == L"奶龙", "literal output");
    check(IsChineseCommit(L"你好"), "word");
    check(IsChineseCommit(L"晚饭想吃什么？"), "sentence");
    check(IsChineseCommit(L"A股"), "mixed");
    check(IsChineseCommit(L"\U00020000"), "supplementary Han");
    check(IsChineseCommit(L"奶龙"), "valid result in floating mode");
    check(!IsChineseCommit(L""), "cancellation");
    check(!IsChineseCommit(L"nihao"), "raw pinyin");
    check(!IsChineseCommit(L"123，。！？"), "digits and punctuation");
    check(!IsChineseCommit(L"\U0001F432"), "emoji");
    check(!IsChineseCommit(L"一\n二"), "line break");
    check(!IsChineseCommit(std::wstring{L'好', 0xd800}), "invalid surrogate");
    check(!IsChineseCommit(std::wstring{0xdc00, L'好'}), "isolated low surrogate");
    check(!IsChineseCommit(std::wstring_view(L"你\0好", 3)), "embedded null");
    check(IsChineseCommit(std::wstring(256, L'好')), "maximum length");
    check(!IsChineseCommit(std::wstring(257, L'好')), "too long");
    check(NewCommit(L"A", L"B", L"A你好", L"B") == L"你好", "mid-line paste");
    check(NewCommit(L"Ani'hao", L"B", L"A你好", L"B") == L"你好", "pinyin replaced");
    check(NewCommit(L"A", L"你好B", L"A你好", L"B").empty(), "arrow keys");
    check(NewCommit(L"之前", L"", L"新的内容", L"").empty(), "unrelated rewrite");
    check(NewCommit(L"你好", L"", L"你好你好", L"") == L"你好", "repeated text");
    check(NewCommit(L"前", L"", L"前奶龙", L"").empty(), "no recursion");
    check(NewCommit(L"", L"", L"nihao ", L"").empty(), "literal space");
    check(NewCommit(L"wo", L"", L"", L"").empty(), "escape");
    Changes diff;
    check(diff.Update({L"原文", L"B"}, true).empty(), "baseline only");
    check(diff.Update({L"原文你好", L"B"}, false).empty(), "first observation");
    check(diff.Update({L"原文你好", L"B"}, false).empty(), "ctrl held");
    check(diff.Update({L"原文你好", L"B"}, true) == L"你好", "stable after Ctrl+V");
    check(diff.Update({L"原文你好", L"B"}, true).empty(), "one-shot");
    diff.Update({L"原文你好新", L"B"}, true);
    diff.Update({L"原文你好", L"新B"}, true);
    check(diff.Update({L"原文你好", L"新B"}, true).empty(), "cancel when caret moves");
    return failed ? 1 : 0;
}
