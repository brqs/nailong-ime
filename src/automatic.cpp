#include "automatic.h"
#include "input.h"

#include <ole2.h>
#include <UIAutomation.h>
#include <wrl.h>

#include <atomic>
#include <string_view>
#include <thread>

namespace {
using namespace Microsoft::WRL;

std::thread worker;
HANDLE stopEvent = nullptr;

// Odd generations are enabled. Toggling off and back on invalidates old callbacks.
std::atomic<unsigned> generation{0};
SRWLOCK sendLock = SRWLOCK_INIT;

bool IsFocused(IUIAutomation* uia, IUIAutomationElement* sender) {
    ComPtr<IUIAutomationElement> focused;
    BOOL same = FALSE;
    return SUCCEEDED(uia->GetFocusedElement(&focused)) && focused &&
           SUCCEEDED(uia->CompareElements(sender, focused.Get(), &same)) && same;
}

ComPtr<IUIAutomationTextRange> Selection(IUIAutomationTextPattern* text) {
    ComPtr<IUIAutomationTextRangeArray> ranges;
    ComPtr<IUIAutomationTextRange> range;
    int count = 0;
    if (FAILED(text->GetSelection(&ranges)) || !ranges ||
        FAILED(ranges->get_Length(&count)) || count != 1 ||
        FAILED(ranges->GetElement(0, &range))) {
        return nullptr;
    }
    return range;
}

bool IsSelected(IUIAutomationTextPattern* text, IUIAutomationTextRange* expected) {
    auto current = Selection(text);
    BOOL same = FALSE;
    return current && SUCCEEDED(current->Compare(expected, &same)) && same;
}

bool Matches(IUIAutomationTextRange* range, std::wstring_view commit) {
    // Request one extra UTF-16 unit so a matching prefix can never pass.
    BSTR actual = nullptr;
    const HRESULT hr = range->GetText(static_cast<int>(commit.size()) + 1, &actual);
    const bool same = SUCCEEDED(hr) && actual &&
                      std::wstring_view(actual, SysStringLen(actual)) == commit;
    SysFreeString(actual);
    return same;
}

bool Replace(IUIAutomation* uia, IUIAutomationElement* sender,
             std::wstring_view commit, unsigned token) {
    if (!(token & 1u) || !sender || !IsChineseCommit(commit) ||
        commit == kReplacement || !ModifiersUp()) {
        return false;
    }

    const HWND window = GetForegroundWindow();
    const HWND focus = FocusedControl(window);
    int pid = 0;
    BOOL password = TRUE, enabled = FALSE;
    if (!window || !focus || FAILED(sender->get_CurrentProcessId(&pid)) ||
        !pid || static_cast<DWORD>(pid) == GetCurrentProcessId() ||
        FAILED(sender->get_CurrentIsPassword(&password)) || password ||
        FAILED(sender->get_CurrentIsEnabled(&enabled)) || !enabled ||
        !IsFocused(uia, sender)) {
        return false;
    }

    ComPtr<IUIAutomationTextPattern> text;
    if (FAILED(sender->GetCurrentPatternAs(UIA_TextPatternId, IID_PPV_ARGS(&text))) || !text) {
        return false;
    }
    auto caret = Selection(text.Get());
    ComPtr<IUIAutomationTextRange> suffix;
    int width = 0;
    if (!caret || FAILED(caret->CompareEndpoints(TextPatternRangeEndpoint_Start, caret.Get(),
                                                 TextPatternRangeEndpoint_End, &width)) ||
        width != 0 || FAILED(caret->Clone(&suffix)) || !suffix) {
        return false;
    }

    // UIA character units can differ from UTF-16. Always verify the actual text.
    int units = 0;
    for (wchar_t ch : commit) {
        if (!IS_LOW_SURROGATE(ch)) ++units;
    }
    int moved = 0;
    if (FAILED(suffix->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character,
                                          -units, &moved)) ||
        moved != -units || !Matches(suffix.Get(), commit)) {
        return false;
    }

    // A slow provider might be reporting the previous commit after typing resumed.
    ComPtr<IUIAutomationTextEditPattern> edit;
    ComPtr<IUIAutomationTextRange> active;
    if (SUCCEEDED(sender->GetCurrentPatternAs(UIA_TextEditPatternId, IID_PPV_ARGS(&edit))) &&
        edit && (FAILED(edit->GetActiveComposition(&active)) || active)) {
        return false;
    }
    VARIANT readOnly{};
    const HRESULT hr = suffix->GetAttributeValue(UIA_IsReadOnlyAttributeId, &readOnly);
    const bool blocked = FAILED(hr) || (readOnly.vt == VT_BOOL && readOnly.boolVal);
    VariantClear(&readOnly);
    if (blocked || !IsFocused(uia, sender) || !IsSelected(text.Get(), caret.Get()) ||
        GetForegroundWindow() != window || FocusedControl(window) != focus ||
        !ModifiersUp() || generation.load() != token || FAILED(suffix->Select())) {
        return false;
    }

