/*
downscale.c (test)

By Jv3xz0

SIMULATED results: GameManager is replaced by tests/fakegame.sh. These tests prove daemon logic,
not Android behaviour on a physical device.
*/

#include "jx.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int fails, checks;
#define check(cond, msg) do { checks++; if (!(cond)) { fails++; printf("FAIL line %d: %s (%s)\n", __LINE__, msg, #cond); } } while (0)

static char tmp[200], gmDir[260], stubDir[260], dataDir[260], gamesFile[300], script[300], logFile[300];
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

static int count(const char *file, const char *needle) {
  int n = 0;
  const char *p = slurp(file);
  char path[400];
  (void)path;
  for (; (p = strstr(p, needle)); p += strlen(needle)) n++;
  return n;
}

static int calls(const char *needle) { char p[400]; snprintf(p, sizeof p, "%s/calls.log", gmDir); return count(p, needle); }
static int stops(void) { char p[400]; snprintf(p, sizeof p, "%s/stopped.log", gmDir); return count(p, "com."); }
static char *logText(void) { return slurp(logFile); }
static int logHas(const char *s) { return strstr(logText(), s) != NULL; }

static const char *scaleOf(const char *pkg) {
  char p[400];
  snprintf(p, sizeof p, "%s/state/%s", gmDir, pkg);
  return access(p, F_OK) ? "" : slurp(p);
}

static void fresh(const char *ver) {
  sh("rm -rf '%s' && mkdir -p '%s/state' '%s'", gmDir, gmDir, dataDir);
  sh("rm -f '%s' '%s/downscale.applied'", logFile, dataDir);
  setenv("GM_VER", ver, 1);
  unsetenv("GM_NONGAME"); unsetenv("GM_FAILAPPLY"); unsetenv("GM_NOLIST"); unsetenv("GM_AMFAIL");
  unsetenv("GM_BASEVAL"); unsetenv("GM_RESTOREFAIL");
  memset(&c, 0, sizeof c);
  snprintf(c.dataDir, sizeof c.dataDir, "%s", dataDir);
  gamesLoad(&c.games, gamesFile);
  c.games.n = 0;
  dsReset();
  logOpen(logFile, 131072);
  T = 100000;
}

static void fgOf(Fg *f, const char *pkg, int pid) {
  memset(f, 0, sizeof *f);
  if (!pkg) return;
  f->n = 1;
  snprintf(f->app[0].pkg, pkgLen, "%s", pkg);
  f->app[0].pid = pid;
  f->app[0].adj = 0;
}

static void tick(const char *pkg, int pid) {
  Fg f;
  fgOf(&f, pkg, pid);
  T += 1000;
  dsTick(&c, &f, T);
}

static void ticks(int n, const char *pkg, int pid) { for (int i = 0; i < n; i++) tick(pkg, pid); }

static void enable(const char *pkg, int pct) { check(gamesSetDownscale(&c.games, pkg, pct) == 0, "enable downscale"); }

