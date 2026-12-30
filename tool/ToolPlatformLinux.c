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
#include "ToolPlatform.h"
#include "../src/LinuxPath.h"
#include <dirent.h>
#include <spawn.h>
#include <stdio.h>
#include <strings.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char** environ;

// ===== Paths and Test Discovery =====

int gmt_platform_is_absolute_path(const char* path) {
  return path[0] == '/';
}

int gmt_platform_get_current_dir(char* out, size_t size) {
  return getcwd(out, size) != NULL;
}

int gmt_platform_file_exists(const char* path) {
  struct stat st;
  return !stat(path, &st) && S_ISREG(st.st_mode);
}

int gmt_platform_is_executable(const char* path) {
  return gmt_platform_file_exists(path) && !access(path, X_OK);
}

int gmt_platform_directory_exists(const char* path) {
  struct stat st;
  return !stat(path, &st) && S_ISDIR(st.st_mode);
}

int gmt_platform_ensure_parent_dirs(const char* path) {
  return GMT__CreateDirectories(path, true);
}

int gmt_platform_discover_gmt_recursive(const char* dir, void* ctx, GmtAppendPathFn append) {
  DIR* stream = opendir(dir);
  if (!stream) return -1;
  int count = 0;
  int ok = 1;
  while (ok) {
    errno = 0;
    struct dirent* entry = readdir(stream);
    if (!entry) {
      ok = errno == 0;
      break;
    }
    const char* name = entry->d_name;
    if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
    size_t n = strlen(name);
    char* path = malloc(strlen(dir) + n + 2);
    if (!path) {
      ok = 0;
      break;
    }
    sprintf(path, "%s/%s", dir, name);
    struct stat st;
    if (lstat(path, &st)) ok = 0;
    else if (S_ISDIR(st.st_mode)) {
      int found = gmt_platform_discover_gmt_recursive(path, ctx, append);
      if (found < 0) ok = 0;
      else
        count += found;
    } else if (S_ISREG(st.st_mode) && n >= 4 && !strcasecmp(name + n - 4, ".gmt")) {
      ok = append(ctx, path);
      if (ok) ++count;
    }
    free(path);
  }
  closedir(stream);
  return ok ? count : -1;
}

// ===== Process Management =====

int gmt_platform_spawn_process(const char* const* args, int count, int isolated, GmtProcessHandle* out) {
  char** argv = calloc((size_t)count + 10, sizeof(*argv));
  if (!argv) return 0;
  int i = 0;
  if (isolated) {
    // Keep Wayland-aware clients on the private X server as well.
    argv[i++] = "env";
    argv[i++] = "-u";
    argv[i++] = "WAYLAND_DISPLAY";
    argv[i++] = "-u";
    argv[i++] = "WAYLAND_SOCKET";
    argv[i++] = "XDG_SESSION_TYPE=x11";
    argv[i++] = "xvfb-run";
    argv[i++] = "-a";
  }
  for (int j = 0; j < count; ++j) argv[i++] = (char*)args[j];
  pid_t pid;
  int err = posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ);
  if (err) fprintf(stderr, "%s: %s\n", argv[0], strerror(err));
  free(argv);
  if (err) return 0;
  *out = (GmtProcessHandle) {.process_id = (unsigned long)pid};
  return 1;
}

static int wait_child(GmtProcessHandle* process, int flags, int* exited, int* code) {
  int status;
  pid_t result;
  do {
    result = waitpid((pid_t)process->process_id, &status, flags);
  } while (result < 0 && errno == EINTR);
  if (result < 0) return 0;
  *exited = result != 0;
  if (*exited) *code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  return 1;
}

int gmt_platform_poll_process(GmtProcessHandle* process, int* exited, int* code) {
  return wait_child(process, WNOHANG, exited, code);
}

int gmt_platform_wait_process(GmtProcessHandle* process, int* code) {
  int exited;
  return wait_child(process, 0, &exited, code);
}

void gmt_platform_close_process(GmtProcessHandle* process) {
  process->process_id = 0;
}

void gmt_platform_sleep_ms(unsigned int ms) {
  struct timespec delay = {ms / 1000, (ms % 1000) * 1000000L};
  while (nanosleep(&delay, &delay) && errno == EINTR) {}
}
