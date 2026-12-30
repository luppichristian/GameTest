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

#define _POSIX_C_SOURCE 200809L
#include "Internal.h"
#include "Record.h"
#include "LinuxPath.h"
#include <fcntl.h>
#include <glob.h>
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>

// ===== X11 State =====

static Display* g_display = NULL;
static pthread_mutex_t g_mutex;
static struct timespec g_origin;
static int g_xi_opcode;
static KeyCode g_keycodes[GMT_KEY_COUNT];
static const int k_buttons[] = {1, 3, 2, 8, 9, 10, 11, 12};
static GMT_InputState g_injected;
static int g_wheel_x, g_wheel_y;

// ===== GMT_Key to X11 KeyCode Mapping =====

static void GMT__MapKeys(void) {
  static const KeySym k_symbols[GMT_KEY_COUNT] = {
      [GMT_Key_UP] = XK_Up, XK_Down, XK_Left, XK_Right,
      XK_Home, XK_End, XK_Page_Up, XK_Page_Down, XK_Insert, XK_Delete,
      XK_BackSpace, XK_Tab, XK_Return, XK_Escape, XK_space, XK_Caps_Lock,
      XK_Shift_L, XK_Shift_R, XK_Control_L, XK_Control_R, XK_Alt_L, XK_Alt_R, XK_Super_L, XK_Super_R,
      [GMT_Key_KP_DECIMAL] = XK_KP_Decimal, XK_KP_Add, XK_KP_Subtract, XK_KP_Multiply, XK_KP_Divide, XK_Num_Lock,
      XK_minus, XK_equal, XK_bracketleft, XK_bracketright, XK_backslash, XK_semicolon, XK_apostrophe, XK_comma, XK_period, XK_slash, XK_grave,
      XK_Print, XK_Scroll_Lock, XK_Pause, XK_Menu,
  };
  for (int i = 1; i < GMT_KEY_COUNT; ++i) {
    KeySym sym = k_symbols[i];
    if (i >= GMT_Key_A && i <= GMT_Key_Z) sym = XK_a + i - GMT_Key_A;
    if (i >= GMT_Key_0 && i <= GMT_Key_9) sym = XK_0 + i - GMT_Key_0;
    if (i >= GMT_Key_F1 && i <= GMT_Key_F12) sym = XK_F1 + i - GMT_Key_F1;
    if (i >= GMT_Key_KP_0 && i <= GMT_Key_KP_9) sym = XK_KP_0 + i - GMT_Key_KP_0;
    g_keycodes[i] = XKeysymToKeycode(g_display, sym);
  }
  if (!g_keycodes[GMT_Key_RIGHT_ALT]) g_keycodes[GMT_Key_RIGHT_ALT] = XKeysymToKeycode(g_display, XK_ISO_Level3_Shift);
}

// ===== Gamepad Capture (evdev) =====

static struct libevdev* g_gamepads[GMT_MAX_GAMEPADS];
static struct libevdev_uinput* g_virtual_gamepads[GMT_MAX_GAMEPADS];
static double g_next_gamepad_scan;

static const struct {
  int code, bit;
} k_gamepad_buttons[] = {
    {     BTN_SOUTH,              GMT_GamepadButton_A},
    {      BTN_EAST,              GMT_GamepadButton_B},
    {     BTN_NORTH,              GMT_GamepadButton_X},
    {      BTN_WEST,              GMT_GamepadButton_Y},
    {        BTN_TL,  GMT_GamepadButton_LEFT_SHOULDER},
    {        BTN_TR, GMT_GamepadButton_RIGHT_SHOULDER},
    {    BTN_THUMBL,     GMT_GamepadButton_LEFT_THUMB},
    {    BTN_THUMBR,    GMT_GamepadButton_RIGHT_THUMB},
    {     BTN_START,          GMT_GamepadButton_START},
    {    BTN_SELECT,           GMT_GamepadButton_BACK},
    {      BTN_MODE,          GMT_GamepadButton_GUIDE},
    {   BTN_DPAD_UP,        GMT_GamepadButton_DPAD_UP},
    { BTN_DPAD_DOWN,      GMT_GamepadButton_DPAD_DOWN},
    { BTN_DPAD_LEFT,      GMT_GamepadButton_DPAD_LEFT},
    {BTN_DPAD_RIGHT,     GMT_GamepadButton_DPAD_RIGHT}
};
#define GMT_GAMEPAD_BUTTON_COUNT (sizeof(k_gamepad_buttons) / sizeof(k_gamepad_buttons[0]))

