// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L
#include "Internal.h"
#include "Record.h"
#include "LinuxPath.h"
#include "GamepadLinux.h"
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>

static Display* display;
static pthread_mutex_t mutex;
static struct timespec origin;
static int xi_opcode;
static KeyCode codes[GMT_KEY_COUNT];
static const int buttons[] = {1, 3, 2, 8, 9, 10, 11, 12};
static GMT_InputState injected;
static int wheel_x, wheel_y;

static void map_keys(void) {
  static const KeySym symbols[GMT_KEY_COUNT] = {
      [GMT_Key_UP] = XK_Up, XK_Down, XK_Left, XK_Right,
      XK_Home, XK_End, XK_Page_Up, XK_Page_Down, XK_Insert, XK_Delete,
      XK_BackSpace, XK_Tab, XK_Return, XK_Escape, XK_space, XK_Caps_Lock,
      XK_Shift_L, XK_Shift_R, XK_Control_L, XK_Control_R, XK_Alt_L, XK_Alt_R, XK_Super_L, XK_Super_R,
      [GMT_Key_KP_DECIMAL] = XK_KP_Decimal, XK_KP_Add, XK_KP_Subtract, XK_KP_Multiply, XK_KP_Divide, XK_Num_Lock,
      XK_minus, XK_equal, XK_bracketleft, XK_bracketright, XK_backslash, XK_semicolon, XK_apostrophe, XK_comma, XK_period, XK_slash, XK_grave,
      XK_Print, XK_Scroll_Lock, XK_Pause, XK_Menu,
  };
  for (int i = 1; i < GMT_KEY_COUNT; ++i) {
    KeySym sym = symbols[i];
    if (i >= GMT_Key_A && i <= GMT_Key_Z) sym = XK_a + i - GMT_Key_A;
    if (i >= GMT_Key_0 && i <= GMT_Key_9) sym = XK_0 + i - GMT_Key_0;
    if (i >= GMT_Key_F1 && i <= GMT_Key_F12) sym = XK_F1 + i - GMT_Key_F1;
    if (i >= GMT_Key_KP_0 && i <= GMT_Key_KP_9) sym = XK_KP_0 + i - GMT_Key_KP_0;
    codes[i] = XKeysymToKeycode(display, sym);
  }
  if (!codes[GMT_Key_RIGHT_ALT]) codes[GMT_Key_RIGHT_ALT] = XKeysymToKeycode(display, XK_ISO_Level3_Shift);
}

bool GMT_Platform_Init(void) {
  display = XOpenDisplay(NULL);
  if (!display) {
    GMT_LogError("Cannot open X11 display. Set DISPLAY or run under xvfb-run -a.");
    return false;
  }
  int event, error, major = 2, minor = 0;
  if (!XQueryExtension(display, "XInputExtension", &xi_opcode, &event, &error) ||
      XIQueryVersion(display, &major, &minor) != Success ||
      !XTestQueryExtension(display, &event, &error, &major, &minor)) {
    GMT_LogError("GameTest requires XInput2 and XTEST.");
    XCloseDisplay(display);
    display = NULL;
    return false;
  }
  pthread_mutexattr_t attr;
  pthread_mutexattr_init(&attr);
  pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
  int result = pthread_mutex_init(&mutex, &attr);
  pthread_mutexattr_destroy(&attr);
  if (result) {
    XCloseDisplay(display);
    display = NULL;
    return false;
  }
  clock_gettime(CLOCK_MONOTONIC, &origin);
  map_keys();
  if (g_gmt.mode == GMT_Mode_RECORD) {
    unsigned char mask[XIMaskLen(XI_LASTEVENT)] = {0};
    XISetMask(mask, XI_RawKeyPress);
    XISetMask(mask, XI_RawKeyRelease);
    XISetMask(mask, XI_RawButtonPress);
    XISetMask(mask, XI_RawButtonRelease);
    XIEventMask events = {XIAllMasterDevices, sizeof(mask), mask};
    XISelectEvents(display, DefaultRootWindow(display), &events, 1);
    XSync(display, False);
  }
  return true;
}

void GMT_Platform_SetWorkDir(const char* path) {
  if (chdir(path)) GMT_LogError("chdir(%s): %s", path, strerror(errno));
}

bool GMT_Platform_CreateDirRecursive(const char* path) {
  return gmt_mkdirs(path, false);
}

double GMT_Platform_GetTime(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (t.tv_sec - origin.tv_sec) + (t.tv_nsec - origin.tv_nsec) * 1e-9;
}

void GMT_Platform_MutexLock(void) {
  pthread_mutex_lock(&mutex);
}
void GMT_Platform_MutexUnlock(void) {
  pthread_mutex_unlock(&mutex);
}

