#!/bin/sh
# fakedisplay.sh
#
# SIMULATED display and settings services for host tests. Installed as "settings" and "dumpsys".
# Proves daemon logic only, never real device behaviour.
#
# Env: RF_DIR state dir, RF_MODEL multi|single|fail, RF_FMT new|old (fps= or refreshRate=),
#      RF_IGNORE=1 (panel ignores the settings, like OEM controlled rates),
#      RF_NOGET, RF_PUTFAIL (put silently ignored).

name=${0##*/}
mkdir -p "$RF_DIR/s"
printf '%s %s\n' "$name" "$*" >> "$RF_DIR/calls.log"

if [ "$name" = settings ]; then
  op=$1; ns=$2; key=$3
  [ "$ns" = system ] || exit 0
  case $op in
    get)
      [ -n "$RF_NOGET" ] && exit 1
      if [ -f "$RF_DIR/s/$key" ]; then cat "$RF_DIR/s/$key"; echo; else echo null; fi ;;
    put)
      [ -n "$RF_PUTFAIL" ] && exit 0
      printf '%s' "$4" > "$RF_DIR/s/$key" ;;
    delete)
      [ -n "$RF_PUTFAIL" ] && exit 0
      rm -f "$RF_DIR/s/$key" ;;
  esac
  exit 0
fi

[ "$1" = display ] || exit 0
[ "$RF_MODEL" = fail ] && { echo "Can't find service: display"; exit 20; }
key=fps; [ "$RF_FMT" = old ] && key=refreshRate

mode() { echo "    DisplayMode{id=$1, width=$2, height=$3, $key=$4.000004, vsync=$4.000004, alternativeRefreshRates=[]}"; }

active=1
if [ -z "$RF_IGNORE" ] && [ -f "$RF_DIR/s/peak_refresh_rate" ]; then
  case $(cat "$RF_DIR/s/peak_refresh_rate") in
    120*) active=3 ;;
    90*) active=2 ;;
  esac
fi

echo "Display Manager State (dumpsys display):"
echo "  mSyncRoot:"
if [ "$RF_MODEL" = single ]; then
  echo "    mDefaultModeId=1"
  mode 1 1080 2400 60
else
  echo "    mDefaultModeId=2"
  mode 1 1080 2400 60
  mode 2 1080 2400 90
  mode 3 1080 2400 120
  mode 4 720 1600 60
  mode 5 720 1600 90
  mode 6 1080 2400 60
fi
echo "    mActiveModeId=$active"
exit 0