static void GMT__DisconnectGamepad(int i) {
  if (g_gamepads[i]) {
    close(libevdev_get_fd(g_gamepads[i]));
    libevdev_free(g_gamepads[i]);
    g_gamepads[i] = NULL;
  }
  if (g_virtual_gamepads[i]) {
    libevdev_uinput_destroy(g_virtual_gamepads[i]);
    g_virtual_gamepads[i] = NULL;
  }
}

static void GMT__CloseGamepads(void) {
  for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) GMT__DisconnectGamepad(i);
  g_next_gamepad_scan = 0;
}

// Only open readable event nodes. Match device numbers across scans so hot-plugging
// a controller does not renumber the slots of the other connected pads.
static void GMT__ScanGamepads(void) {
  glob_t paths = {0};
  glob("/dev/input/event*", 0, NULL, &paths);
  for (size_t j = 0; j < paths.gl_pathc; ++j) {
    int slot = -1;
    for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) {
      if (!g_gamepads[i]) {
        slot = i;
        break;
      }
    }
    if (slot < 0) break;
    int fd = open(paths.gl_pathv[j], O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) continue;
    struct libevdev* dev = NULL;
    if (libevdev_new_from_fd(fd, &dev) == 0) {
      bool gamepad = libevdev_has_event_code(dev, EV_KEY, BTN_SOUTH) && libevdev_has_event_code(dev, EV_ABS, ABS_X);
      struct stat st, other;
      if (fstat(fd, &st)) gamepad = false;
      for (int i = 0; gamepad && i < GMT_MAX_GAMEPADS; ++i)
        if (g_gamepads[i] && !fstat(libevdev_get_fd(g_gamepads[i]), &other) && st.st_rdev == other.st_rdev) gamepad = false;
      if (gamepad) {
        g_gamepads[slot] = dev;
        continue;
      }
      libevdev_free(dev);
    }
    close(fd);
  }
  globfree(&paths);
}

// Normalize the device's advertised range to the on-disk XInput convention.
// evdev Y axes grow downwards, while positive GameTest Y points up.
static int GMT__ReadAxis(struct libevdev* dev, int code, bool trigger, bool invert) {
  const struct input_absinfo* a = libevdev_get_abs_info(dev, code);
  if (!a || a->maximum <= a->minimum) return 0;
  int64_t range = (int64_t)a->maximum - a->minimum;
  int64_t value = invert ? (int64_t)a->maximum - a->value : (int64_t)a->value - a->minimum;
  if (value < 0) value = 0;
  if (value > range) value = range;
  if (trigger) return (int)(value * 255 / range);
  return (int)(value * 65535 / range) - 32768;
}

static void GMT__ReadGamepad(struct libevdev* dev, GMT_GamepadState* pad) {
  pad->connected = 1;
  for (size_t k = 0; k < GMT_GAMEPAD_BUTTON_COUNT; ++k)
    if (libevdev_get_event_value(dev, EV_KEY, k_gamepad_buttons[k].code)) pad->buttons |= k_gamepad_buttons[k].bit;
  int x = libevdev_get_event_value(dev, EV_ABS, ABS_HAT0X);
  int y = libevdev_get_event_value(dev, EV_ABS, ABS_HAT0Y);
  if (x) pad->buttons |= x < 0 ? GMT_GamepadButton_DPAD_LEFT : GMT_GamepadButton_DPAD_RIGHT;
  if (y) pad->buttons |= y < 0 ? GMT_GamepadButton_DPAD_UP : GMT_GamepadButton_DPAD_DOWN;
  pad->left_stick_x = GMT__ReadAxis(dev, ABS_X, false, false);
  pad->left_stick_y = GMT__ReadAxis(dev, ABS_Y, false, true);
  pad->right_stick_x = GMT__ReadAxis(dev, ABS_RX, false, false);
  pad->right_stick_y = GMT__ReadAxis(dev, ABS_RY, false, true);
  pad->left_trigger = GMT__ReadAxis(dev, ABS_Z, true, false);
  pad->right_trigger = GMT__ReadAxis(dev, ABS_RZ, true, false);
}

