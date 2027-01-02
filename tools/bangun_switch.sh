#!/usr/bin/env bash
# Di dalam image devkitpro/devkita64. Lingkungan: MINE PS2RECOMP KODE SSE2NEON B OUT VERSI JALUR (deko3d|vulkan)
#   vulkan: MB MESA_SDK    deko3d: VKH (Vulkan-Headers), $KODE/shader.bin
set -euo pipefail
export DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
JALUR=${JALUR:-vulkan}
if [ "$JALUR" = deko3d ]; then
  N=KOF-Switch-deko3d; HOST="gsdk"
  [ -f "$DEVKITPRO/libnx/lib/libdeko3d.a" ] || dkp-pacman -S --needed --noconfirm deko3d > /dev/null
  P=$DEVKITPRO/portlibs/switch/include; [ -f "$P/jpeglib.h" ] && [ -f "$P/zlib.h" ] || dkp-pacman -S --needed --noconfirm switch-zlib switch-libjpeg-turbo > /dev/null
  OPSI=(-DDEKO3D=ON -DARSIP_SHADER="$KODE/shader.bin" -DVULKAN_HEADERS="$VKH/include")
else
  N=KOF-Switch; HOST="mesabo2_runtime"
  dkp-pacman -S --needed --noconfirm switch-zlib switch-libexpat switch-libjpeg-turbo > /dev/null
  OPSI=(-DVULKAN_HEADERS="$MESA_SDK/include" -DMESABO2="$MB" -DMESA_SDK="$MESA_SDK")
fi
command -v ninja >/dev/null && command -v ccache >/dev/null || { apt-get update -qq && apt-get install -y -qq ninja-build ccache >/dev/null; }
# PCH + ccache: waktu berkas diabaikan karena checkout selalu baru; isi tetap diperiksa
export CCACHE_SLOPPINESS=pch_defines,time_macros,include_file_mtime,include_file_ctime CCACHE_MAXSIZE=3G CCACHE_BASEDIR=/w CCACHE_COMPILERCHECK=content
cmake -S "$MINE" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$DEVKITPRO/cmake/Switch.cmake" -DCMAKE_BUILD_TYPE=Release -DSWITCH=ON -DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache \
  -DPS2RECOMP="$PS2RECOMP" -DGEN="$KODE/gen" -DGENVU="$KODE/genvu" -DSSE2NEON="$SSE2NEON" -DVERSI="$VERSI" "${OPSI[@]}"
case "${1:-semua}" in
cepat) cmake --build "$B" --target rt iop gsvk vu perekam $HOST -- -k 0; cmake --build "$B" --target host -- -k 0 ;;
semua)
  cmake --build "$B" --target kof; ccache -s
  T=$DEVKITPRO/tools/bin; mkdir -p "$OUT"; E="$B/kof"; [ -f "$E" ] || E="$B/kof.elf"
  "$T/nacptool" --create "The King of Fighters 2006" ifrittrifi "0.1 $VERSI" "$OUT/$N.nacp"
  I="$MINE/icon.jpg"; [ -f "$I" ] || I="$DEVKITPRO/libnx/default_icon.jpg"
  "$DEVKITPRO/devkitA64/bin/aarch64-none-elf-nm" -n -C --defined-only "$E" | gzip > "$OUT/$N.map.gz"
  # peta kode ikut di dalam NRO: laporan alat ukur langsung bisa dibaca tanpa berkas lain
  mkdir -p "$B/romfs"; cp "$OUT/$N.map.gz" "$B/romfs/peta.gz"
  "$T/elf2nro" "$E" "$OUT/$N.nro" --nacp="$OUT/$N.nacp" --icon="$I" --romfsdir="$B/romfs"
  rm "$OUT/$N.nacp"; ls -l "$OUT" ;;
esac
