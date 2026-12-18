/*
refresh.c

By Jv3xz0
*/

#include "jx.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { maxRates = 16, dumpLen = 196608, probeRetryMs = 60000, restoreRetryMs = 30000, restoreTries = 5, exitMisses = 8, confirmDelayMs = 2500 };

typedef enum { rfIdle, rfActive, rfFailed, rfPending } RfState;
typedef enum { effUnknown, effPending, effConfirmed, effMismatch } Eff;

static struct {
  int avail, n, rates[maxRates];
  char reason[96];
  int64_t probedAt;
} cfg;

static struct {
  RfState st;
  Eff eff;
  char pkg[pkgLen], failPkg[pkgLen], reason[96], origMin[valLen], origPeak[valLen];
  int hz, failHz, seen, missed, retries;
  int64_t checkAt, nextRetry;
} S;

static char recPath[320];
static const char *const stateNames[] = { "idle", "active", "failed", "pending" };
static const char *const effNames[] = { "unknown", "pending", "confirmed", "mismatch" };
static const char *const keyMin = "min_refresh_rate", *const keyPeak = "peak_refresh_rate";

void rfReset(void) {
  memset(&cfg, 0, sizeof cfg);
  memset(&S, 0, sizeof S);
  recPath[0] = 0;
}

int rfSupported(int hz) {
  for (int i = 0; i < cfg.n; i++)
    if (cfg.rates[i] == hz) return 1;
  return 0;
}

static int intAfter(const char *p, const char *key, double *out) {
  size_t n = strlen(key);
  const char *q = strstr(p, key);
  char *e;
  if (!q) return 0;
  *out = strtod(q + n, &e);
  return e != q + n;
}

typedef struct { int id, w, h, hz; } Mode;

static int fpsOf(const char *line, double *v) { return intAfter(line, "fps=", v) || intAfter(line, "refreshRate=", v); }

static void probe(void) {
  static char out[dumpLen];
  static Mode modes[128];
  char *av[] = { "dumpsys", "display", NULL };
  int nm = 0, defId = -1, w = 0, h = 0;
  double v;
  const char *p;
  memset(&cfg, 0, sizeof cfg);
  cfg.probedAt = nowMs();
  if (shRun(av, 6000, out, sizeof out) != 0 || !out[0]) {
    snprintf(cfg.reason, sizeof cfg.reason, "Display service not readable");
    return;
  }
  for (p = out; (p = strstr(p, "DisplayMode{")) && nm < 128; p += 12) {
    char line[320];
    size_t i = 0;
    Mode m = { -1, 0, 0, 0 };
    while (p[i] && p[i] != '\n' && p[i] != '}' && i + 1 < sizeof line) { line[i] = p[i]; i++; }
    line[i] = 0;
    if (!fpsOf(line, &v)) continue;
    m.hz = (int)lround(v);
    if (intAfter(line, "id=", &v)) m.id = (int)v;
    if (intAfter(line, "width=", &v)) m.w = (int)v;
    if (intAfter(line, "height=", &v)) m.h = (int)v;
    modes[nm++] = m;
  }
  if (!nm) {
    snprintf(cfg.reason, sizeof cfg.reason, "Could not read supported display modes");
    return;
  }
  if (intAfter(out, "mDefaultModeId=", &v) || intAfter(out, "defaultModeId=", &v)) defId = (int)v;
  for (int i = 0; i < nm; i++)
    if (modes[i].id == defId) { w = modes[i].w; h = modes[i].h; break; }
  if (!w) { w = modes[0].w; h = modes[0].h; }
  for (int i = 0; i < nm; i++) {
    int dup = 0;
    if ((w && modes[i].w != w) || (h && modes[i].h != h) || modes[i].hz < 24 || modes[i].hz > 240) continue;
    for (int k = 0; k < cfg.n; k++) dup |= cfg.rates[k] == modes[i].hz;
    if (dup || cfg.n >= maxRates) continue;
    cfg.rates[cfg.n++] = modes[i].hz;
  }
  for (int i = 1; i < cfg.n; i++)
    for (int k = i; k > 0 && cfg.rates[k - 1] > cfg.rates[k]; k--) { int t = cfg.rates[k]; cfg.rates[k] = cfg.rates[k - 1]; cfg.rates[k - 1] = t; }
  if (cfg.n < 2) {
    snprintf(cfg.reason, sizeof cfg.reason, "This display has a single refresh rate");
    cfg.n = cfg.n ? 1 : 0;
    return;
  }
  cfg.avail = 1;
}

