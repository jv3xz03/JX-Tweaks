/*
sysmon.c

By Jv3xz0

03-19-2000
*/

#include "jx.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static int nameHasAny(const char *n, const char *const *list) {
  for (int i = 0; list[i]; i++)
    if (hasText(n, list[i])) return 1;
  return 0;
}

static int firstNum(const char *path, double *out) { return fsReadNum(path, out); }

static const char *const utilPaths[] = {
  "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage", "/sys/class/kgsl/kgsl-3d0/devfreq/gpu_load",
  "/sys/kernel/gpu/gpu_busy", "/sys/kernel/ged/hal/gpu_utilization", "/proc/mali/utilization",
  "/sys/module/ged/parameters/gpu_loading", NULL
};

static const char *const genericUtil[] = {
  "gpu_busy_percentage", "gpu_busy_percent", "gpu_load", "utilization", "utilisation", "gpu_busy", "load", NULL
};

static int genericIn(Gpu *g, const char *dir) {
  char path[pathLen + 48];
  double x;
  for (int i = 0; genericUtil[i]; i++) {
    snprintf(path, sizeof path, "%s/%s", dir, genericUtil[i]);
    if (strlen(path) >= sizeof g->utilPath || firstNum(path, &x) || x < 0 || x > 100) continue;
    snprintf(g->utilPath, sizeof g->utilPath, "%s", path);
    g->generic = 1;
    return 1;
  }
  return 0;
}

static int genericScan(Gpu *g) {
  static const char *const tags[] = { "gpu", "mali", "g3d", NULL };
  static const char *const skip[] = { "bw", "bus", "ddr", "mem", "cache", "cpu", "llcc", NULL };
  static char names[256][64];
  char dir[pathLen];
  int n;
  if (g->dir[0]) {
    if (genericIn(g, g->dir)) return 1;
    snprintf(dir, sizeof dir, "%s/device", g->dir);
    if (genericIn(g, dir)) return 1;
  }
  if (genericIn(g, "/sys/class/misc/mali0/device")) return 1;
  if (genericIn(g, "/sys/kernel/gpu")) return 1;
  {
    static const char *const roots[] = { "/sys/devices/platform", "/sys/devices/platform/soc", NULL };
    for (int r = 0; roots[r]; r++) {
      n = fsList(roots[r], names, 256);
      for (int i = 0; i < n; i++) {
        if (!nameHasAny(names[i], tags) || nameHasAny(names[i], skip)) continue;
        snprintf(dir, sizeof dir, "%s/%s", roots[r], names[i]);
        if (genericIn(g, dir)) return 1;
      }
    }
  }
  {
    static const char *const kgslTags[] = { "kgsl", "3d", NULL };
    char kgsl[pathLen];
    if (fsFindTagged("/sys/class/kgsl", kgslTags, NULL, kgsl, sizeof kgsl) && genericIn(g, kgsl)) return 1;
  }
  return 0;
}

static void exposed(const Gpu *g, char *out, size_t n) {
  static char names[64][64];
  char dir[pathLen];
  size_t len = 0;
  out[0] = 0;
  if (!g->dir[0]) { snprintf(out, n, "no GPU node found"); return; }
  for (int pass = 0; pass < 2; pass++) {
    int cnt;
    snprintf(dir, sizeof dir, pass ? "%s/device" : "%s", g->dir);
    cnt = fsList(dir, names, 64);
    for (int i = 0; i < cnt && len + 24 < n; i++) {
      if (!strcmp(names[i], "power") || !strcmp(names[i], "subsystem") || !strcmp(names[i], "uevent") || !strcmp(names[i], "driver") || !strcmp(names[i], "device")) continue;
      len += (size_t)snprintf(out + len, n - len, "%s%s", len ? " " : "", names[i]);
    }
  }
  if (!len) snprintf(out, n, "nothing readable");
}

