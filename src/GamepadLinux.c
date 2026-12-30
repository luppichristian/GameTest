// SPDX-License-Identifier: MIT
#define _POSIX_C_SOURCE 200809L
#include "GamepadLinux.h"
#include "Platform.h"
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <libevdev/libevdev.h>
#include <libevdev/libevdev-uinput.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

static struct libevdev* devices[GMT_MAX_GAMEPADS];
static struct libevdev_uinput* virtual_pads[GMT_MAX_GAMEPADS];
static double next_scan;

static const struct {
  int code, bit;
} keys[] = {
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
#define KEY_COUNT (sizeof(keys) / sizeof(keys[0]))

static void disconnect(int i) {
  if (devices[i]) {
    close(libevdev_get_fd(devices[i]));
    libevdev_free(devices[i]);
    devices[i] = NULL;
  }
  if (virtual_pads[i]) {
    libevdev_uinput_destroy(virtual_pads[i]);
    virtual_pads[i] = NULL;
  }
}

void gmt_close_gamepads(void) {
  for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) disconnect(i);
  next_scan = 0;
}

static void scan(void) {
  glob_t paths = {0};
  glob("/dev/input/event*", 0, NULL, &paths);
  for (size_t j = 0; j < paths.gl_pathc; ++j) {
    int slot = -1;
    for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) {
      if (!devices[i]) {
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
        if (devices[i] && !fstat(libevdev_get_fd(devices[i]), &other) && st.st_rdev == other.st_rdev) gamepad = false;
      if (gamepad) {
        devices[slot] = dev;
        continue;
      }
      libevdev_free(dev);
    }
    close(fd);
  }
  globfree(&paths);
}

static int axis(struct libevdev* dev, int code, bool trigger, bool invert) {
  const struct input_absinfo* a = libevdev_get_abs_info(dev, code);
  if (!a || a->maximum <= a->minimum) return 0;
  int64_t range = (int64_t)a->maximum - a->minimum;
  int64_t value = invert ? (int64_t)a->maximum - a->value : (int64_t)a->value - a->minimum;
  if (value < 0) value = 0;
  if (value > range) value = range;
  if (trigger) return (int)(value * 255 / range);
  return (int)(value * 65535 / range) - 32768;
}

static void read_pad(struct libevdev* dev, GMT_GamepadState* pad) {
  pad->connected = 1;
  for (size_t k = 0; k < KEY_COUNT; ++k)
    if (libevdev_get_event_value(dev, EV_KEY, keys[k].code)) pad->buttons |= keys[k].bit;
  int x = libevdev_get_event_value(dev, EV_ABS, ABS_HAT0X);
  int y = libevdev_get_event_value(dev, EV_ABS, ABS_HAT0Y);
  if (x) pad->buttons |= x < 0 ? GMT_GamepadButton_DPAD_LEFT : GMT_GamepadButton_DPAD_RIGHT;
  if (y) pad->buttons |= y < 0 ? GMT_GamepadButton_DPAD_UP : GMT_GamepadButton_DPAD_DOWN;
  pad->left_stick_x = axis(dev, ABS_X, false, false);
  pad->left_stick_y = axis(dev, ABS_Y, false, true);
  pad->right_stick_x = axis(dev, ABS_RX, false, false);
  pad->right_stick_y = axis(dev, ABS_RY, false, true);
  pad->left_trigger = axis(dev, ABS_Z, true, false);
  pad->right_trigger = axis(dev, ABS_RZ, true, false);
}

void gmt_capture_gamepads(GMT_GamepadState* pads) {
  double now = GMT_Platform_GetTime();
  if (now >= next_scan) {
    next_scan = now + 1;
    scan();
  }
  for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) {
    if (!devices[i]) continue;
    struct input_event event;
    int rc;
    do {
      rc = libevdev_next_event(devices[i], LIBEVDEV_READ_FLAG_NORMAL, &event);
      if (rc == LIBEVDEV_READ_STATUS_SYNC) {
        while (libevdev_next_event(devices[i], LIBEVDEV_READ_FLAG_SYNC, &event) == LIBEVDEV_READ_STATUS_SYNC) {}
        continue;
      }
    } while (rc >= 0);
    if (rc != -EAGAIN) disconnect(i);
    else
      read_pad(devices[i], &pads[i]);
  }
}

static bool create_pad(int i) {
  struct libevdev* dev = libevdev_new();
  if (!dev) return false;
  libevdev_set_name(dev, "GameTest Virtual Gamepad");
  for (size_t k = 0; k < KEY_COUNT; ++k) libevdev_enable_event_code(dev, EV_KEY, keys[k].code, NULL);
  for (int code = ABS_X; code <= ABS_RZ; ++code) {
    bool trigger = code == ABS_Z || code == ABS_RZ;
    struct input_absinfo info = {.minimum = trigger ? 0 : -32768, .maximum = trigger ? 255 : 32767};
    libevdev_enable_event_code(dev, EV_ABS, code, &info);
  }
  int rc = libevdev_uinput_create_from_device(dev, LIBEVDEV_UINPUT_OPEN_MANAGED, &virtual_pads[i]);
  libevdev_free(dev);
  if (rc) GMT_LogError("Cannot create virtual gamepad via /dev/uinput: %s", strerror(-rc));
  return rc == 0;
}

bool gmt_replay_gamepads(const GMT_GamepadState* pads) {
  for (int i = 0; i < GMT_MAX_GAMEPADS; ++i) {
    const GMT_GamepadState* p = &pads[i];
    if (!p->connected) {
      if (virtual_pads[i]) disconnect(i);
      continue;
    }
    if (!virtual_pads[i] && !create_pad(i)) return false;
    struct libevdev_uinput* dev = virtual_pads[i];
    for (size_t k = 0; k < KEY_COUNT; ++k)
      if (libevdev_uinput_write_event(dev, EV_KEY, keys[k].code, !!(p->buttons & keys[k].bit))) return false;
    const int values[] = {p->left_stick_x, ~p->left_stick_y, p->left_trigger, p->right_stick_x, ~p->right_stick_y, p->right_trigger};
    for (int code = ABS_X; code <= ABS_RZ; ++code)
      if (libevdev_uinput_write_event(dev, EV_ABS, code, values[code])) return false;
    if (libevdev_uinput_write_event(dev, EV_SYN, SYN_REPORT, 0)) return false;
  }
  return true;
}
