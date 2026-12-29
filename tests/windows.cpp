#include <windows.h>
#include <ole2.h>
#include <UIAutomation.h>
#include <wrl/client.h>

#include <cstdio>
#include <cwchar>
#include <iterator>

#include "automatic.h"

namespace {
using Microsoft::WRL::ComPtr;

constexpr int skipped = 77;
constexpr wchar_t hostClass[] = L"Nailong.Integration.Host";
constexpr UINT prepare = WM_APP + 1;
constexpr UINT verify = WM_APP + 2;

struct Example {
    const char* name;
    const wchar_t* text;
    const wchar_t* commit;
    int start, end;
    const wchar_t* replacement = nullptr; // nullptr means the edit must stay unchanged.
    bool enabled = true;
    bool password = false;
};

constexpr Example cases[] = {
    {"disabled", L"前缀你好", L"你好", 4, 4, nullptr, false},
    {"moved caret", L"前缀你好", L"你好", 2, 2},
    {"nonempty selection", L"前缀你好", L"你好", 2, 4},
    {"wrong suffix", L"前缀你好", L"再见", 4, 4},
    {"empty commit", L"前缀你好", L"", 4, 4},
    {"already converted", L"前缀奶龙", L"奶龙", 4, 4},
    {"password field", L"前缀你好", L"你好", 4, 4, nullptr, true, true},
    {"confirmed suffix", L"前缀早上好", L"早上好", 5, 5, L"前缀奶龙"},
    {"mid-line commit", L"前缀你后缀", L"你", 3, 3, L"前缀奶龙后缀"},
};

// Only indices cross the process boundary. In particular the worker never
// requests the contents of a password field, even from the test process.
LRESULT CALLBACK hostProc(HWND window, UINT message, WPARAM index, LPARAM param) {
    if ((message == prepare || message == verify) && index < std::size(cases)) {
        const auto& test = cases[index];
        HWND edit = GetDlgItem(window, test.password ? 2 : 1);
        if (message == prepare) {
            if (!SetWindowTextW(edit, test.text)) return FALSE;
            SetFocus(edit);
            SendMessageW(edit, EM_SETSEL, test.start, test.end);
            return GetFocus() == edit;
        }
        if (!test.replacement && SendMessageW(edit, EM_GETSEL, 0, 0) != MAKELONG(test.start, test.end))
            return FALSE;
        wchar_t text[64]{};
        GetWindowTextW(edit, text, static_cast<int>(std::size(text)));
        return wcscmp(text, test.replacement ? test.replacement : test.text) == 0;
    }
    if (message == WM_TIMER && index == 1) {
        DestroyWindow(window);
        return 0;
    }
    if (message == WM_DESTROY) PostQuitMessage(0);
    return DefWindowProcW(window, message, index, param);
}

int host() {
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = hostClass;
    wc.lpfnWndProc = hostProc;
    if (!RegisterClassW(&wc)) return 1;
    HWND window = CreateWindowW(hostClass, L"Nailong integration test", WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, 420, 150, nullptr, nullptr, wc.hInstance, nullptr);
    if (!window || !SetTimer(window, 1, 20000, nullptr)) return 1;
    for (int i = 0; i < 2; ++i) {
        const DWORD style = WS_CHILD | WS_VISIBLE | WS_BORDER | (i ? ES_PASSWORD : 0);
        if (!CreateWindowW(L"EDIT", L"", style, 8, 8 + 40 * i, 360, 32, window,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(i + 1)), wc.hInstance, nullptr)) return 1;
    }
    ShowWindow(window, SW_SHOW);
    SetForegroundWindow(window);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

template<class Predicate>
bool until(DWORD timeout, Predicate ready) {
    const auto deadline = GetTickCount64() + timeout;
    do {
        if (ready()) return true;
        Sleep(20);
    } while (GetTickCount64() < deadline);
    return false;
}

bool request(HWND window, UINT message, size_t index) {
    DWORD_PTR result = 0;
    return SendMessageTimeoutW(window, message, index, 0, SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 500, &result)
        && result != 0;
}

int exercise(IUIAutomation* automation, HWND window, DWORD thread) {
    if (!until(2500, [&] { return GetForegroundWindow() == window; })) {
        std::puts("SKIP: test window cannot take foreground focus on this desktop");
        return skipped;
    }
    for (size_t i = 0; i < std::size(cases); ++i) {
        const auto& test = cases[i];
        std::printf("Testing %s\n", test.name);
        SetAutomaticEnabled(test.enabled);
        if (!request(window, prepare, i)) return 1;
        HWND edit = GetDlgItem(window, test.password ? 2 : 1);
        ComPtr<IUIAutomationElement> sender;
        if (!edit || !until(1500, [&] {
            UIA_HWND handle{};
            return GetForegroundWindow() == window
                && SUCCEEDED(automation->GetFocusedElement(sender.ReleaseAndGetAddressOf())) && sender
                && SUCCEEDED(sender->get_CurrentNativeWindowHandle(&handle)) && handle == edit;
        })) {
            std::puts("Failed to obtain the test EDIT via UI Automation");
            return 1;
        }

        GUITHREADINFO focus{sizeof(GUITHREADINFO)};
        if (!GetGUIThreadInfo(thread, &focus) || focus.hwndFocus != edit || GetForegroundWindow() != window) {
            std::puts("Aborting because the test EDIT lost focus");
            return 1;
        }
        const bool accepted = TryAutomaticForTest(sender.Get(), test.commit);
        if (accepted != (test.replacement != nullptr)) {
            std::puts("Unexpected SendInput decision");
            return 1;
        }
        // SendInput queues events. Give unexpected input time to arrive in
        // negative tests, and poll for the complete result in positive tests.
        if (!accepted) Sleep(80);
        if (!until(accepted ? 2000 : 0, [&] { return request(window, verify, i); })) {
            std::puts("Unexpected EDIT text or selection");
            return 1;
        }
    }
    return 0;
}

int worker() {
    BOOL receivesInput = FALSE;
    if (!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_IO,
                                   &receivesInput, sizeof(receivesInput), nullptr) || !receivesInput) {
        std::puts("SKIP: no interactive input desktop");
        return skipped;
    }
    ComPtr<IUIAutomation> automation;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation)))) return 1;
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH) return 1;
    wchar_t args[] = L"NailongTest --run-integration --host";
    STARTUPINFOW startup{sizeof(STARTUPINFOW)};
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(path, args, nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &child)) return 1;
    HWND window = nullptr;
    int result = 1;
    if (until(3000, [&] {
        HWND current = nullptr;
        while ((current = FindWindowExW(nullptr, current, hostClass, nullptr))) {
            if (GetWindowThreadProcessId(current, nullptr) == child.dwThreadId) {
                window = current;
                return IsWindowVisible(window) != FALSE;
            }
        }
        return false;
    })) {
        result = exercise(automation.Get(), window, child.dwThreadId);
    } else {
        std::puts("Test host failed to start");
    }
    SetAutomaticEnabled(false);
    if (window) PostMessageW(window, WM_CLOSE, 0, 0);
    WaitForSingleObject(child.hProcess, 1500);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return result;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2 || wcscmp(argv[1], L"--run-integration") != 0) {
        std::puts("SKIP: pass --run-integration to test real desktop input");
        return skipped;
    }
    if (argc == 3 && wcscmp(argv[2], L"--host") == 0) return host();
    if (argc != 2 || FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    const int result = worker();
    CoUninitialize();
    return result;
}
