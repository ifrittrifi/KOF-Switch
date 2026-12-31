#pragma once
#include <cstdint>
struct KofOpsi { bool fps = true, lebar = true, rekam = true, suaraJepang = true; };
const KofOpsi &kofOpsi();           // dari config.ini
struct R5900Context; class PS2Runtime;
void kofCheat(uint8_t *ram, uint64_t vsync);
void kofKaitKamera(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt);
void kofKaitPerintah(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt);
