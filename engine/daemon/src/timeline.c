/*
timeline.c

By Jv3xz0
*/

#include "jx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  int sec;
  double fps, worst, cpu, mem, io, temp;
} Point;

enum { maxPoints = 600, stepMs = 1800, keepMs = 300000, lineLen = 80 };
static Point pts[maxPoints];
static int head, count;
static FrameAcc acc;
static char game[pkgLen];
static int64_t start, lastAt;
static long long stall[3];

static double stallPct(const char *path, int k, double ms) {
  char buf[256];
  const char *p;
  long long total;
  double pct;
  if (fsRead(path, buf, sizeof buf) <= 0 || !(p = strstr(buf, "total="))) return 0;
  total = strtoll(p + 6, NULL, 10);
  pct = stall[k] && ms > 0 ? (double)(total - stall[k]) / (ms * 10.0) : 0;
  stall[k] = total;
  return pct;
}

void timelineStart(const char *pkg, int64_t now) {
  if (!strcmp(game, pkg) && now - lastAt < keepMs) return;
  snprintf(game, sizeof game, "%s", pkg);
  head = count = 0;
  start = lastAt = now;
  memset(stall, 0, sizeof stall);
  frameAccReset(&acc);
}

void timelineTick(const char *pkg, double temp, int64_t now) {
  Point pt;
  int got, first;
  double gap = (double)(now - lastAt), span, worst = 0;
  if (gap < stepMs) return;
  if (gap > 3 * stepMs) acc.n = 0;
  lastAt = now;
  pt.cpu = stallPct("/proc/pressure/cpu", 0, gap);
  pt.mem = stallPct("/proc/pressure/memory", 1, gap);
  pt.io = stallPct("/proc/pressure/io", 2, gap);
  got = frameSource(pkg, &acc);
  if (got < 0 || acc.n < 2) return;
  first = acc.n - 1 >= got;
  if (acc.n - first < 2) {
    acc.ts[0] = acc.ts[acc.n - 1];
    acc.n = 1;
    return;
  }
  for (int i = first + 1; i < acc.n; i++) {
    double ms = (double)(acc.ts[i] - acc.ts[i - 1]) / 1e6;
    if (ms > worst) worst = ms;
  }
  span = (double)(acc.ts[acc.n - 1] - acc.ts[first]) / 1e9;
  pt.sec = (int)((now - start) / 1000);
  pt.fps = span > 0 ? (acc.n - 1 - first) / span : 0;
  pt.worst = worst;
  pt.temp = temp;
  pts[(head + count) % maxPoints] = pt;
  if (count < maxPoints) count++;
  else head = (head + 1) % maxPoints;
  acc.ts[0] = acc.ts[acc.n - 1];
  acc.n = 1;
}

char *timelineText(void) {
  size_t cap = (size_t)count * lineLen + 1, len = 0;
  char *out = malloc(cap);
  if (!out) return NULL;
  out[0] = 0;
  for (int i = 0; i < count && len + lineLen < cap; i++) {
    const Point *p = &pts[(head + i) % maxPoints];
    len += (size_t)snprintf(out + len, cap - len, "%d,%.1f,%.0f,%.0f,%.0f,%.0f,%.0f\n", p->sec, p->fps, p->worst,
                            p->cpu, p->mem, p->io, p->temp);
  }
  return out;
}
