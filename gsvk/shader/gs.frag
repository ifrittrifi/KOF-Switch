#version 450
// Satu shader dengan konstanta spesialisasi; driver membuang cabang yang tidak dipakai saat pipeline dibuat.
layout(constant_id = 0) const int TME = 0;
layout(constant_id = 1) const int TFX = 0;         // 0 modulate 1 decal 2 highlight 3 highlight2
layout(constant_id = 2) const int TCC = 0;
layout(constant_id = 3) const int FGE = 0;
layout(constant_id = 4) const int ATE = 0;         // 0 tanpa uji, 1 buang yang gagal, 2 buang yang lulus
layout(constant_id = 5) const int KALI = 0;        // Cs dikali: 0 satu, 1 F, 2 1-F, 3 1+F, 4 nol
layout(constant_id = 6) const int LILIT_U = 0;     // 0 oleh sampler, 1 region clamp, 2 region repeat, 3 repeat, 4 clamp
layout(constant_id = 7) const int LILIT_V = 0;
layout(constant_id = 8) const int SPR = 0;
layout(constant_id = 9) const int DARI_RT = 0;     // 1 = alfa tersimpan As/128, 2 = CT24 (alfa dari TEXA)
layout(constant_id = 10) const int F_FIX = 0;      // F: 0 As, 1 FIX
layout(constant_id = 11) const int FBA = 0;
layout(constant_id = 12) const int DATE = 0;       // 1 lulus bila bit alfa tujuan 0, 2 lulus bila 1
layout(push_constant) uniform P {
    vec4 layar;
    vec4 uv;                                       // 1/lebar, 1/tinggi, geser u, geser v
    vec4 wil;                                      // minU, maxU, minV, maxV
    vec4 kabut;                                    // rgb, FIX/128
    vec4 uji;                                      // batas bawah, batas atas, balik, longgar klem / TA0
} p;
layout(set = 0, binding = 0) uniform sampler2D tex;
layout(set = 0, binding = 1) uniform sampler2D tujuan;
layout(location = 0) in vec3 vStq;
layout(location = 1) noperspective in vec4 vWarna;
layout(location = 2) noperspective in float vKabut;
layout(location = 3) flat in vec4 vKlem;
layout(location = 0) out vec4 keluar;

float lilit(float t, int mode, float a, float b) {
    if (mode == 1) return clamp(t, a + 0.5, b + 0.5);
    if (mode == 2) { float i = floor(t); return float((int(i) & int(a)) | int(b)) + (t - i); }
    if (mode == 3) return mod(t, b + 1.0);
    if (mode == 4) return clamp(t, 0.5, b + 0.5);
    return t;
}
void main() {
    vec3 c = vWarna.rgb; float a = vWarna.a;
    if (DATE != 0) {
        float d = texelFetch(tujuan, ivec2(gl_FragCoord.xy), 0).a;
        if ((d > 0.997) != (DATE == 2)) discard;
    }
    if (TME != 0) {
        vec2 t = vStq.xy / vStq.z;
        if (SPR != 0) t = clamp(t, vKlem.xy, vKlem.zw);
        t = vec2(lilit(t.x, LILIT_U, p.wil.x, p.wil.y), lilit(t.y, LILIT_V, p.wil.z, p.wil.w));
        vec4 x = texture(tex, (t + p.uv.zw) * p.uv.xy);
        vec3 ct = x.rgb * 255.0;
        float at = DARI_RT == 1 ? x.a * 128.0 : DARI_RT == 2 ? p.uji.w : x.a * 255.0;
        if (TFX == 0) { c = ct * c * (1.0 / 128.0); if (TCC != 0) a = at * a * (1.0 / 128.0); }
        else if (TFX == 1) { c = ct; if (TCC != 0) a = at; }
        else { c = ct * c * (1.0 / 128.0) + a; if (TCC != 0) a = TFX == 2 ? at + a : at; }
        c = min(c, 255.0); a = min(a, 255.0);
    }
    if (ATE != 0) {
        float u = a + 0.02;
        bool lulus = (u >= p.uji.x && u < p.uji.y) != (p.uji.z != 0.0);
        if (lulus != (ATE == 1)) discard;
    }
    if (FGE != 0) c = mix(p.kabut.rgb, c, vKabut);
    float f = F_FIX != 0 ? p.kabut.a : a * (1.0 / 128.0);
    float k = KALI == 1 ? f : KALI == 2 ? max(1.0 - f, 0.0) : KALI == 3 ? 1.0 + f : KALI == 4 ? 0.0 : 1.0;
    if (FBA != 0) a = 128.0;
    keluar = vec4(c * k * (1.0 / 255.0), min(a * (1.0 / 128.0), 1.0));
}
