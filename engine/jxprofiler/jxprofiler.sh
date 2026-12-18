# jxprofiler.sh
#
# By Jv3xz0
#
# 03-19-2000

PATH=$PATH:/system/bin:/system/xbin:/vendor/bin
export PATH
case $0 in
  */*) scriptDir=${0%/*} ;;
  *) scriptDir=. ;;
esac
engineDir=${JX_ENGINE:-$scriptDir/..}
profileDir=$engineDir/profiles
dataDir=${JX_DATA:-/data/adb/jxtweaks}
daemon=${JX_DAEMON:-$engineDir/jxdaemon}
groups="cpuFloor cpuRate topUclamp gpuFloor memReclaim memSwap ioReadAhead ioScheduler socBoost"

logLine() {
  printf '%s\t%s\t%s\n' "$(date +%s)" "$1" "$2" >> "$dataDir/jx.log"
}

runDaemon() {
  if [ -n "$JX_ROOT" ]; then
    "$daemon" --root "$JX_ROOT" --data "$dataDir" "$@"
  else
    "$daemon" --data "$dataDir" "$@"
  fi
}

clampValue() {
  case $1 in
    profile.performance.*) printf '%s' "$2"; return 0 ;;
    limit.cpuC|limit.gpuC) maxValue=95 ;;
    limit.batteryC) maxValue=45 ;;
    profile.*.cpuCapPct|profile.*.gpuCapPct) maxValue=80 ;;
    profile.*.uclampPct) maxValue=50 ;;
    *) printf '%s' "$2"; return 0 ;;
  esac
  intPart=${2%%.*}
  intPart=${intPart:-0}
  if [ "$intPart" -gt "$maxValue" ]; then
    printf '%s' "$maxValue"
  else
    printf '%s' "$2"
  fi
}

emitProfile() {
  while IFS='=' read -r key value; do
    case $key in
      ''|'#'*) continue ;;
      *[!A-Za-z0-9._]*) logLine E "JXProfiler: rejected key in $1"; continue ;;
    esac
    case $value in
      ''|*[!0-9.]*)
        case $key in
          profile.*.ioSched)
            case $value in
              ''|*[!A-Za-z0-9_-]*) logLine E "JXProfiler: rejected value for $key"; continue ;;
            esac
            ;;
          *) logLine E "JXProfiler: rejected value for $key"; continue ;;
        esac
        ;;
    esac
    printf '%s=%s\n' "$key" "$(clampValue "$key" "$value")"
  done < "$1"
}

generate() {
  mkdir -p "$dataDir"
  chmod 700 "$dataDir"
  if [ ! -x "$daemon" ]; then
    logLine E "JXProfiler: jxdaemon not found at $daemon"
    return 1
  fi
  detected=$(runDaemon detect 2>/dev/null)
  if [ -z "$detected" ]; then
    logLine E "JXProfiler: device detection failed, no profile generated"
    return 1
  fi
  if [ ! -f "$profileDir/common.conf" ]; then
    logLine E "JXProfiler: common.conf missing, no profile generated"
    return 1
  fi
  vendor=$(printf '%s\n' "$detected" | sed -n 's/^socVendor=//p')
  [ -n "$vendor" ] || vendor=unknown
  tmpFile=$dataDir/active.conf.tmp
  {
    printf 'generatedBy=jxprofiler\n'
    printf 'family=%s\n' "$vendor"
    emitProfile "$profileDir/common.conf"
    if [ -f "$profileDir/$vendor.conf" ]; then
      emitProfile "$profileDir/$vendor.conf"
    fi
    for group in $groups; do
      if printf '%s\n' "$detected" | grep -q "^cap\.$group=0"; then
        printf 'tweak.%s=0\n' "$group"
      fi
    done
  } > "$tmpFile"
  chmod 600 "$tmpFile"
  mv "$tmpFile" "$dataDir/active.conf"
  enabled=0
  unsupported=0
  for group in $groups; do
    if printf '%s\n' "$detected" | grep -q "^cap\.$group=1"; then
      enabled=$((enabled + 1))
    else
      unsupported=$((unsupported + 1))
    fi
  done
  logLine S "JXProfiler: profile generated for $vendor, $enabled tweak groups supported, $unsupported unsupported"
  runDaemon ctl reload > /dev/null 2>&1
  return 0
}

apps() {
  pm list packages -3 2>/dev/null | sed 's/^package:/u:/'
  pm list packages -s 2>/dev/null | sed 's/^package:/s:/'
}

line() {
  printf '%s=%s\n' "$1" "$2"
}

prop() {
  line "$1" "$(getprop "$2" 2> /dev/null)"
}

firstProp() {
  key=$1
  shift
  for name; do
    value=$(getprop "$name" 2> /dev/null)
    [ -z "$value" ] || break
  done
  line "$key" "$value"
}

device() {
  prop manufacturer ro.product.manufacturer
  prop model ro.product.model
  prop codename ro.product.device
  prop product ro.product.name
  line deviceName "$(settings get global device_name 2> /dev/null | grep -vx null)"
  prop platform ro.board.platform
  prop android ro.build.version.release
  prop sdk ro.build.version.sdk
  firstProp romName ro.lineage.version ro.modversion ro.vivo.os.name ro.build.display.id
  firstProp romVersion ro.vivo.os.version ro.build.version.incremental
  prop fingerprint ro.build.fingerprint
  prop patch ro.build.version.security_patch
  prop abi ro.product.cpu.abi
  prop soc ro.soc.model
  line kernel "$(uname -r 2> /dev/null)"
  line kernelBuild "$(uname -v 2> /dev/null)"
  line arch "$(uname -m 2> /dev/null)"
  line kernelInfo "$(cat /proc/version 2> /dev/null)"
  [ -r /proc/config.gz ] && line kernelConfig "/proc/config.gz"
  line cores "$(grep -c '^processor' /proc/cpuinfo 2> /dev/null)"
  line gles "$(dumpsys SurfaceFlinger 2> /dev/null | grep -m 1 '^GLES:' | sed 's/^GLES: *//')"
}

live() {
  line thermal "$(dumpsys thermalservice 2> /dev/null | sed -n 's/^Thermal Status: *//p' | head -n 1)"
  line storage "$(df -k /data 2> /dev/null | awk 'END { print $(NF-4), $(NF-2) }')"
}

case $1 in
  device) device ;;
  live) live ;;
  generate) generate ;;
  apps) apps ;;
  *) echo "usage: jxprofiler.sh generate|apps|device|live" >&2; exit 2 ;;
esac