static int activeHz(void) {
  static char out[dumpLen];
  char *av[] = { "dumpsys", "display", NULL };
  double v;
  int id = -1;
  const char *p;
  if (shRun(av, 6000, out, sizeof out) != 0) return -1;
  if (!(intAfter(out, "mActiveModeId=", &v) || intAfter(out, "activeModeId=", &v))) return -1;
  id = (int)v;
  for (p = out; (p = strstr(p, "DisplayMode{")); p += 12) {
    char line[320];
    size_t i = 0;
    double f, mid;
    while (p[i] && p[i] != '\n' && p[i] != '}' && i + 1 < sizeof line) { line[i] = p[i]; i++; }
    line[i] = 0;
    if (intAfter(line, "id=", &mid) && (int)mid == id && fpsOf(line, &f)) return (int)lround(f);
  }
  return -1;
}

static int getSetting(const char *key, char *out) {
  char buf[64];
  char *av[] = { "settings", "get", "system", (char *)key, NULL };
  size_t i = 0;
  out[0] = 0;
  if (shRun(av, 3000, buf, sizeof buf) != 0) return -1;
  while (buf[i] == ' ' || buf[i] == '\n') i++;
  for (size_t k = 0; buf[i] && buf[i] != '\n' && buf[i] != ' ' && k + 1 < valLen; i++, k++) { out[k] = buf[i]; out[k + 1] = 0; }
  if (!out[0]) return -1;
  if (!strcmp(out, "null")) { out[0] = '-'; out[1] = 0; return 0; }
  for (char *c = out; *c; c++)
    if (!isdigit((unsigned char)*c) && *c != '.' && *c != '-') return -1;
  return 0;
}

static int putSetting(const char *key, const char *val) {
  char *put[] = { "settings", "put", "system", (char *)key, (char *)val, NULL };
  char *del[] = { "settings", "delete", "system", (char *)key, NULL };
  return val[0] == '-' && !val[1] ? shRun(del, 3000, NULL, 0) : shRun(put, 3000, NULL, 0);
}

static int sameNum(const char *a, const char *b) {
  if (a[0] == '-' && !a[1]) return b[0] == '-' && !b[1];
  if (b[0] == '-' && !b[1]) return 0;
  return fabs(atof(a) - atof(b)) < 0.05;
}

static void hzText(char *out, size_t n, int hz) { snprintf(out, n, "%d.0", hz); }

static int writePair(int hz, int raiseFirst) {
  char v[valLen];
  hzText(v, sizeof v, hz);
  if (raiseFirst) return putSetting(keyPeak, v) | putSetting(keyMin, v);
  return putSetting(keyMin, v) | putSetting(keyPeak, v);
}

static int verifyPair(int hz) {
  char want[valLen], a[valLen], b[valLen];
  hzText(want, sizeof want, hz);
  return getSetting(keyMin, a) == 0 && getSetting(keyPeak, b) == 0 && sameNum(a, want) && sameNum(b, want);
}

static void saveRec(void) {
  char buf[160];
  if (!recPath[0]) return;
  snprintf(buf, sizeof buf, "%s %d %s %s\n", S.pkg, S.hz, S.origMin, S.origPeak);
  fsWriteAtomic(recPath, buf, 1);
}

static void dropRec(void) {
  if (recPath[0]) unlink(recPath);
}

static int restoreValues(const char *pkg, int hz, const char *oMin, const char *oPeak) {
  char want[valLen], curMin[valLen], curPeak[valLen];
  int ok = 1, skipped = 0;
  hzText(want, sizeof want, hz);
  if (getSetting(keyMin, curMin) || getSetting(keyPeak, curPeak)) {
    logError("refresh %s: restore could not read the current settings", pkg);
    return 0;
  }
  if (sameNum(curMin, want)) {
    putSetting(keyMin, oMin);
    getSetting(keyMin, curMin);
    ok &= sameNum(curMin, oMin);
  } else skipped = 1;
  if (sameNum(curPeak, want)) {
    putSetting(keyPeak, oPeak);
    getSetting(keyPeak, curPeak);
    ok &= sameNum(curPeak, oPeak);
  } else skipped = 1;
  if (!ok) { logError("refresh %s: restore wrote the original values but they did not read back", pkg); return 0; }
  if (skipped) logSuccess("refresh %s: restore skipped for a setting changed by something else", pkg);
  else logSuccess("refresh %s: refresh rate settings restored (verified)", pkg);
  return 1;
}

static void toIdle(void) {
  S.st = rfIdle;
  S.eff = effUnknown;
  S.seen = S.missed = S.hz = 0;
  S.pkg[0] = S.reason[0] = 0;
}

static void fail(const char *pkg, int hz, const char *why) {
  S.st = rfFailed;
  S.missed = 0;
  S.failHz = hz;
  snprintf(S.failPkg, sizeof S.failPkg, "%s", pkg);
  snprintf(S.reason, sizeof S.reason, "%s", why);
}

