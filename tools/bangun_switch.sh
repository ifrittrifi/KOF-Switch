#!/usr/bin/env bash
# Di dalam image devkitpro/devkita64. Lingkungan: MINE PS2RECOMP KODE MB MESA_SDK SSE2NEON B OUT VERSI
set -euo pipefail
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
dkp-pacman -S --needed --noconfirm switch-zlib switch-libexpat > /dev/null
command -v ninja >/dev/null && command -v ccache >/dev/null || { apt-get update -qq && apt-get install -y -qq ninja-build ccache >/dev/null; }
# PCH + ccache: waktu berkas diabaikan karena checkout selalu baru; isi tetap diperiksa
export CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime CCACHE_MAXSIZE=3G CCACHE_BASEDIR=/w CCACHE_COMPILERCHECK=content
cmake -S "$MINE" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake" -DCMAKE_BUILD_TYPE=Release -DSWITCH=ON -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
  -DPS2RECOMP="$PS2RECOMP" -DGEN="$KODE/gen" -DGENVU="$KODE/genvu" -DVULKAN_HEADERS="$MESA_SDK/include" -DSSE2NEON="$SSE2NEON" \
  -DMESABO2="$MB" -DMESA_SDK="$MESA_SDK" -DVERSI="$VERSI"
case "${1:-semua}" in
cepat) cmake --build "$B" --target rt iop gsvk vu mesabo2_runtime -- -k 0; cmake --build "$B" --target host -- -k 0 ;;
semua)
  cmake --build "$B" --target kof; ccache -s
  T=$DEVKITPRO/tools/bin; mkdir -p "$OUT"; E="$B/kof"; [ -f "$E" ] || E="$B/kof.elf"
  "$T/nacptool" --create "The King of Fighters 2006" ifrittrifi "0.1 $VERSI" "$OUT/KOF-Switch.nacp"
  I="$MINE/icon.jpg"; [ -f "$I" ] || I="$DEVKITPRO/libnx/default_icon.jpg"
  "$T/elf2nro" "$E" "$OUT/KOF-Switch.nro" --nacp="$OUT/KOF-Switch.nacp" --icon="$I"
  "$DEVKITPRO/devkitA64/bin/aarch64-none-elf-nm" -n -C --defined-only "$E" | gzip > "$OUT/KOF-Switch.map.gz"
  rm "$OUT/KOF-Switch.nacp"; ls -l "$OUT" ;;
esac
