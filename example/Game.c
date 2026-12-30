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

// Uncomment to strip all GameTest calls at compile time (zero overhead, production builds).
// #define GMT_DISABLE
#include <GameTest.h>
#include <GameTestInput.h>

#include <GLFW/glfw3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define GRID_W    20
#define GRID_H    20
#define CELL_SIZE 30
#define WIN_W     (GRID_W * CELL_SIZE)
#define WIN_H     (GRID_H * CELL_SIZE)
#define MAX_SNAKE (GRID_W * GRID_H)

typedef struct {
  int x, y;
} Vec2;

typedef enum {
  DIR_UP,
  DIR_DOWN,
  DIR_LEFT,
  DIR_RIGHT
} Direction;

static struct {
  Vec2 body[MAX_SNAKE], food;
  int length, game_over, input_count;
  Direction dir, input_queue[2];
  double next_tick, tick_rate;
} G;

// Use the original Windows example's 32-bit generator on every platform.
// The bundled playing.gmt pins its seed, and libc rand() varies across systems.
static uint32_t g_random_state;

static int next_random(void) {
  g_random_state = g_random_state * 214013u + 2531011u;
  return (int)((g_random_state >> 16) & 0x7fffu);
}

static void place_food(void) {
  for (;;) {
    int x = next_random() % GRID_W;
    int y = next_random() % GRID_H;
    int ok = 1;
    for (int i = 0; i < G.length; i++)
      if (G.body[i].x == x && G.body[i].y == y) {
        ok = 0;
        break;
      }
    if (ok) {
      G.food.x = x;
      G.food.y = y;

      // Food must land on a cell inside the grid and not on any snake segment.
      GMT_AssertMsg(G.food.x >= 0 && G.food.x < GRID_W && G.food.y >= 0 && G.food.y < GRID_H,
                    "Food placed outside grid");
      for (int i = 0; i < G.length; i++) {
        GMT_AssertMsg(!(G.body[i].x == G.food.x && G.body[i].y == G.food.y),
                      "Food placed on top of snake body");
      }
      return;
    }
  }
}

static void queue_dir(Direction d) {
  Direction cur = G.input_count > 0 ? G.input_queue[G.input_count - 1] : G.dir;
  if ((cur == DIR_UP && d == DIR_DOWN) || (cur == DIR_DOWN && d == DIR_UP) ||
      (cur == DIR_LEFT && d == DIR_RIGHT) || (cur == DIR_RIGHT && d == DIR_LEFT) || cur == d)
    return;
  if (G.input_count < 2) G.input_queue[G.input_count++] = d;

  // Input queue must never exceed its capacity of 2.
  GMT_AssertMsg(G.input_count >= 0 && G.input_count <= 2,
                "Input queue count out of range");
}

static void game_init(void) {
  memset(&G, 0, sizeof(G));
  G.length = 3;
  G.dir = DIR_RIGHT;
  G.tick_rate = 0.12;
  G.next_tick = G.tick_rate;
  for (int i = 0; i < G.length; i++) {
    G.body[i].x = GRID_W / 2 - i;
    G.body[i].y = GRID_H / 2;
  }
  place_food();

  // Verify the game starts in a known valid state.
  GMT_AssertEqualMsg(G.length, 3, "Snake must start with length 3");
  GMT_AssertEqualMsg(G.dir, DIR_RIGHT, "Snake must start facing right");
  GMT_AssertFalseMsg(G.game_over, "game_over must be clear after init");
  GMT_AssertMsg(G.tick_rate > 0.0, "Tick rate must be positive");
  GMT_AssertEqualMsg(G.input_count, 0, "Input queue must be empty after init");
  // All starting body segments must be inside the grid.
  for (int i = 0; i < G.length; i++) {
    GMT_AssertMsg(G.body[i].x >= 0 && G.body[i].x < GRID_W && G.body[i].y >= 0 && G.body[i].y < GRID_H,
                  "Starting body segment outside grid");
  }
  GMT_AssertMsg(G.food.x >= 0 && G.food.x < GRID_W && G.food.y >= 0 && G.food.y < GRID_H,
                "Initial food position must be inside the grid");
}