    if (!IsSelected(text.Get(), suffix.Get()) || !IsFocused(uia, sender)) return false;
    bool sent = false;
    if (Matches(suffix.Get(), commit)) {
        // Only the final input call is serialized with the toggle, never UIA calls.
        AcquireSRWLockExclusive(&sendLock);
        sent = generation.load() == token && SendNailong(window, focus);
        ReleaseSRWLockExclusive(&sendLock);
    }
    if (!sent && IsFocused(uia, sender) && IsSelected(text.Get(), suffix.Get())) {
        caret->Select();
    }
    return sent;
}

class CommitHandler final : public RuntimeClass<RuntimeClassFlags<ClassicCom>,
                                               IUIAutomationTextEditTextChangedEventHandler> {
public:
    explicit CommitHandler(IUIAutomation* uia) : uia_(uia) {}

    HRESULT STDMETHODCALLTYPE HandleTextEditTextChangedEvent(
        IUIAutomationElement* sender, TextEditChangeType type, SAFEARRAY* strings) override {
        const unsigned token = generation.load();
        if (!(token & 1u) || type != TextEditChangeType_CompositionFinalized ||
            !strings || SafeArrayGetDim(strings) != 1) {
            return S_OK;
        }
        VARTYPE vt = VT_EMPTY;
        LONG first = 0, last = 0;
        if (FAILED(SafeArrayGetVartype(strings, &vt)) || vt != VT_BSTR ||
            FAILED(SafeArrayGetLBound(strings, 1, &first)) ||
            FAILED(SafeArrayGetUBound(strings, 1, &last)) || first != last ||
            busy_.test_and_set()) {
            return S_OK;
        }
        BSTR commit = nullptr;
        if (SUCCEEDED(SafeArrayGetElement(strings, &first, &commit)) && commit) {
            Replace(uia_.Get(), sender, {commit, SysStringLen(commit)}, token);
        }
        SysFreeString(commit);
        busy_.clear();
        return S_OK;
    }

private:
    ComPtr<IUIAutomation> uia_;
    std::atomic_flag busy_ = ATOMIC_FLAG_INIT;
};

ComPtr<IUIAutomation3> CreateAutomation() {
    ComPtr<IUIAutomation3> uia;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&uia)))) {
        return nullptr;
    }
    return uia;
}

void Subscribe(HWND window, UINT message) {
    auto uia = CreateAutomation();
    auto handler = Make<CommitHandler>(uia.Get());
    ComPtr<IUIAutomationElement> root;
    const bool ready = uia && handler && SUCCEEDED(uia->GetRootElement(&root)) && root &&
        SUCCEEDED(uia->AddTextEditTextChangedEventHandler(
            root.Get(), TreeScope_Subtree, TextEditChangeType_CompositionFinalized,
            nullptr, handler.Get()));
    PostMessageW(window, message, ready ? 1 : 0, 0);
    if (ready) {
        WaitForSingleObject(stopEvent, INFINITE);
        uia->RemoveTextEditTextChangedEventHandler(root.Get(), handler.Get());
    }
}
} // namespace

bool StartAutomatic(HWND notifyWindow, UINT notifyMessage) {
    if (worker.joinable()) return false;
    SetAutomaticEnabled(false);
    stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!stopEvent) return false;
    try {
        worker = std::thread([=] {
            if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
                PostMessageW(notifyWindow, notifyMessage, 0, 0);
                return;
            }
            Subscribe(notifyWindow, notifyMessage);
            CoUninitialize();
        });
    } catch (...) {
        CloseHandle(stopEvent);
        stopEvent = nullptr;
        return false;
    }
    return true;
}

void SetAutomaticEnabled(bool enabled) {
    AcquireSRWLockExclusive(&sendLock);
    if (static_cast<bool>(generation.load() & 1u) != enabled) ++generation;
    ReleaseSRWLockExclusive(&sendLock);
}

void StopAutomatic() {
    SetAutomaticEnabled(false);
    if (!worker.joinable()) return;
    SetEvent(stopEvent);
    worker.join();
    CloseHandle(stopEvent);
    stopEvent = nullptr;
}

#ifdef NAILONG_TEST
bool TryAutomaticForTest(IUIAutomationElement* sender, std::wstring_view commit) {
    auto uia = CreateAutomation();
    return uia && Replace(uia.Get(), sender, commit, generation.load());
}
#endif