static void GMT__CaptureGamepads(GMT_GamepadState* pads) {
  double now = GMT_Platform_GetTime();
  if (now >= g_next_gamepad_scan) {
    g_next_gamepad_scan = now + 1;
    GMT__ScanGamepads();
  }
  for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) {
    if (!g_gamepads[i]) continue;
    struct input_event event;
    int rc;
    do {
      rc = libevdev_next_event(g_gamepads[i], LIBEVDEV_READ_FLAG_NORMAL, &event);
      if (rc == LIBEVDEV_READ_STATUS_SYNC) {
        while (libevdev_next_event(g_gamepads[i], LIBEVDEV_READ_FLAG_SYNC, &event) == LIBEVDEV_READ_STATUS_SYNC) {}
        continue;
      }
    } while (rc >= 0);
    if (rc != -EAGAIN) {
      GMT__DisconnectGamepad(i);
    } else {
      GMT__ReadGamepad(g_gamepads[i], &pads[i]);
    }
  }
}

// ===== Gamepad Replay (uinput) =====

// Allocate virtual devices lazily. Keyboard-only tests never need /dev/uinput.
static bool GMT__CreateVirtualGamepad(int i) {
  struct libevdev* dev = libevdev_new();
  if (!dev) return false;
  libevdev_set_name(dev, "GameTest Virtual Gamepad");
  for (size_t k = 0; k < GMT_GAMEPAD_BUTTON_COUNT; ++k) libevdev_enable_event_code(dev, EV_KEY, k_gamepad_buttons[k].code, NULL);
  for (int code = ABS_X; code <= ABS_RZ; ++code) {
    bool trigger = code == ABS_Z || code == ABS_RZ;
    struct input_absinfo info = {.minimum = trigger ? 0 : -32768, .maximum = trigger ? 255 : 32767};
    libevdev_enable_event_code(dev, EV_ABS, code, &info);
  }
  int rc = libevdev_uinput_create_from_device(dev, LIBEVDEV_UINPUT_OPEN_MANAGED, &g_virtual_gamepads[i]);
  libevdev_free(dev);
  if (rc) GMT_LogError("Cannot create virtual gamepad via /dev/uinput: %s", strerror(-rc));
  return rc == 0;
}

static bool GMT__ReplayGamepads(const GMT_GamepadState* pads) {
  for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) {
    const GMT_GamepadState* p = &pads[i];
    if (!p->connected) {
      if (g_virtual_gamepads[i]) GMT__DisconnectGamepad(i);
      continue;
    }
    if (!g_virtual_gamepads[i] && !GMT__CreateVirtualGamepad(i)) return false;
    struct libevdev_uinput* dev = g_virtual_gamepads[i];
    for (size_t k = 0; k < GMT_GAMEPAD_BUTTON_COUNT; ++k)
      if (libevdev_uinput_write_event(dev, EV_KEY, k_gamepad_buttons[k].code, !!(p->buttons & k_gamepad_buttons[k].bit))) return false;
    const int values[] = {p->left_stick_x, ~p->left_stick_y, p->left_trigger, p->right_stick_x, ~p->right_stick_y, p->right_trigger};
    for (int code = ABS_X; code <= ABS_RZ; ++code)
      if (libevdev_uinput_write_event(dev, EV_ABS, code, values[code])) return false;
    if (libevdev_uinput_write_event(dev, EV_SYN, SYN_REPORT, 0)) return false;
  }
  return true;
}

// ===== Platform Initialization =====

static bool GMT__OpenDisplay(void) {
  g_display = XOpenDisplay(NULL);
  if (!g_display) {
    GMT_LogError("Cannot open X11 display. Set DISPLAY or run under xvfb-run -a.");
    return false;
  }
  int event, error, major = 2, minor = 0;
  if (!XQueryExtension(g_display, "XInputExtension", &g_xi_opcode, &event, &error) ||
      XIQueryVersion(g_display, &major, &minor) != Success ||
      !XTestQueryExtension(g_display, &event, &error, &major, &minor)) {
    GMT_LogError("GameTest requires XInput2 and XTEST.");
    XCloseDisplay(g_display);
    g_display = NULL;
    return false;
  }
  return true;
}