static void game_step(void) {
  if (G.game_over) return;
  if (G.input_count > 0) {
    G.dir = G.input_queue[0];
    G.input_queue[0] = G.input_queue[1];
    G.input_count--;
  }
  Vec2 head = G.body[0];
  switch (G.dir) {
    case DIR_UP:    head.y++; break;
    case DIR_DOWN:  head.y--; break;
    case DIR_LEFT:  head.x--; break;
    case DIR_RIGHT: head.x++; break;
  }
  if (head.x < 0 || head.x >= GRID_W || head.y < 0 || head.y >= GRID_H) {
    G.game_over = 1;
    return;
  }
  for (int i = 0; i < G.length; i++)
    if (G.body[i].x == head.x && G.body[i].y == head.y) {
      G.game_over = 1;
      return;
    }
  int ate = (head.x == G.food.x && head.y == G.food.y);
  int prev_length = G.length;
  for (int i = ate ? G.length : G.length - 1; i > 0; i--) G.body[i] = G.body[i - 1];
  if (ate) G.length++;
  G.body[0] = head;
  if (ate)
    place_food();

  // Snake length must always stay within valid bounds.
  GMT_AssertMsg(G.length > 0 && G.length <= MAX_SNAKE, "Snake length out of bounds after step");

  // Eating must increase length by exactly 1; not eating must leave it unchanged.
  if (ate) {
    GMT_AssertEqualMsg(G.length, prev_length + 1, "Length must increase by 1 after eating");
  } else {
    GMT_AssertEqualMsg(G.length, prev_length, "Length must not change when not eating");
  }
  // Head must be inside the grid after a successful step.
  GMT_AssertMsg(G.body[0].x >= 0 && G.body[0].x < GRID_W && G.body[0].y >= 0 && G.body[0].y < GRID_H,
                "Snake head out of grid after step");

  // Food must remain inside the grid after the step.
  GMT_AssertMsg(G.food.x >= 0 && G.food.x < GRID_W && G.food.y >= 0 && G.food.y < GRID_H,
                "Food outside grid after step");
}

static void draw_quad(float x, float y, float w, float h, float r, float g, float b) {
  glColor3f(r, g, b);
  glBegin(GL_QUADS);
  glVertex2f(x, y);
  glVertex2f(x + w, y);
  glVertex2f(x + w, y + h);
  glVertex2f(x, y + h);
  glEnd();
}

static void render(void) {
  glViewport(0, 0, WIN_W, WIN_H);
  glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);
  glMatrixMode(GL_PROJECTION);
  glLoadIdentity();
  glOrtho(-0.002, 1.002, -0.002, 1.002, -1.0, 1.0);
  glMatrixMode(GL_MODELVIEW);
  glLoadIdentity();

  float cw = 1.0f / GRID_W, ch = 1.0f / GRID_H, pad = 0.1f;

  glColor3f(0.15f, 0.15f, 0.15f);
  glBegin(GL_LINES);
  for (int i = 0; i <= GRID_W; i++) {
    float x = (float)i / GRID_W;
    glVertex2f(x, 0);
    glVertex2f(x, 1);
  }
  for (int i = 0; i <= GRID_H; i++) {
    float y = (float)i / GRID_H;
    glVertex2f(0, y);
    glVertex2f(1, y);
  }
  glEnd();

  draw_quad(G.food.x * cw + cw * pad, G.food.y * ch + ch * pad, cw * (1 - 2 * pad), ch * (1 - 2 * pad), 0.9f, 0.2f, 0.2f);
  for (int i = 0; i < G.length; i++) {
    float b = i == 0 ? 1.0f : 0.7f;
    draw_quad(G.body[i].x * cw + cw * pad, G.body[i].y * ch + ch * pad, cw * (1 - 2 * pad), ch * (1 - 2 * pad), 0.2f * b, 0.8f * b, 0.2f * b);
  }

  if (G.game_over) {
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0, 0, 0, 0.6f);
    glBegin(GL_QUADS);
    glVertex2f(0, 0);
    glVertex2f(1, 0);
    glVertex2f(1, 1);
    glVertex2f(0, 1);
    glEnd();
    glDisable(GL_BLEND);
  }
}

