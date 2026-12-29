// End-to-end tests for the packaged application on a disposable Windows runner.
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <cwchar>

namespace {
constexpr wchar_t kApp[] = L"Nailong.InputHelper.1";
HWND field;

LRESULT CALLBACK TestProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SETFOCUS && field) SetFocus(field);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

template<class Check>
bool waitFor(Check done) {
    const auto deadline = GetTickCount64() + 2500;
    do {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (done()) return true;
        // Unlike Sleep, wake immediately for synchronous UIA provider calls.
        MsgWaitForMultipleObjectsEx(0, nullptr, 10, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    } while (GetTickCount64() < deadline);
    return false;
}

// UI Automation calls back into this thread. Keep pumping while the helper
// captures the initial caret or waits for the inserted text to stabilize.
void settle() {
    const auto deadline = GetTickCount64() + 450;
    waitFor([&] { return GetTickCount64() >= deadline; });
}

bool hasText(HWND edit, const wchar_t* expected) {
    wchar_t text[64]{};
    return SendMessageTimeoutW(edit, WM_GETTEXT, ARRAYSIZE(text), reinterpret_cast<LPARAM>(text),
                               SMTO_ABORTIFHUNG, 500, nullptr) && wcscmp(text, expected) == 0;
}

bool preparePaste(HWND window) {
    constexpr wchar_t phrase[] = L"早上好";
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, sizeof(phrase));
    if (!data) return false;
    void* buffer = GlobalLock(data);
    if (buffer) {
        std::memcpy(buffer, phrase, sizeof(phrase));
        GlobalUnlock(data);
        if (waitFor([&] { return OpenClipboard(window) != FALSE; })) {
            const bool ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data);
            CloseClipboard();
            if (ok) return true; // Clipboard now owns data.
        }
    }
    GlobalFree(data);
    return false;
}

bool checkAutomatic(HWND main, HWND window) {
    const auto focused = [&] { return GetForegroundWindow() == window && GetFocus() == field; };
    const auto hotkey = [&](int id, UINT key) {
        return focused() && PostMessageW(main, WM_HOTKEY, id, MAKELPARAM(MOD_ALT | MOD_CONTROL, key));
    };
    const auto expect = [&](const wchar_t* text) {
        if (waitFor([&] { return focused() && hasText(field, text); })) return true;
        wchar_t actual[64]{};
        GetWindowTextW(field, actual, ARRAYSIZE(actual));
        std::printf("Test EDIT mismatch, focus=%d, caret=%ld, UTF-16:", focused(),
                    static_cast<long>(SendMessageW(field, EM_GETSEL, 0, 0)));
        for (auto c : actual) {
            if (!c) break;
            std::printf(" %04x", static_cast<unsigned>(c));
        }
        std::puts("");
        return false;
    };
    std::puts("Default mode: paste in an external EDIT without IME events");
    if (!waitFor(focused)) return false;
    SendMessageW(field, EM_SETSEL, 1, 1);
    settle();
    SendMessageW(field, WM_PASTE, 0, 0);
    if (!expect(L"A奶龙B")) return false;

    std::puts("Pause conversion and paste unchanged");
    if (!hotkey(101, 'N')) return false;
    settle();
    SetWindowTextW(field, L"AwordB");
    SendMessageW(field, EM_SETSEL, 1, 1);
    SendMessageW(field, WM_PASTE, 0, 0);
    settle();
    if (!hasText(field, L"A早上好wordB")) return false;

    std::puts("Ctrl+Alt+V replaces a selection and inserts at a caret while paused");
    SendMessageW(field, EM_SETSEL, 4, 8);
    if (!hotkey(105, 'V') || !expect(L"A早上好奶龙B")) return false;
    SendMessageW(field, EM_SETSEL, 0, 0);
    if (!hotkey(105, 'V') || !expect(L"奶龙A早上好奶龙B")) return false;

    std::puts("Resume: preserve old Chinese text, caret moves and English");
    SetWindowTextW(field, L"A旧字B");
    SendMessageW(field, EM_SETSEL, 1, 1);
    if (!hotkey(101, 'N')) return false;
    settle();
    SendMessageW(field, EM_SETSEL, 3, 3);
    settle();
    if (!hasText(field, L"A旧字B") || SendMessageW(field, EM_GETSEL, 0, 0) != MAKELONG(3, 3)) return false;
    SendMessageW(field, WM_CHAR, 'x', 1);
    settle();
    if (!hasText(field, L"A旧字xB")) return false;
    std::puts("Convert only newly inserted Chinese without IME events");
    SendMessageW(field, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(L"你好"));
    return expect(L"A旧字x奶龙B");
}

