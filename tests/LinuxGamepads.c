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

// Run on a dedicated Linux test host with /dev/uinput access and no other
// gamepads. One process replays four controllers, another records via evdev.
#include <GameTestInput.h>
#include <glob.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(expr)                                 \
  do {                                              \
    if (!(expr)) {                                  \
      fprintf(stderr, "%d: %s\n", __LINE__, #expr); \
      exit(1);                                      \
    }                                               \
  } while (0)

static GMT_InputState g_input;

static void GMT__OnInput(const GMT_InputState* input, const GMT_InputState* previous, double elapsed) {
  (void)previous;
  (void)elapsed;
  g_input = *input;
}

int main(void) {
  CHECK(getenv("GMT_TEST_UINPUT"));
  GMT_Setup setup = {.mode = GMT_Mode_RECORD, .test_path = "test output/virtual.gmt"};
  GMT_InputState source = {0};
  for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) {
    GMT_GamepadState* pad = &source.gamepads[i];
    pad->connected = 1;
    pad->buttons = GMT_GamepadButton_A | GMT_GamepadButton_DPAD_UP | GMT_GamepadButton_LEFT_SHOULDER;
    pad->left_trigger = 135 + i;
    pad->right_trigger = 255;
    pad->left_stick_x = -32768;
    pad->left_stick_y = 32767;
    pad->right_stick_x = 1234;
    pad->right_stick_y = -2468;
  }
  CHECK(GMT_InitWithInput(&setup, GMT__OnInput));
  CHECK(GMT_SubmitInput(&source));
  GMT_Quit();

  // Fork before opening either X11 connection. Keep the virtual devices alive
  // until the capture process has finished taking its snapshot.
  int ready[2];
  CHECK(pipe(ready) == 0);
  pid_t child = fork();
  CHECK(child >= 0);
  if (!child) {
    close(ready[1]);
    char byte;
    CHECK(read(ready[0], &byte, 1) == 1);
    close(ready[0]);
    setup.test_path = "test output/evdev.gmt";
    CHECK(GMT_Init(&setup));
    GMT_Update();
    GMT_Quit();
    return 0;
  }
  close(ready[0]);
  setup.mode = GMT_Mode_REPLAY;
  CHECK(GMT_Init(&setup));
  usleep(100000);
  GMT_Update();
  // udev may publish the last device after the first SYN_REPORT. Wait for
  // the nodes before allowing the recording process to take its first frame.
  for (int attempt = 0; attempt < 100; ++attempt) {
    glob_t paths = {0};
    glob("/dev/input/event*", 0, NULL, &paths);
    size_t count = paths.gl_pathc;
    globfree(&paths);
    if (count >= GMT_MAX_GAMEPADS) break;
    usleep(10000);
  }
  CHECK(write(ready[1], "1", 1) == 1);
  close(ready[1]);
  int status;
  CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
  GMT_Quit();

  setup.test_path = "test output/evdev.gmt";
  CHECK(GMT_InitWithInput(&setup, GMT__OnInput));
  usleep(100000);
  GMT_Update();
  GMT_Quit();
  unsigned seen = 0;
  for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) {
    GMT_GamepadState* pad = &g_input.gamepads[i];
    CHECK(pad->connected);
    int index = pad->left_trigger - 135;
    CHECK(index >= 0 && index < GMT_MAX_GAMEPADS);
    CHECK(!memcmp(pad, &source.gamepads[index], sizeof(*pad)));
    seen |= 1u << index;
  }
  CHECK(seen == (1u << GMT_MAX_GAMEPADS) - 1);
  return 0;
}
