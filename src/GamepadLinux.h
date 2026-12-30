// SPDX-License-Identifier: MIT
#pragma once
#include "InputState.h"

void gmt_capture_gamepads(GMT_GamepadState* pads);
bool gmt_replay_gamepads(const GMT_GamepadState* pads);
void gmt_close_gamepads(void);
