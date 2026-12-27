#pragma once
// DirectDraw 1 on plain memory for the hidden original (original_host.h): the exe and HD Mod draw into surfaces of
// 16-bit (565) pixels that no screen shows. DirectDrawCreate of the run.
#include <windows.h>
#include <ddraw.h>

namespace replay {

HRESULT WINAPI MemoryDirectDrawCreate(GUID* driver, IDirectDraw** out, IUnknown* outer);
// The desktop the game asks about (GetDeviceCaps): 16 bits, large enough for any window.
int WINAPI MemoryDeviceCaps(HDC dc, int index);

}  // namespace replay