// Drain our own connection so quick taps survive between game polls.
static void capture_events(GMT_InputState* out) {
  GMT_InputState state = g_gmt.record_prev_input;
  state.mouse_x = out->mouse_x;
  state.mouse_y = out->mouse_y;
  memset(state.key_repeats, 0, sizeof(state.key_repeats));
  state.mouse_wheel_x = state.mouse_wheel_y = 0;
  // Snapshot the queue length so continuous input cannot stall the frame.
  int pending = XPending(display);
  while (pending-- > 0) {
    XEvent event;
    XNextEvent(display, &event);
    if (event.type == MappingNotify) {
      XRefreshKeyboardMapping(&event.xmapping);
      map_keys();
      continue;
    }
    if (event.type != GenericEvent || event.xcookie.extension != xi_opcode ||
        !XGetEventData(display, &event.xcookie)) continue;
    XIRawEvent* raw = event.xcookie.data;
    int n = raw->detail;
    if (raw->evtype == XI_RawKeyPress || raw->evtype == XI_RawKeyRelease) {
      for (int i = 1; i < GMT_KEY_COUNT; ++i) {
        if (codes[i] != n) continue;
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
        if (buttons[i] != n) continue;
        if (raw->evtype == XI_RawButtonPress) state.mouse_buttons |= 1u << i;
        else
          state.mouse_buttons &= ~(1u << i);
        GMT_Record_WriteSnapshot(&state);
      }
    }
    XFreeEventData(display, &event.xcookie);
  }
}

void GMT_Platform_CaptureInput(GMT_InputState* out) {
  GMT_InputState_Clear(out);
  char keys[32];
  XQueryKeymap(display, keys);
  for (int i = 1; i < GMT_KEY_COUNT; ++i) {
    int k = codes[i];
    if (k && (keys[k / 8] & (1 << (k % 8)))) out->keys[i] = 0x80;
  }
  int pointer;
  if (XIGetClientPointer(display, None, &pointer)) {
    Window root, child;
    double x, y, wx, wy;
    XIButtonState mask = {0};
    XIModifierState mods;
    XIGroupState group;
    if (XIQueryPointer(display, pointer, DefaultRootWindow(display), &root, &child, &x, &y, &wx, &wy, &mask, &mods, &group)) {
      out->mouse_x = (int)x;
      out->mouse_y = (int)y;
      for (int i = 0; i < 8; ++i)
        if (buttons[i] < mask.mask_len * 8 && XIMaskIsSet(mask.mask, buttons[i])) out->mouse_buttons |= 1u << i;
    }
    XFree(mask.mask);
  }
  capture_events(out);
  gmt_capture_gamepads(out->gamepads);
}

static void scroll(int* remainder, int delta, int positive, int negative) {
  int64_t total = (int64_t)*remainder + delta;
  *remainder = total % 120;
  int button = total > 0 ? positive : negative;
  // Bound work for malformed recordings.
  int64_t steps = llabs(total) / 120;
  if (steps > 1024) steps = 1024;
  for (; steps > 0; --steps) {
    XTestFakeButtonEvent(display, button, True, 0);
    XTestFakeButtonEvent(display, button, False, 0);
  }
}

void GMT_Platform_InjectInput(const GMT_InputState* input, const GMT_InputState* prev) {
  (void)prev;
  XTestFakeMotionEvent(display, DefaultScreen(display), input->mouse_x, input->mouse_y, 0);
  for (int i = 1; i < GMT_KEY_COUNT; ++i) {
    if (!codes[i]) continue;
    if (input->keys[i] != injected.keys[i]) XTestFakeKeyEvent(display, codes[i], !!input->keys[i], 0);
  }
  for (int i = 0; i < 8; ++i)
    if ((input->mouse_buttons ^ injected.mouse_buttons) & (1u << i))
      XTestFakeButtonEvent(display, buttons[i], !!(input->mouse_buttons & (1u << i)), 0);
  scroll(&wheel_x, input->mouse_wheel_x, 7, 6);
  scroll(&wheel_y, input->mouse_wheel_y, 4, 5);
  XSync(display, False);
  injected = *input;
  if (!gmt_replay_gamepads(input->gamepads)) GMT_Fail();
}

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
  if (display && g_gmt.mode == GMT_Mode_REPLAY) {
    for (int i = 1; i < GMT_KEY_COUNT; ++i)
      if (codes[i] && injected.keys[i]) XTestFakeKeyEvent(display, codes[i], False, 0);
    for (int i = 0; i < 8; ++i)
      if (injected.mouse_buttons & (1u << i)) XTestFakeButtonEvent(display, buttons[i], False, 0);
    XSync(display, False);
    GMT_InputState_Clear(&injected);
    wheel_x = wheel_y = 0;
  }
  gmt_close_gamepads();
}

void GMT_Platform_Quit(void) {
  GMT_Platform_RemoveInputHooks();
  XCloseDisplay(display);
  display = NULL;
  pthread_mutex_destroy(&mutex);
}
