#include "automatic.h"
#include "input.h"
#include "changes.h"

#include <commctrl.h>
#include <imm.h>
#include <shellapi.h>

#include <algorithm>
#include <string>
#include <utility>

namespace {
constexpr wchar_t kClass[] = L"Nailong.InputHelper.1";
constexpr wchar_t kTitle[] = L"奶龙输入助手";
constexpr UINT kTray = WM_APP + 1, kReady = WM_APP + 2, kCommit = WM_APP + 3;
constexpr int kToggle = 101, kPanel = 102, kShow = 103, kExit = 104;
constexpr int kInsert = 105, kCopy = 106;
constexpr UINT_PTR kAfterInput = 1, kWaitKeys = 2;
constexpr DWORD kFrame = WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;

HINSTANCE instance;
HWND mainWindow, panel, sample, editor, status, toggle, shortcuts;
HFONT bodyFont, titleFont;
HICON icon;
NOTIFYICONDATAW tray{};
UINT taskbarCreated;
int dpi = 96;
bool testing, ready, enabled, toggleKey, panelKey, insertKey, hasTray;
HWND composing;
std::wstring sampleBefore;

// A floating input session belongs to exactly one external control.
struct Target {
    HWND window{};
    HWND focus{};
    DWORD process{};
} target, manual;
ULONGLONG manualDeadline;
unsigned session;

int Px(int value) { return MulDiv(value, dpi, 96); }

HFONT Font(int size, int weight) {
    return CreateFontW(-Px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, L"Microsoft YaHei UI");
}

HWND Child(HWND parent, const wchar_t* type, const wchar_t* text, DWORD style,
           int x, int y, int w, int h, int id = 0, HFONT font = nullptr) {
    HWND control = CreateWindowExW(0, type, text, WS_CHILD | WS_VISIBLE | style,
        Px(x), Px(y), Px(w), Px(h), parent, reinterpret_cast<HMENU>(INT_PTR(id)), instance, nullptr);
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font ? font : bodyFont), FALSE);
    return control;
}

void ShowMain() {
    ShowWindow(mainWindow, SW_RESTORE);
    SetForegroundWindow(mainWindow);
    SetFocus(sample);
}

void Tip(const wchar_t* message) {
    if (!hasTray || testing) return;
    tray.uFlags = NIF_INFO;
    tray.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    wcscpy_s(tray.szInfoTitle, kTitle);
    wcscpy_s(tray.szInfo, message);
    Shell_NotifyIconW(NIM_MODIFY, &tray);
}

void SetMode(bool on) {
    KillTimer(mainWindow, kAfterInput);
    wchar_t current[1025]{};
    GetWindowTextW(sample, current, ARRAYSIZE(current));
    sampleBefore = current;
    enabled = ready && on;
    SetAutomaticEnabled(enabled);
    SetWindowTextW(toggle, enabled ? L"暂停转换" : L"开启转换");
    EnableWindow(toggle, ready);
    SetWindowTextW(status, !ready ? L"自动模式不可用，请用浮窗" :
                           enabled ? L"自动转换已开启" : L"自动转换已暂停");
    tray.uFlags = NIF_TIP;
    wcscpy_s(tray.szTip, enabled ? L"奶龙输入助手 · 自动转换已开启" : L"奶龙输入助手 · 自动转换已暂停");
    if (hasTray) Shell_NotifyIconW(NIM_MODIFY, &tray);
}

void AddIcon() {
    tray.cbSize = sizeof(tray);
    tray.hWnd = mainWindow;
    tray.uID = 1;
    tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    tray.uCallbackMessage = kTray;
    tray.hIcon = icon;
    hasTray = Shell_NotifyIconW(NIM_ADD, &tray) != FALSE;
    if (!hasTray) ShowMain();
}

void Menu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kShow, L"打开奶龙输入助手");
    AppendMenuW(menu, MF_STRING | (ready ? MF_ENABLED : MF_GRAYED), kToggle,
                enabled ? L"暂停自动转换" : L"开启自动转换");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kExit, L"退出");
    SetMenuDefaultItem(menu, kShow, FALSE);
    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(mainWindow);
    const int action = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                      pt.x, pt.y, 0, mainWindow, nullptr);
    DestroyMenu(menu);
    PostMessageW(mainWindow, WM_NULL, 0, 0);
    if (action) PostMessageW(mainWindow, WM_COMMAND, action, 0);
}

