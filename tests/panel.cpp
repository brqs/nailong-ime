// Run only in an isolated CI desktop. Start the actual packaged app, give it
// the panel hotkey message, and check that Enter/cancel go to the right place.
#include <windows.h>
#include <cstdio>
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
        Sleep(10);
    } while (GetTickCount64() < deadline);
    return false;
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
    if (!window || !field) return false;
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    SetFocus(field);
    SendMessageW(field, EM_SETSEL, 1, 1);
    for (UINT key : {UINT(VK_ESCAPE), UINT(VK_RETURN)}) {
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
        if (!edit || !SendMessageW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"你好"))) return false;
        PostMessageW(edit, WM_KEYDOWN, key, 0);
        if (!waitFor([&] {
            wchar_t text[16]{};
            GetWindowTextW(field, text, ARRAYSIZE(text));
            return !IsWindowVisible(popup) && GetForegroundWindow() == window && GetFocus() == field &&
                   wcscmp(text, key == VK_ESCAPE ? L"AB" : L"A奶龙B") == 0;
        })) {
            std::printf("Panel failed to restore destination or text, key %u\n", key);
            return false;
        }
        std::puts(key == VK_ESCAPE ? "Cancel preserved text" : "Panel inserted at original caret");
    }
    DestroyWindow(window);
    return true;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc != 3 || wcscmp(argv[1], L"--isolated-desktop") != 0 ||
        FindWindowW(kApp, nullptr)) return 1;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(argv[2], nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return 1;
    WaitForInputIdle(pi.hProcess, 3500);
    HWND main = FindWindowW(kApp, L"奶龙输入助手");
    const bool found = main && GetWindowThreadProcessId(main, nullptr) == pi.dwThreadId;
    const bool ok = found && check(main, pi.dwProcessId, pi.dwThreadId);
    if (found) PostMessageW(main, WM_COMMAND, 104, 0);
    const bool exited = WaitForSingleObject(pi.hProcess, 2500) == WAIT_OBJECT_0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return ok && exited ? 0 : 1;
}
