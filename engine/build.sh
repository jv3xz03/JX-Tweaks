# build.sh
#
# By Jv3xz0
#
# 03-19-2000

case $0 in
  */*) engineDir=$(cd "${0%/*}" && pwd) ;;
  *) engineDir=$(pwd) ;;
esac
projectDir=$(dirname "$engineDir")
daemonDir=$engineDir/daemon
version=$(sed -n 's/^version=//p' "$projectDir/module.prop")
apiLevel=${JX_API:-24}
abis="arm64-v8a:aarch64-linux-android armeabi-v7a:armv7a-linux-androideabi"
cflags="-std=gnu11 -O2 -D_GNU_SOURCE -Wall -Wextra -Wno-format-truncation -fstack-protector-strong -D_FORTIFY_SOURCE=2 -fPIE -pie -ffunction-sections -fdata-sections -Wl,-z,relro,-z,now -Wl,--gc-sections"

fail() {
  echo "build.sh: $1" >&2
  exit 1
}

usage() {
  echo "usage: sh engine/build.sh test|daemon|native|package" >&2
  echo "  test     run host unit, end-to-end, JXProfiler, script and packaging tests" >&2
  echo "  daemon   cross-compile JXDaemon for arm64-v8a and armeabi-v7a (needs ANDROID_NDK_HOME)" >&2
  echo "  native   compile JXDaemon with this machine's compiler for its own ABI (Termux: pkg install clang)" >&2
  echo "  package  create the flashable JXTweaks-$version.zip from the built daemon binaries" >&2
  exit 2
}

checkVersion() {
  grep -Fq "jxVersion \"$version\"" "$daemonDir/src/jx.h" || fail "jxVersion in jx.h does not match module.prop version $version"
}

cleanBin() {
  if [ -d "$engineDir/bin" ]; then
    rm -rf "$engineDir/bin"
  fi
}

compileDaemon() {
  abi=$1
  compiler=$2
  stripTool=$3
  mkdir -p "$engineDir/bin/$abi"
  $compiler $cflags -DjxVersion=\""$version"\" "$daemonDir"/src/*.c -o "$engineDir/bin/$abi/jxdaemon" -lm || fail "compile failed for $abi"
  if [ -n "$stripTool" ]; then
    "$stripTool" "$engineDir/bin/$abi/jxdaemon"
  else
    echo "strip not found, binary left unstripped"
  fi
  echo "built $abi: $(wc -c < "$engineDir/bin/$abi/jxdaemon") bytes"
}

buildNdk() {
  ndk=${ANDROID_NDK_HOME:-$ANDROID_NDK_ROOT}
  [ -n "$ndk" ] && [ -d "$ndk" ] || fail "set ANDROID_NDK_HOME to an Android NDK (r23 or newer)"
  checkVersion
  case $(uname -s) in
    Linux) hostTag=linux-x86_64 ;;
    Darwin) hostTag=darwin-x86_64 ;;
    *) fail "unsupported build host $(uname -s)" ;;
  esac
  toolchain=$ndk/toolchains/llvm/prebuilt/$hostTag/bin
  [ -d "$toolchain" ] || fail "NDK toolchain not found at $toolchain"
  cleanBin
  for entry in $abis; do
    triple=${entry##*:}
    [ -x "$toolchain/$triple$apiLevel-clang" ] || fail "compiler not found: $toolchain/$triple$apiLevel-clang"
    compileDaemon "${entry%%:*}" "$toolchain/$triple$apiLevel-clang" "$toolchain/llvm-strip"
  done
}

buildNative() {
  checkVersion
  case $(uname -m) in
    aarch64|arm64) abi=arm64-v8a ;;
    armv7l|armv8l|arm) abi=armeabi-v7a ;;
    *) abi= ;;
  esac
  abi=${JX_ABI:-$abi}
  [ -n "$abi" ] || fail "unknown CPU $(uname -m), set JX_ABI to arm64-v8a or armeabi-v7a"
  compiler=${CC:-clang}
  command -v "${compiler%% *}" > /dev/null 2>&1 || fail "compiler $compiler not found (Termux: pkg install clang)"
  stripTool=${STRIP:-strip}
  command -v "$stripTool" > /dev/null 2>&1 || stripTool=llvm-strip
  command -v "$stripTool" > /dev/null 2>&1 || stripTool=
  cleanBin
  compileDaemon "$abi" "$compiler" "$stripTool"
}

packageModule() {
  command -v zip > /dev/null 2>&1 || fail "zip is required (Termux: pkg install zip)"
  found=0
  for entry in $abis; do
    [ -f "$engineDir/bin/${entry%%:*}/jxdaemon" ] && found=1
  done
  [ "$found" -eq 1 ] || fail "no daemon binary in engine/bin, run: sh engine/build.sh daemon (NDK) or native (this device)"
  out=$projectDir/JXTweaks-$version.zip
  rm -f "$out"
  [ -f "$projectDir/webroot/banner.png" ] || fail "banner not found at webroot/banner.png"
  (cd "$projectDir" && zip -r -X -q "$out" module.prop notifList.txt customize.sh service.sh uninstall.sh LICENSE META-INF webroot \
    engine/bin engine/jxprofiler engine/profiles engine/jxconflicts.sh) || fail "zip failed"
  (cd "$projectDir" && zip -j -X -q "$out" webroot/banner.png) || fail "banner packaging failed"
  echo "created $out"
  [ -f "$engineDir/jxconflicts.sh" ] || fail "jxconflicts.sh not found"
  (cd "$projectDir" && zip -X -q "$out" engine/jxconflicts.sh) || fail "jxconflicts.sh packaging failed"
}

case $1 in
  test) make -C "$daemonDir" test ;;
  daemon) buildNdk ;;
  native) buildNative ;;
  package)
    if ! ls "$engineDir"/bin/*/jxdaemon > /dev/null 2>&1 && [ -n "${ANDROID_NDK_HOME:-$ANDROID_NDK_ROOT}" ]; then
      buildNdk
    fi
    packageModule
    ;;
  *) usage ;;
esac
