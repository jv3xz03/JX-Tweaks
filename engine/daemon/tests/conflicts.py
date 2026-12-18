# conflicts.py
#
# By Jv3xz0
#
# Runs the real customize.sh against fake /data/adb/modules trees. The volume key is injected
# (JX_TEST_KEY) or read through a fake getevent. Proves installer logic on a host, not on a phone.

import os
import shutil
import subprocess
import sys
import tempfile

binary = os.path.abspath(sys.argv[1])
here = os.path.dirname(os.path.abspath(__file__))
project = os.path.abspath(here + "/../../..")
tmp = tempfile.mkdtemp(prefix="jxconf.")
fails = checks = 0


def check(cond, msg):
    global fails, checks
    checks += 1
    if not cond:
        fails += 1
        print("FAIL: " + msg)


def write(path, text, mode=None):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write(text)
    if mode:
        os.chmod(path, mode)


def module(mods, mid, name, files=None, flags=()):
    d = mods + "/" + mid
    write(d + "/module.prop", "id=%s\nname=%s\nversion=1\nversionCode=1\n" % (mid, name))
    for rel, text in (files or {}).items():
        write(d + "/" + rel, text)
    for fl in flags:
        write(d + "/" + fl, "")
    return d


def elf(path, strings):
    data = b"\x7fELF" + b"\x02\x01\x01" + b"\x00" * 25 + b"\x00".join(s.encode() for s in strings) + b"\x00" * 30000
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    os.chmod(path, 0o755)


def build():
    mods = tmp + "/modules"
    shutil.rmtree(mods, ignore_errors=True)
    os.makedirs(mods)
    module(mods, "looptuner", "Loop Tuner", {"service.sh":
        "#!/system/bin/sh\nwhile true; do\n  echo 1190400 > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq\n"
        "  echo 60 > /proc/sys/vm/swappiness\n  sleep 5\ndone &\n"})
    module(mods, "bootonly", "Boot Only Tweaks", {"service.sh":
        "#!/system/bin/sh\necho 60 > /proc/sys/vm/swappiness\necho 1190400 > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq\n"})
    module(mods, "offtuner", "Disabled Tuner", {"service.sh":
        "while true; do echo 1 > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq; sleep 1; done &\n"}, ("disable",))
    module(mods, "gonetuner", "Removing Tuner", {"service.sh":
        "while true; do echo 1 > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq; sleep 1; done &\n"}, ("remove",))
    module(mods, "batterylog", "Battery Logger", {"service.sh":
        "while true; do dumpsys battery > /data/local/tmp/b.txt; sleep 60; done &\n"})
    module(mods, "split", "Split Scripts", {"post-fs-data.sh": "echo 60 > /proc/sys/vm/swappiness\n",
                                             "service.sh": "while true; do date > /dev/null; sleep 30; done &\n"})
    d = module(mods, "bintuner", "Binary Tuner", {"service.sh": "nohup $MODDIR/bin/tuner > /dev/null 2>&1 &\n"})
    elf(d + "/bin/tuner", ["/sys/devices/system/cpu/cpufreq/policy%d/scaling_max_freq", "/sys/class/kgsl/kgsl-3d0/devfreq/min_freq"])
    d = module(mods, "bintiny", "Binary One Area", {"service.sh": "nohup $MODDIR/bin/helper > /dev/null 2>&1 &\n"})
    elf(d + "/bin/helper", ["/sys/class/thermal/thermal_zone0/temp"])
    d = module(mods, "binboot", "Binary Without Launcher", {"service.sh": "echo done\n"})
    elf(d + "/bin/tuner", ["/sys/devices/system/cpu/cpufreq/policy%d/scaling_max_freq", "/sys/class/kgsl/kgsl-3d0/devfreq/min_freq"])
    module(mods, "jxtweaks", "JX Tweaks", {"service.sh": "while true; do echo 1 > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq; sleep 1; done &\n"})
    module(mods, "noprop", "x")
    os.remove(mods + "/noprop/module.prop")
    return mods


