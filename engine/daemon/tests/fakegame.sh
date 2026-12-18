#!/bin/sh
# fakegame.sh
#
# SIMULATED GameManager for host tests. Installed as both "cmd" and "am".
# It copies the validation rules of AOSP GameManagerShellCommand (exact scale tokens, "disable",
# help text per Android generation). It proves daemon logic only, never real device behaviour.
#
# Env: GM_DIR state dir, GM_VER legacy12|set13|set14|none, GM_NONGAME pkgs ignored silently,
#      GM_FAILAPPLY, GM_NOLIST, GM_AMFAIL, GM_BASEVAL stock scale shown in configs,
#      GM_RESTOREFAIL file holding how many restore calls must still fail.

name=${0##*/}
mkdir -p "$GM_DIR/state"
printf '%s %s\n' "$name" "$*" >> "$GM_DIR/calls.log"

if [ "$name" = am ]; then
  [ "$1" = force-stop ] || exit 1
  [ -n "$GM_AMFAIL" ] && exit 1
  printf '%s\n' "$2" >> "$GM_DIR/stopped.log"
  exit 0
fi

[ "$1" = game ] || exit 0
shift
if [ "$GM_VER" = none ]; then
  echo "Can't find service: game"
  exit 20
fi
sub=$1
[ $# -gt 0 ] && shift

help() {
  echo "Game manager (game) commands:"
  echo "  help"
  echo "      Print this help text."
  case $GM_VER in
    legacy12)
      echo "  downscale [0.5|0.6|0.7|0.8|0.9|disable] <PACKAGE_NAME>"
      echo "      Force app to run at the specified scaling ratio."
      echo "  mode [1|2|3|standard|performance|battery] <PACKAGE_NAME> <USER_ID>"
      echo "      Force app to run in the specified game mode, if supported."
      ;;
    set13)
      echo "  downscale"
      echo "      Deprecated. Please use \`set\` command."
      echo "  mode [--user <USER_ID>] [1|2|3|standard|performance|battery] <PACKAGE_NAME>"
      echo "      Set app to run in the specified game mode, if supported."
      echo "  set --mode [2|3|performance|battery] [intervention configs] <PACKAGE_NAME>"
      echo "      Set app to run at given game mode with configs, if supported."
      echo "      Intervention configs consists of:"
      echo "      --downscale [0.3|0.35|0.4|0.45|0.5|0.55|0.6|0.65"
      echo "                  |0.7|0.75|0.8|0.85|0.9|disable]"
      echo "      --fps [30|45|60|90|120|disable]"
      echo "  reset [--mode [2|3|performance|battery] --user <USER_ID>] <PACKAGE_NAME>"
      echo "      Resets the game mode of the app to device configuration."
      ;;
    *)
      echo "  downscale"
      echo "      Deprecated. Please use \`custom\` command."
      echo "  list-configs <PACKAGE_NAME>"
      echo "      Lists the current intervention configs of an app."
      echo "  list-modes <PACKAGE_NAME>"
      echo "      Lists the current selected and available game modes of an app."
      echo "  set [intervention configs] <PACKAGE_NAME>"
      echo "      Set app to run at custom mode using provided intervention configs"
      echo "      Intervention configs consists of:"
      echo "      --downscale [0.3|0.35|0.4|0.45|0.5|0.55|0.6|0.65"
      echo "                  |0.7|0.75|0.8|0.85|0.9|disable]: Set app to run at the"
      echo "                                                   specified scaling ratio."
      echo "      --fps [30|45|60|90|120|disable]: Set app to run at the specified fps,"
      echo "                                       if supported."
      echo "  reset [--mode [2|3|performance|battery] --user <USER_ID>] <PACKAGE_NAME>"
      ;;
  esac
}

validToken() {
  case $GM_VER in
    legacy12) list="0.5 0.6 0.7 0.8 0.9 disable" ;;
    *) list="0.3 0.35 0.4 0.45 0.5 0.55 0.6 0.65 0.7 0.75 0.8 0.85 0.9 disable" ;;
  esac
  for t in $list; do [ "$t" = "$1" ] && return 0; done
  return 1
}

