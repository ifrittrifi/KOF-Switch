#!/usr/bin/env bash
# ELF game -> kode C++ (EE dan VU1) dengan panggilan langsung.  bangun_kode.sh PS2RECOMP FOLDER_KERJA
set -euo pipefail
R=$(cd "$(dirname "$0")/.." && pwd); P=$(cd "$1" && pwd); mkdir -p "$2"; cd "$2"
cmake -S "$P" -B alat -G Ninja -DCMAKE_BUILD_TYPE=Release -DPS2X_BUILD_RUNTIME=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_STUDIO=OFF > alat.log
cmake --build alat --target ps2_recomp >> alat.log 2>&1 || { tail -40 alat.log; exit 1; }
mkdir -p split genb; xz -dc "$R/game/SLUS_213.65.xz" > split/SLUS_213.65; cp "$R/kof.toml" kof2.toml
"$(find "$PWD/alat" -name ps2_recomp -type f -perm -u+x | head -1)" kof2.toml > recomp.log 2>&1 || { tail -40 recomp.log; exit 1; }
python3 -I "$R/tools/periksa_petunjuk.py" split/SLUS_213.65 genb
python3 -I "$R/tools/susun_panggilan.py" genb gen
python3 "$R/tools/vu_terjemah.py" split/SLUS_213.65 genvu
echo "fungsi: $(ls gen | wc -l), VU: $(ls genvu | wc -l)"
