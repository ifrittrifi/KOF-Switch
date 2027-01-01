# Aturan proyek KOF-Switch (dari pemilik repo)

- Ada dua jalur gambar yang terpisah; satu NRO hanya berisi satu jalur:
  - **deko3d** (`gsdk/`, jalur utama sejak 1 Jan 2027 atas perintah pemilik). Referensinya hanya `celosia-nx` dan `mgr-nx-deko`; ARMSX2 tidak dipakai.
  - **Vulkan** lewat **MesaBO2-Switch** (NVK). Tetap disimpan dan tidak boleh terpengaruh oleh jalur deko3d. Bukan OpenGL.
  Simulasi PC memakai SwiftShader untuk keduanya (deko3d lewat `gsdk/uji/dk_tiruan.cpp`). Hasil gambar kedua jalur harus sama persis.
- Render dibagi dua: `gsvk/` = inti umum GS->Vulkan (tidak boleh menyebut KOF, bisa dipakai game PS2 lain sebagai
  referensi, ada README cara memakainya) dan `profil/kof/` = jalan pintas khusus KOF (bisa dimatikan, game tetap tampil).
  Panggilan ke GPU lewat tabel fungsi (`GsvkAlat`): diisi MesaBO2 (Vulkan) atau `gsdk/` (deko3d).
- Panggilan antarfungsi langsung ke target, tidak lewat tabel (`tools/susun_panggilan.py` wajib melaporkan sisa 0).
- **ATURAN MUTLAK: dilarang menaikkan clock CPU/GPU/memori tanpa izin pemilik.** Panduan lain yang menyarankannya tidak berlaku sebagai izin.
- **ATURAN MUTLAK: dilarang menurunkan resolusi**, baik otomatis, lewat bawaan config, maupun demi FPS. Resolusi internal wajib 2x dan semua efek harus keluar.
- `lemasterxar5/celosia-nx` **hanya referensi** saat macet atau ada bug/glitch. Salin seperlunya untuk mengatasi masalah
  itu saja, bukan menyalin secara total. Setiap bagian yang disalin dicatat di bawah ini beserta alasannya (GPLv3).
- Cheat: unlock semua, regen darah, regen stamina, R3 = skill bintang 3 dan L3 = skill bintang 2 untuk semua karakter; diatur lewat config.ini.
- Uji di simulasi sampai 2 ronde gameplay sebelum NRO.
- Build NRO hanya lewat workflow GitHub Actions (`full-build.yml` = dari nol, `no-cache-build.yml` = hanya yang berubah; keduanya memakai `_build.yml`), bukan build lokal.
- Build dijalankan pemilik secara manual (Actions > full-build atau no-cache-build > Run workflow > pilih jalur `deko3d` atau `vulkan`). Setiap kali repo berubah, cukup bilang "Repo telah di update".
- L3/R3 memanggil nomor jurus langsung, bukan meniru kombinasi tombol. Nilai regen = persen dari maksimum per detik; `false` = mati.
- Repo privat: berisi kode game.

## Bagian yang disalin dari celosia-nx
(belum ada)