bool IsPasswordEdit(HWND control) {
    wchar_t name[64]{};
    GetClassNameW(control, name, ARRAYSIZE(name));
    return (!_wcsicmp(name, L"Edit") || !_wcsnicmp(name, L"RichEdit", 8)) &&
        (GetWindowLongPtrW(control, GWL_STYLE) & ES_PASSWORD);
}

// Explicit action. The ordinary conversion path never changes the clipboard.
bool CopyNailong() {
    const size_t bytes = (kReplacement.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!memory) return false;
    void* data = GlobalLock(memory);
    if (!data) { GlobalFree(memory); return false; }
    CopyMemory(data, kReplacement.data(), bytes);
    GlobalUnlock(memory);
    bool copied = false;
    if (OpenClipboard(mainWindow)) {
        copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
        CloseClipboard();
    }
    if (!copied) GlobalFree(memory);
    return copied;
}

// Ctrl+Alt+V stays available when automatic conversion is paused. Wait for
// the physical modifiers to be released and never follow focus to a new field.
void ManualInsert(bool begin) {
    if (begin) {
        manual.window = GetForegroundWindow();
        manual.focus = FocusedControl(manual.window);
        GetWindowThreadProcessId(manual.window, &manual.process);
        manualDeadline = GetTickCount64() + 1500;
    }
    KillTimer(mainWindow, kWaitKeys);
    DWORD pid = 0;
    GetWindowThreadProcessId(manual.window, &pid);
    if (manual.focus && manual.process == pid && GetTickCount64() < manualDeadline &&
        FocusedControl(manual.window) == manual.focus && !IsPasswordEdit(manual.focus)) {
        if (!ModifiersUp()) {
            if (SetTimer(mainWindow, kWaitKeys, 25, nullptr)) return;
        } else if (SendNailong(manual.window, manual.focus)) {
            manual = {};
            return;
        }
    }
    manual = {};
    Tip(L"已取消写入，请将光标放在普通输入框后重试。");
}

void ClosePanel(bool restore, bool send) {
    const Target dest = std::exchange(target, Target{});
    ++session;
    if (!dest.window) return;
    const bool wasActive = GetForegroundWindow() == panel;
    if (restore && wasActive && IsWindow(dest.window)) SetForegroundWindow(dest.window);
    KillTimer(panel, kAfterInput);
    if (composing == editor) composing = nullptr;
    ShowWindow(panel, SW_HIDE);
    SetWindowTextW(editor, L"");
    SendMessageW(editor, EM_EMPTYUNDOBUFFER, 0, 0);
    if (!send || !wasActive) return;

    // Activation of a window on another UI thread can complete asynchronously.
    DWORD pid = 0;
    GetWindowThreadProcessId(dest.window, &pid);
    for (int i = 0; i < 20 && pid == dest.process; ++i) {
        HWND active = GetForegroundWindow();
        if (active && active != panel && active != dest.window) break;
        HWND focus = FocusedControl(dest.window);
        if (focus && focus != dest.focus) break;
        if (focus && ModifiersUp()) {
            if (!IsPasswordEdit(focus) && SendNailong(dest.window, focus)) return;
            break;
        }
        Sleep(5);
    }
    Tip(L"原输入框未就绪，已取消本次输入。请在普通文本框中重试。");
}

void OpenPanel() {
    if (target.window) { ClosePanel(true, false); return; }
    HWND window = GetForegroundWindow();
    HWND focus = FocusedControl(window);
    DWORD pid = 0;
    DWORD thread = GetWindowThreadProcessId(window, &pid);
    if (!focus || !pid || pid == GetCurrentProcessId() || IsPasswordEdit(focus)) {
        Tip(L"请先点击其他应用的普通文本框，再按 Ctrl + Alt + J。");
        return;
    }
    target = {window, focus, pid};
    ++session;

    POINT pt{};
    GUITHREADINFO info{sizeof(info)};
    if (GetGUIThreadInfo(thread, &info) && info.hwndCaret) {
        pt = {info.rcCaret.left, info.rcCaret.bottom};
        ClientToScreen(info.hwndCaret, &pt);
    } else {
        GetCursorPos(&pt);
    }
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST), &monitor);
    const RECT& work = monitor.rcWork;
    RECT r{};
    GetWindowRect(panel, &r);
    const LONG x = std::max(work.left, std::min(pt.x, work.right - (r.right-r.left)));
    const LONG y = std::max(work.top, std::min(pt.y + Px(12), work.bottom - (r.bottom-r.top)));
    SetWindowPos(panel, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(panel);
    SetFocus(editor);
    if (GetForegroundWindow() != panel) ClosePanel(false, false);
}

