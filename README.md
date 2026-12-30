<p align="center">
  <img src="res/full_logo.png" width="480" alt="GameTest" />
</p>

<p align="center">
  A record/replay testing framework for games written in C.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/platform-Win32%20%7C%20Linux-blue" alt="Platform: Win32 and Linux" />
  <img src="https://img.shields.io/badge/language-C11-blue" alt="Language: C11" />
  <a href="https://github.com/luppichristian/GameTest/releases"><img src="https://img.shields.io/github/v/release/luppichristian/GameTest" alt="Latest release" /></a>
  <img src="https://img.shields.io/badge/license-MIT-green" alt="License: MIT" />
  <img src="https://img.shields.io/badge/build-CMake_3.19+-orange" alt="Build: CMake 3.19+" />
</p>

---

GameTest captures keyboard, mouse, and gamepad input during a recording session and injects that input back deterministically during replay, allowing automated regression testing of game logic without mocking or restructuring the game loop.

![Replay](res/RECORD_REPLAY.gif)

---

## Documentation

| Document | Description |
|---|---|
| [EXAMPLE.md](EXAMPLE.md) | Walkthrough of the bundled Snake game — initialization, seed pinning, sync signals, inline assertions, and score verification. |
| [HOW_IT_WORKS.md](HOW_IT_WORKS.md) | Record/replay lifecycle, input capture, Pin, Track, and SyncSignal. |
| [TOOL.md](TOOL.md) | `GameTest-Tool` CLI reference. |
| [DETAILS.md](DETAILS.md) | Hard limits, known edge cases, and the complete API reference. |

---

## Building

CMake 3.19 or later is required.

```sh
cmake -B build
cmake --build build
```

### Linux (X11)

On Debian or Ubuntu, install the build dependencies and the optional virtual display tools.

```sh
sudo apt install build-essential cmake pkg-config libx11-dev libxi-dev libxtst-dev libevdev-dev libglfw3-dev libgl1-mesa-dev xvfb xauth
cmake -B build -DGMT_BUILD_TESTS=ON
cmake --build build --parallel
(cd build && ctest --output-on-failure)
```

Record Snake on an X11 desktop, then replay on a private Xvfb display.

```sh
./build/GameTest-Tool record ./build/GameTest-Game snake
./build/GameTest-Tool replay ./build/GameTest-Game snake --isolated
```

**Input is display-wide.** Recording can capture keystrokes outside the game. Replay moves the pointer and sends events to the focused window. Use a dedicated display, keep the game focused and use trusted recordings. XInput2 and XTEST are required. Native Wayland and direct evdev keyboard/mouse polling are unsupported. Disabled mode needs no display. For reproducible results, match the keyboard layout, display geometry, key repeat settings and game build between runs.

Gamepad capture uses readable Linux evdev gamepads with Xbox-style axes. Replay creates virtual devices and requires write access to `/dev/uinput` only for recordings with connected controllers. Games must support hot-plugging. Physical controllers remain visible and virtual controllers are shared across displays. Run controller tests one at a time on a dedicated host.

### CMake options

| Option | Default | Description |
|---|---|---|
| `GMT_BUILD_SHARED` | `OFF` | Build GameTest as a shared library instead of static. |
| `GMT_BUILD_EXAMPLE` | `ON` | Build the bundled example game (uses system GLFW 3.3+ on Linux when available, otherwise fetches GLFW 3.4). |
| `GMT_BUILD_TESTS` | `OFF` | Build Linux integration tests. Running them requires Xvfb and xauth. |
| `GMT_BUILD_TOOL` | `ON` | Build `GameTest-Tool`, the CLI runner. |

---

## Integration

Link the `GameTest` target and include `GameTest.h`.

```c
#include <GameTest.h>
```

Call `GMT_Init` once at startup, `GMT_Update` at the top of every frame, and `GMT_Quit` on shutdown:

```c
GMT_Setup setup = {0};
setup.mode      = mode;       // GMT_Mode_RECORD, GMT_Mode_REPLAY, or GMT_Mode_DISABLED
setup.test_path = test_path;  // path to the .gmt file
GMT_Init(&setup);

while (running) {
    GMT_Update();    // must be first, before any input polling
    PollInput();
    UpdateGame(dt);
    Render();
}

GMT_PrintReport();
GMT_Quit();
```

Parse the mode and path from command-line arguments rather than hard-coding them:

```c
char path[512];
GMT_Mode mode;
GMT_ParseTestFilePath((const char**)argv, argc, path, sizeof(path));
GMT_ParseTestMode((const char**)argv, argc, &mode);
```

The framework accepts `--test=<path>` and `--test-mode=record|replay|disabled`. These are the arguments that `GameTest-Tool` passes automatically when it launches your game.

### Disabling at compile time

Define `GMT_DISABLE` before including the header to turn every macro into a no-op. No object code is generated and no runtime overhead is incurred.

---

## License

MIT. Copyright (c) 2026 Christian Luppi.