static void testConfig(void) {
  Games g;
  char *f;
  sh("printf 'com.a.b 1 0 balanced\\ncom.c.d 0 1 performance 1\\ncom.e.f 1 1 max\\nbad line\\n' > '%s'", gamesFile);
  check(gamesLoad(&g, gamesFile) == 3, "old file loads");
  check(g.g[0].downscale == 0 && g.g[1].downscale == 0 && g.g[2].downscale == 0, "existing games default to downscale disabled");
  check(g.g[1].thermal == 1 && !strcmp(g.g[2].profile, "performance"), "old fields intact");
  check(gamesSave(&g) == 0, "save");
  f = slurp(gamesFile);
  check(!strcmp(f, "com.a.b 1 0 balanced\ncom.c.d 0 1 performance 1\ncom.e.f 1 1 performance\n"), "file without downscale keeps the V1.1 format byte for byte");
  check(gamesSetDownscale(&g, "com.a.b", 50) == 0, "set 0.50");
  check(gamesSetDownscale(&g, "com.c.d", 25) == 0, "set 0.25 with thermal");
  f = slurp(gamesFile);
  check(strstr(f, "com.a.b 1 0 balanced 0 50\n") && strstr(f, "com.c.d 0 1 performance 1 25\n"), "downscale persisted after thermal field");
  check(gamesLoad(&g, gamesFile) == 3 && gamesFind(&g, "com.a.b")->downscale == 50 && gamesFind(&g, "com.c.d")->downscale == 25 && gamesFind(&g, "com.c.d")->thermal == 1, "round trip");
  check(gamesSet(&g, "com.a.b", 0, 0, "balanced", 0) == 0 && gamesFind(&g, "com.a.b") && gamesFind(&g, "com.a.b")->downscale == 50, "turning every other option off keeps the downscale-only entry");
  check(gamesFind(&g, "com.a.b")->tweaks == 0, "downscale works independently of Apply Tweaks");
  check(gamesSetDownscale(&g, "com.a.b", 0) == 0 && !gamesFind(&g, "com.a.b"), "downscale off with nothing else removes the entry");
  check(gamesSetDownscale(&g, "com.new.game", 35) == 0 && gamesFind(&g, "com.new.game") && !gamesFind(&g, "com.new.game")->tweaks, "downscale-only game can be created");
  check(gamesSetDownscale(&g, "com.new.game", 0) == 0 && !gamesFind(&g, "com.new.game"), "and removed");
  check(gamesSetDownscale(&g, "com.never.set", 0) == 0 && !gamesFind(&g, "com.never.set"), "off for an unknown game creates nothing");
  {
    int goodN = 0, badN = 0, n0 = g.n;
    for (int h = -5; h <= 130; h++) {
      int ok = h == 0 || (h >= 10 && h <= 100 && h % 5 == 0);
      int r = gamesSetDownscale(&g, "com.range.test", h);
      if (ok) { goodN += h > 0; check(r == 0, "valid value accepted"); }
      else { badN++; check(r == -1, "invalid value rejected"); }
      check(downscaleValid(h) == ok, "downscaleValid agrees");
    }
    check(goodN == 19, "exactly 19 non-zero values 0.10 to 1.00");
    check(badN == 136 - 20, "everything else rejected");
    gamesSetDownscale(&g, "com.range.test", 0);
    check(g.n == n0, "entry cleaned up");
  }
  {
    static const int spec[] = { 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90, 95, 100 };
    for (size_t i = 0; i < sizeof spec / sizeof *spec; i++) check(downscaleValid(spec[i]) && spec[i] % 5 == 0, "spec value valid");
    check(!downscaleValid(23) && !downscaleValid(67) && !downscaleValid(9) && !downscaleValid(101) && !downscaleValid(-5), "0.23 0.67 and out of range are never valid");
  }
  sh("printf 'com.a.b 1 0 balanced 0 23\\ncom.c.d 0 1 balanced 1 999\\n' > '%s'", gamesFile);
  gamesLoad(&g, gamesFile);
  check(g.g[0].downscale == 0 && g.g[1].downscale == 0, "corrupt stored values fall back to disabled");
  {
    Games h;
    sh("printf 'com.a.b 1 0 balanced\\ncom.c.d 1 0 balanced\\ncom.e.f 1 0 balanced\\n' > '%s'", gamesFile);
    gamesLoad(&h, gamesFile);
    gamesSetDownscale(&h, "com.a.b", 60);
    gamesSet(&h, "com.a.b", 0, 0, "balanced", 0);
    gamesSet(&h, "com.c.d", 0, 0, "balanced", 0);
    gamesSet(&h, "com.g.h", 1, 0, "balanced", 0);
    check(gamesFind(&h, "com.g.h") && gamesFind(&h, "com.g.h")->downscale == 0, "a recycled slot never inherits a removed game's downscale");
  }
  check(downscaleValid(0) && gamesSetDownscale(&g, "bad name", 50) == -1, "invalid package rejected");
}

static void testProbe(void) {
  fresh("legacy12"); dsInit(&c);
  check(!dsAvailable() && logHas("Android 12 GameManager cannot report its config"), "Android 12 reported unsupported: cannot be verified");
  fresh("set13"); dsInit(&c);
  check(dsAvailable() && logHas("(set --mode)") && logHas("accepts 0.30x to 0.90x"), "Android 13 syntax detected");
  fresh("set14"); dsInit(&c);
  check(dsAvailable() && logHas("(set)") && logHas("accepts 0.30x to 0.90x"), "Android 14+ syntax detected");
  fresh("none"); dsInit(&c);
  check(!dsAvailable() && logHas("downscale unavailable"), "device without GameManager reported unavailable");
}

