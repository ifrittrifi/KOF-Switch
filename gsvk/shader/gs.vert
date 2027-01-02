#version 450
// Posisi dalam piksel asli PS2 (sudah dikurangi XYOFFSET); st dalam texel, dibagi q di fragment shader.
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 stq;
layout(location = 2) in vec4 warna;
layout(location = 3) in vec4 lain;                 // x = kabut
layout(location = 4) in vec4 klemMasuk;            // hanya sprite: batas texel yang benar-benar diambil PS2
layout(constant_id = 8) const int SPR = 0;
layout(push_constant) uniform P { vec4 layar; vec4 uv; vec4 wil; vec4 kabut; vec4 uji; } p;
layout(location = 0) out vec3 vStq;
layout(location = 1) noperspective out vec4 vWarna;
layout(location = 2) noperspective out float vKabut;
layout(location = 3) flat out vec4 vKlem;
invariant gl_Position;
void main() {
    // lain.y = 1: titik berkoordinat klip; pos sudah dikali w dan w ada di stq.z
    bool klip = lain.y > 0.5; float w = klip ? stq.z : 1.0;
    gl_Position = vec4(pos.xy * p.layar.xy + p.layar.zw * w, pos.z, w);
    vStq = klip ? vec3(stq.xy, 1.0) : stq; vWarna = warna * 255.0; vKabut = lain.x;
    vKlem = SPR != 0 ? klemMasuk : vec4(0.0);
}