isNonGame() {
  for g in $GM_NONGAME; do [ "$g" = "$1" ] && return 0; done
  return 1
}

setScale() {
  tok=$1; pkg=$2
  validToken "$tok" || { echo "Invalid scaling ratio '$tok'"; exit 255; }
  [ -n "$GM_FAILAPPLY" ] && [ "$tok" != disable ] && { echo "Error: java.lang.SecurityException: denied"; exit 255; }
  if [ "$tok" = disable ]; then restore "$pkg"; return; fi
  isNonGame "$pkg" && return 0
  printf '%s' "$tok" > "$GM_DIR/state/$pkg"
}

restore() {
  if [ -n "$GM_RESTOREFAIL" ] && [ -f "$GM_RESTOREFAIL" ]; then
    left=$(cat "$GM_RESTOREFAIL")
    if [ "$left" -gt 0 ]; then
      echo $((left - 1)) > "$GM_RESTOREFAIL"
      echo "Error: restore failed"
      exit 255
    fi
  fi
  rm -f "$GM_DIR/state/$1"
}

listConfigs() {
  pkg=$1
  [ -n "$GM_NOLIST" ] && exit 255
  isNonGame "$pkg" && { echo "Package configuration not found for $pkg"; return 0; }
  if [ "$GM_VER" = set14 ]; then
    echo "$pkg interventions:"
    echo "[Name:$pkg Modes: {4=[Game Mode:4,Scaling:1.0,Use Angle:false,Fps:,Loading Boost Duration:-1]"
    [ -n "$GM_BASEVAL" ] && echo "{2=[Game Mode:2,Scaling:$GM_BASEVAL,Use Angle:false,Fps:,Loading Boost Duration:-1]"
    if [ -f "$GM_DIR/state/$pkg" ]; then
      echo "{1=[Game Mode:1,Scaling:$(cat "$GM_DIR/state/$pkg"),Use Angle:false,Fps:,Loading Boost Duration:-1]"
    fi
    echo "}]"
    return 0
  fi
  echo "Package: $pkg"
  echo "[Game Mode:1,Scaling:1.0,Use Angle:false,Fps:,Loading Boost Duration:-1]"
  [ -n "$GM_BASEVAL" ] && echo "[Game Mode:2,Scaling:$GM_BASEVAL,Use Angle:false,Fps:,Loading Boost Duration:-1]"
  if [ -f "$GM_DIR/state/$pkg" ]; then
    echo "[Game Mode:4,Scaling:$(cat "$GM_DIR/state/$pkg"),Use Angle:false,Fps:,Loading Boost Duration:-1]"
  fi
}

case $sub in
  help) help; exit 255 ;;
  downscale)
    [ "$GM_VER" = legacy12 ] || { echo "Unknown command: downscale"; exit 255; }
    setScale "$1" "$2" ;;
  set)
    [ "$GM_VER" = legacy12 ] && { echo "Unknown command: set"; exit 255; }
    mode=
    if [ "$1" = --mode ]; then mode=$2; shift 2; fi
    [ "$GM_VER" = set13 ] && [ -z "$mode" ] && { echo "Invalid option ''"; exit 255; }
    [ "$GM_VER" = set14 ] && [ -n "$mode" ] && { echo "Invalid option '--mode'"; exit 255; }
    [ "$1" = --downscale ] || { echo "Invalid option '$1'"; exit 255; }
    setScale "$2" "$3" ;;
  reset)
    [ "$GM_VER" = legacy12 ] && { echo "Unknown command: reset"; exit 255; }
    restore "$1" ;;
  list-configs)
    [ "$GM_VER" = set14 ] || { echo "Unknown command: list-configs"; exit 255; }
    listConfigs "$1" ;;
  list)
    [ "$GM_VER" = set13 ] || { echo "Unknown command: list"; exit 255; }
    listConfigs "$1" ;;
  *) echo "Unknown command: $sub"; exit 255 ;;
esac
exit 0
