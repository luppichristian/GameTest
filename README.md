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

### Linux

Install the build and integration test dependencies on Ubuntu 24.04.

```sh
sudo apt install build-essential cmake git pkg-config libx11-dev libxi-dev libxtst-dev libevdev-dev libgl1-mesa-dev libxrandr-dev libxinerama-dev libxcursor-dev libxkbcommon-dev libwayland-dev weston xvfb xauth xdotool
cmake -B build -DGMT_BUILD_TESTS=ON
cmake --build build --parallel
(cd build && ctest --output-on-failure)
```

Record Snake on X11 or native Wayland. Replay the bundled Windows recording to verify the expected score of 5.

```sh
./build/GameTest-Tool record ./build/GameTest-Game snake
./build/GameTest-Tool replay ./build/GameTest-Game example/tests/playing.gmt
./build/GameTest-Tool replay ./build/GameTest-Game snake --isolated
```

**Application input** works on native Wayland, X11 and Windows. Snake uses this path. Include [GameTestInput.h](include/GameTestInput.h), initialize with `GMT_InitWithInput` and route game events or polling through GameTest. Replay filters out live controls inside the game. This path requires no desktop grabs or virtual controller permissions. See [the integration guide](HOW_IT_WORKS.md#application-input).

**Desktop input** via `GMT_Init` on Linux uses XInput2 and XTEST. Capture is display-wide and may include other windows. Replay sends events to the focused window and moves the pointer. External input can interfere on a shared display. Use trusted recordings and `--isolated` for private Xvfb displays. Native Wayland clients should use application input.

Desktop gamepad capture reads accessible evdev gamepads with Xbox-style axes. Replay creates virtual devices and requires write access to `/dev/uinput` for recordings with connected controllers. Games must support hot-plugging. Physical controllers remain visible and virtual controllers are shared across displays. Run desktop controller tests one at a time on a dedicated host.

The optional four-controller test requires an otherwise empty input setup, access to `/dev/uinput` and read access to the resulting event devices. Run it on a dedicated test host with `GMT_TEST_UINPUT=1 xvfb-run -a ./build/GameTest-GamepadTest`. It is excluded from the default CTest run because it creates system-wide devices.

### CMake options

| Option | Default | Description |
|---|---|---|
| `GMT_BUILD_SHARED` | `OFF` | Build GameTest as a shared library instead of static. |
| `GMT_BUILD_EXAMPLE` | `ON` | Build the bundled example game (uses GLFW 3.4, fetched if needed). |
| `GMT_EXAMPLE_WAYLAND` | `ON` | Linux example with GLFW 3.4 and native Wayland. Set to `OFF` for X11-only builds with GLFW 3.3+. |
| `GMT_BUILD_TESTS` | `OFF` | Build integration tests. Linux display tests use Xvfb, xauth, xdotool and Weston. |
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