static void testSession(const char *ver, const char *applyCall, const char *restoreCall) {
  char msg[200];
  fresh(ver); dsInit(&c); enable(pk, 50);
  tick(pk, 100);
  check(calls("game") == 1, "first sighting only probes: nothing applied yet (debounce)");
  tick(pk, 100);
  snprintf(msg, sizeof msg, "%s applies exactly the verified command", ver);
  check(calls(applyCall) == 1, msg);
  check(!strcmp(scaleOf(pk), "0.5"), "GameManager holds token 0.5, never 0.50");
  check(calls(" 0.50 ") == 0, "no two-decimal token ever sent");
  check(stops() == 1 && access(gmDir, F_OK) == 0, "game stopped once so it relaunches scaled");
  check(logHas("set and verified in GameManager"), "success logged only after verification");
  { char p[400]; snprintf(p, sizeof p, "%s/downscale.applied", dataDir); check(access(p, F_OK) == 0, "recovery record written"); }
  ticks(3, pk, 100);
  check(calls(applyCall) == 1 && stops() == 1, "dying old process does not trigger a second apply or stop");
  ticks(2, pk, 200);
  check(logHas("game relaunched with 0.50x"), "relaunch recognised");
  ticks(5, pk, 200);
  check(!strcmp(scaleOf(pk), "0.5") && stops() == 1, "scale stays while the game runs");
  ticks(7, NULL, 0);
  check(!strcmp(scaleOf(pk), "0.5"), "short absence does not restore");
  tick(NULL, 0);
  check(!strcmp(scaleOf(pk), ""), "restored to 1.00x after the game exits");
  check(calls(restoreCall) == 1, "restore uses the matching command");
  check(stops() == 1, "restore on exit never stops a game");
  { char p[400]; snprintf(p, sizeof p, "%s/downscale.applied", dataDir); check(access(p, F_OK) != 0, "record removed after verified restore"); }
  check(logHas("restored to 1.00x (verified"), "restore logged as verified");
  {
    int idleBase = calls("game");
    ticks(20, NULL, 0);
    check(calls("game") == idleBase, "idle ticks run no commands");
  }
}

static void testRange(void) {
  int before;
  fresh("set14"); dsInit(&c); enable(pk, 10);
  before = calls("game");
  ticks(3, pk, 100);
  check(calls("set --downscale") == 0 && stops() == 0, "0.10 is rejected before any command runs");
  check(logHas("not accepted by this device (accepts 0.30x to 0.90x)"), "rejection explains the device range");
  check(calls("game") == before, "no apply or list calls for a rejected value");
  ticks(30, pk, 100);
  check(calls("game") == before, "a failed value is not retried while the game stays open");
  tick(NULL, 0); ticks(8, NULL, 0);
  ticks(3, pk, 101);
  check(calls("game") == before, "same rejected value is attempted again after the game exits, still no command");
  fresh("legacy12"); dsInit(&c); enable(pk, 50);
  before = calls("game");
  ticks(5, pk, 100);
  check(calls("downscale 0.5") == 0 && stops() == 0 && calls("game") == before, "Android 12: no unverifiable command is ever sent, game untouched");
  check(logHas("downscale com.test.game: Android 12 GameManager cannot report"), "reason logged for the game");
  fresh("set14"); dsInit(&c); enable(pk, 100);
  ticks(5, pk, 100);
  check(calls("set --downscale") == 0 && stops() == 0, "1.00x is the normal state: nothing applied");
}

