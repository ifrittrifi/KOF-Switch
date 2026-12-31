#pragma once
#include <cstdint>
struct R5900Context; class PS2Runtime;
void kofCheat(uint8_t *ram, uint64_t vsync);
void kofKaitPerintah(uint8_t *rdram, R5900Context *ctx, PS2Runtime *rt);
