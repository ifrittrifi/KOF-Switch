# KOF-Switch
The King of Fighters 2006 (PS2, SLUS-21365, NTSC-U) untuk Nintendo Switch: rekompilasi statis, render 2x lewat deko3d (`gsdk/`) atau Vulkan (MesaBO2-Switch).

**Repo ini berisi kode game dan harus tetap privat.**

## Pasang
1. Ambil `KOF-Switch.nro` dari Actions > `no-cache-build` (cepat, hanya yang berubah) atau `full-build` (semua dari nol); pilih jalur `deko3d` (bawaan) atau `vulkan` > artefak `KOF-Switch-deko3d` atau `KOF-Switch`. Simpan `.map.gz`-nya (untuk membaca log bila jatuh).
2. Salin NRO ke `/switch/KOF-Switch/`, dan **isi disc** (SLUS_213.65, SYSTEM.CNF, *.AFS, *.SFD, folder MODULES) ke `/switch/KOF-Switch/disc/`.
3. Jalankan dari hbmenu dalam mode aplikasi (tahan R saat membuka sebuah game), bukan dari album.

Keluar: tahan + dan - selama 1 detik. Log: `/switch/KOF-Switch/KOF-Switch.log`.

Melaporkan masalah: main satu pertarungan, keluar lewat + dan -, lalu kirim `KOF-Switch-laporan-1.zip` (dan nomor berikutnya bila ada). Bila game menutup sendiri, kirim juga `KOF-Switch.log`.

## Tombol
Analog kiri atau tombol arah = gerak. B/A/Y/X = silang/bulat/kotak/segitiga menurut letak. **R3 = jurus bintang 3, L3 = jurus bintang 2.**

## config.ini (dibuat otomatis di /switch/KOF-Switch/)
| Kunci | Bawaan | Arti |
|---|---|---|
| unlock_all | true | semua karakter, warna, arena, musik, profil |
| regen_health | 5 | persen dari darah penuh yang pulih tiap detik; `false` = mati |
| regen_stamina | 10 | persen dari meteran tenaga penuh (3 bintang) tiap detik |
| regen_guard | 20 | persen dari meteran pertahanan tiap detik |
| r3_bintang3, l3_bintang2 | true | tombol pintas jurus |
| l3_chae_selalu_serang | true | bintang 2 Chae Lim lewat L3 selalu menyerang; `false` = jurus balasan seperti aslinya |
| fps | true | penghitung FPS di kiri atas |
| widescreen | true | 16:9 di semua layar: sudut pandang 3D dilebarkan, HUD menempel ke tepi, menu tetap di tengah dengan latar dan bingkai disambung sampai tepi. Model, tulisan, dan ikon tidak ditarik |
| rekam | true | alat ukur otomatis: `KOF-Switch-laporan-1.zip` dst. ([isi dan cara baca](docs/alat-ukur.md)) |
| rekam_layar | true | video dan potret ikut direkam ke zip itu |

## Susunan
`gsvk/` perender GS umum (bisa dipakai game PS2 lain) · `gsdk/` jalur GPU deko3d · `profil/kof/` jalan pintas khusus game ini · `runtime/` panggilan langsung, VU1, model karakter/panggung ke GPU (`kof_asli.cpp`), cheat ·
`host/` Switch dan simulasi · `tools/` penerjemah dan build.

Lisensi GPLv3 (turunan PS2Recomp). Memakai MesaBO2-Switch, deko3d (zlib) dan sse2neon; shader dikompilasi dengan uam dari mgr-nx-deko.
