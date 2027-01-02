// Isi sama dengan gsvk/shader/gs.frag. Konstanta TME..DATE diisi saat kompilasi; dengan SERBA semuanya dibaca dari uniform,
// dipakai hanya bila kombinasinya tidak ada di arsip (tidak pernah mengompilasi saat bermain = tidak tersendat).
layout(std140, binding = 0) uniform P {
    vec4 layar;
    vec4 uv;                                       // 1/lebar, 1/tinggi, geser u, geser v
    vec4 wil;                                      // minU, maxU, minV, maxV
    vec4 kabut;                                    // rgb, FIX/128
    vec4 uji;                                      // batas bawah, batas atas, balik, longgar klem / TA0
#ifdef SERBA
    ivec4 k0, k1, k2, k3;
#endif
} p;
#ifdef SERBA
#define TME p.k0.x
#define TFX p.k0.y
#define TCC p.k0.z
#define FGE p.k0.w
#define ATE p.k1.x
#define KALI p.k1.y
#define LILIT_U p.k1.z
#define LILIT_V p.k1.w
#define SPR p.k2.x
#define DARI_RT p.k2.y
#define F_FIX p.k2.z
#define FBA p.k2.w
#define DATE p.k3.x
#endif
layout(binding = 0) uniform sampler2D tex;
layout(binding = 1) uniform sampler2D tujuan;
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
