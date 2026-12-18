/*
config.c

By Jv3xz0

03-19-2000
*/

#include "jx.h"
#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int pkgValid(const char *p) {
  size_t l = strlen(p);
  int dot = 0;
  if (l < 3 || l >= pkgLen || !isalpha((unsigned char)p[0])) return 0;
  for (size_t i = 0; i < l; i++) {
    if (p[i] == '.') dot = 1;
    else if (!isalnum((unsigned char)p[i]) && p[i] != '_') return 0;
  }
  return dot;
}

static int profileValid(const char *n) { return !strcmp(n, "balanced") || !strcmp(n, "performance"); }

int gamesLoad(Games *g, const char *file) {
  static char buf[maxGames * 160];
  char *line, *save = NULL;
  memset(g, 0, sizeof *g);
  snprintf(g->file, sizeof g->file, "%s", file);
  if (fsReadReal(file, buf, sizeof buf) <= 0) return 0;
  for (line = strtok_r(buf, "\n", &save); line && g->n < maxGames; line = strtok_r(NULL, "\n", &save)) {
    char pkg[pkgLen], prof[16] = "balanced";
    int t, d, th = 0, ds = 0, rr = 0;
    if (sscanf(line, "%95s %d %d %15s %d %d %d", pkg, &t, &d, prof, &th, &ds, &rr) < 3 || !pkgValid(pkg)) continue;
    if (!strcmp(prof, "max")) snprintf(prof, sizeof prof, "performance");
    if (!profileValid(prof)) snprintf(prof, sizeof prof, "balanced");
    snprintf(g->g[g->n].pkg, pkgLen, "%s", pkg);
    g->g[g->n].tweaks = t != 0;
    g->g[g->n].dnd = d != 0;
    snprintf(g->g[g->n].profile, sizeof g->g[g->n].profile, "%s", prof);
    g->g[g->n].thermal = th != 0;
    g->g[g->n].downscale = downscaleValid(ds) ? ds : 0;
    g->g[g->n].refresh = refreshValid(rr) ? rr : 0;
    g->n++;
  }
  return g->n;
}

int gamesSave(const Games *g) {
  static char buf[maxGames * 160];
  size_t n = 0;
  for (int i = 0; i < g->n; i++) {
    n += (size_t)snprintf(buf + n, sizeof buf - n, "%s %d %d %s", g->g[i].pkg, g->g[i].tweaks, g->g[i].dnd,
                          g->g[i].profile);
    if (g->g[i].refresh) n += (size_t)snprintf(buf + n, sizeof buf - n, " %d %d %d", g->g[i].thermal, g->g[i].downscale, g->g[i].refresh);
    else if (g->g[i].downscale) n += (size_t)snprintf(buf + n, sizeof buf - n, " %d %d", g->g[i].thermal, g->g[i].downscale);
    else if (g->g[i].thermal) n += (size_t)snprintf(buf + n, sizeof buf - n, " 1");
    n += (size_t)snprintf(buf + n, sizeof buf - n, "\n");
  }
  buf[n] = 0;
  return fsWriteAtomic(g->file, buf, 1);
}

Game *gamesFind(Games *g, const char *pkg) {
  for (int i = 0; i < g->n; i++)
    if (!strcmp(g->g[i].pkg, pkg)) return &g->g[i];
  return NULL;
}

int gamesSet(Games *g, const char *pkg, int tweaks, int dnd, const char *profile, int thermal) {
  Game *e = gamesFind(g, pkg);
  if (!pkgValid(pkg)) return -1;
  if (!profile || !profile[0]) profile = "balanced";
  if (!strcmp(profile, "max")) profile = "performance";
  if (!profileValid(profile)) return -1;
  if (!tweaks && !dnd && !thermal && !(e && (e->downscale || e->refresh))) {
    if (e) {
      *e = g->g[--g->n];
    }
    return gamesSave(g);
  }
  if (!e) {
    if (g->n >= maxGames) return -1;
    e = &g->g[g->n++];
    memset(e, 0, sizeof *e);
    snprintf(e->pkg, pkgLen, "%s", pkg);
  }
  e->tweaks = tweaks != 0;
  e->dnd = dnd != 0;
  e->thermal = thermal != 0;
  snprintf(e->profile, sizeof e->profile, "%s", profile);
  return gamesSave(g);
}

int downscaleValid(int h) { return h == 0 || (h >= 10 && h <= 100 && h % 5 == 0); }

