/*
gpuutil.c (test)

By Jv3xz0

Builds fake sysfs trees (host files, not a real device) to test GPU load source discovery.
*/

#include "jx.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails, checks;
#define check(cond, msg) do { checks++; if (!(cond)) { fails++; printf("FAIL line %d: %s (%s)\n", __LINE__, msg, #cond); } } while (0)

static char tmp[200], root[260], logFile[300];

static void sh(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void sh(const char *fmt, ...) {
  char cmd[1200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(cmd, sizeof cmd, fmt, ap);
  va_end(ap);
  if (system(cmd)) { printf("shell failed: %s\n", cmd); exit(2); }
}

static char *slurp(const char *path) {
  static char b[16384];
  FILE *f = fopen(path, "r");
  size_t n = 0;
  if (f) { n = fread(b, 1, sizeof b - 1, f); fclose(f); }
  b[n] = 0;
  return f ? b : (b[0] = 0, b);
}

static void fresh(void) {
  sh("rm -rf '%s' && mkdir -p '%s/sys/class/devfreq' '%s/sys/devices/platform' '%s/sys/class/misc'", root, root, root, root);
  sh("rm -f '%s'", logFile);
  logOpen(logFile, 131072);
}

static void devfreq(const char *name) {
  sh("mkdir -p '%s/sys/devices/platform/%s' && ln -s ../../devices/platform/%s '%s/sys/class/devfreq/%s'", root, name, name, root, name);
  sh("cd '%s/sys/devices/platform/%s' && printf 614400000 > max_freq && printf 153600000 > min_freq && printf 384000000 > cur_freq && printf '153600000 384000000 614400000' > available_frequencies", root, name);
}

static void put(const char *rel, const char *v) {
  sh("mkdir -p \"$(dirname '%s/%s')\" && printf '%s' > '%s/%s'", root, rel, v, root, rel);
}

static int hasErrorLine(void) { return strstr(slurp(logFile), "\tE\t") != NULL; }

int main(void) {
  Gpu g;
  snprintf(tmp, sizeof tmp, "/tmp/jxgpu.%d", (int)getpid());
  snprintf(root, sizeof root, "%s/root", tmp);
  snprintf(logFile, sizeof logFile, "%s/log", tmp);
  sh("mkdir -p '%s'", tmp);
  fsSetRoot(root);

  fresh(); devfreq("60000000.gpu");
  put("sys/devices/platform/60000000.gpu/load", "37@614400000Hz");
  check(gpuDiscover(&g) == 1 && g.ok, "Unisoc style devfreq node found");
  check(!strcmp(g.utilPath, "/sys/class/devfreq/60000000.gpu/load") && g.generic == 1, "load file inside the devfreq node used");
  check(fabs(gpuUtil(&g) - 37.0) < 0.01, "value read as 37 percent");
  check(!hasErrorLine() && !strstr(slurp(logFile), "not exposed"), "no error or warning when a source exists");

  fresh(); devfreq("60000000.gpu");
  sh("mkdir -p '%s/sys/devices/platform/gpu_dev' && printf 55 > '%s/sys/devices/platform/gpu_dev/utilisation' && ln -s ../../../devices/platform/gpu_dev '%s/sys/devices/platform/60000000.gpu/device'", root, root, root);
  check(gpuDiscover(&g) == 1 && strstr(g.utilPath, "/device/utilisation") != NULL, "file behind the node's device link found");

  fresh(); devfreq("60000000.gpu");
  put("sys/class/misc/mali0/device/utilization", "21");
  gpuDiscover(&g);
  check(!strcmp(g.utilPath, "/sys/class/misc/mali0/device/utilization"), "Mali misc node found");

  fresh(); devfreq("60000000.gpu");
  put("sys/devices/platform/gpu.test/gpu_busy_percentage", "12");
  gpuDiscover(&g);
  check(!strcmp(g.utilPath, "/sys/devices/platform/gpu.test/gpu_busy_percentage"), "platform GPU node scanned");
  put("sys/devices/platform/gpu_bw_x/load", "40");
  fresh(); devfreq("60000000.gpu");
  put("sys/devices/platform/ddr_gpu_bw/load", "40");
  gpuDiscover(&g);
  check(g.utilPath[0] == 0, "bandwidth and memory nodes are never taken as GPU load");

  fresh(); devfreq("60000000.gpu");
  gpuDiscover(&g);
  check(g.ok && g.utilPath[0] == 0 && isnan(gpuUtil(&g)), "no source: utilisation unknown, never invented");
  check(!hasErrorLine(), "missing load source is no longer reported as an error");
  check(strstr(slurp(logFile), "GPU load source not exposed by this kernel (60000000.gpu exposes: ") != NULL, "diagnostic names the node");
  check(strstr(slurp(logFile), "cur_freq") != NULL && strstr(slurp(logFile), "tweaks are unaffected") != NULL, "diagnostic lists what the node exposes and says what still works");

  fresh(); devfreq("60000000.gpu");
  put("sys/devices/platform/60000000.gpu/load", "250");
  gpuDiscover(&g);
  check(g.utilPath[0] == 0, "unknown scale (value above 100) rejected at discovery");
  fresh(); devfreq("60000000.gpu");
  put("sys/devices/platform/60000000.gpu/load", "50");
  gpuDiscover(&g);
  check(fabs(gpuUtil(&g) - 50) < 0.01, "valid at start");
  put("sys/devices/platform/60000000.gpu/load", "400");
  check(isnan(gpuUtil(&g)), "later value above 100 is unknown instead of being clamped to a fake 100");
  put("sys/devices/platform/60000000.gpu/load", "0");
  check(fabs(gpuUtil(&g) - 0) < 0.01, "idle zero accepted once live");

  fresh(); devfreq("60000000.gpu");
  put("sys/devices/platform/60000000.gpu/load", "0");
  gpuDiscover(&g);
  check(g.generic == 1 && isnan(gpuUtil(&g)) && !g.live, "idle zero at start does not go live");
  put("sys/devices/platform/60000000.gpu/load", "64");
  check(fabs(gpuUtil(&g) - 64) < 0.01 && g.live, "goes live on first positive reading");

  fresh();
  sh("mkdir -p '%s/sys/class/kgsl/kgsl-3d0' && printf 150 > '%s/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage'", root, root);
  devfreq("5000000.qcom,kgsl-3d0");
  gpuDiscover(&g);
  check(g.generic == 0 && !strcmp(g.utilPath, "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage"), "known Adreno path still preferred, behaviour unchanged");
  check(fabs(gpuUtil(&g) - 100) < 0.01, "Adreno values keep the original clamping to 100");

  fresh();
  gpuDiscover(&g);
  check(!g.ok && strstr(slurp(logFile), "no GPU node found") != NULL, "device with no GPU node reports it plainly");

  sh("rm -rf '%s'", tmp);
  printf("%d checks, %d failures\n", checks, fails);
  return fails ? 1 : 0;
}
