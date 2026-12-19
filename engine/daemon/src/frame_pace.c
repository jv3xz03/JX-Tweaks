/*
frame_pace.c

By Jv3xz0

03-19-2000
*/

#include "jx.h"
#include <math.h>
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <stdio.h>
#include <time.h>

static struct {
  int active;
  int64_t targetPeriodNs;
  int64_t nextVsyncNs;
  int64_t lastFrameNs;
  int missedFrames;
  int fd;
  char pkg[pkgLen];
} pace;

static int vsyncFd(void) {
  static const char *paths[] = {
    "/dev/graphics/fb0",
    "/dev/dri/card0",
    "/sys/class/graphics/fb0/vsync",
    NULL
  };
  for (int i = 0; paths[i]; i++) {
    int fd = open(paths[i], O_RDONLY | O_CLOEXEC);
    if (fd >= 0) return fd;
  }
  return -1;
}

int framePaceInit(const char *pkg) {
  if (pace.active) return 0;
  memset(&pace, 0, sizeof pace);
  pace.fd = vsyncFd();
  if (pace.fd < 0) return -1;
  snprintf(pace.pkg, sizeof pace.pkg, "%s", pkg);
  pace.active = 1;
  pace.missedFrames = 0;
  pace.lastFrameNs = nowMs() * 1000000LL;
  return 0;
}

void framePaceTick(int64_t now) {
  if (!pace.active) return;
  int64_t nowNs = now * 1000000LL;
  if (pace.targetPeriodNs == 0) return;
  int64_t elapsed = nowNs - pace.lastFrameNs;
  if (elapsed >= pace.targetPeriodNs) {
    int frames = (int)(elapsed / pace.targetPeriodNs);
    pace.missedFrames += frames - 1;
    pace.lastFrameNs += frames * pace.targetPeriodNs;
  }
  pace.nextVsyncNs = pace.lastFrameNs + pace.targetPeriodNs;
}

void framePaceEnd(void) {
  if (!pace.active) return;
  if (pace.fd >= 0) close(pace.fd);
  memset(&pace, 0, sizeof pace);
}

void framePaceSetTargetFps(double fps) {
  if (fps <= 0) return;
  pace.targetPeriodNs = (int64_t)(1e9 / fps);
}

int framePaceWait(int64_t now) {
  if (!pace.active || pace.targetPeriodNs == 0) return 0;
  int64_t nowNs = now * 1000000LL;
  int64_t sleepNs = pace.nextVsyncNs - nowNs;
  if (sleepNs <= 0) return 0;
  if (sleepNs > pace.targetPeriodNs) sleepNs = pace.targetPeriodNs;
  struct timespec ts = { sleepNs / 1000000000LL, sleepNs % 1000000000LL };
  nanosleep(&ts, NULL);
  return 1;
}

int framePaceActive(void) { return pace.active; }
int framePaceMissed(void) { return pace.missedFrames; }
int64_t framePacePeriod(void) { return pace.targetPeriodNs; }