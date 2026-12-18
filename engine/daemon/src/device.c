/*
device.c

By Jv3xz0

03-19-2000
*/

#include "jx.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const qcomCodenames[] = {
  "kona", "lito", "lahaina", "shima", "yupik", "taro", "kalama", "pineapple", "bengal", "holi", "scuba",
  "trinket", "atoll", "msmnile", "parrot", "cape", "waipio", "crow", "sun", "khaje", "monaco", "blair",
  "diwali", "volcano", "kailua", NULL
};

static void lowerCopy(char *d, size_t n, const char *s) {
  size_t i = 0;
  for (; s && s[i] && i + 1 < n; i++) d[i] = (char)tolower((unsigned char)s[i]);
  d[i] = 0;
}

static int prefixDigit(const char *s, const char *p) {
  size_t l = strlen(p);
  return strncmp(s, p, l) == 0 && isdigit((unsigned char)s[l]);
}

static SocVendor classifyOne(const char *s) {
  if (!s[0]) return socUnknown;
  if (hasText(s, "mediatek") || prefixDigit(s, "mt")) return socMediatek;
  if (hasText(s, "unisoc") || hasText(s, "sprd") || hasText(s, "spreadtrum") || prefixDigit(s, "ums") ||
      prefixDigit(s, "sp") || prefixDigit(s, "sc") || prefixDigit(s, "t6") || prefixDigit(s, "t7"))
    return socUnisoc;
  if (!strcmp(s, "qcom") || hasText(s, "qualcomm") || hasPrefix(s, "msm") || hasPrefix(s, "sdm") ||
      prefixDigit(s, "sm") || hasPrefix(s, "apq") || hasPrefix(s, "qcs") || hasPrefix(s, "sdx"))
    return socQualcomm;
  for (int i = 0; qcomCodenames[i]; i++)
    if (!strcmp(s, qcomCodenames[i])) return socQualcomm;
  if (hasPrefix(s, "exynos") || hasPrefix(s, "s5e") || hasPrefix(s, "universal") || hasText(s, "samsungexynos"))
    return socExynos;
  if (prefixDigit(s, "gs") || !strcmp(s, "zuma") || !strcmp(s, "zumapro")) return socTensor;
  if (hasPrefix(s, "kirin") || prefixDigit(s, "hi")) return socKirin;
  return socUnknown;
}

SocVendor socClassify(const char *man, const char *plat, const char *hw, const char *chip) {
  char m[48], p[48], h[48], c[48];
  SocVendor v;
  lowerCopy(m, sizeof m, man);
  lowerCopy(p, sizeof p, plat);
  lowerCopy(h, sizeof h, hw);
  lowerCopy(c, sizeof c, chip);
  if (hasText(m, "qualcomm") || hasText(m, "qti")) return socQualcomm;
  if (hasText(m, "mediatek") || hasText(m, "mtk")) return socMediatek;
  if (hasText(m, "unisoc") || hasText(m, "spreadtrum") || hasText(m, "sprd")) return socUnisoc;
  if (hasText(m, "samsung") || hasText(m, "exynos")) return socExynos;
  if (hasText(m, "google")) return socTensor;
  if (hasText(m, "hisilicon") || hasText(m, "huawei")) return socKirin;
  if ((v = classifyOne(p)) != socUnknown) return v;
  if ((v = classifyOne(c)) != socUnknown) return v;
  return classifyOne(h);
}

const char *socVendorName(SocVendor v) {
  static const char *const n[] = { "unknown", "qualcomm", "mediatek", "unisoc", "exynos", "tensor", "kirin" };
  return n[v];
}

static void prop(const char *k, char *out, size_t n) {
  if (propGet(k, out, n)) out[0] = 0;
}

static void cpuInfoHardware(char *out, size_t n) {
  static char buf[8192];
  char *p;
  size_t i = 0;
  out[0] = 0;
  if (fsReadRaw("/proc/cpuinfo", buf, sizeof buf) <= 0 || !(p = strstr(buf, "Hardware")) || !(p = strchr(p, ':'))) return;
  for (p++; *p == ' ' || *p == '\t'; p++) {}
  for (; *p && *p != '\n' && i + 1 < n; p++) out[i++] = *p;
  out[i] = 0;
  trimEnd(out);
}

static int gpuInfoFrom(const char *dir, char *out, size_t n) {
  static const char *const files[] = { "gpuinfo", "gpu_model", "gpu_info", "model", NULL };
  char path[512];
  for (int i = 0; files[i]; i++) {
    snprintf(path, sizeof path, "%s/%s", dir, files[i]);
    if (fsRead(path, out, n) > 0 && out[0]) { trimEnd(out); return 1; }
  }
  return 0;
}

static void setGpu(Device *d, const char *name, const char *path) {
  const char *v = hasText(name, "adreno") || (path && hasText(path, "kgsl")) ? "adreno" :
                  hasText(name, "mali") || (path && hasText(path, "mali")) ? "mali" :
                  hasText(name, "powervr") || hasText(name, "pvr") ? "powervr" :
                  hasText(name, "xclipse") ? "xclipse" : "unknown";
  snprintf(d->gpuName, sizeof d->gpuName, "%s", name);
  snprintf(d->gpuVendor, sizeof d->gpuVendor, "%s", v);
}