std::wstring Result(HWND edit) {
    HIMC context = ImmGetContext(edit);
    if (!context) return {};
    wchar_t buffer[kMaxCommitUnits]{};
    LONG bytes = ImmGetCompositionStringW(context, GCS_RESULTSTR, nullptr, 0);
    if (bytes > 0 && bytes <= static_cast<LONG>(sizeof(buffer)) && bytes % 2 == 0) {
        if (ImmGetCompositionStringW(context, GCS_RESULTSTR, buffer, sizeof(buffer)) != bytes)
            bytes = 0;
    } else {
        bytes = 0;
    }
    ImmReleaseContext(edit, context);
    return {buffer, static_cast<size_t>(bytes) / sizeof(wchar_t)};
}

// The trial field is private to this window. Only change the exact new suffix.
bool TrySample(std::wstring_view text) {
    DWORD start = 0, end = 0;
    SendMessageW(sample, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    wchar_t value[1025]{};
    const int length = GetWindowTextW(sample, value, ARRAYSIZE(value));
    if (start != end || end > static_cast<DWORD>(length) || end < text.size() ||
        std::wstring_view(value + end - text.size(), text.size()) != text) return false;
    SendMessageW(sample, EM_SETSEL, end - text.size(), end);
    SendMessageW(sample, EM_REPLACESEL, TRUE, reinterpret_cast<LPARAM>(kReplacement.data()));
    return true;
}

// EDIT can send EN_CHANGE without supplying a GCS_RESULTSTR, e.g. for
// paste or a TSF commit. Let it finish updating its caret before we compare.
void CheckEdit(HWND edit) {
    if (edit == composing || GetFocus() != edit) return;
    wchar_t value[1025]{};
    GetWindowTextW(edit, value, ARRAYSIZE(value));
    if (edit == editor) {
        if (target.window && IsChineseCommit(value)) PostMessageW(panel, kCommit, session, 0);
        return;
    }
    std::wstring_view current(value);
    DWORD start = 0, end = 0;
    SendMessageW(edit, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    if (enabled && start == end && end <= current.size()) {
        const auto right = current.substr(end);
        const std::wstring_view previous(sampleBefore);
        if (right.size() <= previous.size()) {
            const auto split = previous.size() - right.size();
            auto added = NewCommit(previous.substr(0, split), previous.substr(split),
                                   current.substr(0, end), right);
            if (!added.empty() && TrySample(added)) GetWindowTextW(edit, value, ARRAYSIZE(value));
        }
    }
    sampleBefore = value;
}

LRESULT CALLBACK EditProc(HWND edit, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_IME_STARTCOMPOSITION) composing = edit;
    if (msg == WM_IME_ENDCOMPOSITION || msg == WM_KILLFOCUS) {
        if (composing == edit) composing = nullptr;
        if (msg == WM_IME_ENDCOMPOSITION) SetTimer(GetParent(edit), kAfterInput, 140, nullptr);
        else KillTimer(GetParent(edit), kAfterInput);
    }
    if (edit == sample && msg == WM_SETFOCUS) {
        wchar_t text[1025]{};
        GetWindowTextW(sample, text, ARRAYSIZE(text));
        sampleBefore = text;
    }
    if (msg == WM_IME_COMPOSITION && (lp & GCS_RESULTSTR)) {
        const auto text = Result(edit);
        const unsigned token = session;
        LRESULT result = DefSubclassProc(edit, msg, wp, lp);
        if (IsChineseCommit(text) && GetFocus() == edit) {
            if (edit == editor) PostMessageW(panel, kCommit, token, 0);
            else if (enabled && text != kReplacement && TrySample(text)) {
                wchar_t value[1025]{};
                GetWindowTextW(sample, value, ARRAYSIZE(value));
                sampleBefore = value;
            }
        }
        return result;
    }
    if (edit == editor && msg == WM_KEYDOWN) {
        if (wp == VK_ESCAPE) { ClosePanel(true, false); return 0; }
        if (wp == VK_RETURN) {
            // Some IMEs insert into EDIT without exposing a GCS_RESULTSTR.
            wchar_t text[kMaxCommitUnits + 1]{};
            GetWindowTextW(editor, text, ARRAYSIZE(text));
            if (IsChineseCommit(text)) PostMessageW(panel, kCommit, session, 0);
            return 0;
        }
    }
    return DefSubclassProc(edit, msg, wp, lp);
}

LRESULT CALLBACK WindowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_COMMAND && HIWORD(wp) == EN_CHANGE) {
        HWND control = reinterpret_cast<HWND>(lp);
        if ((control == sample && enabled) || (control == editor && target.window))
            SetTimer(window, kAfterInput, 140, nullptr);
        return 0;
    }
    if (msg == WM_TIMER && wp == kAfterInput) {
        KillTimer(window, wp);
        CheckEdit(window == panel ? editor : sample);
        return 0;
    }
    if (window == panel) {
        switch (msg) {
        case WM_CLOSE: ClosePanel(true, false); return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) ClosePanel(false, false);
            break;
        case kCommit:
            if (wp == session && GetFocus() == editor) ClosePanel(true, true);
            return 0;
        }
    }
    if (window == mainWindow) {
        if (taskbarCreated && msg == taskbarCreated && !testing) { AddIcon(); return 0; }
        switch (msg) {
        case WM_CLOSE:
            if (hasTray) ShowWindow(window, SW_HIDE);
            else PostQuitMessage(0);
            return 0;
        case WM_TIMER:
            if (wp == kWaitKeys && manual.focus) ManualInsert(false);
            return 0;
        case WM_COMMAND:
        case WM_HOTKEY:
            switch (LOWORD(wp)) {
            case kShow: ShowMain(); break;
            case kExit: PostQuitMessage(0); break;
            case kToggle:
                if (ready) {
                    SetMode(!enabled);
                    if (msg == WM_HOTKEY) Tip(enabled ? L"已开启自动转换" : L"已暂停自动转换");
                }
                break;
            case kPanel: OpenPanel(); break;
            case kInsert:
                if (msg == WM_HOTKEY) ManualInsert(true);
                break;
            case kCopy:
                if (msg == WM_COMMAND && reinterpret_cast<HWND>(lp) == GetDlgItem(mainWindow, kCopy))
                    SetWindowTextW(GetDlgItem(mainWindow, kCopy), CopyNailong() ? L"已复制奶龙" : L"重试复制");
                break;
            }
            return 0;
        case kTray:
            if (lp == WM_LBUTTONUP) ShowMain();
            if (lp == WM_RBUTTONUP) Menu();
            return 0;
        case kReady:
            ready = wp != 0;
            SetMode(ready);
            if (testing) {
                SetWindowTextW(sample, L"前缀早上好后缀");
                SendMessageW(sample, EM_SETSEL, 5, 5);
                const bool matched = TrySample(L"早上好");
                wchar_t check[32]{};
                GetWindowTextW(sample, check, ARRAYSIZE(check));
                PostQuitMessage(ready && matched && wcscmp(check, L"前缀奶龙后缀") == 0 ? 0 : 1);
            }
            return 0;
        }
    }
    if (msg == WM_CTLCOLORSTATIC) {
        HDC dc = reinterpret_cast<HDC>(wp);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, reinterpret_cast<HWND>(lp) == status ? RGB(36,34,27) : RGB(77,77,74));
        return reinterpret_cast<LRESULT>(GetStockObject(WHITE_BRUSH));
    }
    return DefWindowProcW(window, msg, wp, lp);
}