inst = tmp + "/inst"
try:
    shutil.copytree(project, inst, ignore=shutil.ignore_patterns("build", "__pycache__", "*.zip", "bin", ".git", ".tmp"))
    os.makedirs(inst + "/engine/bin/arm64-v8a")
    shutil.copy(binary, inst + "/engine/bin/arm64-v8a/jxdaemon")
    prelude = 'ui_print() { echo "$1"; }; abort() { echo "ABORT $1"; exit 1; }; set_perm() { :; }; set_perm_recursive() { :; }; MODPATH=%s; ' % inst

    def install(mods, key=None, extraPath=None, timeout=None):
        shutil.rmtree(tmp + "/data", ignore_errors=True)
        env = dict(os.environ, KSU="true", API="34", ARCH="arm64", JX_DATA=tmp + "/data", JX_INSTALLED=tmp + "/none", JX_MODULES=mods)
        if key:
            env["JX_TEST_KEY"] = key
        if timeout:
            env["JX_KEY_TIMEOUT"] = str(timeout)
        if extraPath:
            env["PATH"] = extraPath + ":" + env["PATH"]
        # customize.sh moves the daemon out of engine/bin, so restore the staged binary each time
        os.makedirs(inst + "/engine/bin/arm64-v8a", exist_ok=True)
        shutil.copy(binary, inst + "/engine/bin/arm64-v8a/jxdaemon")
        shutil.rmtree(inst + "/engine/jxdaemon", ignore_errors=True)
        if os.path.exists(inst + "/engine/jxdaemon"):
            os.remove(inst + "/engine/jxdaemon")
        r = subprocess.run(["sh", "-c", prelude + ". " + project + "/customize.sh"], capture_output=True, text=True, env=env, cwd=tmp, timeout=60)
        log = open(tmp + "/data/jx.log").read() if os.path.exists(tmp + "/data/jx.log") else ""
        return r, log

    flagged = ["bintuner", "looptuner"]
    notFlagged = ["bootonly", "offtuner", "gonetuner", "batterylog", "split", "bintiny", "binboot", "jxtweaks", "noprop"]

    mods = build()
    r, log = install(mods, "up")
    out = r.stdout
    check(r.returncode == 0, "installer finishes: " + r.stdout[-200:])
    check("Conflict check: found modules that may fight with JX Tweaks" in out, "conflict reported")
    for mid, name in (("looptuner", "Loop Tuner"), ("bintuner", "Binary Tuner")):
        check("* %s (%s)" % (name, mid) in out, "%s named with its id" % name)
    for mid in notFlagged:
        check("(%s)" % mid not in out, "%s not flagged" % mid)
    check("it keeps running in the background and rewrites CPU frequency and scheduler, memory reclaim and swap" in out, "reason lists what the loop module rewrites")
    check("rewrites CPU frequency and scheduler, GPU frequency" in out, "binary module reason lists CPU and GPU")
    check("Vol Up   = continue and uninstall" in out and "Vol Down = continue and keep" in out, "both options explained")
    check("No key in 20s continues and uninstalls them" in out, "timeout default explained")
    check("restores the originals" in out, "why it matters explained")
    for mid in flagged:
        check(os.path.exists(mods + "/%s/remove" % mid), "%s marked for removal after Vol Up" % mid)
    for mid in notFlagged:
        check(not os.path.exists(mods + "/%s/remove" % mid) or mid == "gonetuner", "%s untouched" % mid)
    check(not os.path.exists(mods + "/bootonly/remove") and not os.path.exists(mods + "/jxtweaks/remove"), "boot-only module and JX itself untouched")
    check("removing bintuner looptuner at reboot by choice" in log or "removing looptuner bintuner at reboot by choice" in log, "choice logged: " + log)
    check("complete, reboot to activate" in log, "install still completes")
    check(os.path.isfile(inst + "/engine/jxdaemon"), "daemon installed")

    mods = build()
    r, log = install(mods, "down")
    check(r.returncode == 0 and "Keeping the conflicting module(s)" in r.stdout, "Vol Down continues")
    check(not any(os.path.exists(mods + "/%s/remove" % m) for m in ("looptuner", "bintuner", "bootonly")), "Vol Down removes nothing")
    check("kept" in log and "by choice" in log, "keep choice logged")
    check("complete, reboot to activate" in log, "install completes with modules kept")

    mods = build()
    r, log = install(mods, "none")
    check(r.returncode == 0 and "No key pressed: uninstalling" in r.stdout, "no key continues and uninstalls")
    for mid in flagged:
        check(os.path.exists(mods + "/%s/remove" % mid), "no key removes %s" % mid)
    for mid in notFlagged:
        check(not os.path.exists(mods + "/%s/remove" % mid) or mid == "gonetuner", "no key leaves %s untouched" % mid)
    check("removing bintuner looptuner at reboot, no key pressed" in log or "removing looptuner bintuner at reboot, no key pressed" in log, "timeout logged: " + log)
    check("complete, reboot to activate" in log, "install completes after timeout")

    # real key path: fake getevent prints a touch event, then volume up
    bindir = tmp + "/fakebin"
    write(bindir + "/getevent", '#!/bin/sh\nn=$(cat "%s/n" 2>/dev/null || echo 0)\necho $((n+1)) > "%s/n"\n'
          'if [ "$n" -lt 2 ]; then echo "EV_ABS       ABS_MT_POSITION_X    000001f4"; else echo "EV_KEY       %s         DOWN"; fi\n' % (tmp, tmp, "KEY_VOLUMEUP"), 0o755)
    for k, expect in (("KEY_VOLUMEUP", True), ("KEY_VOLUMEDOWN", False)):
        mods = build()
        write(tmp + "/n", "0")
        write(bindir + "/getevent", '#!/bin/sh\nn=$(cat "%s/n")\necho $((n+1)) > "%s/n"\n'
              'if [ "$n" -lt 2 ]; then echo "EV_ABS       ABS_MT_POSITION_X    000001f4"; else echo "EV_KEY       %s         DOWN"; fi\n' % (tmp, tmp, k), 0o755)
        r, log = install(mods, None, bindir, 10)
        check(os.path.exists(mods + "/looptuner/remove") == expect, "getevent %s path: removal=%s" % (k, expect))
    # key release events must not count
    mods = build()
    write(tmp + "/n", "0")
    write(bindir + "/getevent", '#!/bin/sh\nsleep 1\necho "EV_KEY       KEY_VOLUMEUP         UP"\n', 0o755)
    r, log = install(mods, None, bindir, 3)
    check("No key pressed: uninstalling" in r.stdout and os.path.exists(mods + "/looptuner/remove"), "key release alone is ignored and timeout uninstalls")

    # clean device
    clean = tmp + "/cleanmods"
    os.makedirs(clean)
    module(clean, "bootonly", "Boot Only Tweaks", {"service.sh": "echo 60 > /proc/sys/vm/swappiness\n"})
    r, log = install(clean, "up")
    check("no conflicting modules found" in r.stdout and "Vol Up" not in r.stdout and "no conflicting modules" in log, "clean device: no prompt")
    r, log = install(tmp + "/doesnotexist", "up")
    check(r.returncode == 0 and "no conflicting modules found" in r.stdout, "missing modules directory handled")
finally:
    shutil.rmtree(tmp, ignore_errors=True)

print("%d checks, %d failures (host shell, injected or fake key events)" % (checks, fails))
sys.exit(1 if fails else 0)