static void testFailures(void) {
  int n;
  fresh("set14"); dsInit(&c); enable(pk, 50);
  setenv("GM_FAILAPPLY", "1", 1);
  ticks(2, pk, 100);
  n = calls("set --downscale");
  check(n == 1 && stops() == 0, "command failure: one attempt, game not stopped");
  check(logHas("GameManager rejected 0.50x: Error: java.lang.SecurityException"), "failure reported with the reason");
  ticks(40, pk, 100);
  check(calls("set --downscale") == n, "no repeated command while failed");
  check(!strcmp(scaleOf(pk), ""), "nothing left applied");
  unsetenv("GM_FAILAPPLY");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  setenv("GM_NONGAME", pk, 1);
  ticks(2, pk, 100);
  check(stops() == 0 && logHas("not visible in GameManager config"), "silent no-op (non-game app) is caught by verification, game untouched");
  check(!logHas("set and verified"), "no success reported for an unverified apply");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  setenv("GM_NOLIST", "1", 1);
  ticks(2, pk, 100);
  check(stops() == 0 && logHas("cannot list configs, not verified") && !logHas("set and verified"), "cannot verify means not applied");
  check(!strcmp(scaleOf(pk), ""), "unverified apply is rolled back");
  fresh("none"); dsInit(&c); enable(pk, 50);
  ticks(3, pk, 100);
  check(stops() == 0 && logHas("downscale com.test.game: GameManager service not available"), "unsupported device handled without touching the game");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  setenv("GM_AMFAIL", "1", 1);
  ticks(2, pk, 100);
  check(logHas("could not stop the game, relaunch it manually") && !strcmp(scaleOf(pk), "0.5"), "stop failure reported, scale stays registered");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  setenv("GM_BASEVAL", "0.5", 1);
  ticks(2, pk, 100);
  ticks(2, pk, 200);
  ticks(9, NULL, 0);
  check(logHas("restore command accepted, not verified (same value exists in stock config)"), "stock config with the same value cannot be verified and says so");
}

static void testRestoreRetry(void) {
  char p[400];
  fresh("set14"); dsInit(&c); enable(pk, 50);
  snprintf(p, sizeof p, "%s/rf", gmDir);
  sh("echo 99 > '%s'", p);
  setenv("GM_RESTOREFAIL", p, 1);
  ticks(2, pk, 100); ticks(2, pk, 200); ticks(9, NULL, 0);
  check(logHas("restore to 1.00x failed"), "failed restore reported");
  check(!strcmp(scaleOf(pk), "0.5"), "scale still set after failed restore");
  snprintf(p, sizeof p, "%s/downscale.applied", dataDir);
  check(access(p, F_OK) == 0, "record kept so recovery can retry");
  {
    int before = calls("set --downscale disable");
    ticks(10, NULL, 0);
    check(calls("set --downscale disable") == before, "retry is paced (not every tick)");
    snprintf(p, sizeof p, "%s/rf", gmDir);
    sh("echo 0 > '%s'", p);
    T += 31000; tick(NULL, 0);
    check(!strcmp(scaleOf(pk), "") , "pending restore completes once the device accepts it");
    snprintf(p, sizeof p, "%s/downscale.applied", dataDir);
    check(access(p, F_OK) != 0, "record removed");
  }
  fresh("set14"); dsInit(&c); enable(pk, 50);
  snprintf(p, sizeof p, "%s/rf", gmDir);
  sh("echo 99 > '%s'", p);
  setenv("GM_RESTOREFAIL", p, 1);
  ticks(2, pk, 100); ticks(2, pk, 200); ticks(9, NULL, 0);
  for (int i = 0; i < 7; i++) { T += 31000; tick(NULL, 0); }
  check(logHas("restore failed 5 times"), "gives up after five tries");
  snprintf(p, sizeof p, "%s/downscale.applied", dataDir);
  check(access(p, F_OK) == 0, "record still kept for the next daemon start");
}

