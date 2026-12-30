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

#include <GameTest.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr)                           \
  do {                                        \
    if (!(expr)) {                            \
      fprintf(stderr, "Failed: %s\n", #expr); \
      return 1;                               \
    }                                         \
  } while (0)

int main(int argc, char** argv) {
  // This test moves the pointer and changes focus. Run only via the Xvfb harness.
  CHECK(getenv("GMT_TEST_XVFB"));
  GMT_Setup setup = {0};
  char path[4096] = "test output/roundtrip.gmt";
  if (argc > 1) {
    CHECK(!getenv("WAYLAND_DISPLAY"));
    GMT_ParseTestMode((const char**)argv, argc, &setup.mode);
    GMT_ParseTestFilePath((const char**)argv, argc, path, sizeof(path));
    CHECK(!strcmp(argv[argc - 1], "two words"));
  }
  setup.test_path = path;
  Display* d = XOpenDisplay(NULL);
  CHECK(d);
  Window root = DefaultRootWindow(d);
  int key = XKeysymToKeycode(d, XK_a);
  KeyCode tap = XKeysymToKeycode(d, XK_b);
  if (argc == 1 || setup.mode == GMT_Mode_RECORD) {
    setup.mode = GMT_Mode_RECORD;
    CHECK(GMT_Init(&setup));
    unsigned seed = 42;
    GMT_PinUIntString("seed", &seed);
    XTestFakeMotionEvent(d, 0, 100, 150, 0);
    XTestFakeKeyEvent(d, tap, True, 0);
    XTestFakeKeyEvent(d, tap, False, 0);
    XTestFakeKeyEvent(d, key, True, 0);
    XTestFakeButtonEvent(d, 1, True, 0);
    XTestFakeButtonEvent(d, 4, True, 0);
    XTestFakeButtonEvent(d, 4, False, 0);
    XSync(d, False);
    GMT_Update();
    GMT_Quit();
    XTestFakeKeyEvent(d, key, False, 0);
    XTestFakeButtonEvent(d, 1, False, 0);
    XTestFakeMotionEvent(d, 0, 5, 5, 0);
    XSync(d, False);
    if (argc > 1) {
      XCloseDisplay(d);
      return 0;
    }
  }
  XSetInputFocus(d, root, RevertToPointerRoot, CurrentTime);
  XSelectInput(d, root, ButtonPressMask | KeyPressMask | KeyReleaseMask);
  XSync(d, False);
  setup.mode = GMT_Mode_REPLAY;
  CHECK(GMT_Init(&setup));
  unsigned seed = 0;
  GMT_PinUIntString("seed", &seed);
  CHECK(seed == 42);
  char keys[32];
  Window r, child;
  int x, y, wx, wy;
  unsigned mask;
  int scroll = 0;
  for (int i = 0; i < 200 && !scroll; ++i) {
    usleep(10000);
    GMT_Update();
    XSync(d, False);
    XEvent ev;
    while (XCheckTypedEvent(d, ButtonPress, &ev))
      if (ev.xbutton.button == 4) ++scroll;
  }
  CHECK(scroll == 1);
  XEvent tap_event;
  CHECK(XCheckTypedEvent(d, KeyPress, &tap_event) && tap_event.xkey.keycode == tap);
  CHECK(XCheckTypedEvent(d, KeyRelease, &tap_event) && tap_event.xkey.keycode == tap);
  XQueryKeymap(d, keys);
  CHECK(keys[key / 8] & (1 << (key % 8)));
  CHECK(XQueryPointer(d, root, &r, &child, &x, &y, &wx, &wy, &mask));
  CHECK(x == 100 && y == 150 && (mask & Button1Mask));
  GMT_Quit();
  XQueryKeymap(d, keys);
  CHECK(!(keys[key / 8] & (1 << (key % 8))));
  CHECK(XQueryPointer(d, root, &r, &child, &x, &y, &wx, &wy, &mask));
  CHECK(!(mask & Button1Mask));
  XCloseDisplay(d);
  return 0;
}
