// SPDX-License-Identifier: MIT
#pragma once
#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static bool gmt_mkdirs(const char* path, bool parents_only) {
  if (!path || !*path) return false;
  char* copy = strdup(path);
  if (!copy) return false;
  bool ok = true;
  for (char* p = copy + 1;; ++p) {
    if (*p && *p != '/') continue;
    char sep = *p;
    if (!sep && parents_only) break;
    *p = 0;
    struct stat st;
    if (mkdir(copy, 0777) && (errno != EEXIST || stat(copy, &st) || !S_ISDIR(st.st_mode))) {
      ok = false;
      break;
    }
    if (!sep) break;
    *p = sep;
  }
  free(copy);
  return ok;
}
