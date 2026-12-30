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

#include <GameTestInput.h>
#include <stdlib.h>
#include <time.h>

#define CHECK(expr)                                      \
  do {                                                   \
    if (!(expr)) {                                       \
      fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); \
      exit(1);                                           \
    }                                                    \
  } while (0)

static int g_count;
static GMT_InputState g_last;

static void GMT__OnInput(const GMT_InputState* input, const GMT_InputState* previous, double elapsed) {
  CHECK(elapsed >= 0.0);
  CHECK(previous->keys[GMT_Key_W] == g_last.keys[GMT_Key_W]);
  CHECK(input->keys[GMT_Key_W] == (g_count < 3 ? 0x80 : 0));
  CHECK(input->mouse_buttons == (GMT_MouseButton_RIGHT | GMT_MouseButton_X1));
  CHECK(input->mouse_x == -100 && input->mouse_y == 450);
  CHECK(input->gamepads[3].buttons == GMT_GamepadButton_Y);
  CHECK(input->gamepads[3].left_stick_x == -12345);
  CHECK(input->gamepads[3].right_trigger == 200);
  CHECK(input->key_repeats[GMT_Key_W] == (g_count == 1 || g_count == 2));
  g_last = *input;
  ++g_count;
}

static void GMT__CheckReplay(void) {
  GMT_InputState noise = {0};
  noise.keys[GMT_Key_ESCAPE] = 0x80;
  noise.gamepads[3].buttons = GMT_GamepadButton_A;
  CHECK(!GMT_SubmitInput(&noise));
  CHECK(GMT_GetReplayInput(&noise));
  CHECK(!noise.keys[GMT_Key_ESCAPE] && !noise.gamepads[3].buttons);

  // Consume the tap and both repeat events, even when they share one frame.
  int scroll = 0;
  int repeats = 0;
  clock_t start = clock();
  while (g_count < 4 && clock() - start < CLOCKS_PER_SEC) {
    GMT_Update();
    CHECK(GMT_GetReplayInput(&noise));
    scroll += noise.mouse_wheel_x;
    repeats += noise.key_repeats[GMT_Key_W];
  }
  CHECK(g_count == 4 && scroll == -240 && repeats == 2);
  GMT_Update();
  CHECK(GMT_GetReplayInput(&noise));
  CHECK(!noise.keys[GMT_Key_W] && !noise.mouse_wheel_x && !noise.key_repeats[GMT_Key_W]);
  CHECK(noise.gamepads[3].buttons == GMT_GamepadButton_Y);
}

int main(void) {
  GMT_Setup setup = {.mode = GMT_Mode_RECORD, .test_path = "test output/application.gmt"};
  GMT_InputState input = {0};
  GMT_Setup disabled = {0};
  CHECK(GMT_InitWithInput(&disabled, GMT__OnInput));
  CHECK(GMT_SubmitInput(&input));
  CHECK(!GMT_GetReplayInput(&input));
  GMT_Quit();
  CHECK(GMT_InitWithInput(&setup, GMT__OnInput));
  input.keys[GMT_Key_W] = 0x80;
  input.mouse_x = -100;
  input.mouse_y = 450;
  input.mouse_buttons = GMT_MouseButton_RIGHT | GMT_MouseButton_X1;
  input.gamepads[3].connected = 1;
  input.gamepads[3].buttons = GMT_GamepadButton_Y;
  input.gamepads[3].left_stick_x = -12345;
  input.gamepads[3].right_trigger = 200;
  CHECK(GMT_SubmitInput(&input));
  input.key_repeats[GMT_Key_W] = 1;
  input.mouse_wheel_x = -120;
  CHECK(GMT_SubmitInput(&input));
  CHECK(GMT_SubmitInput(&input));
  input.mouse_wheel_x = 0;
  input.keys[GMT_Key_W] = input.key_repeats[GMT_Key_W] = 0;
  CHECK(GMT_SubmitInput(&input));
  GMT_Quit();

  setup.mode = GMT_Mode_REPLAY;
  CHECK(GMT_InitWithInput(&setup, GMT__OnInput));
  GMT__CheckReplay();
  GMT_Reset();
  g_count = 0;
  GMT__CheckReplay();
  GMT_Quit();
  CHECK(GMT_SubmitInput(&input));
  CHECK(!GMT_GetReplayInput(&input));
  return 0;
}