static void handle_key(GLFWwindow* win, int key) {
  if (G.game_over && key == GLFW_KEY_R) {
    game_init();
    return;
  }
  switch (key) {
    case GLFW_KEY_UP:
    case GLFW_KEY_W:      queue_dir(DIR_UP); break;
    case GLFW_KEY_DOWN:
    case GLFW_KEY_S:      queue_dir(DIR_DOWN); break;
    case GLFW_KEY_LEFT:
    case GLFW_KEY_A:      queue_dir(DIR_LEFT); break;
    case GLFW_KEY_RIGHT:
    case GLFW_KEY_D:      queue_dir(DIR_RIGHT); break;
    case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(win, GLFW_TRUE); break;
  }
}

// A slow frame can span both a movement tick and a turn. Apply any ticks
// preceding the recorded turn before putting that turn in the queue.
static double g_start_time;

static void advance_to(double elapsed) {
  while (!G.game_over && G.next_tick <= elapsed) {
    game_step();
    G.next_tick += G.tick_rate;
  }
}

#ifndef GMT_DISABLE
// Route only the controls used by Snake. Native Wayland and X11 both deliver
// GLFW events to this window, so replay can ignore hardware without a grab.
static GLFWwindow* g_window;
static GMT_InputState g_live_input;
static const int k_controls[GMT_KEY_COUNT] = {
    [GMT_Key_UP] = GLFW_KEY_UP,
    [GMT_Key_DOWN] = GLFW_KEY_DOWN,
    [GMT_Key_LEFT] = GLFW_KEY_LEFT,
    [GMT_Key_RIGHT] = GLFW_KEY_RIGHT,
    [GMT_Key_W] = GLFW_KEY_W,
    [GMT_Key_A] = GLFW_KEY_A,
    [GMT_Key_S] = GLFW_KEY_S,
    [GMT_Key_D] = GLFW_KEY_D,
    [GMT_Key_R] = GLFW_KEY_R,
    [GMT_Key_ESCAPE] = GLFW_KEY_ESCAPE,
};

static void replay_input(const GMT_InputState* input, const GMT_InputState* previous, double elapsed) {
  advance_to(elapsed);
  for (int k = 1; k < GMT_KEY_COUNT; ++k) {
    if (k_controls[k] && input->keys[k] && !previous->keys[k]) {
      handle_key(g_window, k_controls[k]);
    }
  }
}
#endif

static void key_callback(GLFWwindow* win, int key, int scancode, int action, int mods) {
  (void)scancode;
  (void)mods;
  if (action == GLFW_REPEAT) return;
#ifndef GMT_DISABLE
  int k;
  for (k = 1; k < GMT_KEY_COUNT; ++k) {
    if (!k_controls[k] || k_controls[k] != key) continue;
    g_live_input.keys[k] = action == GLFW_PRESS ? 0x80 : 0;
    if (!GMT_SubmitInput(&g_live_input)) return;
    break;
  }
  if (k == GMT_KEY_COUNT) return;
#endif
  advance_to(glfwGetTime() - g_start_time);
  if (action == GLFW_PRESS) handle_key(win, key);
}

