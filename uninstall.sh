# uninstall.sh
#
# By Jv3xz0
#
# 03-19-2000

modDir=${0%/*}
dataDir=${JX_DATA:-/data/adb/jxtweaks}
if [ -x "$modDir/engine/jxdaemon" ]; then
  "$modDir/engine/jxdaemon" --data "$dataDir" ctl stop > /dev/null 2>&1
  sleep 2
  "$modDir/engine/jxdaemon" --data "$dataDir" recover > /dev/null 2>&1
fi
rm -rf "$dataDir"