HWND Frame(const wchar_t* title, int width, int height, DWORD extra) {
    RECT bounds{0, 0, Px(width), Px(height)};
    AdjustWindowRectEx(&bounds, kFrame, FALSE, extra);
    int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    return CreateWindowExW(extra, kClass, title, kFrame,
        (area.left + area.right - w) / 2, (area.top + area.bottom - h) / 2,
        w, h, nullptr, nullptr, instance, nullptr);
}

HWND Input(HWND parent, int x, int y, int width, const wchar_t* cue, int limit) {
    auto edit = Child(parent, L"EDIT", L"", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                      x, y, width, 32);
    if (!edit || !SetWindowSubclass(edit, EditProc, 1, 0)) return nullptr;
    SendMessageW(edit, EM_SETLIMITTEXT, limit, 0);
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(Px(8), Px(8)));
    SendMessageW(edit, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(cue));
    return edit;
}

bool BuildWindows() {
    dpi = static_cast<int>(GetDpiForSystem());
    bodyFont = Font(15, FW_NORMAL);
    titleFont = Font(19, FW_SEMIBOLD);
    icon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpszClassName = kClass;
    wc.lpfnWndProc = WindowProc;
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
    wc.hIcon = icon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc)) return false;
    mainWindow = Frame(kTitle, 456, 344, 0);
    panel = Frame(L"奶龙选词  ·  Esc 取消", 328, 92, WS_EX_TOOLWINDOW | WS_EX_TOPMOST);
    if (!mainWindow || !panel || !icon) return false;

    status = Child(mainWindow, L"STATIC", L"正在启动…", SS_CENTERIMAGE,
                   22, 17, 304, 40, 0, titleFont);
    toggle = Child(mainWindow, L"BUTTON", L"开启转换", WS_TABSTOP | WS_DISABLED,
                   326, 18, 108, 38, kToggle);
    Child(mainWindow, L"STATIC", L"按空格选词，或粘贴一段中文，稍等就会变成「奶龙」。",
          0, 22, 68, 420, 25);
    sample = Input(mainWindow, 22, 100, 412, L"试试输入 nihao 后按空格，或粘贴「你好」", 1024);
    shortcuts = Child(mainWindow, L"STATIC", L"", 0, 22, 148, 420, 72);
    Child(mainWindow, L"STATIC", L"没有变化？选中原文按 Ctrl + Alt + V。", 0,
          22, 222, 420, 25);
    Child(mainWindow, L"STATIC", L"v1.1.0  ·  关窗后保留在托盘", SS_CENTERIMAGE,
          22, 281, 210, 36);
    Child(mainWindow, L"BUTTON", L"复制奶龙", WS_TABSTOP, 235, 281, 106, 36, kCopy);
    Child(mainWindow, L"BUTTON", L"退出", WS_TABSTOP, 352, 281, 82, 36, kExit);

    editor = Input(panel, 14, 14, 300, L"用原输入法选词", static_cast<int>(kMaxCommitUnits));
    Child(panel, L"STATIC", L"选词后自动写入，未响应时按回车。", 0, 14, 56, 305, 28);
    return status && toggle && sample && shortcuts && editor;
}

