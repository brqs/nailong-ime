#pragma once
#include <windows.h>
#include "rules.h"

HWND FocusedControl(HWND expectedForeground);
bool ModifiersUp();
bool SendNailong(HWND expectedForeground, HWND expectedFocus);
