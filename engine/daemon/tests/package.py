# package.py
#
# By Jv3xz0
#
# 03-19-2000

import os
import platform
import shutil
import subprocess
import sys
import tempfile
import zipfile

here = os.path.dirname(os.path.abspath(__file__))
project = os.path.abspath(os.path.join(here, "..", "..", ".."))
tmp = tempfile.mkdtemp(prefix="jxpkg.")
fails = 0
checks = 0


def check(cond, msg):
    global fails, checks
    checks += 1
    if not cond:
        fails += 1
        print("FAIL: " + msg)


def script(path, body):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w") as f:
        f.write("#!/bin/sh\n" + body)
    os.chmod(path, 0o755)


def copy(name):
    dst = tmp + "/" + name
    shutil.copytree(project, dst, ignore=shutil.ignore_patterns("build", "__pycache__", "*.zip", "bin", ".git"))
    return dst


def build(proj, *args, **env):
    base = dict(os.environ, ANDROID_NDK_HOME="", ANDROID_NDK_ROOT="")
    base.update(env)
    return subprocess.run(["sh", proj + "/engine/build.sh"] + list(args), capture_output=True, text=True, env=base, cwd=tmp, timeout=300)


def install(inst, arch):
    prelude = 'ui_print() { echo "$1"; }; abort() { echo "ABORT $1"; exit 1; }; set_perm() { :; }; set_perm_recursive() { :; }; MODPATH=%s; KSU=true; API=34; ARCH=%s; JX_DATA=%s; JX_INSTALLED=%s; ' % (inst, arch, tmp + "/instData", tmp + "/installed")
    return subprocess.run(["sh", "-c", prelude + ". " + project + "/customize.sh"], capture_output=True, text=True, cwd=tmp)


try:
    tag = "linux-x86_64" if platform.system() == "Linux" else "darwin-x86_64"
    ndk = tmp + "/ndk"
    tools = ndk + "/toolchains/llvm/prebuilt/" + tag + "/bin"
    for name in ("aarch64-linux-android24-clang", "armv7a-linux-androideabi24-clang"):
        script(tools + "/" + name, 'exec gcc "$@"\n')
    script(tools + "/llvm-strip", 'exec strip "$@"\n')

    a = copy("a")
    with open(a + "/banner.png", "wb") as f:
        f.write(b"png")
    r = build(a, "package")
    check(r.returncode == 1 and "no daemon binary" in r.stderr, "package refuses to run without a daemon binary")
    r = build(a, "daemon")
    check(r.returncode == 1 and "ANDROID_NDK_HOME" in r.stderr, "daemon target explains the missing NDK")
    r = build(a, "bogus")
    check(r.returncode == 2 and "usage" in r.stderr, "usage shown for unknown target")

    r = build(a, "package", ANDROID_NDK_HOME=ndk)
    out = a + "/JXTweaks-V1.zip"
    check(r.returncode == 0 and os.path.isfile(out), "package builds both ABIs and creates the zip: " + r.stderr)
    names = zipfile.ZipFile(out).namelist()
    required = ["module.prop", "customize.sh", "service.sh", "uninstall.sh", "LICENSE", "META-INF/com/google/android/update-binary",
                "META-INF/com/google/android/updater-script", "webroot/index.html", "webroot/style.css", "webroot/app.js",
                "engine/jxprofiler/jxprofiler.sh", "engine/profiles/common.conf", "engine/profiles/mediatek.conf",
                "engine/profiles/unisoc.conf", "engine/bin/arm64-v8a/jxdaemon", "engine/bin/armeabi-v7a/jxdaemon"]
    check("banner.png" in names, "banner is packaged when present")
    check(all(n in names for n in required), "flashable zip has every runtime file: " + str([n for n in required if n not in names]))
    bad = [n for n in names if n.endswith((".c", ".h", ".py", ".js") ) and not n.startswith("webroot/")]
    bad += [n for n in names if n.startswith(("engine/daemon", ".github")) or n.endswith(("Makefile", "build.sh", "README.md"))]
    check(not bad, "no source, tests or build files inside the zip: " + str(bad))

    inst = tmp + "/inst"
    subprocess.run(["unzip", "-q", out, "-d", inst], check=True)
    r = install(inst, "arm64")
    check(r.returncode == 0 and os.path.isfile(inst + "/engine/jxdaemon") and not os.path.exists(inst + "/engine/bin"), "installer keeps only the daemon for this ABI")
    check(subprocess.run([inst + "/engine/jxdaemon", "version"], capture_output=True, text=True).stdout.strip() == "V1", "installed daemon runs and reports V1")

    c = copy("c")
    with open(c + "/module.prop") as f:
        prop = f.read()
    with open(c + "/module.prop", "w") as f:
        f.write(prop.replace("version=V1", "version=V2"))
    r = build(c, "daemon", ANDROID_NDK_HOME=ndk)
    check(r.returncode == 1 and "does not match" in r.stderr, "version mismatch between module.prop and daemon is refused")

    d = copy("d")
    r = build(d, "native", JX_ABI="arm64-v8a", CC="gcc")
    check(r.returncode == 0 and os.path.isfile(d + "/engine/bin/arm64-v8a/jxdaemon"), "native build on this machine: " + r.stderr)
    r = build(d, "native", JX_ABI="arm64-v8a", CC="no-such-compiler")
    check(r.returncode == 1 and "not found" in r.stderr, "native build explains a missing compiler")
    r = build(d, "package")
    names = zipfile.ZipFile(d + "/JXTweaks-V1.zip").namelist()
    check(r.returncode == 0 and "engine/bin/arm64-v8a/jxdaemon" in names and "engine/bin/armeabi-v7a/jxdaemon" not in names, "single ABI package from a native build")
    inst2 = tmp + "/inst2"
    subprocess.run(["unzip", "-q", d + "/JXTweaks-V1.zip", "-d", inst2], check=True)
    r = install(inst2, "arm")
    check(r.returncode == 1 and "missing" in r.stdout, "installer refuses an ABI that was not built")
finally:
    shutil.rmtree(tmp, ignore_errors=True)

print("%d checks, %d failures" % (checks, fails))
sys.exit(1 if fails else 0)