int gamesSetDownscale(Games *g, const char *pkg, int h) {
  Game *e = gamesFind(g, pkg);
  if (!pkgValid(pkg) || !downscaleValid(h)) return -1;
  if (!e) {
    if (!h) return 0;
    if (g->n >= maxGames) return -1;
    e = &g->g[g->n++];
    memset(e, 0, sizeof *e);
    snprintf(e->pkg, pkgLen, "%s", pkg);
    snprintf(e->profile, sizeof e->profile, "balanced");
  }
  e->downscale = h;
  if (!h && !e->tweaks && !e->dnd && !e->thermal && !e->refresh) *e = g->g[--g->n];
  return gamesSave(g);
}

int refreshValid(int hz) { return hz == 0 || (hz >= 24 && hz <= 240); }

int gamesSetRefresh(Games *g, const char *pkg, int hz) {
  Game *e = gamesFind(g, pkg);
  if (!pkgValid(pkg) || !refreshValid(hz)) return -1;
  if (!e) {
    if (!hz) return 0;
    if (g->n >= maxGames) return -1;
    e = &g->g[g->n++];
    memset(e, 0, sizeof *e);
    snprintf(e->pkg, pkgLen, "%s", pkg);
    snprintf(e->profile, sizeof e->profile, "balanced");
  }
  e->refresh = hz;
  if (!hz && !e->tweaks && !e->dnd && !e->thermal && !e->downscale) *e = g->g[--g->n];
  return gamesSave(g);
}

typedef struct { const char *k; size_t off; int isInt; } Key;

#define dKey(n, f) { n, offsetof(PlanCfg, f), 0 }
#define iKey(n, f) { n, offsetof(PlanCfg, f), 1 }

static const Key planKeys[] = {
  dKey("limit.cpuC", limCpuC), dKey("limit.gpuC", limGpuC), dKey("limit.batteryC", limBatC),
  dKey("limit.softMarginC", softMarginC),
  iKey("timing.warmupSec", warmupSec), iKey("timing.windowSec", windowSec), iKey("timing.settleSec", settleSec),
  iKey("timing.maxBaselineSec", maxBaselineSec), iKey("timing.sampleMs", sampleMs), iKey("timing.idleMs", idleMs),
  iKey("timing.maxTrials", maxTrials), iKey("timing.firstSampleSec", firstSampleSec),
  iKey("timing.remeasureSec", remeasureSec), iKey("verify.minFrames", minFrames), iKey("verify.allowUnverified", unverified),
  dKey("detect.dvfsUtilPct", th.dvfsUtilPct), dKey("detect.dvfsFreqPct", th.dvfsFreqPct),
  dKey("detect.placementHotPct", th.placementHotPct), dKey("detect.placementBigShare", th.placementBigShare),
  dKey("detect.schedWaitUs", th.schedWaitUs),
  dKey("detect.gpuBusyPct", th.gpuBusyPct), dKey("detect.gpuLagFreqPct", th.gpuLagFreqPct),
  dKey("detect.gpuSatFreqPct", th.gpuSatFreqPct), dKey("detect.memPsiPct", th.memPsiPct),
  dKey("detect.memFullPct", th.memFullPct), dKey("detect.allocstallPerSec", th.allocstallPerSec),
  dKey("detect.swapPagesPerSec", th.swapPagesPerSec), dKey("detect.ioPsiPct", th.ioPsiPct),
  dKey("detect.ioAwaitMs", th.ioAwaitMs), dKey("detect.irqSkew", th.irqSkew),
  dKey("detect.targetFps", th.targetFps), dKey("detect.targetJankPct", th.targetJankPct), { NULL, 0, 0 }
};

static const Key profKeys[] = {
  { "cpuFloorPct", offsetof(Profile, cpuFloorPct), 0 }, { "cpuCapPct", offsetof(Profile, cpuCapPct), 0 },
  { "cpuRateUs", offsetof(Profile, cpuRateUs), 0 }, { "uclampPct", offsetof(Profile, uclampPct), 0 },
  { "gpuFloorPct", offsetof(Profile, gpuFloorPct), 0 }, { "gpuCapPct", offsetof(Profile, gpuCapPct), 0 },
  { "memWatermark", offsetof(Profile, memWatermark), 0 }, { "memSwappiness", offsetof(Profile, memSwappiness), 0 },
  { "ioReadAheadKb", offsetof(Profile, ioReadAheadKb), 0 }, { NULL, 0, 0 }
};