static void finishRestore(int64_t now) {
  if (restoreValues(S.pkg, S.hz, S.origMin, S.origPeak)) { dropRec(); toIdle(); return; }
  S.st = rfPending;
  S.retries = 0;
  S.nextRetry = now + restoreRetryMs;
  snprintf(S.reason, sizeof S.reason, "restore failed, retrying");
}

static void retryPending(int64_t now) {
  if (now < S.nextRetry) return;
  if (restoreValues(S.pkg, S.hz, S.origMin, S.origPeak)) { dropRec(); toIdle(); return; }
  if (++S.retries >= restoreTries) {
    logError("refresh %s: restore failed %d times, settings left in place, will retry when the daemon next starts", S.pkg, restoreTries);
    toIdle();
    return;
  }
  S.nextRetry = now + restoreRetryMs;
}

static void ratesText(char *out, size_t n) {
  size_t o = 0;
  out[0] = 0;
  for (int i = 0; i < cfg.n && o + 8 < n; i++) o += (size_t)snprintf(out + o, n - o, "%s%d", i ? ", " : "", cfg.rates[i]);
}

static int applyHz(const char *pkg, int hz, int keepOrig, char *why, size_t whyN) {
  char list[96];
  int curPeak;
  char peak[valLen];
  if (!rfSupported(hz)) {
    ratesText(list, sizeof list);
    snprintf(why, whyN, "%d Hz is not supported by this display (supports %s Hz)", hz, list);
    logError("refresh %s: %s", pkg, why);
    return 0;
  }
  if (!keepOrig) {
    if (getSetting(keyMin, S.origMin) || getSetting(keyPeak, S.origPeak)) {
      snprintf(why, whyN, "Refresh rate settings are not readable");
      logError("refresh %s: %s", pkg, why);
      return 0;
    }
    snprintf(S.pkg, sizeof S.pkg, "%s", pkg);
  }
  S.hz = hz;
  saveRec();
  getSetting(keyPeak, peak);
  curPeak = peak[0] == '-' ? 0 : atoi(peak);
  writePair(hz, hz >= curPeak);
  if (!verifyPair(hz)) {
    snprintf(why, whyN, "%d Hz did not read back from system settings", hz);
    logError("refresh %s: %s", pkg, why);
    if (restoreValues(pkg, hz, S.origMin, S.origPeak)) dropRec();
    S.hz = 0;
    return 0;
  }
  return 1;
}

static const Game *pickWant(Ctx *c, const Fg *fg, const FgApp **app) {
  for (int i = 0; i < fg->n; i++) {
    const Game *g;
    if (fg->app[i].adj > 0) continue;
    g = gamesFind(&c->games, fg->app[i].pkg);
    if (g && g->refresh > 0) { *app = &fg->app[i]; return g; }
  }
  return NULL;
}

static void confirm(int64_t now) {
  int hz;
  if (S.eff != effPending || now < S.checkAt) return;
  hz = activeHz();
  if (hz < 0) { S.eff = effUnknown; logSuccess("refresh %s: %d Hz stored, active rate not readable on this device", S.pkg, S.hz); return; }
  if (abs(hz - S.hz) <= 1) { S.eff = effConfirmed; logSuccess("refresh %s: display confirmed at %d Hz", S.pkg, hz); return; }
  S.eff = effMismatch;
  logError("refresh %s: %d Hz stored but the display runs at %d Hz, this device may use its own refresh rate control", S.pkg, S.hz, hz);
}

static void startApply(const Game *g, const FgApp *w, int64_t now) {
  char why[96] = "";
  if (!cfg.avail && now - cfg.probedAt >= probeRetryMs) probe();
  if (!cfg.avail) {
    logError("refresh %s: %s", w->pkg, cfg.reason[0] ? cfg.reason : "not available");
    fail(w->pkg, g->refresh, cfg.reason[0] ? cfg.reason : "Not available on this device");
    return;
  }
  if (!applyHz(w->pkg, g->refresh, 0, why, sizeof why)) { fail(w->pkg, g->refresh, why); return; }
  S.st = rfActive;
  S.missed = 0;
  S.eff = effPending;
  S.checkAt = now + confirmDelayMs;
  logSuccess("refresh %s: locked to %d Hz (settings verified)", w->pkg, g->refresh);
}

void rfTick(Ctx *c, const Fg *fg, int64_t now) {
  const FgApp *w = NULL;
  const Game *g = pickWant(c, fg, &w);
  if (S.st == rfPending) {
    retryPending(now);
    if (S.st == rfPending) return;
  }
  switch (S.st) {
    case rfIdle:
      if (!g) { S.seen = 0; return; }
      if (++S.seen < 2) return;
      S.seen = 0;
      startApply(g, w, now);
      return;
    case rfFailed:
      if (g && !strcmp(w->pkg, S.failPkg) && g->refresh == S.failHz) { S.missed = 0; return; }
      if (++S.missed >= exitMisses) toIdle();
      return;
    case rfActive:
      if (g && !strcmp(w->pkg, S.pkg)) { S.missed = 0; confirm(now); return; }
      if (g || ++S.missed >= exitMisses) {
        logSuccess("refresh %s: %s", S.pkg, g ? "another game started" : "game left the foreground");
        finishRestore(now);
      }
      return;
    default: return;
  }
}

