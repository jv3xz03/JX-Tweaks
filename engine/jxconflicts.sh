# jxconflicts.sh
#
# By Jv3xz0
#
# Sourced by customize.sh. Finds installed root modules that keep rewriting the same kernel
# settings JX Tweaks controls while a game runs. Judges by evidence in the module's own files,
# never by name. Boot-time-only tuners are not flagged: JX saves their values as the originals
# and restores them after the game.

cpuPattern='scaling_(min|max)_freq|scaling_governor|cpufreq/policy|hard_userlimit_(max|min)_cpu_freq|/proc/ppm|/proc/cpufreq|cpu\.uclamp|schedtune|/dev/cpuset|/dev/cpuctl|cpu_boost|sched_(boost|migration_cost|min_granularity|wakeup_granularity)|/eas/enable'
gpuPattern='devfreq|/kgsl|min_pwrlevel|max_pwrlevel|min_clock_mhz|max_clock_mhz|/proc/gpufreq|power_policy|/ged/'
memPattern='watermark_scale_factor|min_free_kbytes|vm/swappiness|vfs_cache_pressure|extra_free_kbytes|page-cluster|compaction_proactiveness'
ioPattern='read_ahead_kb|queue/scheduler'
thermalPattern='thermalservice|thermal-engine|thermald|/sys/class/thermal|mtk_thermal|thermal_'
dndPattern='zen_mode|set_dnd'
persistPattern='(^|[^a-zA-Z_])while[[:space:]]+(true|:|\[|read|\(\()|(^|[[:space:]])until[[:space:]]|sleep[[:space:]]+[0-9]|inotifyd|nohup|setsid|&[[:space:]]*$'
jxElfMagic=$(printf '\177ELF')

jxAddCat() {
  case " $jxCats " in
    *" $1 "*) ;;
    *) jxCats="$jxCats $1" ;;
  esac
}

jxCatsOf() {
  jxCats=
  grep -aEq "$cpuPattern" "$1" 2> /dev/null && jxAddCat cpu
  grep -aEq "$gpuPattern" "$1" 2> /dev/null && jxAddCat gpu
  grep -aEq "$memPattern" "$1" 2> /dev/null && jxAddCat mem
  grep -aEq "$ioPattern" "$1" 2> /dev/null && jxAddCat io
  grep -aEq "$thermalPattern" "$1" 2> /dev/null && jxAddCat thermal
  grep -aEq "$dndPattern" "$1" 2> /dev/null && jxAddCat dnd
}

jxListHas() {
  [ -n "$(xargs grep -aEl "$1" < "$2" 2> /dev/null)" ]
}

jxCatsOfList() {
  jxCats=
  jxListHas "$cpuPattern" "$1" && jxAddCat cpu
  jxListHas "$gpuPattern" "$1" && jxAddCat gpu
  jxListHas "$memPattern" "$1" && jxAddCat mem
  jxListHas "$ioPattern" "$1" && jxAddCat io
  jxListHas "$thermalPattern" "$1" && jxAddCat thermal
  jxListHas "$dndPattern" "$1" && jxAddCat dnd
}

jxMergeCats() {
  for c in $1; do jxAddCat "$c"; done
}

jxCatText() {
  out=
  for c in $1; do
    case $c in
      cpu) t="CPU frequency and scheduler" ;;
      gpu) t="GPU frequency" ;;
      mem) t="memory reclaim and swap" ;;
      io) t="storage read-ahead and I/O scheduler" ;;
      thermal) t="thermal limits" ;;
      dnd) t="Do Not Disturb" ;;
      *) t=$c ;;
    esac
    out="${out:+$out, }$t"
  done
  printf '%s' "$out"
}

jxIsElf() {
  [ "$(head -c 4 "$1" 2> /dev/null)" = "$jxElfMagic" ]
}

# jxScanModule moduleDir workFile. Prints the categories when the module conflicts.
jxScanModule() {
  dir=$1
  work=$2
  found=
  persistent=0
  find "$dir" -maxdepth 3 -type f -name '*.sh' -size -512k 2> /dev/null | head -n 40 > "$work.files"
  if [ -s "$work.files" ]; then
    xargs grep -aEl "$persistPattern" < "$work.files" > "$work.persist" 2> /dev/null
    if [ -s "$work.persist" ]; then
      persistent=1
      jxCatsOfList "$work.persist"
      found=$jxCats
    fi
  fi
  if [ "$persistent" = 1 ]; then
    find "$dir" -maxdepth 4 -type f -size +20k -size -12288k ! -name '*.sh' ! -name '*.png' ! -name '*.jpg' ! -name '*.webp' ! -name '*.zip' 2> /dev/null | head -n 30 > "$work.bin"
    checked=0
    while IFS= read -r f; do
      [ "$checked" -ge 6 ] && break
      jxIsElf "$f" || continue
      checked=$((checked + 1))
      jxCatsOf "$f"
      count=0
      for c in $jxCats; do count=$((count + 1)); done
      if [ "$count" -ge 2 ]; then
        jxCats2=$jxCats
        jxCats=$found
        jxMergeCats "$jxCats2"
        found=$jxCats
      fi
    done < "$work.bin"
  fi
  rm -f "$work.files" "$work.persist" "$work.bin"
  printf '%s' "$found"
}

# jxFindConflicts modulesDir outFile. Writes one line per conflicting module: id|name|categories
# Sets jxScanned to the number of installed modules checked.
jxFindConflicts() {
  modules=$1
  outFile=$2
  jxScanned=0
  : > "$outFile"
  [ -d "$modules" ] || return 0
  for dir in "$modules"/*/; do
    dir=${dir%/}
    [ -f "$dir/module.prop" ] || continue
    id=${dir##*/}
    [ "$id" = jxtweaks ] && continue
    [ -e "$dir/disable" ] || [ -e "$dir/remove" ] && continue
    jxScanned=$((jxScanned + 1))
    cats=$(jxScanModule "$dir" "$outFile.work")
    [ -n "$cats" ] || continue
    name=$(sed -n 's/^name=//p' "$dir/module.prop" 2> /dev/null | head -n 1 | tr -d '\r')
    printf '%s|%s|%s\n' "$id" "${name:-$id}" "${cats# }" >> "$outFile"
  done
}

# jxWaitKey seconds. Prints up, down or none.
jxWaitKey() {
  if [ -n "$JX_TEST_KEY" ]; then
    printf '%s' "$JX_TEST_KEY"
    return 0
  fi
  end=$(($(date +%s) + $1))
  while [ "$(date +%s)" -lt "$end" ]; do
    ev=$(timeout 2 getevent -lqc 1 2> /dev/null)
    case $ev in
      *KEY_VOLUMEUP*DOWN*) printf up; return 0 ;;
      *KEY_VOLUMEDOWN*DOWN*) printf down; return 0 ;;
    esac
  done
  printf none
}
