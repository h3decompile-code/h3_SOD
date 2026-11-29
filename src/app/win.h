#pragma once
// <windows.h> for the app's sources, without the ANSI/Unicode macros that rename the game's own methods
// (PrefsHost::RegCreateKey, ..., widget::SendMessage).
#include <windows.h>
#undef RegCreateKey
#undef RegOpenKeyEx
#undef RegQueryValueEx
#undef RegSetValueEx
#undef SendMessage
#undef LoadMenu
#undef DrawText
#undef GetObject
#undef DialogBox
#undef CreateWindow
#undef PostMessage
