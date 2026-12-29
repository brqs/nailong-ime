#pragma once
#include "rules.h"
#include <string>
#include <utility>

// Only consider an insertion at the old caret, or raw pinyin being replaced
// in place. Comparing the other side rejects arrow keys and cursor jumps.
inline std::wstring_view NewCommit(std::wstring_view oldLeft, std::wstring_view oldRight,
                                  std::wstring_view left, std::wstring_view right) {
    if (oldRight != right || oldLeft == left) return {};
    size_t common = 0;
    while (common < oldLeft.size() && common < left.size() && oldLeft[common] == left[common])
        ++common;
    const auto preedit = oldLeft.substr(common);
    if (preedit.size() > 80 ||
        preedit.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ'’") !=
        std::wstring_view::npos) return {};
    auto added = left.substr(common);
    if (added == kReplacement || !IsChineseCommit(added)) return {};
    return added;
}

struct AroundCaret {
    std::wstring left, right;
};

// A candidate must survive another sample. Never infer text from the first
// observation of a new control. Hold a paste while Ctrl is still down.
class Changes {
    AroundCaret last;
    std::wstring pending;
    bool initialized = false;
    unsigned held = 0;
public:
    std::wstring Update(AroundCaret now, bool modifiersUp) {
        if (!initialized || last.left != now.left || last.right != now.right) {
            auto added = initialized ? NewCommit(last.left, last.right, now.left, now.right)
                                     : std::wstring_view{};
            pending = added;
            initialized = true;
            held = 0;
            last = std::move(now);
            return {};
        }
        if (!modifiersUp) {
            if (++held >= 12) pending.clear();
            return {};
        }
        return std::exchange(pending, {});
    }
};
