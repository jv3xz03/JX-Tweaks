minApi=26
if [ "$KSU" = "true" ]; then
  rootSolution=KernelSU
elif [ "$APATCH" = "true" ]; then
  rootSolution=APatch
else
  rootSolution=Magisk
fi
version=$(sed -n 's/^version=//p' "$MODPATH/module.prop")
dataDir=${JX_DATA:-/data/adb/jxtweaks}
installed=${JX_INSTALLED:-/data/adb/modules/jxtweaks}
if [ -f "$installed/module.prop" ]; then
  installKind=update
else
  installKind="fresh install"
fi
mkdir -p "$dataDir"
chmod 700 "$dataDir"
: > "$dataDir/jx.log"
logLine() {
  printf '%s\t%s\t%s\n' "$(date +%s)" "$1" "$2" >> "$dataDir/jx.log"
}
fail() {
  logLine E "$installKind failed: $1"
  abort "! $1"
}
logLine S "$installKind $version started"
ui_print "- JX Tweaks $version by Jv3xz0 ($installKind)"
ui_print "- Root solution: $rootSolution"
[ "$API" -ge "$minApi" ] || fail "Android 8.0 or newer is required, this device has API $API"
case "$ARCH" in
  arm64) abi=arm64-v8a ;;
  arm) abi=armeabi-v7a ;;
  *) fail "Unsupported architecture: $ARCH (arm64 or arm required)" ;;
esac
daemonBinary=$MODPATH/engine/bin/$abi/jxdaemon
[ -f "$daemonBinary" ] || fail "JXDaemon for $abi is missing. Build the module with engine/build.sh"
if [ "$BOOTMODE" = "true" ]; then
  for tool in getprop pm cmd dumpsys settings; do
    command -v "$tool" > /dev/null 2>&1 || fail "Required Android tool is missing: $tool"
  done
  [ -r /proc/stat ] && [ -r /proc/meminfo ] || fail "Kernel does not expose /proc/stat and /proc/meminfo"
  ls -d /sys/devices/system/cpu/cpufreq/policy* > /dev/null 2>&1 || fail "Kernel does not expose cpufreq controls"
  chmod 0755 "$daemonBinary"
  detected=$("$daemonBinary" --data "$dataDir" detect 2> /dev/null) || fail "JXDaemon cannot run on this device"
  ui_print "- Chipset: $(printf '%s\n' "$detected" | sed -n 's/^socVendor=//p') $(printf '%s\n' "$detected" | sed -n 's/^socName=//p')"
  ui_print "- Android API $API, kernel $(uname -r)"
  ui_print "- Compatibility check passed. Unsupported optional tweaks are skipped"
  checkResult="compatibility check passed"
else
  ui_print "- Not booted: hardware checks skipped"
  checkResult="hardware checks skipped (recovery install)"
fi
mv "$daemonBinary" "$MODPATH/engine/jxdaemon"
rm -rf "$MODPATH/engine/bin"
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/engine/jxdaemon" 0 0 0755
set_perm "$MODPATH/engine/jxprofiler/jxprofiler.sh" 0 0 0755
set_perm "$MODPATH/service.sh" 0 0 0755
set_perm "$MODPATH/uninstall.sh" 0 0 0755
ui_print "- Nothing is applied during boot. JXDaemon starts after boot completes"
ui_print "- Open the module WebUI to choose games"
if [ -x "$installed/engine/jxdaemon" ]; then
  "$installed/engine/jxdaemon" --data "$dataDir" ctl stop > /dev/null 2>&1
  sleep 2
fi
if [ -f "$installed/module.prop" ]; then
  sed -i "s/^description=.*/description=Not the best but works best/" "$installed/module.prop"
fi
[ -f "$dataDir/notifList.txt" ] || cp "$MODPATH/notifList.txt" "$dataDir/notifList.txt" 2> /dev/null
rm -f "$dataDir/daemon.out"
: > "$dataDir/jx.log"
logLine S "$checkResult"
logLine S "$installKind $version complete, reboot to activate"
