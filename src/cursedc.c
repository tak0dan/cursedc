/* cursedc: unified driver. Stage 3 first step: picks the dialect by extension (or --from) and runs holyc2c / c2holyc.
   C++ input is tier A/B work and is refused with the tier C style diagnostic until the unified front end exists.
   Copyright (C) 2026 tak0dan. SPDX-License-Identifier: GPL-3.0-or-later */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *dialect_of(const char *f) {
  const char *e = strrchr(f, '.');
  if (!e) return NULL;
  if (!strcmp(e, ".c") || !strcmp(e, ".h")) return "c";
  if (!strcmp(e, ".cc") || !strcmp(e, ".cpp") || !strcmp(e, ".cxx") || !strcmp(e, ".hpp")) return "c++";
  if (!strcmp(e, ".HC") || !strcmp(e, ".hc") || !strcmp(e, ".HH")) return "holyc";
  return NULL;
}

int main(int argc, char **argv) {
  const char *from = NULL, *to = NULL, *file = NULL;
  if (argc == 3 && !strcmp(argv[1], "--check-core")) {   /* conformance to docs/CURSEDC-CORE.md */
    char path[4096];
    const char *slash = strrchr(argv[0], '/');
    if (slash && (size_t)(slash - argv[0]) + 16 < sizeof path) {
      snprintf(path, sizeof path, "%.*s/c2holyc", (int)(slash - argv[0]), argv[0]);
      if (access(path, X_OK) == 0) execl(path, "c2holyc", "--check-core", argv[2], (char *)NULL);
    }
    execlp("c2holyc", "c2holyc", "--check-core", argv[2], (char *)NULL);
    fprintf(stderr, "cursedc: cannot run c2holyc\n");
    return 1;
  }
  for (int i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--to") && i + 1 < argc) to = argv[++i];
    else if (!strcmp(argv[i], "--from") && i + 1 < argc) from = argv[++i];
    else if (!file && argv[i][0] != '-') file = argv[i];
    else { to = NULL; break; }
  }
  if (!file || !to || (strcmp(to, "c") && strcmp(to, "holyc"))) {
    fprintf(stderr, "usage: cursedc --to c|holyc [--from c|c++|holyc] FILE | cursedc --check-core FILE\n");
    return 2;
  }
  if (!from) from = dialect_of(file);
  if (!from) { fprintf(stderr, "%s:1:1: error: cannot tell the dialect from the extension; use --from c|c++|holyc\n", file); return 1; }
  if (!strcmp(from, "c++")) {
    fprintf(stderr, "%s:1:1: error: unsupported: C++ input (tier A is not implemented yet, see docs/CURSEDC-LANGUAGE.md)\n", file);
    return 1;
  }
  if (!strcmp(from, to)) { fprintf(stderr, "%s:1:1: error: input and output dialect are both %s\n", file, to); return 1; }
  const char *tool = !strcmp(from, "holyc") ? "holyc2c" : "c2holyc";
  char path[4096];
  const char *slash = strrchr(argv[0], '/');
  if (slash && (size_t)(slash - argv[0]) + strlen(tool) + 2 < sizeof path) {
    snprintf(path, sizeof path, "%.*s/%s", (int)(slash - argv[0]), argv[0], tool);
    if (access(path, X_OK) == 0) { execl(path, tool, file, (char *)NULL); }
  }
  execlp(tool, tool, file, (char *)NULL);
  fprintf(stderr, "cursedc: cannot run %s\n", tool);
  return 1;
}
