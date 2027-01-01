# gsdk: jalur GPU deko3d untuk gsvk

gsvk (GS PS2 -> GPU) memanggil GPU hanya lewat tabel fungsi `GsvkAlat::gdpa`. gsdk mengisi tabel itu langsung dengan
perintah deko3d, tanpa Mesa/NVK. Perender, profil game, dan jalur Vulkan tidak diubah. Satu NRO hanya berisi satu jalur.

| Berkas | Isi |
|---|---|
| `gsdk.h`, `gsdk.cpp` | fungsi GPU, memori, shader, antrean, layar (swapchain 3 gambar), angka FPS |
| `shader/` | shader gsvk dalam GLSL untuk `uam` |
| `kombinasi.txt` | kombinasi shader yang pernah terekam |
| `uji/` | hanya simulasi PC: tiruan deko3d di atas Vulkan/SwiftShader |
| `../tools/buat_shader_dk.py` | membuat arsip shader |

Build: `-DDEKO3D=ON -DARSIP_SHADER=<arsip>`; di GitHub Actions pilih jalur `deko3d`.

## Shader
DKSH tidak bisa dispesialisasi saat bermain, jadi semua kombinasi dikompilasi di workflow dan ikut dalam NRO. Kombinasi
yang belum ada memakai shader serbaguna (hasil gambar sama, hanya lebih berat) dan dicatat di log sebagai
`[deko3d] kombinasi baru`; salin angkanya ke `kombinasi.txt`. Tidak ada kompilasi saat bermain.

## Hal yang perlu diingat
- Resolusi internal tetap 2x dari gsvk; `ukuran` hanya ukuran gambar layar (dok 1920x1080, genggam 1280x720). Clock tidak disentuh.
- `dkCmdBufBindBlendStates` 0.5.0 salah mengisi faktor alfa tujuan, jadi registernya ditulis langsung.
- Image devkitA64 membawa deko3d **0.5.0**; periksa dengan versi itu, bukan sumber terbaru. 0.5.0 belum punya `YAxisPointsDown`, jadi
  skala Y viewport ditulis langsung.
- Gambar setinggi sampai 8 baris diberi ubin satu gob; pilihan bawaan deko3d tidak cocok dengan yang dibaca GPU.
- uam resmi punya dua cacat jadwal instruksi yang menimbulkan bintik berkedip 4x8 piksel; workflow memakai uam yang sudah
  diperbaiki dari mgr-nx-deko (`app/thirdparty/uam/PATCHES.md`, butir 7 dan 8).
- Zcull dan kompresi kedalaman dimatikan (belum terbukti aman).

Fakta deko3d di atas berasal dari mgr-nx-deko (plume, MIT). Kodenya ditulis sendiri; tidak ada bagian yang disalin.

## Uji di PC
`-DDEKO3D=ON` tanpa SWITCH memakai `uji/dk_tiruan.cpp`. Arsipnya dibuat dengan `buat_shader_dk.py spv <glslang>`.
Gambar harus sama persis dengan jalur Vulkan, dan log tidak boleh berisi `[tiruan]`. Yang tidak bisa diuji di PC: shader DKSH
dan perilaku GPU Maxwell yang sebenarnya.