int gpuDiscover(Gpu *g) {
  static const char *const incl[] = { "kgsl", "mali", "gpu", "g3d", "pvr", "bifrost", "midgard", NULL };
  static const char *const excl[] = { "bw", "bus", "ddr", "mem", "cache", "llcc", "cpu", NULL };
  static const struct { const char *path; double scale; } freqPaths[] = {
    { "/sys/class/kgsl/kgsl-3d0/gpuclk", 1.0 }, { "/sys/kernel/ged/hal/current_freqency", 1000.0 },
    { "/sys/kernel/gpu/gpu_clock", 1000000.0 }, { NULL, 0 }
  };
  char names[128][64], path[pathLen + 48], buf[1024];
  double v[maxFreqs], x;
  int n;
  memset(g, 0, sizeof *g);
  n = fsList("/sys/class/devfreq", names, 128);
  for (int i = 0; i < n && !g->ok; i++) {
    if (!nameHasAny(names[i], incl) || nameHasAny(names[i], excl)) continue;
    snprintf(g->dir, sizeof g->dir, "/sys/class/devfreq/%s", names[i]);
    snprintf(path, sizeof path, "%s/max_freq", g->dir);
    if (fsReadNum(path, &x) || x <= 0) continue;
    g->maxHz = (long long)x;
    snprintf(path, sizeof path, "%s/min_freq", g->dir);
    g->minHz = fsReadNum(path, &x) ? 0 : (long long)x;
    snprintf(path, sizeof path, "%s/available_frequencies", g->dir);
    if (fsReadRaw(path, buf, sizeof buf) > 0) {
      int k = parseNums(buf, v, maxFreqs);
      for (int j = 0; j < k; j++) g->freqs[g->nFreq++] = (long long)v[j];
      for (int a = 1; a < g->nFreq; a++) {
        long long key = g->freqs[a];
        int b = a - 1;
        while (b >= 0 && g->freqs[b] > key) { g->freqs[b + 1] = g->freqs[b]; b--; }
        g->freqs[b + 1] = key;
      }
    }
    snprintf(g->name, sizeof g->name, "%s", names[i]);
    g->ok = 1;
  }
  if (!g->ok) {
    g->dir[0] = 0;
    logError("GPU devfreq node not found: GPU frequency control unavailable");
  }
  for (int i = 0; utilPaths[i]; i++)
    if (!firstNum(utilPaths[i], &x)) { snprintf(g->utilPath, sizeof g->utilPath, "%s", utilPaths[i]); break; }
  if (!g->utilPath[0]) genericScan(g);
  if (!g->utilPath[0]) {
    char list[200];
    exposed(g, list, sizeof list);
    logSuccess("GPU load source not exposed by this kernel (%s exposes: %s): GPU-bound detection is skipped, GPU clock control and tweaks are unaffected", g->dir[0] ? g->name : "GPU", list);
  }
  if (g->ok) {
    snprintf(g->freqPath, sizeof g->freqPath, "%s/cur_freq", g->dir);
    g->freqScale = 1.0;
  }
  if (!g->freqPath[0] || firstNum(g->freqPath, &x))
    for (int i = 0; freqPaths[i].path; i++)
      if (!firstNum(freqPaths[i].path, &x)) {
        snprintf(g->freqPath, sizeof g->freqPath, "%s", freqPaths[i].path);
        g->freqScale = freqPaths[i].scale;
        break;
      }
  return g->ok;
}

static double clampPct(double v) { return v < 0 ? NAN : (v > 100 ? 100 : v); }

double gpuUtil(Gpu *g) {
  double v;
  if (g->doubt) return NAN;
  if (g->live) {
    if (firstNum(g->utilPath, &v)) return NAN;
    return g->generic && v > 100 ? NAN : clampPct(v);
  }
  if (g->generic && g->utilPath[0]) {
    if (!firstNum(g->utilPath, &v) && v > 0 && v <= 100) { g->live = 1; return v; }
    return NAN;
  }
  for (int i = 0; utilPaths[i]; i++)
    if (!firstNum(utilPaths[i], &v) && v > 0) {
      snprintf(g->utilPath, sizeof g->utilPath, "%s", utilPaths[i]);
      g->live = 1;
      return clampPct(v);
    }
  return NAN;
}

long long gpuCurHz(const Gpu *g) {
  double v;
  if (!g->freqPath[0] || firstNum(g->freqPath, &v)) return -1;
  return (long long)(v * g->freqScale);
}

static int psiOne(const char *path, Psi *p) {
  char b[256], *l, *t;
  memset(p, 0, sizeof *p);
  if (fsReadRaw(path, b, sizeof b) <= 0) return 0;
  if ((l = strstr(b, "some")) && (t = strstr(l, "total="))) p->someUs = strtoull(t + 6, NULL, 10);
  if ((l = strstr(b, "full")) && (t = strstr(l, "total="))) p->fullUs = strtoull(t + 6, NULL, 10);
  p->ok = 1;
  return 1;
}

