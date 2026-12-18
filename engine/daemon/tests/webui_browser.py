# webui_browser.py
#
# By Jv3xz0
#
# Real Chromium drives the real WebUI files against the real daemon binary.
# GameManager, display and settings are SIMULATED (fakegame.sh, fakedisplay.sh), and the manager's
# ksu.exec bridge is replaced by a stub that forwards "ctl" calls to the daemon.
# Proves WebUI behaviour in a desktop browser, not on a phone.

import json
import os
import shlex
import subprocess
import sys
import tempfile
import time

from playwright.sync_api import sync_playwright

binary = os.path.abspath(sys.argv[1])
here = os.path.dirname(os.path.abspath(__file__))
web = os.path.abspath(here + "/../../../webroot")
tmp = tempfile.mkdtemp(prefix="jxweb.")
os.chmod(tmp, 0o755)
root, data, gm, rf, bindir = tmp + "/root", tmp + "/data", tmp + "/gm", tmp + "/rf", tmp + "/bin"
fails = checks = 0
pkg = "com.example.game"


def check(cond, msg):
    global fails, checks
    checks += 1
    if not cond:
        fails += 1
        print("FAIL: " + msg)


import fixture as fx

fx.init(root, data)
os.makedirs(bindir)
for n in ("cmd", "am"):
    subprocess.run(["cp", here + "/fakegame.sh", bindir + "/" + n], check=True)
for n in ("settings", "dumpsys"):
    subprocess.run(["cp", here + "/fakedisplay.sh", bindir + "/" + n], check=True)
os.makedirs(gm)
os.makedirs(rf)
env = dict(os.environ, PATH=bindir + ":" + os.environ["PATH"], GM_DIR=gm, GM_VER="set14", RF_DIR=rf, RF_MODEL="multi")
fx.build("qualcomm")
os.makedirs(data, exist_ok=True)
with open(data + "/active.conf", "w") as f:
    f.write("family=qualcomm\ntweak.cpuFloor=1\nverify.allowUnverified=1\ntiming.warmupSec=1\ntiming.windowSec=3\ntiming.maxBaselineSec=2\ntiming.sampleMs=300\ntiming.idleMs=500\n")
fx.put("/props/sys.boot_completed", "1")
fx.put("/dev/cpuset/top-app/cgroup.procs", "")


def ctl(*a):
    return subprocess.run([binary, "--root", root, "--data", data] + list(a), capture_output=True, text=True, timeout=30, env=env)


launches = []
launchOk = [True]


def hostExec(cmd):
    if "resolve-activity" in cmd:
        launches.append(cmd)
        return {"errno": 0, "stdout": "launched\n" if launchOk[0] else "", "stderr": ""}
    if " ctl " in cmd:
        args = shlex.split(cmd.split(" ctl ", 1)[1])
        r = ctl("ctl", *args)
        return {"errno": r.returncode, "stdout": r.stdout, "stderr": r.stderr}
    if cmd.endswith(" apps"):
        return {"errno": 0, "stdout": "u:%s\nu:com.example.other\n" % pkg, "stderr": ""}
    return {"errno": 0, "stdout": "", "stderr": ""}


def games():
    return json.loads(ctl("ctl", "games").stdout)["games"]


def waitFor(cond, timeout, step=0.1):
    end = time.time() + timeout
    while time.time() < end:
        try:
            if cond():
                return True
        except Exception:
            pass
        time.sleep(step)
    return False


stub = """
window.ksu = {
  exec: (cmd, opts, cb) => { window.hostExec(cmd).then((r) => window[cb](r.errno, r.stdout, r.stderr)); },
  getPackagesInfo: (j) => JSON.stringify(JSON.parse(j).map((p) => ({ packageName: p, appLabel: p === 'com.example.game' ? 'Example Game' : 'Other' })))
};
"""