bool GMT_Platform_Init(void) {
  // Native Wayland clients supply their own window events. Never open an
  // unrelated Xwayland display or inject into another window in this mode.
  if (!g_gmt.input_callback && !GMT__OpenDisplay()) return false;
  pthread_mutexattr_t attr;
  int result = pthread_mutexattr_init(&attr);
  if (!result) {
    result = pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    if (!result) result = pthread_mutex_init(&g_mutex, &attr);
    pthread_mutexattr_destroy(&attr);
  }
  if (result) {
    GMT_LogError("Cannot create recursive mutex: %s", strerror(result));
    if (g_display) XCloseDisplay(g_display);
    g_display = NULL;
    return false;
  }
  clock_gettime(CLOCK_MONOTONIC, &g_origin);
  if (g_gmt.input_callback) return true;
  GMT__MapKeys();
  if (g_gmt.mode == GMT_Mode_RECORD) {
    unsigned char mask[XIMaskLen(XI_LASTEVENT)] = {0};
    XISetMask(mask, XI_RawKeyPress);
    XISetMask(mask, XI_RawKeyRelease);
    XISetMask(mask, XI_RawButtonPress);
    XISetMask(mask, XI_RawButtonRelease);
    XIEventMask events = {XIAllMasterDevices, sizeof(mask), mask};
    XISelectEvents(g_display, DefaultRootWindow(g_display), &events, 1);
    XSync(g_display, False);
  }
  return true;
}

// ===== Directory =====

void GMT_Platform_SetWorkDir(const char* path) {
  if (chdir(path)) GMT_LogError("chdir(%s): %s", path, strerror(errno));
}

bool GMT_Platform_CreateDirRecursive(const char* path) {
  return GMT__CreateDirectories(path, false);
}

// ===== High-Resolution Timer =====

double GMT_Platform_GetTime(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (t.tv_sec - g_origin.tv_sec) + (t.tv_nsec - g_origin.tv_nsec) * 1e-9;
}

// ===== Mutex =====

void GMT_Platform_MutexLock(void) {
  pthread_mutex_lock(&g_mutex);
}

void GMT_Platform_MutexUnlock(void) {
  pthread_mutex_unlock(&g_mutex);
}

// ===== Input Capture =====

// Drain our own connection so quick taps survive between game polls.
static void GMT__CaptureEvents(GMT_InputState* out) {
  GMT_InputState state = g_gmt.record_prev_input;
  state.mouse_x = out->mouse_x;
  state.mouse_y = out->mouse_y;
  memset(state.key_repeats, 0, sizeof(state.key_repeats));
  state.mouse_wheel_x = state.mouse_wheel_y = 0;

  // Snapshot the queue length so continuous input cannot stall the frame.
  int pending = XPending(g_display);
  while (pending-- > 0) {
    XEvent event;
    XNextEvent(g_display, &event);
    if (event.type == MappingNotify) {
      XRefreshKeyboardMapping(&event.xmapping);
      GMT__MapKeys();
      continue;
    }
    if (event.type != GenericEvent || event.xcookie.extension != g_xi_opcode ||
        !XGetEventData(g_display, &event.xcookie)) continue;
    XIRawEvent* raw = event.xcookie.data;
    int n = raw->detail;
    if (raw->evtype == XI_RawKeyPress || raw->evtype == XI_RawKeyRelease) {
      for (int i = 1; i < GMT_KEY_COUNT; ++i) {
        if (g_keycodes[i] != n) continue;
        if (raw->flags & XIKeyRepeat) {
          if (out->key_repeats[i] < 255) ++out->key_repeats[i];
        } else {
          state.keys[i] = raw->evtype == XI_RawKeyPress ? 0x80 : 0;
          GMT_Record_WriteSnapshot(&state);
        }
        break;
      }
    } else if (n >= 4 && n <= 7) {
      if (raw->evtype == XI_RawButtonPress) {
        if (n <= 5) out->mouse_wheel_y += n == 4 ? 120 : -120;
        else
          out->mouse_wheel_x += n == 7 ? 120 : -120;
      }
    } else {
      for (int i = 0; i < 8; ++i) {
        if (k_buttons[i] != n) continue;
        if (raw->evtype == XI_RawButtonPress) state.mouse_buttons |= 1u << i;
        else
          state.mouse_buttons &= ~(1u << i);
        GMT_Record_WriteSnapshot(&state);
      }
    }
    XFreeEventData(g_display, &event.xcookie);
  }
}