int psiRead(PsiSet *p) {
  return psiOne("/proc/pressure/cpu", &p->cpu) + psiOne("/proc/pressure/memory", &p->mem) +
         psiOne("/proc/pressure/io", &p->io);
}

static FILE *openProc(const char *path) {
  char rp[512];
  if (fsReal(rp, sizeof rp, path)) return NULL;
  return fopen(rp, "r");
}

int vmRead(VmStat *v) {
  FILE *f = openProc("/proc/vmstat");
  char line[160], key[64];
  unsigned long long val;
  memset(v, 0, sizeof *v);
  if (!f) return 0;
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, "%63s %llu", key, &val) != 2) continue;
    if (hasPrefix(key, "allocstall")) v->allocstall += val;
    else if (hasPrefix(key, "pgscan_direct")) v->pgscanDirect += val;
    else if (!strcmp(key, "pswpin")) v->pswpin = val;
    else if (!strcmp(key, "pswpout")) v->pswpout = val;
    else if (hasPrefix(key, "workingset_refault")) v->refault += val;
    else if (!strcmp(key, "pgmajfault")) v->majfault = val;
  }
  fclose(f);
  v->ok = 1;
  return 1;
}

int memInfoRead(MemInfo *m) {
  FILE *f = openProc("/proc/meminfo");
  char line[160], key[48];
  long long val;
  memset(m, 0, sizeof *m);
  if (!f) return 0;
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, "%47[^:]: %lld", key, &val) != 2) continue;
    if (!strcmp(key, "MemAvailable")) m->availKb = val;
    else if (!strcmp(key, "MemTotal")) m->totalKb = val;
    else if (!strcmp(key, "SwapTotal")) m->swapTotalKb = val;
    else if (!strcmp(key, "SwapFree")) m->swapFreeKb = val;
  }
  fclose(f);
  m->ok = m->totalKb > 0;
  return m->ok;
}

int zramRead(Zram *z) {
  char b[256];
  unsigned long long o, c, u;
  memset(z, 0, sizeof *z);
  if (fsReadRaw("/sys/block/zram0/mm_stat", b, sizeof b) <= 0) return 0;
  if (sscanf(b, "%llu %llu %llu", &o, &c, &u) != 3) return 0;
  z->origKb = (long long)(o / 1024);
  z->usedKb = (long long)(u / 1024);
  z->ratio = c ? (double)o / (double)c : 0;
  z->ok = 1;
  return 1;
}

static int diskName(const char *n) {
  static const char *const skip[] = { "loop", "ram", "zram", "dm-", "nbd", "sr", "md", NULL };
  for (int i = 0; skip[i]; i++)
    if (hasPrefix(n, skip[i])) return 0;
  if (hasText(n, "boot") || hasText(n, "rpmb")) return 0;
  return hasPrefix(n, "sd") || hasPrefix(n, "mmcblk") || hasPrefix(n, "nvme") || hasPrefix(n, "vd");
}

int ioDiscover(Blk *b) {
  static char names[512][64];
  char path[96];
  double sz, best = -1, rem;
  int n = fsList("/sys/block", names, 512);
  memset(b, 0, sizeof *b);
  for (int i = 0; i < n && b->n < maxBlk; i++) {
    if (!diskName(names[i])) continue;
    snprintf(path, sizeof path, "/sys/block/%s/queue/read_ahead_kb", names[i]);
    if (!fsExists(path)) continue;
    snprintf(path, sizeof path, "/sys/block/%s/removable", names[i]);
    if (!fsReadNum(path, &rem) && rem > 0) continue;
    snprintf(b->name[b->n], sizeof b->name[0], "%s", names[i]);
    snprintf(path, sizeof path, "/sys/block/%s/size", names[i]);
    if (fsReadNum(path, &sz) == 0 && sz > best) { best = sz; b->primary = b->n; }
    b->n++;
  }
  if (!b->n) logError("block devices not found: storage analysis and I/O tweaks unavailable");
  return b->n;
}