static void setProfileDefaults(Profile *p, const char *name, int level) {
  static const double floorPct[] = { 35, 100 }, capPct[] = { 55, 100 }, rateUs[] = { 1000, 500 };
  static const double uclamp[] = { 12, 40 }, gpuFloor[] = { 30, 100 }, gpuCap[] = { 55, 100 };
  static const double watermark[] = { 30, 40 }, swappiness[] = { 80, 60 }, readAhead[] = { 256, 32 };
  memset(p, 0, sizeof *p);
  snprintf(p->name, sizeof p->name, "%s", name);
  p->cpuFloorPct = floorPct[level];
  p->cpuCapPct = capPct[level];
  p->cpuRateUs = rateUs[level];
  p->uclampPct = uclamp[level];
  p->gpuFloorPct = gpuFloor[level];
  p->gpuCapPct = gpuCap[level];
  p->memWatermark = watermark[level];
  p->memSwappiness = swappiness[level];
  p->ioReadAheadKb = readAhead[level];
  snprintf(p->ioSched, sizeof p->ioSched, "mq-deadline");
}

void planDefaults(PlanCfg *p) {
  memset(p, 0, sizeof *p);
  p->warmupSec = 4;
  p->windowSec = 8;
  p->settleSec = 2;
  p->maxBaselineSec = 40;
  p->sampleMs = 800;
  p->idleMs = 2000;
  p->maxTrials = 4;
  p->minFrames = 150;
  p->firstSampleSec = 90;
  p->limCpuC = 90;
  p->limGpuC = 90;
  p->limBatC = 44;
  p->softMarginC = 4;
  p->th = (Thresholds){ 70, 65, 60, 0.5, 2000, 85, 80, 95, 5, 1, 20, 2000, 5, 15, 3, 60, 2 };
  setProfileDefaults(&p->prof[0], "balanced", 0);
  setProfileDefaults(&p->prof[1], "performance", 1);
  p->adaptive = 1;
}

const Profile *planProfile(const PlanCfg *p, const char *name) {
  return name && !strcmp(name, "performance") ? &p->prof[1] : &p->prof[0];
}

static void setKey(PlanCfg *p, const char *k, const char *v) {
  char *e;
  double d = strtod(v, &e);
  if (hasPrefix(k, "tweak.")) {
    for (int g = 0; g < gCount; g++)
      if (!strcmp(k + 6, groupNames[g])) p->enabled[g] = atoi(v) != 0;
    return;
  }
  if (!strcmp(k, "priority")) { p->priority = atoi(v) != 0; return; }
  if (!strcmp(k, "timeline")) { p->timeline = atoi(v) != 0; return; }
  if (!strcmp(k, "cleanup")) { p->cleanup = atoi(v) != 0; return; }
  if (!strcmp(k, "adaptive")) { p->adaptive = atoi(v) != 0; return; }
  if (!strcmp(k, "family")) { snprintf(p->family, sizeof p->family, "%.15s", v); return; }
  if (hasPrefix(k, "profile.")) {
    const char *dot = strchr(k + 8, '.');
    Profile *pr = NULL;
    if (!dot) return;
    if (dot - k - 8 == 8 && !strncmp(k + 8, "balanced", 8)) pr = &p->prof[0];
    else if (dot - k - 8 == 11 && !strncmp(k + 8, "performance", 11)) pr = &p->prof[1];
    if (!pr) return;
    if (!strcmp(dot + 1, "ioSched")) { snprintf(pr->ioSched, sizeof pr->ioSched, "%.15s", v); return; }
    if (e == v) return;
    for (int i = 0; profKeys[i].k; i++)
      if (!strcmp(dot + 1, profKeys[i].k)) *(double *)((char *)pr + profKeys[i].off) = d;
    return;
  }
  if (e == v) return;
  for (int i = 0; planKeys[i].k; i++)
    if (!strcmp(k, planKeys[i].k)) {
      if (planKeys[i].isInt) *(int *)((char *)p + planKeys[i].off) = (int)d;
      else *(double *)((char *)p + planKeys[i].off) = d;
    }
}

int planLoad(PlanCfg *p, const char *file) {
  static char buf[16384];
  char *line, *save = NULL;
  planDefaults(p);
  if (fsReadReal(file, buf, sizeof buf) <= 0) return -1;
  for (line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
    char *eq = strchr(line, '=');
    if (line[0] == '#' || !eq) continue;
    *eq = 0;
    trimEnd(line);
    trimEnd(eq + 1);
    setKey(p, line, eq + 1);
  }
  if (p->windowSec < 3) p->windowSec = 3;
  if (p->sampleMs < 200) p->sampleMs = 200;
  if (p->maxTrials > maxCand) p->maxTrials = maxCand;
  p->loaded = 1;
  return 0;
}
