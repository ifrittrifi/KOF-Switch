// Sama dengan gsvk/shader/gs.vert; konstanta diisi saat kompilasi (tools/buat_shader_dk.py) karena DKSH tidak bisa dispesialisasi.
layout(location = 0) in vec3 pos;
layout(location = 1) in vec3 stq;
layout(location = 2) in vec4 warna;
layout(location = 3) in vec4 lain;
#if SPR != 0
layout(location = 4) in vec4 klemMasuk;
#endif
layout(std140, binding = 0) uniform P { vec4 layar; vec4 uv; vec4 wil; vec4 kabut; vec4 uji; } p;
layout(location = 0) out vec3 vStq;
layout(location = 1) noperspective out vec4 vWarna;
layout(location = 2) noperspective out float vKabut;
layout(location = 3) flat out vec4 vKlem;
out gl_PerVertex { invariant vec4 gl_Position; };
void main() {
    // lain.y = 1: titik berkoordinat klip; pos sudah dikali w dan w ada di stq.z
    bool klip = lain.y > 0.5; float w = klip ? stq.z : 1.0;
    gl_Position = vec4(pos.xy * p.layar.xy + p.layar.zw * w, pos.z, w);
    vStq = klip ? vec3(stq.xy, 1.0) : stq; vWarna = warna * 255.0; vKabut = lain.x;
#if SPR != 0
    vKlem = klemMasuk;
#else
    vKlem = vec4(0.0);
#endif
}