bool check(HWND main, DWORD process, DWORD thread) {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"Nailong.TestPanel";
    wc.lpfnWndProc = TestProc;
    if (!RegisterClassW(&wc)) return false;
    HWND window = CreateWindowW(wc.lpszClassName, L"Panel test", WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 360, 120, nullptr, nullptr, wc.hInstance, nullptr);
    field = CreateWindowW(L"EDIT", L"AB", WS_CHILD | WS_VISIBLE | WS_BORDER,
        15, 10, 300, 36, window, nullptr, wc.hInstance, nullptr);
    if (!window || !field || !preparePaste(window)) return false;
    std::puts("Default mode: paste in the app sample without IME events");
    AllowSetForegroundWindow(process);
    PostMessageW(main, WM_COMMAND, 103, 0);
    HWND sample = FindWindowExW(main, nullptr, L"EDIT", nullptr);
    if (!sample || !waitFor([&] {
        GUITHREADINFO info{sizeof(info)};
        return IsWindowEnabled(GetDlgItem(main, 101)) && GetForegroundWindow() == main &&
               GetGUIThreadInfo(thread, &info) && info.hwndFocus == sample;
    })) return false;
    settle();
    PostMessageW(sample, WM_PASTE, 0, 0);
    if (!waitFor([&] { return hasText(sample, L"奶龙"); })) return false;

    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    SetFocus(field);
    if (!checkAutomatic(main, window)) return false;
    std::puts("External insertion passed. Checking floating window");
    for (UINT key : {UINT(VK_ESCAPE), UINT(VK_RETURN), 0u}) {
        SetWindowTextW(field, L"AB");
        SendMessageW(field, EM_SETSEL, 1, 1);
        if (!waitFor([&] { return GetForegroundWindow() == window && GetFocus() == field; })) {
            std::puts("Could not focus the test field");
            return false;
        }
        // Provide the activation right that a real user hotkey would confer.
        AllowSetForegroundWindow(process);
        PostMessageW(main, WM_HOTKEY, 102, MAKELPARAM(MOD_ALT | MOD_CONTROL, 'J'));
        HWND popup = nullptr;
        if (!waitFor([&] {
            popup = GetForegroundWindow();
            return popup && popup != main && GetWindowThreadProcessId(popup, nullptr) == thread;
        })) {
            std::puts("Panel did not open");
            return false;
        }
        HWND edit = FindWindowExW(popup, nullptr, L"EDIT", nullptr);
        if (!edit) return false;
        if (key) {
            if (!SendMessageTimeoutW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"你好"),
                                     SMTO_ABORTIFHUNG, 500, nullptr)) return false;
            PostMessageW(edit, WM_KEYDOWN, key, 0);
        } else {
            PostMessageW(edit, WM_PASTE, 0, 0); // No Enter, no WM_IME_COMPOSITION.
        }
        if (!waitFor([&] {
            return !IsWindowVisible(popup) && GetForegroundWindow() == window && GetFocus() == field &&
                   hasText(field, key == VK_ESCAPE ? L"AB" : L"A奶龙B");
        })) {
            std::printf("Panel failed to restore destination or text, key %u\n", key);
            return false;
        }
        std::puts(key == VK_ESCAPE ? "Cancel preserved text" :
                  key == VK_RETURN ? "Enter inserted at original caret" : "Panel auto-committed paste");
    }
    DestroyWindow(window);
    return true;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    // This test intentionally replaces the clipboard. Never run on a personal
    // desktop or on a self-hosted runner, even with the command-line opt-in.
    const auto envIs = [](const wchar_t* key, const wchar_t* expected) {
        wchar_t value[32]{};
        return GetEnvironmentVariableW(key, value, ARRAYSIZE(value)) == wcslen(expected) &&
               wcscmp(value, expected) == 0;
    };
    if (argc != 3 || wcscmp(argv[1], L"--isolated-desktop") != 0 ||
        !envIs(L"GITHUB_ACTIONS", L"true") || !envIs(L"RUNNER_ENVIRONMENT", L"github-hosted") ||
        FindWindowW(kApp, nullptr)) return 1;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(argv[2], nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return 1;
    WaitForInputIdle(pi.hProcess, 3500);
    HWND main = FindWindowW(kApp, L"奶龙输入助手");
    const bool found = main && GetWindowThreadProcessId(main, nullptr) == pi.dwThreadId;
    const bool ok = found && check(main, pi.dwProcessId, pi.dwThreadId);
    if (found) PostMessageW(main, WM_COMMAND, 104, 0);
    const bool exited = waitFor([&] { return WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0; });
    if (!exited) std::puts("Application did not exit");
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok && exited ? 0 : 1;
}