int ioRead(const char *dev, BlkStat *s) {
  char path[96], buf[256];
  unsigned long long v[11] = { 0 };
  memset(s, 0, sizeof *s);
  double on;
  snprintf(path, sizeof path, "/sys/block/%s/queue/iostats", dev);
  if (!fsReadNum(path, &on) && on == 0) return 0;
  snprintf(path, sizeof path, "/sys/block/%s/stat", dev);
  if (fsReadRaw(path, buf, sizeof buf) <= 0) return 0;
  if (sscanf(buf, "%llu %llu %llu %llu %llu %llu %llu %llu %llu %llu %llu", &v[0], &v[1], &v[2], &v[3], &v[4],
             &v[5], &v[6], &v[7], &v[8], &v[9], &v[10]) < 10)
    return 0;
  s->rIos = v[0];
  s->rSect = v[2];
  s->rTicks = v[3];
  s->wIos = v[4];
  s->wSect = v[6];
  s->wTicks = v[7];
  s->ioTicks = v[9];
  s->ok = 1;
  return 1;
}

int irqRead(IrqSnap *s) {
  FILE *f = openProc("/proc/interrupts");
  static char line[4096];
  memset(s, 0, sizeof *s);
  if (!f) return 0;
  if (fgets(line, sizeof line, f)) {
    char *p = line;
    while ((p = strstr(p, "CPU"))) { s->nCpu++; p += 3; }
  }
  if (s->nCpu > maxCpus) s->nCpu = maxCpus;
  while (fgets(line, sizeof line, f) && s->nIrq < maxIrq) {
    char *p = strchr(line, ':'), *e, *last;
    unsigned long long sum = 0;
    if (!p) continue;
    p++;
    for (int c = 0; c < s->nCpu; c++) {
      unsigned long long v = strtoull(p, &e, 10);
      if (e == p) break;
      s->cpu[c] += v;
      sum += v;
      p = e;
    }
    trimEnd(line);
    while (*p == ' ') p++;
    last = strstr(line, "IPI");
    last = last && last < p ? p : strrchr(p, ' ');
    if (last && *last == ' ') last++;
    snprintf(s->names[s->nIrq], sizeof s->names[0], "%s", last && *last ? last : "irq");
    s->tot[s->nIrq++] = sum;
  }
  fclose(f);
  s->ok = s->nCpu > 0;
  return s->ok;
}

static double normTemp(double raw) {
  double a = fabs(raw);
  if (a >= 10000) return raw / 1000.0;
  if (a >= 150) return raw / 10.0;
  return raw;
}

static int tokenIs(const char *type, const char *tok) {
  size_t l = strlen(tok);
  for (const char *p = type; *p; p++) {
    int start = p == type || !isalnum((unsigned char)p[-1]);
    if (start && strncasecmp(p, tok, l) == 0 && !isalnum((unsigned char)p[l])) return 1;
  }
  return 0;
}

static int zoneIsGpu(const char *type) {
  return hasText(type, "gpu") || hasText(type, "mali") || hasText(type, "g3d") || hasText(type, "pvr");
}

static int zoneIsCpu(const char *type) {
  return hasText(type, "cpu") || hasText(type, "big") || hasText(type, "little") || hasText(type, "cluster") ||
         hasText(type, "prime");
}

static int zoneIsSoc(const char *type) {
  return hasText(type, "soc") || hasText(type, "mtktsap") || hasText(type, "tsap") || tokenIs(type, "ap");
}

static void zoneNote(Thermal *t, const char *type) {
  size_t l = strlen(t->zones);
  if (l + strlen(type) + 3 >= sizeof t->zones) return;
  snprintf(t->zones + l, sizeof t->zones - l, "%s%s", l ? ", " : "", type);
}