d = subprocess.Popen([binary, "--root", root, "--data", data, "run"], stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
try:
    check(waitFor(lambda: ctl("ctl", "ping").stdout.strip() == "pong", 10), "daemon up")
    with sync_playwright() as p:
        b = p.chromium.launch()
        pg = b.new_page(viewport={"width": 390, "height": 844}, has_touch=True)
        errors = []
        pg.on("pageerror", lambda e: errors.append(str(e)))
        pg.expose_function("hostExec", hostExec)
        pg.add_init_script(stub)
        pg.goto("file://" + web + "/index.html")
        pg.click("button[data-tab=games]")
        pg.wait_for_selector(".app[data-pkg='%s']" % pkg, timeout=15000)
        pg.click(".app[data-pkg='%s'] .appHead" % pkg)
        row = ".app[data-pkg='%s']" % pkg
        pg.wait_for_selector(row + " .panelBody", timeout=5000)
        pg.wait_for_function("document.querySelector(\"%s .rfSelect\") && !document.querySelector(\"%s .rfSelect\").disabled" % (row, row), timeout=15000)

        check(pg.query_selector(row + " .dsRange") is None, "slider and value hidden while Enable Downscaling is off")
        opts = pg.eval_on_selector_all(row + " .rfSelect option", "o => o.map(x => x.textContent)")
        check(opts == ["Default", "60 Hz", "90 Hz", "120 Hz"], "dropdown lists Default plus only the panel's rates: %r" % opts)

        before = games()
        btn = pg.query_selector(row + " button[data-act=launch]")
        check(btn is not None and "Launch" in btn.get_attribute("aria-label"), "launch button present in the expanded panel")
        check(btn.inner_text().strip() == "Launch Example Game", "launch button carries an app label")
        box = btn.bounding_box()
        panelW = pg.eval_on_selector(row + " .panelBody", "e => e.clientWidth - parseFloat(getComputedStyle(e).paddingLeft)")
        check(box is not None and abs(box["width"] - panelW) <= 1, "launch button fills the expanded panel width")
        check(btn.query_selector("svg path") is not None, "launch button shows the box and arrow icon")
        btn.click()
        check(waitFor(lambda: len(launches) == 1, 5), "tapping launch runs a command")
        check(pkg in launches[0] and "android.intent.category.LAUNCHER" in launches[0] and "am start" in launches[0] and "monkey" in launches[0], "command resolves the launcher activity and starts it, monkey as fallback")
        pg.wait_for_function("document.getElementById('toast').classList.contains('show')", timeout=3000)
        check(pg.inner_text("#toast") == "Launching Example Game", "toast confirms: " + pg.inner_text("#toast"))
        check(pg.query_selector(row + " .panelBody") is not None and games() == before, "launching keeps the panel open and changes no settings")
        launchOk[0] = False
        pg.wait_for_function("!document.getElementById('toast').classList.contains('show')", timeout=5000)
        pg.click(row + " button[data-act=launch]")
        pg.wait_for_function("document.getElementById('toast').textContent.indexOf('Could not launch') === 0", timeout=5000)
        check("Could not launch Example Game" in pg.inner_text("#toast"), "failure reported honestly")
        launchOk[0] = True

        pg.click(row + " button[data-act=downscale]")
        pg.wait_for_selector(row + " .dsRange", timeout=5000)
        check(pg.inner_text(row + " .dsValue") == "1.00x (100%)", "slider appears at default 1.00x (100%)")
        attrs = pg.eval_on_selector(row + " .dsRange", "e => [e.min, e.max, e.step, e.value]")
        check(attrs == ["10", "100", "5", "100"], "slider bounds 10..100 step 5: %r" % attrs)
        check(waitFor(lambda: games() and games()[0].get("downscale") == 100, 5), "enable saved with 1.00x")

        # real pointer drag on the track, not on the thumb
        box = pg.eval_on_selector(row + " .dsRange", "e => { const r = e.getBoundingClientRect(); return [r.x, r.y, r.width, r.height]; }")
        x0, y0, w, h = box
        cy = y0 + h / 2
        seen = []

        def val():
            return int(pg.eval_on_selector(row + " .dsRange", "e => e.value"))

        pg.mouse.move(x0 + w - 10, cy)
        pg.mouse.down()
        for frac in (0.9, 0.7, 0.5, 0.31, 0.2):
            pg.mouse.move(x0 + 10 + (w - 20) * frac, cy, steps=6)
            v = val()
            seen.append(v)
            check(v % 5 == 0 and 10 <= v <= 100, "dragging lands only on valid increments (%d)" % v)
            check(pg.inner_text(row + " .dsValue") == "%.2fx (%d%%)" % (v / 100, v), "label follows the thumb live (%d)" % v)
        pg.mouse.up()
        check(len(set(seen)) >= 4, "thumb moves across the track while dragging: %r" % seen)
        final = val()
        check(waitFor(lambda: games()[0].get("downscale") == final, 5), "released value %d saved to the daemon" % final)

        # clicking anywhere on the track jumps there (whole track draggable)
        pg.mouse.click(x0 + 5, cy)
        check(val() == 10, "tapping the left end selects 0.10x, got %d" % val())
        check(pg.inner_text(row + " .dsValue") == "0.10x (10%)", "0.10x (10%) shown")
        check(waitFor(lambda: games()[0].get("downscale") == 10, 5), "0.10 saved")

        # keyboard steps are exactly 0.05
        pg.focus(row + " .dsRange")
        pg.keyboard.press("ArrowRight")
        check(val() == 15, "one keyboard step is exactly 0.05")
        for want in (25, 45, 60, 85, 95, 100):
            pg.eval_on_selector(row + " .dsRange", "(e, v) => { e.value = v; e.dispatchEvent(new Event('input', {bubbles: true})); e.dispatchEvent(new Event('change', {bubbles: true})); }", want)
            check(waitFor(lambda: games()[0].get("downscale") == want, 5), "value %.2f saved" % (want / 100))
            check(pg.inner_text(row + " .dsValue") == "%.2fx (%d%%)" % (want / 100, want), "label %.2fx" % (want / 100))
        for odd, snapped in ((23, 25), (67, 65), (12, 10), (98, 100)):
            pg.eval_on_selector(row + " .dsRange", "(e, v) => { e.value = v; e.dispatchEvent(new Event('input', {bubbles: true})); }", odd)
            check(val() == snapped, "forced %d snaps to %d, never stored" % (odd, snapped))
        pg.eval_on_selector(row + " .dsRange", "(e, v) => { e.value = v; e.dispatchEvent(new Event('change', {bubbles: true})); }", 55)
        check(waitFor(lambda: games()[0].get("downscale") == 55, 5), "55 saved")

        # refresh dropdown
        pg.select_option(row + " .rfSelect", "90")
        check(waitFor(lambda: games()[0].get("refresh") == 90, 5), "choosing 90 Hz saves the lock")
        check("90 Hz" in pg.inner_text(row + " .appMeta"), "chip shows 90 Hz")
        check(open(data + "/games.conf").read().strip() == pkg + " 0 0 balanced 0 55 90", "games.conf holds both settings: " + open(data + "/games.conf").read())

        if os.environ.get("SHOT"):
            pg.locator(row).scroll_into_view_if_needed()
            pg.screenshot(path=os.environ["SHOT"])

        # toggling downscale off hides slider and clears value, keeps the refresh lock
        pg.click(row + " button[data-act=downscale]")
        pg.wait_for_function("!document.querySelector(\"%s .dsRange\")" % row, timeout=5000)
        check(pg.query_selector(row + " .dsValue") is None, "value hidden again when disabled")
        check(waitFor(lambda: games()[0].get("downscale") is None and games()[0].get("refresh") == 90, 5), "downscale cleared, refresh lock kept")
        pg.select_option(row + " .rfSelect", "0")
        check(waitFor(lambda: games() == [], 5), "Default removes the empty entry")

        # reload the page: state comes back from the daemon
        pg.select_option(row + " .rfSelect", "120")
        check(waitFor(lambda: games()[0].get("refresh") == 120, 5), "120 Hz saved")
        pg.reload()
        pg.click("button[data-tab=games]")
        pg.wait_for_selector(row, timeout=15000)
        pg.click(row + " .appHead")
        pg.wait_for_selector(row + " .rfSelect", timeout=5000)
        check(pg.eval_on_selector(row + " .rfSelect", "e => e.value") == "120", "selection survives a reload")

        # Support Me link
        pg.click("button[data-tab=home]")
        href = pg.get_attribute(".supportCard", "href")
        check(href == "https://t.me/jxmodules", "Support Me opens the Telegram link: %s" % href)
        check("Discord" not in pg.inner_text(".supportCard") and "Telegram" in pg.inner_text(".supportCard"), "card text updated")
        check(not errors, "no page errors: %r" % errors[:3])
        b.close()
finally:
    d.terminate()
    try:
        d.wait(timeout=10)
    except subprocess.TimeoutExpired:
        d.kill()
    import shutil
    shutil.rmtree(tmp, ignore_errors=True)

print("%d checks, %d failures (real Chromium, real WebUI and daemon, simulated Android services)" % (checks, fails))
sys.exit(1 if fails else 0)
