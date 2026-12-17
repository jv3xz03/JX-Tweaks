/*
soc.c

By Jv3xz0

03-19-2000
*/

#include "jx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { Wr *o; int n, max; } List;

static void add(List *l, const char *path, const char *val, const char *restore) {
  Wr *w;
  if (l->n >= l->max) return;
  w = &l->o[l->n++];
  snprintf(w->path, sizeof w->path, "%s", path);
  snprintf(w->val, sizeof w->val, "%s", val);
  snprintf(w->restore, sizeof w->restore, "%s", restore);
}

static void put(List *l, const char *path, const char *val, const char *restore) {
  if (fsExists(path) && fsCanWrite(path) == 0) add(l, path, val, restore);
}

static int cmpNum(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

static int pickClock(const char *list, int level, char *out, size_t n) {
  char buf[1024];
  double v[maxFreqs];
  int cnt, i = 0;
  if (fsRead(list, buf, sizeof buf) <= 0 || (cnt = parseNums(buf, v, maxFreqs)) <= 0) return 0;
  qsort(v, (size_t)cnt, sizeof *v, cmpNum);
  while (i < cnt - 1 && (level > 1 || v[i] < v[cnt - 1] * 0.6)) i++;
  snprintf(out, n, "%.0f", v[i]);
  return 1;
}

static void floorTo(List *l, const char *dir, const char *table, const char *top, const char *node, int level) {
  char list[pathLen], path[pathLen], val[valLen];
  double cur;
  snprintf(list, sizeof list, "%s/%s", dir, table);
  if (!pickClock(list, 2, val, sizeof val)) return;
  snprintf(path, sizeof path, "%s/%s", dir, top);
  put(l, path, val, "");
  snprintf(path, sizeof path, "%s/%s", dir, node);
  pickClock(list, level, val, sizeof val);
  if (!fsReadNum(path, &cur) && cur > atof(val)) return;
  put(l, path, val, "");
}

static void devfreqFloor(List *l, const char *const *tags, int level) {
  static char names[128][64];
  int n = fsList("/sys/class/devfreq", names, 128);
  for (int i = 0; i < n; i++)
    for (int k = 0; tags[k]; k++)
      if (hasText(names[i], tags[k])) {
        char dir[pathLen];
        snprintf(dir, sizeof dir, "/sys/class/devfreq/%s", names[i]);
        floorTo(l, dir, "available_frequencies", "max_freq", "min_freq", level);
        break;
      }
}

static int maliDir(char *out, size_t n) {
  static const char *const roots[] = { "/sys/devices/platform", "/sys/devices/platform/soc", NULL };
  static char names[512][64];
  for (int r = 0; roots[r]; r++) {
    int cnt = fsList(roots[r], names, 512);
    for (int i = 0; i < cnt; i++) {
      size_t len = strlen(names[i]);
      if (len > 5 && !strcmp(names[i] + len - 5, ".mali")) {
        snprintf(out, n, "%s/%s", roots[r], names[i]);
        return 1;
      }
    }
  }
  return 0;
}

static void devfreqGov(List *l, const char *const *tags, int level) {
  static char names[128][64];
  int n = fsList("/sys/class/devfreq", names, 128);
  for (int i = 0; i < n; i++)
    for (int k = 0; tags[k]; k++)
      if (hasText(names[i], tags[k])) {
        char dir[pathLen - 16], path[pathLen];
        snprintf(dir, sizeof dir, "/sys/class/devfreq/%s", names[i]);
        snprintf(path, sizeof path, "%s/governor", dir);
        if (level > 1) put(l, path, "performance", "");
        else floorTo(l, dir, "available_frequencies", "max_freq", "min_freq", level);
        break;
      }
}

static void maliOn(List *l) {
  char dir[pathLen - 16], path[pathLen];
  if (!maliDir(dir, sizeof dir)) return;
  snprintf(path, sizeof path, "%s/power_policy", dir);
  put(l, path, "always_on", "coarse_demand");
}

static long long floorKhz(const Policy *p, int level) {
  long long f = p->maxKhz;
  if (level > 1) return f;
  if (!p->nFreq) return 0;
  for (int i = 0; i < p->nFreq; i++)
    if (p->freqs[i] * 10 >= p->maxKhz * 6 && p->freqs[i] < f) f = p->freqs[i];
  return f;
}

static void ppmFloor(const Ctx *c, List *l, int level) {
  for (int i = 0; i < c->topo.nPol; i++) {
    char val[valLen], rest[valLen];
    long long low = floorKhz(&c->topo.pol[i], level);
    snprintf(val, sizeof val, "%d %lld", i, c->topo.pol[i].maxKhz);
    snprintf(rest, sizeof rest, "%d -1|%d %lld", i, i, c->topo.pol[i].maxKhz);
    put(l, "/proc/ppm/policy/hard_userlimit_max_cpu_freq", val, rest);
    if (!low) continue;
    snprintf(val, sizeof val, "%d %lld", i, low);
    snprintf(rest, sizeof rest, "%d -1|%d %lld", i, i, c->topo.pol[i].minKhz);
    put(l, "/proc/ppm/policy/hard_userlimit_min_cpu_freq", val, rest);
  }
}

static void mtkGpuFix(List *l) {
  char buf[4096], val[valLen], *p;
  if (fsExists("/proc/gpufreqv2/fix_target_opp_index")) {
    put(l, "/proc/gpufreqv2/fix_target_opp_index", "0", "-1");
    return;
  }
  if (fsRead("/proc/gpufreq/gpufreq_opp_dump", buf, sizeof buf) <= 0 || !(p = strstr(buf, "freq = "))) return;
  snprintf(val, sizeof val, "%ld", strtol(p + 7, NULL, 10));
  put(l, "/proc/gpufreq/gpufreq_opp_freq", val, "0");
}

static void ddrForce(List *l) {
  static char names[512][64];
  int n = fsList("/sys/devices/platform", names, 512);
  for (int i = 0; i < n; i++) {
    char path[pathLen];
    if (!hasText(names[i], ".dvfsrc")) continue;
    snprintf(path, sizeof path, "/sys/devices/platform/%s/helio-dvfsrc/dvfsrc_req_ddr_opp", names[i]);
    put(l, path, "0", "-1|16");
  }
}

static void mediatek(const Ctx *c, List *l, int level) {
  static const char *const dram[] = { "mtk-dvfsrc-devfreq", NULL };
  put(l, "/proc/cpufreq/cpufreq_cci_mode", "1", "0");
  put(l, "/proc/cpufreq/cpufreq_power_mode", "3", "0");
  put(l, "/sys/devices/system/cpu/eas/enable", "0", "2");
  devfreqGov(l, dram, level);
  ppmFloor(c, l, level);
  if (level < 2) return;
  put(l, "/sys/kernel/helio-dvfsrc/dvfsrc_force_vcore_dvfs_opp", "0", "-1|16");
  ddrForce(l);
  mtkGpuFix(l);
}

static void qualcomm(List *l, int level) {
  static const char *const lat[] = { "cpu-ddr-latfloor", "-lat", "cpu-cpu-ddr-bw", "cpu-cpu-llcc-bw", NULL };
  static const char *const buses[] = { "LLCC", "L3", "DDR", "DDRQOS", NULL };
  static char names[32][64];
  devfreqGov(l, lat, level);
  for (int i = 0; buses[i]; i++) {
    char dir[pathLen - 80];
    snprintf(dir, sizeof dir, "/sys/devices/system/cpu/bus_dcvs/%s", buses[i]);
    int n = fsList(dir, names, 32);
    for (int k = 0; k < n; k++) {
      char node[pathLen];
      snprintf(node, sizeof node, "%s/%s", dir, names[k]);
      floorTo(l, node, "../available_frequencies", "max_freq", "min_freq", level);
    }
  }
  floorTo(l, "/sys/class/kgsl/kgsl-3d0/devfreq", "available_frequencies", "max_freq", "min_freq", level);
}

static void exynos(List *l, int level) {
  const char *dir = "/sys/kernel/gpu";
  floorTo(l, dir, fsExists("/sys/kernel/gpu/gpu_available_frequencies") ? "gpu_available_frequencies" : "gpu_freq_table",
          "gpu_max_clock", "gpu_min_clock", level);
  maliOn(l);
}

static void tensor(List *l, int level) {
  char dir[pathLen - 16];
  if (maliDir(dir, sizeof dir)) floorTo(l, dir, "available_frequencies", "scaling_max_freq", "scaling_min_freq", level);
}

static void unisoc(List *l, int level) {
  static const char *const gpu[] = { ".gpu", NULL };
  devfreqFloor(l, gpu, level);
}

static void off(List *l, const char *path) {
  char cur[valLen];
  if (fsRead(path, cur, sizeof cur) > 0) put(l, path, *cur >= '0' && *cur <= '9' ? "0" : "N", "");
}

static void network(List *l) {
  static const char *const algos[] = { "bbr2", "cubic" };
  char list[256], pad[260], key[16];
  if (fsRead("/proc/sys/net/ipv4/tcp_available_congestion_control", list, sizeof list) <= 0) return;
  snprintf(pad, sizeof pad, " %s ", list);
  for (size_t i = 0; i < sizeof algos / sizeof *algos; i++) {
    snprintf(key, sizeof key, " %s ", algos[i]);
    if (!strstr(pad, key)) continue;
    put(l, "/proc/sys/net/ipv4/tcp_congestion_control", algos[i], "");
    return;
  }
}

static void schedLib(List *l) {
  const char *name = "/proc/sys/kernel/sched_lib_name";
  char cur[valLen] = "";
  if (!fsExists("/proc/sys/kernel/sched_lib_mask_force")) return;
  fsRead(name, cur, sizeof cur);
  if (strlen(cur) >= valLen - 1) return;
  put(l, name, "libunity.so,libil2cpp.so,libmain.so,libUE4.so", cur[0] ? "" : "none");
  put(l, "/proc/sys/kernel/sched_lib_mask_force", "255", "");
}

static unsigned long cpuMask(const char *s) {
  unsigned long m = 0;
  while (*s) {
    char *e;
    long a = strtol(s, &e, 10), b = a;
    if (e == s) break;
    if (*e == '-') b = strtol(e + 1, &e, 10);
    for (; a <= b && a < maxCpus; a++) m |= 1UL << a;
    s = *e == ',' ? e + 1 : e;
  }
  return m;
}

static void cpuText(unsigned long m, char *out, size_t n) {
  size_t len = 0;
  out[0] = 0;
  for (int i = 0; i < maxCpus && len < n; i++) {
    int j = i;
    if (!(m >> i & 1)) continue;
    while (j + 1 < maxCpus && (m >> (j + 1) & 1)) j++;
    len += (size_t)snprintf(out + len, n - len, "%s%d", len ? "," : "", i);
    if (j > i && len < n) len += (size_t)snprintf(out + len, n - len, "-%d", j);
    i = j;
  }
}

static void narrow(List *l, const char *group, unsigned long want) {
  char path[pathLen], cur[valLen], val[valLen];
  unsigned long have, m;
  snprintf(path, sizeof path, "/dev/cpuset/%s/cpus", group);
  if (fsRead(path, cur, sizeof cur) <= 0) return;
  have = cpuMask(cur);
  m = have & want;
  if (!m || m == have) return;
  cpuText(m, val, sizeof val);
  put(l, path, val, "");
}

static void background(const Ctx *c, List *l) {
  const Policy *low = NULL;
  unsigned long little = 0, two = 0;
  for (int i = 0; i < c->topo.nPol; i++)
    if (!low || c->topo.pol[i].maxKhz < low->maxKhz) low = &c->topo.pol[i];
  if (!low) return;
  for (int i = 0; i < low->nCpu; i++) little |= 1UL << low->cpus[i];
  for (int i = 0, n = 0; i < maxCpus && n < 2; i++)
    if (little >> i & 1) {
      two |= 1UL << i;
      n++;
    }
  narrow(l, "background", two);
  narrow(l, "restricted", two);
  narrow(l, "system-background", little);
}

static void common(const Ctx *c, List *l, int level) {
  static const char *const features[] = { "/sys/kernel/debug/sched_features", "/sys/kernel/debug/sched/features" };
  static const char *const fixed[][3] = {
    { "/proc/sys/kernel/sched_schedstats", "0", "" },
    { "/proc/sys/kernel/task_cpustats_enable", "0", "" },
    { "/proc/sys/kernel/sched_autogroup_enabled", "0", "" },
    { "/proc/sys/kernel/sched_child_runs_first", "1", "" },
    { "/proc/sys/kernel/sched_nr_migrate", "32", "" },
    { "/proc/sys/kernel/sched_migration_cost_ns", "50000", "" },
    { "/proc/sys/kernel/sched_min_granularity_ns", "1000000", "" },
    { "/proc/sys/kernel/sched_wakeup_granularity_ns", "1500000", "" },
    { "/proc/sys/kernel/split_lock_mitigate", "0", "" },
    { "/proc/sys/vm/page-cluster", "0", "" },
    { "/proc/sys/vm/stat_interval", "120", "" },
    { "/proc/sys/vm/compaction_proactiveness", "0", "" },
    { "/proc/sys/vm/vfs_cache_pressure", "80", "" },
    { "/proc/sys/net/ipv4/tcp_low_latency", "1", "" },
    { "/proc/sys/net/ipv4/tcp_ecn", "1", "" },
    { "/proc/sys/net/ipv4/tcp_fastopen", "3", "" },
    { "/proc/sys/net/ipv4/tcp_sack", "1", "" },
    { "/proc/sys/net/ipv4/tcp_timestamps", "0", "" },
    { "/proc/task_info/task_sched_info/task_sched_info_enable", "0", "1" },
    { "/proc/oplus_scheduler/sched_assist/sched_assist_enabled", "0", "1" },
    { "/dev/stune/top-app/schedtune.prefer_idle", "1", "" },
    { "/dev/stune/top-app/schedtune.boost", "1", "" },
    { "/proc/touchpanel/game_switch_enable", "1", "0" },
    { "/proc/touchpanel/oplus_tp_limit_enable", "0", "1" },
    { "/proc/touchpanel/oppo_tp_limit_enable", "0", "1" },
    { "/proc/touchpanel/oplus_tp_direction", "1", "0" },
    { "/proc/touchpanel/oppo_tp_direction", "1", "0" }
  };
  static const char *const flags[] = {
    "/sys/module/mmc_core/parameters/use_spi_crc", "/sys/module/opchain/parameters/chain_on",
    "/sys/module/cpufreq_bouncing/parameters/enable", "/sys/module/battery_saver/parameters/enabled"
  };
  for (size_t i = 0; i < sizeof fixed / sizeof *fixed; i++) put(l, fixed[i][0], fixed[i][1], fixed[i][2]);
  for (size_t i = 0; i < sizeof flags / sizeof *flags; i++) off(l, flags[i]);
  for (int i = 0; i < 2; i++) {
    put(l, features[i], "NEXT_BUDDY", "NO_NEXT_BUDDY");
    put(l, features[i], "NO_TTWU_QUEUE", "TTWU_QUEUE");
  }
  for (int i = 0; i < c->blk.n; i++) {
    static const char *const node[][2] = { { "iostats", "0" }, { "add_random", "0" }, { "nr_requests", "64" } };
    for (int k = 0; k < 3; k++) {
      char path[pathLen];
      snprintf(path, sizeof path, "/sys/block/%s/queue/%s", c->blk.name[i], node[k][0]);
      put(l, path, node[k][1], "");
    }
  }
  static const char *const storage[] = { ".ufshc", "mmc", NULL };
  devfreqGov(l, storage, level);
  put(l, "/sys/devices/system/cpu/cpu1/online", "1", "");
  put(l, "/sys/kernel/fpsgo/common/fpsgo_enable", "0", "");
  network(l);
  schedLib(l);
  background(c, l);
}

int socPlan(const Ctx *c, int level, Wr *out, int max) {
  List l = { out, 0, max };
  for (int i = 0; i < c->topo.nPol; i++) {
    char path[pathLen], val[valLen];
    int id = c->topo.pol[i].id;
    snprintf(path, sizeof path, "/sys/devices/system/cpu/cpufreq/policy%d/scaling_governor", id);
    if (level > 1) put(&l, path, "performance", "");
    snprintf(path, sizeof path, "/sys/devices/system/cpu/cpufreq/policy%d/scaling_max_freq", id);
    snprintf(val, sizeof val, "%lld", c->topo.pol[i].maxKhz);
    put(&l, path, val, "");
  }
  common(c, &l, level);
  switch (c->dev.soc) {
    case socMediatek: mediatek(c, &l, level); break;
    case socQualcomm: qualcomm(&l, level); break;
    case socExynos: exynos(&l, level); break;
    case socTensor: tensor(&l, level); break;
    case socUnisoc: unisoc(&l, level); break;
    default: break;
  }
  floorTo(&l, "/sys/kernel/tegra_gpu", "available_frequencies", "gpu_cap_rate", "gpu_floor_rate", level);
  return l.n;
}

static void thermalPolicy(List *l) {
  static char names[128][64];
  int n = fsList("/sys/class/thermal", names, 128);
  for (int i = 0; i < n; i++) {
    char path[pathLen], cur[valLen];
    if (!hasPrefix(names[i], "thermal_zone")) continue;
    snprintf(path, sizeof path, "/sys/class/thermal/%s/policy", names[i]);
    if (fsRead(path, cur, sizeof cur) > 0 && strcmp(cur, "step_wise")) put(l, path, "step_wise", "");
  }
}

static void ppmThermal(List *l) {
  char buf[2048], *line, *save = NULL;
  if (fsRead("/proc/ppm/policy_status", buf, sizeof buf) <= 0) return;
  for (line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
    char val[valLen], rest[valLen];
    int id;
    if ((!strstr(line, "THERMAL") && !strstr(line, "PWR_THRO")) || !strstr(line, "enabled") || sscanf(line, "[%d]", &id) != 1) continue;
    snprintf(val, sizeof val, "%d 0", id);
    snprintf(rest, sizeof rest, "%d 1", id);
    put(l, "/proc/ppm/policy_status", val, rest);
  }
}

int socPpm(Wr *out, int max) {
  List l = { out, 0, max };
  ppmThermal(&l);
  return l.n;
}

int socThermal(const Ctx *c, Wr *out, int max) {
  static const char *const services[] = {
    "thermald", "thermal_manager", "thermal", "thermal-engine", "vendor.thermal-engine", "mi_thermald", NULL
  };
  List l = { out, 0, max };
  if (c->dev.soc == socMediatek) {
    put(&l, "/sys/kernel/eara_thermal/enable", "0", "1");
    ppmThermal(&l);
    int charged = batLevel(&c->therm) >= 30;
    static const char *const limits[] = { "ignore_thermal_protect", "ignore_batt_percent", "ignore_pbm_limited",
                                          "ignore_batt_oc", "ignore_low_batt" };
    for (int i = 0; i < (charged ? 5 : 3); i++) {
      char val[valLen], rest[valLen];
      snprintf(val, sizeof val, "%s 1", limits[i]);
      snprintf(rest, sizeof rest, "%s 0", limits[i]);
      put(&l, "/proc/gpufreq/gpufreq_power_limited", val, rest);
    }
    if (charged) put(&l, "/proc/mtk_batoc_throttling/battery_oc_protect_stop", "stop 1", "stop 0");
  }
  if (c->dev.soc == socQualcomm) {
    put(&l, "/sys/class/kgsl/kgsl-3d0/throttling", "0", "1");
    put(&l, "/sys/module/msm_thermal/parameters/enabled", "N", "Y");
  }
  for (int i = 0; services[i]; i++) {
    char path[64], state[valLen];
    snprintf(path, sizeof path, "svc:%s", services[i]);
    if (!engReadVal(path, state, sizeof state) && !strcmp(state, "running")) add(&l, path, "stopped", "");
  }
  for (int i = 0; i < c->topo.nPol; i++) {
    char val[valLen];
    snprintf(val, sizeof val, "cpu%d %lld", c->topo.pol[i].cpus[0], c->topo.pol[i].maxKhz);
    put(&l, "/sys/devices/virtual/thermal/thermal_message/cpu_limits", val, val);
  }
  thermalPolicy(&l);
  char status[valLen];
  if (!engReadVal("thermal:status", status, sizeof status)) add(&l, "thermal:status", "0", "");
  return l.n;
}
