/*
MIT License

Copyright (c) 2026 Christian Luppi

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "GameTest.h"
#include "InputState.h"

// ===== Directory =====

// Sets the process working directory.
void GMT_Platform_SetWorkDir(const char* path);

// Creates `path` and all intermediate directories (like mkdir -p).
// Returns true on success or if the directory already exists.
bool GMT_Platform_CreateDirRecursive(const char* path);

// Installs any platform-specific hooks or initializations required.
bool GMT_Platform_Init(void);

// Removes the hooks installed by GMT_Platform_Init.
void GMT_Platform_Quit(void);

// ===== Input Capture (RECORD mode) =====

// Captures the current keyboard and mouse state into *out.
// Key bytes are 0x80 if pressed, 0 otherwise.  key_repeats counts auto-repeat
// key-down events accumulated since the last call.  Mouse coordinates are
// absolute screen pixels.  Wheel deltas are accumulated since the last call
// (positive = right/up) then reset to zero.  mouse_buttons is a GMT_MouseButtons
// bitmask of currently pressed buttons.
void GMT_Platform_CaptureInput(GMT_InputState* out);

// ===== Input Injection (REPLAY mode) =====

// Injects a delta of input events for one frame.
//   new_input  : the target input snapshot for this frame.
//   prev_input : the snapshot from the previous frame (used to compute deltas).
// Only keys and buttons whose state changed are emitted so the application's
// input queue stays consistent.  Mouse position is set unconditionally.
void GMT_Platform_InjectInput(const GMT_InputState* new_input, const GMT_InputState* prev_input);

// ===== Replay Input Interception =====

// Installs IAT hooks on all loaded modules to redirect Win32 input-polling
// functions (GetAsyncKeyState, GetKeyState, GetKeyboardState, GetCursorPos) to
// return the replayed state instead of real hardware state.  Also installs a
// WH_GETMESSAGE hook to strip WM_INPUT (Raw Input) messages.
// Called by desktop replay after loading the recording. X11 uses XTEST directly.
void GMT_Platform_InstallInputHooks(void);

// Removes all IAT hooks and the WH_GETMESSAGE hook installed by
// GMT_Platform_InstallInputHooks.  Called from GMT_Platform_Quit.
void GMT_Platform_RemoveInputHooks(void);

// Updates the replayed input state that the hooked Win32 functions return.
// Called from GMT_Record_InjectInput after determining the current frame's input.
void GMT_Platform_SetReplayedInput(const GMT_InputState* input);

// Enables or disables the application input filter. When enabled, hooked
// Win32 input APIs return the replayed state; when disabled, they call through
// to the original OS functions.
void GMT_Platform_SetReplayHooksActive(bool active);

// ===== High-Resolution Timer =====

// Returns the current time in seconds relative to GMT_Platform_Init.
// Used to stamp recorded frames and signals with floating-point timestamps
// and to drive time-based replay.
double GMT_Platform_GetTime(void);

// ===== Mutex =====

// Lock/unlock the single framework-wide recursive mutex.
// The mutex is created in GMT_Platform_Init and destroyed in GMT_Platform_Quit.
void GMT_Platform_MutexLock(void);
void GMT_Platform_MutexUnlock(void);
