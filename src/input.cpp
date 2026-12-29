#include "input.h"

HWND FocusedControl(HWND expectedForeground) {
    if (!expectedForeground || GetForegroundWindow() != expectedForeground) return nullptr;
    DWORD thread = GetWindowThreadProcessId(expectedForeground, nullptr);
    GUITHREADINFO info{sizeof(info)};
    if (!thread || !GetGUIThreadInfo(thread, &info) || info.hwndActive != expectedForeground ||
        (info.flags & (GUI_INMENUMODE | GUI_INMOVESIZE | GUI_POPUPMENUMODE))) return nullptr;
    return info.hwndFocus;
}

bool ModifiersUp() {
    for (int vk : {VK_CONTROL, VK_SHIFT, VK_MENU, VK_LWIN, VK_RWIN}) {
        if (GetAsyncKeyState(vk) & 0x8000) return false;
    }
    return true;
}

bool SendNailong(HWND expectedForeground, HWND expectedFocus) {
    INPUT events[kReplacement.size() * 2]{};
    UINT count = 0;
    for (wchar_t ch : kReplacement) {
        for (DWORD flags : {DWORD{0}, DWORD{KEYEVENTF_KEYUP}}) {
            auto& event = events[count++];
            event.type = INPUT_KEYBOARD;
            event.ki.wScan = ch;
            event.ki.dwFlags = KEYEVENTF_UNICODE | flags;
        }
    }
    if (!expectedFocus || !ModifiersUp() || FocusedControl(expectedForeground) != expectedFocus)
        return false;
    return SendInput(count, events, sizeof(INPUT)) == count;
}
