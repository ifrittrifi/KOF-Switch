# Alat ukur otomatis

Menyala sendiri (`rekam = true`, `rekam_layar = true` di config.ini). Hasil: `/switch/KOF-Switch/KOF-Switch-laporan-1.zip`, lalu `-2` dan
seterusnya bila sudah 24 MB, paling banyak 6. Zip selalu utuh walaupun game ditutup paksa; yang hilang paling banyak sekitar 10 detik
terakhir. Semua dihapus saat game dibuka lagi.

| Isi | Keterangan |
|---|---|
| `laporan.txt` | ringkasan: bagian yang lambat dan frame tersentak, beserta bagian yang paling berat |
| `perf_NNN.csv` | satu baris per frame: selang, waktu CPU tiap thread, GPU (deko3d saja), tunggu GPU, tunggu layar, jumlah gambar, suara putus, tombol |
| `profil_NNN.bin` | cuplikan fungsi yang sedang berjalan di tiap thread; 4 ms saat lambat, 16 ms saat lancar |
| `peta.gz` | nama fungsi build yang sama (ditanam di NRO), jadi `.map.gz` tidak perlu dikirim terpisah |
| `video_NNN.avi` | 640x360; tiap 7 frame di adegan 3D, tiap 31 frame di menu. Selang ganjil supaya kedip satu frame tertangkap |
| `potret_NNNNNN.jpg` | 1280x720 tiap sekitar 10 detik adegan 3D |
| `log.txt` | salinan KOF-Switch.log |

Angka kuning di gambar = vsync, sama dengan kolom `vsync` di CSV. Gambar diambil dari hasil akhir game sebelum angka FPS ditambahkan;
layar 4:3 tampak ditarik ke 16:9. Bagian zip terakhir hanya menerima data kinerja, jadi data itu tetap tercatat setelah video berhenti.

Beban: frame diperkecil dan disalin oleh GPU; JPEG, zip, dan tulisan ke SD dikerjakan thread `perekam` berprioritas terendah. Waktunya ikut
tercatat di kolom `perekam`. Bila thread itu tertinggal, gambar dilewati, bukan gamenya yang menunggu.

    python3 tools/baca_laporan.py KOF-Switch-laporan-*.zip [--gambar FOLDER] [--dari VSYNC --sampai VSYNC]

Simulasi: `KOF_REKAM=awalan`.