int thermDiscover(Thermal *t) {
  static char names[512][64];
  char path[pathLen], type[48], socPath[pathLen] = "";
  const char *root = "/sys/class/thermal";
  int n = fsList(root, names, 512);
  memset(t, 0, sizeof *t);
  if (!n) {
    root = "/sys/devices/virtual/thermal";
    n = fsList(root, names, 512);
  }
  for (int i = 0; i < n; i++) {
    if (!hasPrefix(names[i], "thermal_zone")) continue;
    snprintf(path, sizeof path, "%s/%s/type", root, names[i]);
    if (fsRead(path, type, sizeof type) <= 0) continue;
    snprintf(path, sizeof path, "%s/%s/temp", root, names[i]);
    zoneNote(t, type);
    if (zoneIsGpu(type)) {
      if (t->nGpu < 3) snprintf(t->gpu[t->nGpu++], pathLen, "%s", path);
    } else if (zoneIsCpu(type)) {
      if (t->nCpu < 6) snprintf(t->cpu[t->nCpu++], pathLen, "%s", path);
    } else if (zoneIsSoc(type) && !socPath[0]) {
      snprintf(socPath, sizeof socPath, "%s", path);
    } else if (hasText(type, "battery") && !t->bat[0]) {
      snprintf(t->bat, sizeof t->bat, "%s", path);
    }
  }
  if (!t->nCpu && socPath[0]) {
    snprintf(t->cpu[t->nCpu++], pathLen, "%s", socPath);
    t->cpuShared = 1;
  }
  if (!t->nGpu && socPath[0]) {
    snprintf(t->gpu[t->nGpu++], pathLen, "%s", socPath);
    t->gpuShared = 1;
  }
  {
    static char ps[128][64];
    int pn = fsList("/sys/class/power_supply", ps, 128);
    for (int i = 0; i < pn; i++) {
      char p[pathLen];
      if (!hasText(ps[i], "battery") && !hasText(ps[i], "bms") && !hasPrefix(ps[i], "bat")) continue;
      snprintf(p, sizeof p, "/sys/class/power_supply/%s/temp", ps[i]);
      if (!t->bat[0] && fsExists(p)) snprintf(t->bat, sizeof t->bat, "%s", p);
      snprintf(p, sizeof p, "/sys/class/power_supply/%s/capacity", ps[i]);
      if (!t->batCap[0] && fsExists(p)) snprintf(t->batCap, sizeof t->batCap, "%s", p);
      snprintf(p, sizeof p, "/sys/class/power_supply/%s/status", ps[i]);
      if (!t->batStatus[0] && fsExists(p)) snprintf(t->batStatus, sizeof t->batStatus, "%s", p);
    }
  }
  if (!t->bat[0] && fsExists("/sys/class/power_supply/battery/temp")) snprintf(t->bat, sizeof t->bat, "/sys/class/power_supply/battery/temp");
  if (!t->batCap[0] && fsExists("/sys/class/power_supply/battery/capacity")) snprintf(t->batCap, sizeof t->batCap, "/sys/class/power_supply/battery/capacity");
  if (!t->batStatus[0] && fsExists("/sys/class/power_supply/battery/status")) snprintf(t->batStatus, sizeof t->batStatus, "/sys/class/power_supply/battery/status");
  if (!t->nCpu) logError("CPU thermal zones not found: CPU temperature unavailable (zones: %s)", t->zones[0] ? t->zones : "none");
  else if (t->cpuShared) logSuccess("CPU thermal zone not found: using the SoC sensor for CPU temperature");
  if (!t->nGpu) logError("GPU thermal zones not found: GPU temperature unavailable (zones: %s)", t->zones[0] ? t->zones : "none");
  else if (t->gpuShared) logSuccess("GPU thermal zone not found: using the SoC sensor for GPU temperature");
  if (!t->bat[0]) logError("battery temperature source not found: battery temperature unavailable");
  return t->nCpu + t->nGpu + (t->bat[0] ? 1 : 0);
}

static double maxZone(char (*list)[pathLen], int n) {
  double best = NAN, v;
  for (int i = 0; i < n; i++)
    if (!fsReadNum(list[i], &v)) {
      v = normTemp(v);
      if (v > -40 && v < 200 && (isnan(best) || v > best)) best = v;
    }
  return best;
}

double thermCpu(const Thermal *t) { return maxZone((char (*)[pathLen])t->cpu, t->nCpu); }
double thermGpu(const Thermal *t) { return maxZone((char (*)[pathLen])t->gpu, t->nGpu); }

double thermBat(const Thermal *t) {
  double v;
  if (!t->bat[0] || fsReadNum(t->bat, &v)) return NAN;
  v = normTemp(v);
  return (v > -40 && v < 200) ? v : NAN;
}

int batLevel(const Thermal *t) {
  double v;
  if (!t->batCap[0] || fsReadNum(t->batCap, &v)) return -1;
  return (int)v;
}

void batStatus(const Thermal *t, char *out, size_t n) {
  out[0] = 0;
  if (t->batStatus[0]) fsRead(t->batStatus, out, n);
}