static void testControl(void) {
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100); ticks(2, pk, 200);
  check(stops() == 1, "setup: one stop");
  enable(pk, 70); dsSync(&c, T);
  check(!strcmp(scaleOf(pk), "0.7") && stops() == 2, "slider change while running applies the new value and restarts the game");
  ticks(2, pk, 300);
  enable(pk, 100); dsSync(&c, T);
  check(!strcmp(scaleOf(pk), "") && stops() == 3, "1.00x while running restores and restarts the game");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100); ticks(2, pk, 200);
  gamesSetDownscale(&c.games, pk, 0); dsSync(&c, T);
  check(!strcmp(scaleOf(pk), "") && stops() == 2, "disabling while running restores 1.00x for that game and restarts it");
  check(logHas("turned off"), "logged");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100);
  gamesSetDownscale(&c.games, pk, 0); dsSync(&c, T);
  check(!strcmp(scaleOf(pk), "") && stops() == 1, "disabling while armed (game already stopped) restores without another stop");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100); ticks(2, pk, 200);
  enable(pk2, 40);
  ticks(1, pk2, 300);
  check(!strcmp(scaleOf(pk), ""), "game switching restores the first game at once");
  ticks(2, pk2, 300);
  check(!strcmp(scaleOf(pk2), "0.4") && !strcmp(scaleOf(pk), ""), "second game gets its own scale, first stays 1.00x");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100);
  T += 91000; tick(NULL, 0);
  check(!strcmp(scaleOf(pk), "") && logHas("not relaunched in time"), "never relaunched: restored after the grace period");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100); ticks(2, pk, 200);
  dsShutdown(&c);
  check(!strcmp(scaleOf(pk), ""), "daemon shutdown restores 1.00x");
  { char p[400]; snprintf(p, sizeof p, "%s/downscale.applied", dataDir); check(access(p, F_OK) != 0, "record cleared at shutdown"); }
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100); ticks(2, pk, 200);
  dsReset();
  memset(&c.ses, 0, sizeof c.ses);
  check(!strcmp(scaleOf(pk), "0.5"), "simulated daemon crash leaves the scale registered");
  snprintf(c.dataDir, sizeof c.dataDir, "%s", dataDir);
  dsInit(&c);
  check(!strcmp(scaleOf(pk), "") && logHas("downscale recovery"), "restart recovers and restores 1.00x");
  {
    int before = calls("game");
    dsInit(&c);
    check(calls("game") == before + 1, "second start with no record runs only the capability probe");
  }
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100); ticks(2, pk, 200);
  dsReset();
  setenv("GM_VER", "none", 1);
  snprintf(c.dataDir, sizeof c.dataDir, "%s", dataDir);
  dsInit(&c);
  { char p[400]; snprintf(p, sizeof p, "%s/downscale.applied", dataDir); check(access(p, F_OK) == 0, "recovery without GameManager keeps the record"); }
  check(dsRecover(&c) == -1, "recover reports failure");
  fresh("set14"); dsInit(&c); enable(pk, 50);
  ticks(2, pk, 100); ticks(2, pk, 200);
  dsReset();
  snprintf(c.dataDir, sizeof c.dataDir, "%s", dataDir);
  check(dsRecover(&c) == 1 && !strcmp(scaleOf(pk), ""), "CLI recover restores");
  check(dsRecover(&c) == 0, "and is a no-op afterwards");
}

int main(int argc, char **argv) {
  char cmd[400];
  if (argc < 2) { fprintf(stderr, "usage: downscale-test fakegame.sh\n"); return 2; }
  snprintf(tmp, sizeof tmp, "/tmp/jxds.%d", (int)getpid());
  snprintf(gmDir, sizeof gmDir, "%s/gm", tmp);
  snprintf(stubDir, sizeof stubDir, "%s/bin", tmp);
  snprintf(dataDir, sizeof dataDir, "%s/data", tmp);
  snprintf(gamesFile, sizeof gamesFile, "%s/games.conf", dataDir);
  snprintf(logFile, sizeof logFile, "%s/jx.log", dataDir);
  snprintf(script, sizeof script, "%s", argv[1]);
  sh("rm -rf '%s' && mkdir -p '%s' '%s' '%s'", tmp, stubDir, dataDir, gmDir);
  sh("cp '%s' '%s/cmd' && cp '%s' '%s/am' && chmod +x '%s/cmd' '%s/am'", script, stubDir, script, stubDir, stubDir, stubDir);
  snprintf(cmd, sizeof cmd, "%s:%s", stubDir, getenv("PATH"));
  setenv("PATH", cmd, 1);
  setenv("GM_DIR", gmDir, 1);
  fsSetRoot("");
  testConfig();
  testProbe();
  testSession("set13", "set --mode performance --downscale 0.5 com.test.game", "reset com.test.game");
  testSession("set14", "set --downscale 0.5 com.test.game", "set --downscale disable com.test.game");
  testRange();
  testFailures();
  testRestoreRetry();
  testControl();
  sh("rm -rf '%s'", tmp);
  printf("%d checks, %d failures (simulated GameManager)\n", checks, fails);
  return fails ? 1 : 0;
}
