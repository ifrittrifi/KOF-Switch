// Analog kiri -> 8 arah tombol silang. Sektor 45 derajat sama lebar, jadi diagonal semudah arah lurus (penting untuk
// gerakan jurus). Masuk di 35% dorongan, lepas di 25% supaya tidak bergetar di batas.
#pragma once
#include <cmath>
enum : unsigned { ARAH_ATAS = 1, ARAH_KANAN = 2, ARAH_BAWAH = 4, ARAH_KIRI = 8 };
inline unsigned arah8(float x, float y, bool &aktif)     // y positif = atas; nilai -1..1
{
    const float r = std::sqrt(x * x + y * y);
    aktif = r > (aktif ? 0.25f : 0.35f);
    if (!aktif) return 0;
    static const unsigned kArah[8] = {ARAH_KANAN, ARAH_KANAN | ARAH_ATAS, ARAH_ATAS, ARAH_ATAS | ARAH_KIRI,
                                      ARAH_KIRI, ARAH_KIRI | ARAH_BAWAH, ARAH_BAWAH, ARAH_BAWAH | ARAH_KANAN};
    return kArah[int(std::lround(std::atan2(y, x) * (4 / 3.14159265f)) + 8) & 7];
}