int main(int argc, char** argv) {
#ifdef GMT_DISABLE
  (void)argc;
  (void)argv;
#else
  char test_name[4096] = {0};
  {
    // Initialize GameTest.
    //
    // GMT_ParseTestMode  reads --test-mode=record|replay|disabled from argv.
    // GMT_ParseTestFilePath reads --test=<path> from argv.
    // Pass these to GMT_InitWithInput so the framework knows what to do this run.
    // In a normal (non-test) launch both args are absent and the mode defaults
    // to GMT_Mode_DISABLED, making every GameTest call a no-op.

    GMT_Mode test_mode = GMT_Mode_DISABLED;
    GMT_ParseTestMode((const char**)argv, argc, &test_mode);
    GMT_ParseTestFilePath((const char**)argv, argc, test_name, sizeof(test_name));

    GMT_Setup setup = {
        .mode = test_mode,
        .test_path = test_name,
        // Fail immediately on the first assertion failure so the test runner
        // gets a clear non-zero exit code without letting the game run further.
        .fail_assertion_trigger_count = 1,
    };

    if (!GMT_InitWithInput(&setup, replay_input)) {
      fprintf(stderr, "Failed to initialize GameTest\n");
      return 1;
    }
  }
#endif

  {
    // Pin the random seed so that food placement is identical across record and
    // replay runs.  GMT_Pin reads the current value during RECORD and writes it
    // to the test file; during REPLAY it overwrites the variable with the stored
    // value so next_random() produces the same sequence as the original recording.
    // This call must come after GMT_InitWithInput because the framework must be running.
    unsigned int seed = (unsigned int)time(NULL);
    GMT_PinUIntString("seed", &seed);
    g_random_state = seed;

    GMT_LogInfo("Random seed: %u", seed);
  }

  GLFWwindow* win = NULL;
  {
    // Init GLFW and create window.

#if defined(__linux__) && defined(GLFW_PLATFORM_X11)
    if (getenv("WAYLAND_DISPLAY") && !getenv("DISPLAY")) {
      glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_WAYLAND);
    }
#endif
    if (!glfwInit()) {
      GMT_Quit();
      return 1;
    }
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);
    win = glfwCreateWindow(WIN_W, WIN_H, "Snake", NULL, NULL);
    if (!win) {
      glfwTerminate();
      GMT_Quit();
      return 1;
    }

    const GLFWvidmode* mode = glfwGetVideoMode(glfwGetPrimaryMonitor());
#if defined(__linux__) && defined(GLFW_PLATFORM_WAYLAND)
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
#endif
    {
      if (mode) glfwSetWindowPos(win, (mode->width - WIN_W) / 2, (mode->height - WIN_H) / 2);
    }
#ifndef GMT_DISABLE
    g_window = win;
#endif

    glfwMakeContextCurrent(win);
    glfwSwapInterval(1);
    glfwSetKeyCallback(win, key_callback);
  }

  // Init game
  game_init();

  // Emit a sync signal called "Init" to mark the end of the loading/init phase.
  // In RECORD mode this timestamp is saved to the test file.
  // In REPLAY mode the framework suspends input injection here and waits until
  // the game calls this function before resuming, so that any variation in
  // startup time between runs does not shift all recorded input timestamps.
  GMT_SyncSignalString("Init");

  // Main loop
  {
    g_start_time = glfwGetTime();
    while (!glfwWindowShouldClose(win)) {
      // Advance the GameTest frame counter and drive recording/replay.
      // Must be called once per frame, before polling input or running game logic,
      // so replayed controls take effect on this same frame.
      double elapsed = glfwGetTime() - g_start_time;
      GMT_Update();

      // Update and render the game
      glfwPollEvents();
      advance_to(elapsed);
      if (G.game_over) glfwSetWindowShouldClose(win, GLFW_TRUE);
      render();
      glfwSwapBuffers(win);
    }
  }

  {
    // Score can never be less than the starting length of 3.
    GMT_AssertMsg(G.length >= 3, "Final score must be at least the starting length");

    // GMT_Track checks that a value matches between record and replay.
    // In RECORD mode: snapshots G.length and stores it in the test file.
    // In REPLAY mode: compares G.length against the stored snapshot and
    // triggers an assertion failure if they differ, catching any divergence
    // in game logic that caused a different score.
    GMT_TrackIntString("score", G.length);
    GMT_LogInfo("Final score: %d", G.length);

    glfwDestroyWindow(win);
    glfwTerminate();

    // Flush the recording to disk (RECORD), free replay data (REPLAY),
    // print the test report, and clean up all framework state.
    GMT_Quit();
  }

  return 0;
}