void RegisterKeys() {
    constexpr UINT mods = MOD_CONTROL | MOD_ALT | MOD_NOREPEAT;
    insertKey = RegisterHotKey(mainWindow, kInsert, mods, 'V') != FALSE;
    toggleKey = RegisterHotKey(mainWindow, kToggle, mods, 'N') != FALSE;
    panelKey = RegisterHotKey(mainWindow, kPanel, mods, 'J') != FALSE;
    std::wstring hint = toggleKey ? L"Ctrl + Alt + N     开启或暂停自动转换" :
                                  L"Ctrl + Alt + N 已被占用，请用上方按钮切换";
    hint += panelKey ? L"\r\nCtrl + Alt + J      打开一次选词浮窗" :
                       L"\r\nCtrl + Alt + J 已被占用，请释放按键后重启工具";
    hint += insertKey ? L"\r\nCtrl + Alt + V     替换选中文字，或在光标处插入" :
                        L"\r\nCtrl + Alt + V 已被占用，可点「复制奶龙」后粘贴";
    SetWindowTextW(shortcuts, hint.c_str());
}
} // namespace

int WINAPI wWinMain(HINSTANCE module, HINSTANCE, PWSTR args, int) {
    instance = module;
    testing = wcscmp(args, L"--self-test") == 0;
    HANDLE singleton = nullptr;
    if (!testing) {
        singleton = CreateMutexW(nullptr, FALSE, L"Local\\Nailong.InputHelper.1");
        if (!singleton) return 1;
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            HWND existing = FindWindowW(kClass, kTitle);
            if (existing) PostMessageW(existing, WM_COMMAND, kShow, 0);
            CloseHandle(singleton);
            return 0;
        }
    }
    INITCOMMONCONTROLSEX common{sizeof(common), ICC_STANDARD_CLASSES};
    if (!InitCommonControlsEx(&common) || !BuildWindows()) return 1;
    if (!testing) {
        taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        RegisterKeys();
        AddIcon();
        ShowMain();
    }
    if (!StartAutomatic(mainWindow, kReady)) PostMessageW(mainWindow, kReady, 0, 0);
    MSG msg{};
    int result = 1;
    while (true) {
        int state = GetMessageW(&msg, nullptr, 0, 0);
        if (state <= 0) {
            if (state == 0) result = static_cast<int>(msg.wParam);
            break;
        }
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_TAB &&
            IsDialogMessageW(mainWindow, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (insertKey) UnregisterHotKey(mainWindow, kInsert);
    if (toggleKey) UnregisterHotKey(mainWindow, kToggle);
    if (panelKey) UnregisterHotKey(mainWindow, kPanel);
    if (hasTray) Shell_NotifyIconW(NIM_DELETE, &tray);
    StopAutomatic();
    DestroyWindow(panel);
    DestroyWindow(mainWindow);
    DeleteObject(bodyFont);
    DeleteObject(titleFont);
    if (singleton) CloseHandle(singleton);
    return result;
}
