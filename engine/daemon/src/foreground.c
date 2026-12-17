/*
foreground.c

By Jv3xz0

03-19-2000
*/

#include "jx.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const sources[] = {
  "/dev/cpuset/top-app/cgroup.procs", "/dev/cpuset/top-app/tasks", "/dev/cpuctl/top-app/cgroup.procs",
  "/dev/cpuctl/top-app/tasks", "/dev/stune/top-app/cgroup.procs", "/dev/stune/top-app/tasks",
  "/sys/fs/cgroup/cpuset/top-app/cgroup.procs", "/sys/fs/cgroup/top-app/cgroup.procs", NULL
};

static void consider(Fg *f, int id) {
  char path[64], cmd[pkgLen + 8], adj[16];
  int uid;
  if (f->n >= maxFg) return;
  snprintf(path, sizeof path, "/proc/%d/cmdline", id);
  if (fsReadRaw(path, cmd, sizeof cmd) <= 0) return;
  cmd[pkgLen - 1] = 0;
  if (!pkgValid(cmd)) return;
  snprintf(path, sizeof path, "/proc/%d", id);
  uid = fsStatUid(path);
  if (uid < 0 || uid % 100000 < 10000) return;
  for (int i = 0; i < f->n; i++)
    if (!strcmp(f->app[i].pkg, cmd)) return;
  snprintf(path, sizeof path, "/proc/%d/oom_score_adj", id);
  snprintf(f->app[f->n].pkg, pkgLen, "%s", cmd);
  f->app[f->n].pid = id;
  f->app[f->n].uid = uid;
  f->app[f->n].adj = fsRead(path, adj, sizeof adj) > 0 ? atoi(adj) : 1000;
  f->n++;
}

int fgDetect(Fg *f) {
  static char buf[32768];
  memset(f, 0, sizeof *f);
  for (int s = 0; sources[s]; s++) {
    char *p, *e;
    if (fsReadRaw(sources[s], buf, sizeof buf) < 0) continue;
    snprintf(f->source, sizeof f->source, "%s", sources[s]);
    for (p = buf; *p; p = e) {
      long id = strtol(p, &e, 10);
      if (e == p) { e = p + 1; continue; }
      if (id > 0) consider(f, (int)id);
    }
    return f->n;
  }
  {
    static char names[maxProcs][64];
    int n = fsList("/proc", names, maxProcs);
    snprintf(f->source, sizeof f->source, "procAdj");
    for (int i = 0; i < n; i++) {
      char path[64], adj[16];
      if (!isdigit((unsigned char)names[i][0])) continue;
      snprintf(path, sizeof path, "/proc/%s/oom_score_adj", names[i]);
      if (fsRead(path, adj, sizeof adj) > 0 && atoi(adj) == 0) consider(f, atoi(names[i]));
    }
  }
  return f->n;
}

int fgPickGame(const Fg *f, Games *g) {
  for (int i = 0; i < f->n; i++) {
    Game *e;
    if (f->app[i].adj > 0) continue;
    e = gamesFind(g, f->app[i].pkg);
    if (e && (e->tweaks || e->dnd || e->thermal)) return i;
  }
  return -1;
}