static void detectGpu(Device *d) {
  static const char *const kgslCandidates[] = {
    "/sys/class/kgsl/kgsl-3d0/gpu_model", "/sys/class/kgsl/kgsl-3d0/gpuinfo",
    "/sys/class/kgsl/kgsl-3d0/device/gpu_model", NULL
  };
  static const char *const mali[] = {
    "/sys/class/misc/mali0/device/gpuinfo", "/sys/devices/platform/mali/gpuinfo",
    "/sys/kernel/gpu/gpuinfo", "/sys/kernel/gpu/gpu_model", NULL
  };
  static const char *const roots[] = { "/sys/class/kgsl", "/sys/class/devfreq", "/sys/devices/platform", "/sys/devices/platform/soc", NULL };
  static const char *const tags[] = { "kgsl", "mali", "gpu", "g3d", "adreno", NULL };
  static const char *const skip[] = { "bw", "bus", "ddr", "mem", "cache", "llcc", "cpu", "dvfsrc", NULL };
  static char names[256][64];
  char b[160], path[512], dir[pathLen];
  d->gpuName[0] = 0;
  d->gpuVendor[0] = 0;
  if (fsFindFirst(kgslCandidates, path, sizeof path) && fsRead(path, b, sizeof b) > 0) {
    setGpu(d, b, path);
    return;
  }
  if (fsFindFirst(mali, path, sizeof path) && fsRead(path, b, sizeof b) > 0) {
    setGpu(d, b, path);
    return;
  }
  for (int r = 0; roots[r]; r++) {
    int count = fsList(roots[r], names, 256);
    for (int i = 0; i < count; i++) {
      int match = 0;
      for (int k = 0; skip[k]; k++)
        if (hasText(names[i], skip[k])) { match = -1; break; }
      if (match < 0) continue;
      for (int k = 0; tags[k]; k++)
        if (hasText(names[i], tags[k])) { match = 1; break; }
      if (!match) continue;
      snprintf(dir, sizeof dir, "%s/%s", roots[r], names[i]);
      if (gpuInfoFrom(dir, b, sizeof b)) { setGpu(d, b, dir); return; }
    }
  }
  prop("ro.hardware.egl", b, sizeof b);
  if (!b[0]) prop("ro.hardware.vulkan", b, sizeof b);
  if (b[0] && strcmp(b, "emulation")) {
    setGpu(d, b, NULL);
    return;
  }
  logError("GPU detection failed: no kgsl, mali or egl property found");
}

int devDetect(Device *d) {
  char man[48], chip[48], c1[32], sdk[16];
  memset(d, 0, sizeof *d);
  prop("ro.product.brand", d->brand, sizeof d->brand);
  prop("ro.product.model", d->model, sizeof d->model);
  prop("ro.build.version.release", d->release, sizeof d->release);
  prop("ro.build.version.sdk", sdk, sizeof sdk);
  d->sdk = atoi(sdk);
  prop("ro.soc.manufacturer", man, sizeof man);
  prop("ro.soc.model", d->socName, sizeof d->socName);
  prop("ro.board.platform", d->socPlatform, sizeof d->socPlatform);
  prop("ro.hardware", d->hardware, sizeof d->hardware);
  prop("ro.hardware.chipname", chip, sizeof chip);
  if (!chip[0]) prop("ro.mediatek.platform", chip, sizeof chip);
  if (!chip[0]) prop("ro.chipname", chip, sizeof chip);
  d->soc = socClassify(man, d->socPlatform, d->hardware, chip);
  if (d->soc == socUnknown) {
    char hw[48], low[48];
    cpuInfoHardware(hw, sizeof hw);
    lowerCopy(low, sizeof low, hw);
    if (hw[0] && (d->soc = classifyOne(low)) != socUnknown && !chip[0]) snprintf(chip, sizeof chip, "%s", hw);
  }
  if (!d->socName[0]) snprintf(d->socName, sizeof d->socName, "%s", chip[0] ? chip : d->socPlatform);
  if (!d->socName[0]) snprintf(d->socName, sizeof d->socName, "%s", d->hardware);
  (void)c1;
  if (d->soc == socUnknown)
    logError("SoC detection failed: no vendor signature (platform=%s hardware=%s)",
             d->socPlatform[0] ? d->socPlatform : "none", d->hardware[0] ? d->hardware : "none");
  fsRead("/proc/sys/kernel/osrelease", d->kernel, sizeof d->kernel);
  fsRead("/proc/sys/kernel/random/boot_id", d->bootId, sizeof d->bootId);
  if (!d->bootId[0]) logError("boot id unavailable: stale journal detection disabled");
  detectGpu(d);
  return d->soc != socUnknown ? 0 : -1;
}
