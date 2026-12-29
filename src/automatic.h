#pragma once

#include <windows.h>

// Called on the tray thread. Readiness arrives asynchronously in wParam.
bool StartAutomatic(HWND notifyWindow, UINT notifyMessage);
void SetAutomaticEnabled(bool enabled);
void StopAutomatic();

#ifdef NAILONG_TEST
#include <string_view>
struct IUIAutomationElement;
bool TryAutomaticForTest(IUIAutomationElement* sender, std::wstring_view commit);
#endif