void GMT_Platform_CaptureInput(GMT_InputState* out) {
  GMT_InputState_Clear(out);
  char keys[32];
  XQueryKeymap(g_display, keys);
  for (int i = 1; i < GMT_KEY_COUNT; ++i) {
    int k = g_keycodes[i];
    if (k && (keys[k / 8] & (1 << (k % 8)))) out->keys[i] = 0x80;
  }
  int pointer;
  if (XIGetClientPointer(g_display, None, &pointer)) {
    Window root, child;
    double x, y, wx, wy;
    XIButtonState mask = {0};
    XIModifierState mods;
    XIGroupState group;
    if (XIQueryPointer(g_display, pointer, DefaultRootWindow(g_display), &root, &child, &x, &y, &wx, &wy, &mask, &mods, &group)) {
      out->mouse_x = (int)x;
      out->mouse_y = (int)y;
      for (int i = 0; i < 8; ++i)
        if (k_buttons[i] < mask.mask_len * 8 && XIMaskIsSet(mask.mask, k_buttons[i])) out->mouse_buttons |= 1u << i;
    }
    XFree(mask.mask);
  }
  GMT__CaptureEvents(out);
  GMT__CaptureGamepads(out->gamepads);
}

// ===== Input Injection =====

static void GMT__InjectWheel(int* remainder, int delta, int positive, int negative) {
  int64_t total = (int64_t)*remainder + delta;
  *remainder = total % 120;
  int button = total > 0 ? positive : negative;
  // Bound work for malformed recordings.
  int64_t steps = llabs(total) / 120;
  if (steps > 1024) steps = 1024;
  for (; steps > 0; --steps) {
    XTestFakeButtonEvent(g_display, button, True, 0);
    XTestFakeButtonEvent(g_display, button, False, 0);
  }
}

void GMT_Platform_InjectInput(const GMT_InputState* input, const GMT_InputState* prev) {
  // Track what this connection actually pressed so failure and shutdown can
  // release it even when the last recorded frame still has held controls.
  (void)prev;
  XTestFakeMotionEvent(g_display, DefaultScreen(g_display), input->mouse_x, input->mouse_y, 0);
  for (int i = 1; i < GMT_KEY_COUNT; ++i) {
    if (!g_keycodes[i]) continue;
    if (input->keys[i] != g_injected.keys[i]) XTestFakeKeyEvent(g_display, g_keycodes[i], !!input->keys[i], 0);
  }
  for (int i = 0; i < 8; ++i) {
    if ((input->mouse_buttons ^ g_injected.mouse_buttons) & (1u << i)) {
      XTestFakeButtonEvent(g_display, k_buttons[i], !!(input->mouse_buttons & (1u << i)), 0);
    }
  }
  GMT__InjectWheel(&g_wheel_x, input->mouse_wheel_x, 7, 6);
  GMT__InjectWheel(&g_wheel_y, input->mouse_wheel_y, 4, 5);
  XSync(g_display, False);
  g_injected = *input;
  if (!GMT__ReplayGamepads(input->gamepads)) {
    GMT_LogError("Failed to replay gamepad input.");
    GMT_Fail();
  }
}

// ===== Replay Input Interception =====

// XTEST updates the server's polling state directly. X11 handles held-key repeat.
void GMT_Platform_InstallInputHooks(void) {
}

void GMT_Platform_SetReplayHooksActive(bool active) {
  g_gmt.replay_hooks_active = active;
}

void GMT_Platform_SetReplayedInput(const GMT_InputState* input) {
  g_gmt.replay_current_input = *input;
}

void GMT_Platform_RemoveInputHooks(void) {
  g_gmt.replay_hooks_active = false;
  if (g_display && g_gmt.mode == GMT_Mode_REPLAY) {
    for (int i = 1; i < GMT_KEY_COUNT; ++i)
      if (g_keycodes[i] && g_injected.keys[i]) XTestFakeKeyEvent(g_display, g_keycodes[i], False, 0);
    for (int i = 0; i < 8; ++i)
      if (g_injected.mouse_buttons & (1u << i)) XTestFakeButtonEvent(g_display, k_buttons[i], False, 0);
    XSync(g_display, False);
    GMT_InputState_Clear(&g_injected);
    g_wheel_x = g_wheel_y = 0;
  }
  GMT__CloseGamepads();
}

void GMT_Platform_Quit(void) {
  GMT_Platform_RemoveInputHooks();
  if (g_display) XCloseDisplay(g_display);
  g_display = NULL;
  pthread_mutex_destroy(&g_mutex);
}