void rfSync(Ctx *c, int64_t now) {
  const Game *g;
  int want;
  char why[96] = "";
  if (S.st == rfIdle || S.st == rfPending) return;
  if (S.st == rfFailed) {
    g = gamesFind(&c->games, S.failPkg);
    if (!g || g->refresh != S.failHz) toIdle();
    return;
  }
  g = gamesFind(&c->games, S.pkg);
  want = g ? g->refresh : 0;
  if (want == S.hz) return;
  if (!want) {
    logSuccess("refresh %s: lock turned off", S.pkg);
    finishRestore(now);
    return;
  }
  {
    char old[pkgLen];
    int prev = S.hz;
    snprintf(old, sizeof old, "%s", S.pkg);
    if (!applyHz(old, want, 1, why, sizeof why)) {
      S.hz = prev;
      finishRestore(now);
      if (S.st == rfIdle) fail(old, want, why);
      return;
    }
    logSuccess("refresh %s: lock changed to %d Hz (settings verified)", old, want);
    S.eff = effPending;
    S.checkAt = now + confirmDelayMs;
  }
}

void rfShutdown(Ctx *c) {
  (void)c;
  if (S.st == rfActive || S.st == rfPending) {
    if (restoreValues(S.pkg, S.hz, S.origMin, S.origPeak)) dropRec();
    else logError("refresh %s: restore failed at shutdown, settings left in place, will retry when the daemon next starts", S.pkg);
    toIdle();
  }
}

static int readRec(char *pkg, size_t n, int *hz, char *oMin, char *oPeak) {
  char buf[200], p[pkgLen], a[valLen], b[valLen];
  if (!recPath[0] || fsReadReal(recPath, buf, sizeof buf) <= 0) return 0;
  if (sscanf(buf, "%95s %d %47s %47s", p, hz, a, b) != 4 || !pkgValid(p) || !refreshValid(*hz) || !*hz) { dropRec(); return 0; }
  snprintf(pkg, n, "%s", p);
  snprintf(oMin, valLen, "%s", a);
  snprintf(oPeak, valLen, "%s", b);
  return 1;
}

int rfRecover(Ctx *c) {
  char pkg[pkgLen], oMin[valLen], oPeak[valLen];
  int hz;
  snprintf(recPath, sizeof recPath, "%s/refresh.applied", c->dataDir);
  if (!readRec(pkg, sizeof pkg, &hz, oMin, oPeak)) return 0;
  logSuccess("refresh recovery: %s was left locked at %d Hz by an earlier session", pkg, hz);
  if (restoreValues(pkg, hz, oMin, oPeak)) { dropRec(); return 1; }
  snprintf(S.pkg, sizeof S.pkg, "%s", pkg);
  snprintf(S.origMin, valLen, "%s", oMin);
  snprintf(S.origPeak, valLen, "%s", oPeak);
  S.hz = hz;
  S.st = rfPending;
  S.nextRetry = nowMs() + restoreRetryMs;
  snprintf(S.reason, sizeof S.reason, "restore failed, retrying");
  return -1;
}

void rfInit(Ctx *c) {
  char list[96];
  memset(&S, 0, sizeof S);
  snprintf(recPath, sizeof recPath, "%s/refresh.applied", c->dataDir);
  probe();
  if (cfg.avail) {
    ratesText(list, sizeof list);
    logSuccess("refresh lock available: display supports %s Hz", list);
  } else logSuccess("refresh lock unavailable: %s", cfg.reason);
  rfRecover(c);
}

void rfStatusJson(Json *j, const Ctx *c) {
  (void)c;
  jOpenObj(j, "refresh");
  jBool(j, "available", cfg.avail);
  jOpenArr(j, "rates");
  for (int i = 0; i < cfg.n; i++) jInt(j, NULL, cfg.rates[i]);
  jCloseArr(j);
  jStr(j, "state", stateNames[S.st]);
  jStr(j, "package", S.st == rfFailed ? S.failPkg : S.pkg);
  jInt(j, "hz", S.st == rfFailed ? S.failHz : S.hz);
  jStr(j, "effective", effNames[S.eff]);
  jStr(j, "reason", S.st == rfFailed || S.st == rfPending ? S.reason : (cfg.avail ? "" : cfg.reason));
  jCloseObj(j);
}
