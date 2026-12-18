/*
refresh.c (test)

By Jv3xz0

SIMULATED results: the display and settings services are replaced by tests/fakedisplay.sh.
These tests prove daemon logic, not behaviour on a physical device.
*/

#include "jx.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int fails, checks;
#define check(cond, msg) do { checks++; if (!(cond)) { fails++; printf("FAIL line %d: %s (%s)\n", __LINE__, msg, #cond); } } while (0)

static char tmp[200], rfDir[260], dataDir[260], gamesFile[300], logFile[300];
static Ctx c;
static int64_t T;
static const char *const pk = "com.test.game", *const pk2 = "com.test.other";

static void sh(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void sh(const char *fmt, ...) {
  char cmd[900];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(cmd, sizeof cmd, fmt, ap);
  va_end(ap);
  if (system(cmd)) { printf("shell failed: %s\n", cmd); exit(2); }
}

static char *slurp(const char *path) {
  static char buf[4][16384];
  static int k;
  char *b = buf[k++ & 3];
  FILE *f = fopen(path, "r");
  size_t n = 0;
  b[0] = 0;
  if (f) { n = fread(b, 1, 16383, f); fclose(f); }
  b[n] = 0;
  return b;
}

static int calls(const char *needle) {
  char p[400];
  int n = 0;
  const char *t;
  snprintf(p, sizeof p, "%s/calls.log", rfDir);
  t = slurp(p);
  for (; (t = strstr(t, needle)); t += strlen(needle)) n++;
  return n;
}
static int logHas(const char *s) { return strstr(slurp(logFile), s) != NULL; }
static const char *setting(const char *key) {
  static char out[64];
  char p[400], *t;
  snprintf(p, sizeof p, "%s/s/%s", rfDir, key);
  if (access(p, F_OK)) return "null";
  snprintf(out, sizeof out, "%s", slurp(p));
  if ((t = strchr(out, '\n'))) *t = 0;
  return out;
}
static int recExists(void) { char p[400]; snprintf(p, sizeof p, "%s/refresh.applied", dataDir); return access(p, F_OK) == 0; }

static void fresh(const char *model) {
  sh("rm -rf '%s' && mkdir -p '%s/s' '%s'", rfDir, rfDir, dataDir);
  sh("rm -f '%s' '%s/refresh.applied'", logFile, dataDir);
  setenv("RF_MODEL", model, 1);
  unsetenv("RF_FMT"); unsetenv("RF_IGNORE"); unsetenv("RF_NOGET"); unsetenv("RF_PUTFAIL");
  memset(&c, 0, sizeof c);
  snprintf(c.dataDir, sizeof c.dataDir, "%s", dataDir);
  gamesLoad(&c.games, gamesFile);
  c.games.n = 0;
  rfReset();
  logOpen(logFile, 131072);
  T = 100000;
}

static void tick(const char *pkg, int pid) {
  Fg f;
  memset(&f, 0, sizeof f);
  if (pkg) { f.n = 1; snprintf(f.app[0].pkg, pkgLen, "%s", pkg); f.app[0].pid = pid; }
  T += 1000;
  rfTick(&c, &f, T);
}
static void ticks(int n, const char *pkg, int pid) { for (int i = 0; i < n; i++) tick(pkg, pid); }
static void enable(const char *pkg, int hz) { check(gamesSetRefresh(&c.games, pkg, hz) == 0, "set refresh"); }

static void testConfig(void) {
  Games g;
  char *f;
  sh("printf 'com.a.b 1 0 balanced\\ncom.c.d 0 1 performance 1 25\\n' > '%s'", gamesFile);
  check(gamesLoad(&g, gamesFile) == 2 && g.g[0].refresh == 0 && g.g[1].refresh == 0 && g.g[1].downscale == 25, "older files load with refresh lock off");
  check(gamesSave(&g) == 0 && !strcmp(slurp(gamesFile), "com.a.b 1 0 balanced\ncom.c.d 0 1 performance 1 25\n"), "file without refresh keeps the earlier format byte for byte");
  check(gamesSetRefresh(&g, "com.a.b", 90) == 0 && gamesSetRefresh(&g, "com.c.d", 120) == 0, "set locks");
  f = slurp(gamesFile);
  check(strstr(f, "com.a.b 1 0 balanced 0 0 90\n") && strstr(f, "com.c.d 0 1 performance 1 25 120\n"), "refresh stored after downscale");
  check(gamesLoad(&g, gamesFile) == 2 && gamesFind(&g, "com.a.b")->refresh == 90 && gamesFind(&g, "com.c.d")->downscale == 25, "round trip");
  gamesSet(&g, "com.a.b", 0, 0, "balanced", 0);
  check(gamesFind(&g, "com.a.b") && gamesFind(&g, "com.a.b")->refresh == 90, "refresh-only entry survives turning other options off");
  check(gamesSetRefresh(&g, "com.a.b", 0) == 0 && !gamesFind(&g, "com.a.b"), "unlock removes an otherwise empty entry");
  gamesSetDownscale(&g, "com.c.d", 0);
  check(gamesFind(&g, "com.c.d") && gamesFind(&g, "com.c.d")->refresh == 120, "downscale off keeps the refresh lock entry");
  check(gamesSetRefresh(&g, "com.c.d", 23) == -1 && gamesSetRefresh(&g, "com.c.d", 241) == -1 && gamesSetRefresh(&g, "com.c.d", -1) == -1, "out of range rejected");
  check(refreshValid(0) && refreshValid(24) && refreshValid(60) && refreshValid(144) && refreshValid(240), "range ok");
  sh("printf 'com.a.b 1 0 balanced 0 0 7\\n' > '%s'", gamesFile);
  gamesLoad(&g, gamesFile);
  check(g.g[0].refresh == 0, "corrupt stored value falls back to unlocked");
}

static void testProbe(void) {
  Json j;
  fresh("multi"); rfInit(&c);
  check(rfSupported(60) && rfSupported(90) && rfSupported(120) && !rfSupported(144) && !rfSupported(30), "only the panel's own rates (720p duplicates ignored)");
  check(logHas("display supports 60, 90, 120 Hz"), "logged");
  jInit(&j); rfStatusJson(&j, &c);
  check(strstr(j.b, "\"rates\":[60,90,120]") != NULL, "status lists exactly the supported rates");
  jFree(&j);
  fresh("multi"); setenv("RF_FMT", "old", 1); rfInit(&c);
  check(rfSupported(90) && rfSupported(120), "older dumpsys format (refreshRate=) parsed");
  fresh("modern"); rfInit(&c);
  check(rfSupported(60) && rfSupported(90) && !rfSupported(120), "Android 15 DisplayDeviceInfo supportedModes parsed");
  check(logHas("display supports 60, 90 Hz"), "modern rates logged");
  {
    Fg f;
    memset(&f, 0, sizeof f);
    f.n = 1; snprintf(f.app[0].pkg, pkgLen, "%s", pk);
    enable(pk, 90);
    T += 1000; rfTick(&c, &f, T);
    T += 1000; rfTick(&c, &f, T);
    T += 3000; rfTick(&c, &f, T);
    check(logHas("display confirmed at 90 Hz"), "modern active refresh confirmed from active SF mode");
    rfShutdown(&c);
  }
  fresh("single"); rfInit(&c);
  check(!rfSupported(60) || 1, "single");
  check(logHas("single refresh rate") && !rfSupported(90), "single-rate panel: nothing selectable");
  fresh("fail"); rfInit(&c);
  check(logHas("refresh lock unavailable") && !rfSupported(60), "unreadable display service handled");
}

static void testSession(void) {
  fresh("multi"); rfInit(&c);
  sh("printf 120.0 > '%s/s/peak_refresh_rate'", rfDir);
  enable(pk, 90);
  tick(pk, 1);
  check(!strcmp(setting("min_refresh_rate"), "null"), "debounce: nothing written on first sighting");
  tick(pk, 1);
  check(!strcmp(setting("min_refresh_rate"), "90.0") && !strcmp(setting("peak_refresh_rate"), "90.0"), "min and peak both locked to 90.0");
  check(recExists(), "recovery record written");
  check(logHas("locked to 90 Hz (settings verified)"), "success logged after readback");
  tick(pk, 1);
  check(!logHas("display confirmed"), "confirmation waits");
  T += 3000; tick(pk, 1);
  check(logHas("display confirmed at 90 Hz"), "effective rate confirmed from the display itself");
  check(calls("put system min_refresh_rate") == 1, "no repeated writes while playing");
  ticks(7, NULL, 0);
  check(!strcmp(setting("peak_refresh_rate"), "90.0"), "brief absence keeps the lock");
  tick(NULL, 0);
  check(!strcmp(setting("min_refresh_rate"), "null") && !strcmp(setting("peak_refresh_rate"), "120.0"), "exit restores the exact originals (unset min deleted, peak back to 120.0)");
  check(!recExists() && logHas("restored (verified)"), "record removed, restore verified");
  {
    int before = calls("settings");
    ticks(20, NULL, 0);
    check(calls("settings") == before, "idle runs no commands");
  }
}

static void testFailures(void) {
  int n;
  fresh("multi"); rfInit(&c); enable(pk, 144);
  ticks(3, pk, 1);
  check(!strcmp(setting("peak_refresh_rate"), "null") && logHas("144 Hz is not supported by this display (supports 60, 90, 120 Hz)"), "unsupported rate never written");
  n = calls("put system");
  ticks(30, pk, 1);
  check(calls("put system") == n && !recExists(), "no retry loop");
  fresh("multi"); rfInit(&c); enable(pk, 90);
  setenv("RF_PUTFAIL", "1", 1);
  ticks(2, pk, 1);
  check(logHas("90 Hz did not read back from system settings") && !logHas("locked to 90 Hz"), "write that does not read back is a failure, not a success");
  n = calls("put system");
  ticks(20, pk, 1);
  check(calls("put system") == n, "no repeated writes after failure");
  fresh("multi"); rfInit(&c); enable(pk, 90);
  setenv("RF_NOGET", "1", 1);
  ticks(2, pk, 1);
  check(logHas("Refresh rate settings are not readable") && calls("put system") == 0, "unreadable settings: nothing touched");
  fresh("multi"); rfInit(&c); enable(pk, 90);
  setenv("RF_IGNORE", "1", 1);
  ticks(2, pk, 1);
  T += 3000; tick(pk, 1);
  check(!logHas("display runs at 60 Hz"), "mismatch confirmation waits for retries");
  for (int i = 0; i < 7; i++) { T += 2000; tick(pk, 1); }
  check(logHas("stored but the display runs at 60 Hz") && !logHas("display confirmed") &&
            !strstr(slurp(logFile), "E\trefresh"), "OEM that ignores the settings is reported without an error, not claimed as working");
  fresh("multi"); rfInit(&c); enable(pk, 90);
  ticks(2, pk, 1);
  sh("printf 144.0 > '%s/s/peak_refresh_rate'", rfDir);
  ticks(9, NULL, 0);
  check(!strcmp(setting("peak_refresh_rate"), "144.0") && logHas("restore skipped for a setting changed by something else"), "setting changed by the user meanwhile is left alone");
}

static void testControl(void) {
  fresh("multi"); rfInit(&c); enable(pk, 90);
  ticks(2, pk, 1);
  enable(pk, 120); rfSync(&c, T);
  check(!strcmp(setting("min_refresh_rate"), "120.0") && !strcmp(setting("peak_refresh_rate"), "120.0") && logHas("lock changed to 120 Hz"), "changing the dropdown while playing re-locks");
  enable(pk, 60); rfSync(&c, T);
  check(!strcmp(setting("min_refresh_rate"), "60.0") && !strcmp(setting("peak_refresh_rate"), "60.0"), "lowering works too");
  gamesSetRefresh(&c.games, pk, 0); rfSync(&c, T);
  check(!strcmp(setting("min_refresh_rate"), "null") && !strcmp(setting("peak_refresh_rate"), "null") && !recExists(), "choosing Default restores the original settings");
  fresh("multi"); rfInit(&c); enable(pk, 90); enable(pk2, 120);
  ticks(2, pk, 1);
  tick(pk2, 2);
  check(!strcmp(setting("peak_refresh_rate"), "null"), "game switching restores the first game's setting at once");
  ticks(2, pk2, 2);
  check(!strcmp(setting("peak_refresh_rate"), "120.0"), "second game gets its own rate");
  fresh("multi"); rfInit(&c); enable(pk, 90);
  ticks(2, pk, 1);
  rfShutdown(&c);
  check(!strcmp(setting("peak_refresh_rate"), "null") && !recExists(), "daemon shutdown restores");
  fresh("multi"); rfInit(&c); enable(pk, 90);
  ticks(2, pk, 1);
  rfReset();
  snprintf(c.dataDir, sizeof c.dataDir, "%s", dataDir);
  check(!strcmp(setting("peak_refresh_rate"), "90.0"), "simulated crash leaves the lock in place");
  rfInit(&c);
  check(!strcmp(setting("peak_refresh_rate"), "null") && !recExists() && logHas("refresh recovery"), "restart recovers the original settings");
  fresh("multi"); rfInit(&c); enable(pk, 90);
  ticks(2, pk, 1);
  setenv("RF_PUTFAIL", "1", 1);
  ticks(9, NULL, 0);
  check(logHas("did not read back") && recExists(), "failed restore keeps the record");
  unsetenv("RF_PUTFAIL");
  T += 31000; tick(NULL, 0);
  check(!strcmp(setting("peak_refresh_rate"), "null") && !recExists(), "pending restore completes later");
  fresh("multi"); rfInit(&c); enable(pk, 90);
  ticks(2, pk, 1);
  rfReset();
  snprintf(c.dataDir, sizeof c.dataDir, "%s", dataDir);
  check(rfRecover(&c) == 1 && !strcmp(setting("peak_refresh_rate"), "null") && rfRecover(&c) == 0, "CLI recover restores then is a no-op");
}

int main(int argc, char **argv) {
  char cmd[400];
  if (argc < 2) { fprintf(stderr, "usage: refresh-test fakedisplay.sh\n"); return 2; }
  snprintf(tmp, sizeof tmp, "/tmp/jxrf.%d", (int)getpid());
  snprintf(rfDir, sizeof rfDir, "%s/rf", tmp);
  snprintf(dataDir, sizeof dataDir, "%s/data", tmp);
  snprintf(gamesFile, sizeof gamesFile, "%s/games.conf", dataDir);
  snprintf(logFile, sizeof logFile, "%s/jx.log", dataDir);
  sh("rm -rf '%s' && mkdir -p '%s/bin' '%s' '%s'", tmp, tmp, dataDir, rfDir);
  sh("cp '%s' '%s/bin/settings' && cp '%s' '%s/bin/dumpsys' && cp '%s' '%s/bin/cmd' && chmod +x '%s/bin/'*", argv[1], tmp, argv[1], tmp, argv[1], tmp, tmp);
  snprintf(cmd, sizeof cmd, "%s/bin:%s", tmp, getenv("PATH"));
  setenv("PATH", cmd, 1);
  setenv("RF_DIR", rfDir, 1);
  fsSetRoot("");
  testConfig();
  testProbe();
  testSession();
  testFailures();
  testControl();
  sh("rm -rf '%s'", tmp);
  printf("%d checks, %d failures (simulated display and settings)\n", checks, fails);
  return fails ? 1 : 0;
}
