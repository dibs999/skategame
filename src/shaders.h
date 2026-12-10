// High-Performance WebGL2 (GLES 3.00) & OpenGL 3.3 Core GLSL Shaders:
// - Cook-Torrance GGX PBR + Hardware sampler2DShadow CSM (0/1/4/8/16-tap quality tiers)
// - Separate Opaque & Alpha-Cutout Shadow Depth passes (Early-Z/Hi-Z optimal)
// - Early-Z Post-Opaque Rayleigh/Mie Sky + Pre-Baked 256x256 Tileable Cloud LUT
// - Quality-Tiered California Pacific Ocean Shader (scrolling normal maps, zero per-pixel wnoise)
// - Projected Contact Shadow & Point-Sprite Particles
// - 5-Tap Karis NaN-Safe Dual-Kawase Bloom
// - Fused Single-Pass Post-FX (VX1000 Fisheye, CA, ACES Filmic, Grade, Vignette, Inline FXAA, Gamma)
// Note: glcore.h Shader::preprocess() automatically injects #version + precision preamble.
#pragma once

// ============================================================================
// 1. Cook-Torrance GGX PBR + HW sampler2DShadow CSM + Floodlights + Fast IBL
// ============================================================================
static const char* LIT_VS = R"(
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
layout(location=3) in vec4 aColor;
layout(location=4) in vec4 aTangent;

uniform mat4 uMVP;
uniform mat4 uModel;
uniform mat3 uNormalMat;
uniform mat4 uShadowVP0;
uniform mat4 uShadowVP1;
uniform float uUVScale;

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec4 vTangent;
out vec4 vShadow0;
out vec4 vShadow1;

void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    vWorld = w.xyz;

    vec3 nRaw = uNormalMat * aNormal;
    float nLen2 = dot(nRaw, nRaw);
    vec3 N = (nLen2 > 1e-8) ? (nRaw * inversesqrt(nLen2)) : vec3(0.0, 1.0, 0.0);
    vNormal = N;
    vUV = aUV * uUVScale;
    vColor = aColor;

    // Transform tangent into world space (handedness kept in w)
    vec3 tRaw = mat3(uModel) * aTangent.xyz;
    float tLen2 = dot(tRaw, tRaw);
    vec3 T = (tLen2 > 1e-8) ? (tRaw * inversesqrt(tLen2)) : vec3(0.0);
    vTangent = vec4(T, aTangent.w);

    // Normal-offset bias along geometric normal prevents shadow acne & peter-panning
    vec4 wBias0 = vec4(w.xyz + N * 0.025, 1.0);
    vec4 wBias1 = vec4(w.xyz + N * 0.085, 1.0);
    vShadow0 = uShadowVP0 * wBias0;
    vShadow1 = uShadowVP1 * wBias1;

    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* LIT_FS = R"(
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
in vec4 vTangent;
in vec4 vShadow0;
in vec4 vShadow1;

uniform sampler2D uAlbedoTex;
uniform sampler2D uNormalTex;
uniform sampler2D uOrmTex;
uniform sampler2DShadow uShadowMap0;
uniform sampler2DShadow uShadowMap1;

uniform vec3 uColor;
uniform float uRoughness;
uniform float uMetallic;
uniform float uEmissive;
uniform float uNormalStrength;
uniform float uAlpha;
uniform int uHasAlbedo;
uniform int uHasNormal;
uniform int uHasOrm;
uniform int uAlphaCutout;
uniform int uUnlit;

// Quality toggles & shadow parameters
uniform int uShadowQuality;    // 0=OFF, 1=LOW(1c,1tap), 2=MED(1c,4tap), 3=HIGH(2c,8/4), 4=ULTRA(2c,16/8)
uniform int uUseNormalMaps;    // 0=disabled (Low preset), 1=enabled
uniform float uShadowTexel0;
uniform float uShadowTexel1;

// Atmosphere & Sun
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uCamPos;
uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform vec3 uSkySunGlow;
uniform vec3 uGroundBounce;
uniform vec3 uFogColor;
uniform vec3 uFogSunColor;
uniform float uFogDensity;
uniform float uFogHeightFalloff;

// Dynamic Park Floodlights (up to 8 nearest)
uniform int uLightCount;
uniform vec3 uLightPos[8];
uniform vec3 uLightColor[8];
uniform float uLightRadius;

out vec4 fragColor;

const float PI = 3.14159265359;

// 16-tap well-distributed Poisson disk (prefix 4 / 8 / 16 taps are each balanced!)
const vec2 POISSON_16[16] = vec2[16](
    vec2(-0.613392,  0.617481),
    vec2( 0.751946,  0.453352),
    vec2( 0.170019, -0.040254),
    vec2(-0.299417, -0.791925),
    vec2(-0.840144, -0.073580),
    vec2( 0.645680, -0.493210),
    vec2(-0.106684,  0.861224),
    vec2( 0.251248,  0.720418),
    vec2(-0.915886,  0.457714),
    vec2(-0.815442, -0.879125),
    vec2( 0.945586, -0.768907),
    vec2( 0.974844,  0.756484),
    vec2( 0.443233, -0.975116),
    vec2(-0.241888,  0.997065),
    vec2(-0.464969, -0.318930),
    vec2( 0.344959,  0.293878)
);

vec3 safeNorm(vec3 v, vec3 fb) {
    float l2 = dot(v, v);
    return (l2 > 1e-8) ? (v * inversesqrt(l2)) : fb;
}

float interleavedGradientNoise(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

float sampleShadowHW(sampler2DShadow smap, vec3 p, float texelSize, float spread, float bias, mat2 rot, int taps) {
    if (p.z > 0.9995 || p.z < 0.0 || p.x < 0.001 || p.x > 0.999 || p.y < 0.001 || p.y > 0.999) {
        return 1.0;
    }
    float refZ = clamp(p.z - bias, 0.0, 1.0);
    if (taps <= 1) {
        return texture(smap, vec3(p.xy, refZ));
    }
    float sum = 0.0;
    float r = texelSize * spread;
    for (int i = 0; i < 16; i++) {
        if (i >= taps) break;
        vec2 off = (rot * POISSON_16[i]) * r;
        vec2 uv = clamp(p.xy + off, vec2(0.0005), vec2(0.9995));
        sum += texture(smap, vec3(uv, refZ));
    }
    return sum / float(taps);
}

float computeShadowCSM(float geoNdotL) {
    if (uShadowQuality <= 0) return 1.0;
    // Free early-out: back-facing geometry is already in self-shadow (saves ~40% shadow fetches!)
    if (geoNdotL <= 0.001) return 0.0;

    vec3 p0 = (vShadow0.xyz / max(vShadow0.w, 1e-5)) * 0.5 + 0.5;
    float edge0 = max(max(abs(p0.x - 0.5), abs(p0.y - 0.5)), abs(p0.z - 0.5));

    float bias0 = max(0.00055, 0.0018 * (1.0 - geoNdotL));

    // SHADOW_LOW (1): 1 cascade, 1 HW 2x2 PCF tap (zero trig!)
    if (uShadowQuality == 1) {
        if (edge0 >= 0.49) return 1.0;
        float s0 = sampleShadowHW(uShadowMap0, p0, uShadowTexel0, 1.0, bias0, mat2(1.0), 1);
        float fade = smoothstep(0.42, 0.49, edge0);
        return mix(s0, 1.0, fade);
    }

    // SHADOW_MEDIUM (2): 1 cascade, zero-trig 4-tap RGSS hardware 2x2 PCF (=16 HW sub-samples, silky smooth!)
    if (uShadowQuality == 2) {
        if (edge0 >= 0.49) return 1.0;
        if (p0.z > 0.9995 || p0.z < 0.0 || p0.x < 0.001 || p0.x > 0.999 || p0.y < 0.001 || p0.y > 0.999) return 1.0;
        float refZ = clamp(p0.z - bias0, 0.0, 1.0);
        float t = uShadowTexel0 * 1.15;
        float s0 = 0.25 * (
            texture(uShadowMap0, vec3(clamp(p0.xy + vec2(-0.6 * t, -0.2 * t), vec2(0.0005), vec2(0.9995)), refZ)) +
            texture(uShadowMap0, vec3(clamp(p0.xy + vec2( 0.2 * t, -0.6 * t), vec2(0.0005), vec2(0.9995)), refZ)) +
            texture(uShadowMap0, vec3(clamp(p0.xy + vec2( 0.6 * t,  0.2 * t), vec2(0.0005), vec2(0.9995)), refZ)) +
            texture(uShadowMap0, vec3(clamp(p0.xy + vec2(-0.2 * t,  0.6 * t), vec2(0.0005), vec2(0.9995)), refZ))
        );
        float fade = smoothstep(0.42, 0.49, edge0);
        return mix(s0, 1.0, fade);
    }

    float ang = interleavedGradientNoise(gl_FragCoord.xy) * 6.2831853;
    float ca = cos(ang), sa = sin(ang);
    mat2 rot = mat2(ca, -sa, sa, ca);

    // SHADOW_HIGH (3: 8/4-tap) & SHADOW_ULTRA (4: 16/8-tap): 2-cascade CSM
    int taps0 = (uShadowQuality >= 4) ? 16 : 8;
    int taps1 = (uShadowQuality >= 4) ?  8 : 4;
    vec3 p1 = (vShadow1.xyz / max(vShadow1.w, 1e-5)) * 0.5 + 0.5;
    float edge1 = max(max(abs(p1.x - 0.5), abs(p1.y - 0.5)), abs(p1.z - 0.5));
    float bias1 = max(0.0012, 0.0036 * (1.0 - geoNdotL));

    if (edge0 < 0.42) {
        return sampleShadowHW(uShadowMap0, p0, uShadowTexel0, 1.75, bias0, rot, taps0);
    } else if (edge0 < 0.49) {
        float s0 = sampleShadowHW(uShadowMap0, p0, uShadowTexel0, 1.75, bias0, rot, taps0);
        float s1 = sampleShadowHW(uShadowMap1, p1, uShadowTexel1, 1.90, bias1, rot, taps1);
        float t = smoothstep(0.42, 0.49, edge0);
        return mix(s0, s1, t);
    } else if (edge1 < 0.49) {
        float s1 = sampleShadowHW(uShadowMap1, p1, uShadowTexel1, 1.90, bias1, rot, taps1);
        float fade = smoothstep(0.44, 0.49, edge1);
        return mix(s1, 1.0, fade);
    }
    return 1.0;
}

// Cook-Torrance GGX helpers (100% NaN/Inf guarded)
float D_GGX(float NdotH, float rough) {
    float a = rough * rough;
    float a2 = a * a;
    float d = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-5);
}

float G_SchlickGGX(float NdotX, float k) {
    return NdotX / max(NdotX * (1.0 - k) + k, 1e-5);
}

float G_Smith(float NdotV, float NdotL, float rough) {
    float r = rough + 1.0;
    float k = (r * r) * 0.125;
    return G_SchlickGGX(NdotV, k) * G_SchlickGGX(NdotL, k);
}

vec3 F_Schlick(float cosTheta, vec3 F0) {
    float m = clamp(1.0 - cosTheta, 0.0, 1.0);
    float m2 = m * m;
    return F0 + (vec3(1.0) - F0) * (m2 * m2 * m);
}

vec3 F_SchlickRoughness(float cosTheta, vec3 F0, float rough) {
    float m = clamp(1.0 - cosTheta, 0.0, 1.0);
    float m2 = m * m;
    return F0 + (max(vec3(1.0 - rough), F0) - F0) * (m2 * m2 * m);
}

vec3 evalDirectLight(vec3 N, vec3 V, vec3 L, vec3 radiance, vec3 albedo, vec3 F0, float rough, float metal) {
    float NdotL = max(dot(N, L), 0.0);
    if (NdotL <= 0.0) return vec3(0.0);
    float NdotV = max(dot(N, V), 0.001);
    // Bug B fix: guard L + V == 0 (backlit opposing vectors) so H is NEVER NaN!
    vec3 H = safeNorm(L + V, N);
    float NdotH = max(dot(N, H), 0.0);
    float HdotV = max(dot(H, V), 0.0);

    float D = D_GGX(NdotH, rough);
    float G = G_Smith(NdotV, NdotL, rough);
    vec3  F = F_Schlick(HdotV, F0);

    vec3 spec = (D * G * F) / max(4.0 * NdotV * NdotL, 1e-4);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metal);
    vec3 diff = kD * albedo * (1.0 / PI);
    return (diff + spec) * radiance * NdotL;
}

// Fast analytical coastal IBL filtered by roughness (zero pow() calls!)
vec3 sampleAnalyticalEnv(vec3 dir, vec3 sunDir, float rough) {
    float h = dir.y;
    float blurBand = mix(0.03, 0.55, rough * rough);
    float skyMask = smoothstep(-blurBand, blurBand, h);
    float hc = clamp(h, 0.0, 1.0);
    float hPow = mix(sqrt(hc), hc, rough);
    vec3 skyGrad = mix(uSkyHorizon, uSkyZenith, hPow);

    float sunAlign = max(dot(dir, sunDir), 0.0);
    float sa2 = sunAlign * sunAlign;
    float saGlow = mix(sa2 * sa2 * sa2, sa2, rough);
    skyGrad += uSkySunGlow * saGlow * mix(0.45, 0.18, rough);

    // Sharp reflected sun lobe only on glossy surfaces (chrome/glass/wax/tiles)
    if (rough < 0.72) {
        float specExp = mix(220.0, 12.0, rough);
        float specGain = mix(1.35, 0.12, rough);
        float lobe = exp2(specExp * (sunAlign - 1.0));
        skyGrad += uSunColor * lobe * specGain * smoothstep(-0.05, 0.15, h);
    }

    vec3 groundCol = mix(uGroundBounce * 0.7, uGroundBounce * 1.25, smoothstep(-1.0, 0.0, h));
    return mix(groundCol, skyGrad, skyMask);
}

vec3 perturbNormal(vec3 geoN, vec2 uv) {
    if (uUseNormalMaps == 0 || uHasNormal == 0 || uNormalStrength <= 0.001) return geoN;
    vec3 mapN = texture(uNormalTex, uv).xyz * 2.0 - 1.0;
    mapN.xy *= uNormalStrength;
    mapN = safeNorm(mapN, vec3(0.0, 0.0, 1.0));

    float tLen2 = dot(vTangent.xyz, vTangent.xyz);
    if (tLen2 > 0.0625) {
        vec3 Tnorm = vTangent.xyz * inversesqrt(tLen2);
        if (abs(dot(geoN, Tnorm)) < 0.94) {
            vec3 T = safeNorm(Tnorm - geoN * dot(geoN, Tnorm), vec3(1.0, 0.0, 0.0));
            vec3 B = cross(geoN, T) * (vTangent.w < 0.0 ? -1.0 : 1.0);
            return safeNorm(T * mapN.x + B * mapN.y + geoN * mapN.z, geoN);
        }
    }

    // Screen-space cotangent frame fallback (Schuler) for meshes without tangents
    vec3 dp1 = dFdx(vWorld);
    vec3 dp2 = dFdy(vWorld);
    vec2 duv1 = dFdx(uv);
    vec2 duv2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, geoN);
    vec3 dp1perp = cross(geoN, dp1);
    vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float maxSq = max(dot(T, T), dot(B, B));
    if (maxSq < 1e-10) return geoN;
    float invMax = inversesqrt(maxSq);
    return safeNorm(T * (invMax * mapN.x) + B * (invMax * mapN.y) + geoN * mapN.z, geoN);
}

void main() {
    vec4 texSample = (uHasAlbedo != 0) ? texture(uAlbedoTex, vUV) : vec4(1.0);
    float alpha = texSample.a * uAlpha;
    if (uAlphaCutout != 0 && alpha < 0.45) discard;

    // Albedo textures are uploaded as GL_SRGB8_ALPHA8 (hardware linear decode = 0 ALU!).
    // Vertex tint * uColor uses fast sRGB->linear square (zero pow() ALU & zero NaN).
    vec3 tintSrgb = max(vColor.rgb * uColor, vec3(0.0));
    vec3 albedo = max(texSample.rgb, vec3(0.0)) * (tintSrgb * tintSrgb);

    vec3 toCam = uCamPos - vWorld;
    float dist2 = dot(toCam, toCam);
    float dist = sqrt(max(dist2, 1e-8));
    vec3 V = toCam / dist;
    vec3 Lsun = safeNorm(uSunDir, vec3(0.0, 1.0, 0.0));

    // Precompute atmospheric fog terms (zero pow()!)
    float hFac = exp(-max(vWorld.y + 1.0, 0.0) * uFogHeightFalloff);
    float fog = clamp((1.0 - exp(-dist * uFogDensity)) * mix(0.42, 1.0, hFac), 0.0, 0.90);
    float sunDot = max(dot(-V, Lsun), 0.0);
    float sd2 = sunDot * sunDot;
    float sunScatter = sd2 * sd2 * sd2;
    vec3 fogCol = mix(uFogColor, uFogSunColor, sunScatter * 0.55);

    if (uUnlit != 0) {
        vec3 col = albedo * (1.0 + uEmissive);
        col = mix(col, fogCol, fog);
        col = clamp(col, vec3(0.0), vec3(32.0));
        fragColor = vec4(col, alpha);
        return;
    }

    vec3 geoN = safeNorm(vNormal, vec3(0.0, 1.0, 0.0));
    if (!gl_FrontFacing) geoN = -geoN;
    vec3 N = perturbNormal(geoN, vUV);

    float ao = clamp(vColor.a, 0.0, 1.0);
    float rough = clamp(uRoughness, 0.05, 1.0);
    float metal = clamp(uMetallic, 0.0, 1.0);
    if (uHasOrm != 0) {
        vec3 orm = texture(uOrmTex, vUV).rgb;
        ao *= orm.r;
        rough = clamp(orm.g, 0.05, 1.0);
        metal = clamp(orm.b, 0.0, 1.0);
    }

    vec3 F0 = mix(vec3(0.04), albedo, metal);

    // 1. Directional Sun Light + Quality-Tiered HW CSM Shadows
    float geoNdotL = max(dot(geoN, Lsun), 0.0);
    float sh = computeShadowCSM(geoNdotL);
    vec3 Lo = (sh > 0.001)
            ? (evalDirectLight(N, V, Lsun, uSunColor, albedo, F0, rough, metal) * sh)
            : vec3(0.0);

    // 2. Dynamic Park Floodlights (skipped completely at Noon/Golden when uLightCount==0)
    if (uLightCount > 0) {
        float r2 = uLightRadius * uLightRadius;
        float invR = 1.0 / max(uLightRadius, 0.1);
        for (int i = 0; i < 8; i++) {
            if (i >= uLightCount) break;
            vec3 toL = uLightPos[i] - vWorld;
            float d2 = dot(toL, toL);
            if (d2 >= r2) continue;
            float d = sqrt(max(d2, 1e-4));
            vec3 Lp = toL / d;
            float ratio = d * invR;
            float r2n = ratio * ratio;
            float win = clamp(1.0 - r2n * r2n, 0.0, 1.0);
            float downAim = clamp(Lp.y * 0.70 + 0.55, 0.25, 1.25);
            float atten = (win * win * downAim) / (d2 * 0.18 + 6.0);
            Lo += evalDirectLight(N, V, Lp, uLightColor[i] * atten, albedo, F0, rough, metal);
        }
    }

    // 3. Analytical Coastal IBL (Diffuse + Roughness-Filtered Specular)
    float NdotV = max(dot(N, V), 0.001);
    vec3 F_ibl = F_SchlickRoughness(NdotV, F0, rough);
    vec3 kD_ibl = (vec3(1.0) - F_ibl) * (1.0 - metal);

    vec3 skyIrr = mix(uSkyHorizon, uSkyZenith, clamp(N.y * 0.7 + 0.15, 0.0, 1.0));
    vec3 hemiIrr = mix(uGroundBounce, skyIrr, smoothstep(-0.45, 0.75, N.y));
    float wrapSun = max(dot(N, Lsun) * 0.5 + 0.5, 0.0);
    hemiIrr += uSkySunGlow * (wrapSun * wrapSun) * 0.14;
    vec3 diffIBL = kD_ibl * albedo * hemiIrr;

    vec3 R = reflect(-V, N);
    vec3 envSpec = sampleAnalyticalEnv(R, Lsun, rough);
    float specEnergy = mix(1.0, 0.25, rough * rough);
    vec3 specIBL = envSpec * F_ibl * specEnergy * mix(0.45, 1.0, sh);

    vec3 ambient = (diffIBL + specIBL) * ao;
    vec3 col = ambient + Lo + albedo * uEmissive;

    // 4. Coastal Atmospheric Fog + NaN/Inf HDR Armor [0, 32]
    col = mix(col, fogCol, fog);
    if (any(isnan(col)) || any(isinf(col))) col = fogCol;
    col = clamp(col, vec3(0.0), vec3(32.0));

    fragColor = vec4(col, alpha);
}
)";

// ============================================================================
// 2a. Shadow Depth Pass — Opaque (ZERO discard / ZERO texture -> full Hi-Z speed!)
// ============================================================================
static const char* DEPTH_OPAQUE_VS = R"(
layout(location=0) in vec3 aPos;
uniform mat4 uMVP;
void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* DEPTH_OPAQUE_FS = R"(
void main() {
}
)";

// ============================================================================
// 2b. Shadow Depth Pass — Alpha Cutout (foliage & chain-link fences only)
// ============================================================================
static const char* DEPTH_CUTOUT_VS = R"(
layout(location=0) in vec3 aPos;
layout(location=2) in vec2 aUV;
uniform mat4 uMVP;
uniform float uUVScale;
out vec2 vUV;
void main() {
    vUV = aUV * uUVScale;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* DEPTH_CUTOUT_FS = R"(
in vec2 vUV;
uniform sampler2D uAlbedoTex;
void main() {
    if (texture(uAlbedoTex, vUV).a < 0.45) discard;
}
)";

// ============================================================================
// 3. Early-Z Post-Opaque Rayleigh/Mie Sky + Pre-Baked 256x256 Cloud LUT
// ============================================================================
static const char* SKY_VS = R"(
layout(location=0) in vec3 aPos;
uniform mat4 uVP;
out vec3 vDir;
void main() {
    vDir = aPos;
    vec4 p = uVP * vec4(aPos, 1.0);
    gl_Position = p.xyww;
}
)";

static const char* SKY_FS = R"(
in vec3 vDir;

uniform sampler2D uCloudTex;
uniform int uCloudQuality;     // 0=OFF, 1=FAST(1 tap), 2=VOLUMETRIC(2-3 taps)
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform vec3 uSkySunGlow;
uniform vec3 uGroundBounce;
uniform float uTime;
uniform float uCloudDensity;

out vec4 fragColor;

vec3 safeNorm(vec3 v, vec3 fb) {
    float l2 = dot(v, v);
    return (l2 > 1e-8) ? (v * inversesqrt(l2)) : fb;
}

void main() {
    vec3 d = safeNorm(vDir, vec3(0.0, 1.0, 0.0));
    vec3 sunD = safeNorm(uSunDir, vec3(0.0, 1.0, 0.0));
    float h = d.y;

    // Rayleigh atmospheric sky gradient (pow guarded with max(..., 1e-5))
    float tZen = pow(max(clamp(h, 0.0, 1.0), 1e-5), 0.42);
    vec3 col = mix(uSkyHorizon, uSkyZenith, tZen);

    if (h < 0.0) {
        col = mix(uSkyHorizon * 0.88, uGroundBounce * 0.60, smoothstep(0.0, -0.25, h));
    }

    // Mie forward scattering + crisp HDR sun corona & disc (zero pow(0, y) NaNs!)
    float sd = max(dot(d, sunD), 0.0);
    float invH = 1.0 - clamp(abs(h), 0.0, 1.0);
    float horizonFactor = invH * invH * invH;
    col += uSkySunGlow * exp2(13.0 * (sd - 1.0)) * (0.26 + 0.38 * horizonFactor);
    col += uSunColor * exp2(120.0 * (sd - 1.0)) * 0.24;
    col += uSunColor * exp2(740.0 * (sd - 1.0)) * 0.90;
    float disc = smoothstep(0.99935, 0.99985, dot(d, sunD));
    col += uSunColor * disc * 4.0;

    // Pre-baked 256x256 Cloud Noise LUT (replaces 80-hash/px 4x fbm5!)
    if (uCloudQuality > 0 && h > 0.012 && uCloudDensity > 0.01) {
        vec2 cuv = d.xz / (h + 0.14);
        vec2 wind1 = vec2(uTime * 0.0022, uTime * 0.0009);
        vec2 uv1 = cuv * 0.115 + wind1;

        vec3 lut1 = texture(uCloudTex, uv1).rgb;
        float horFade = smoothstep(0.012, 0.22, h);

        vec3 cloudLit = mix(uSkyHorizon * 1.08, uSunColor * 0.30 + vec3(0.58), 0.65);
        vec3 cloudShad = mix(uSkyZenith * 0.58 + vec3(0.06), uSkyHorizon * 0.46, 0.45);
        float sunSilver = exp2(17.0 * (sd - 1.0));

        if (uCloudQuality == 1) {
            // CLOUDS_FAST: 1 texture lookup cumulus layer
            float c1 = mix(lut1.r, lut1.g, 0.25);
            float cov = smoothstep(0.46, 0.76, c1) * uCloudDensity;
            float lightTrans = clamp(0.45 + 0.55 * (1.0 - cov * 0.65) + 0.22 * lut1.g, 0.18, 1.0);
            vec3 cloudCol = mix(cloudShad, cloudLit, lightTrans);
            cloudCol += uSkySunGlow * sunSilver * (1.0 - cov * 0.55) * 0.48;
            col = mix(col, cloudCol, cov * horFade * 0.86);
        } else {
            // CLOUDS_VOLUMETRIC: 2-tap sun-shifted self-shadowing + cirrus wisps
            vec2 warpOff = (lut1.gb - 0.5) * 0.055;
            float c1 = texture(uCloudTex, uv1 + warpOff).r;
            float cov = smoothstep(0.46, 0.75, c1) * uCloudDensity;

            vec2 sunStep = sunD.xz / max(sunD.y + 0.35, 0.25) * 0.022;
            float cSun = texture(uCloudTex, uv1 + warpOff + sunStep).r;
            float lightTrans = clamp(0.86 - (cSun - c1) * 4.2, 0.14, 1.0);

            vec3 cloudCol = mix(cloudShad, cloudLit, lightTrans);
            cloudCol += uSkySunGlow * sunSilver * (1.0 - cov * 0.55) * 0.52;
            col = mix(col, cloudCol, cov * horFade * 0.88);

            // High-altitude sunlit cirrus wisps (B channel of LUT)
            vec2 wind2 = vec2(-uTime * 0.0014, uTime * 0.0020);
            float c2 = texture(uCloudTex, cuv * 0.24 + wind2).b;
            float wisp = smoothstep(0.60, 0.88, c2) * horFade * 0.22;
            col = mix(col, cloudLit * 1.02, wisp);
        }
    }

    // Coastal horizon haze band
    float band = exp(-abs(h) * 20.0);
    float sdH = sd * sd;
    col = mix(col, mix(uSkyHorizon, uSkySunGlow, sdH * sdH * 0.40), band * 0.26);

    if (any(isnan(col)) || any(isinf(col))) col = uSkyHorizon;
    col = clamp(col, vec3(0.0), vec3(32.0));
    fragColor = vec4(col, 1.0);
}
)";

// ============================================================================
// 4. Quality-Tiered California Pacific Ocean Water Shader (Scrolling Normal Maps)
// ============================================================================
static const char* WATER_VS = R"(
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;

uniform mat4 uMVP;
uniform mat4 uModel;
uniform float uTime;

out vec3 vWorld;
out vec2 vUV;

void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    float swell = sin(w.x * 0.09 + uTime * 0.85) * 0.06
                + cos(w.z * 0.07 - uTime * 0.65) * 0.05;
    w.y += swell;
    vWorld = w.xyz;
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos.x, aPos.y + swell, aPos.z, 1.0);
}
)";

static const char* WATER_FS = R"(
in vec3 vWorld;
in vec2 vUV;

uniform sampler2D uNormalTex;
uniform int uHasNormal;
uniform int uWaterQuality;     // 0=LOW, 1=MEDIUM, 2=HIGH
uniform float uShoreZ;         // Seawall shoreline Z (112.0 on 6-district map, 64.0 legacy)
uniform vec3 uCamPos;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uSkyZenith;
uniform vec3 uSkyHorizon;
uniform vec3 uSkySunGlow;
uniform vec3 uFogColor;
uniform vec3 uFogSunColor;
uniform float uFogDensity;
uniform float uTime;

out vec4 fragColor;

vec3 safeNorm(vec3 v, vec3 fb) {
    float l2 = dot(v, v);
    return (l2 > 1e-8) ? (v * inversesqrt(l2)) : fb;
}

void main() {
    vec3 toCam = uCamPos - vWorld;
    float dist = sqrt(max(dot(toCam, toCam), 1e-8));
    vec3 V = toCam / dist;
    vec3 L = safeNorm(uSunDir, vec3(0.0, 1.0, 0.0));

    // Distance-attenuated wave normals (eliminates horizon shimmer & per-pixel wnoise!)
    float detailFade = 1.0 - smoothstep(140.0, 420.0, dist);
    vec3 N = vec3(0.0, 1.0, 0.0);
    float crest = 0.25;

    if (uHasNormal != 0) {
        vec2 uv1 = vWorld.xz * 0.052 + vec2(uTime * 0.022, uTime * 0.013);
        vec3 n1 = texture(uNormalTex, uv1).xyz * 2.0 - 1.0;
        if (uWaterQuality == 0) {
            // WATER_LOW: single scrolling normal map tap
            N = safeNorm(vec3(n1.x * 0.32 * detailFade, 1.0, n1.y * 0.32 * detailFade), vec3(0.0, 1.0, 0.0));
            crest = clamp(0.5 + n1.x * 0.6, 0.0, 1.0);
        } else {
            // WATER_MEDIUM / HIGH: dual counter-drifting scrolling normal layers
            vec2 uv2 = vWorld.xz * 0.115 + vec2(-uTime * 0.017, uTime * 0.026);
            vec3 n2 = texture(uNormalTex, uv2).xyz * 2.0 - 1.0;
            vec2 nXY = (n1.xy * 0.30 + n2.xy * 0.22) * detailFade;

            if (uWaterQuality >= 2 && dist < 110.0) {
                // WATER_HIGH: close-range analytic dual-sine swell slope
                float nearFade = 1.0 - smoothstep(55.0, 110.0, dist);
                float ph1 = dot(vWorld.xz, vec2(0.42, 0.28)) + uTime * 1.40;
                float ph2 = dot(vWorld.xz, vec2(-0.30, 0.54)) + uTime * 1.12;
                float sx = (cos(ph1) * 0.42 * 0.14 - cos(ph2) * 0.30 * 0.11) * nearFade;
                float sz = (cos(ph1) * 0.28 * 0.14 + cos(ph2) * 0.54 * 0.11) * nearFade;
                nXY += vec2(sx, sz);
                crest = clamp(0.35 + (sin(ph1) * 0.30 + sin(ph2) * 0.25) * nearFade + (n1.x + n2.y) * 0.35, 0.0, 1.0);
            } else {
                crest = clamp(0.42 + (n1.x + n2.y) * 0.42, 0.0, 1.0);
            }
            N = safeNorm(vec3(nXY.x, 1.0, nXY.y), vec3(0.0, 1.0, 0.0));
        }
    }

    // Physical Schlick Fresnel (F0 = 0.02, zero pow()!)
    float NdotV = max(dot(N, V), 0.001);
    float omv = 1.0 - NdotV;
    float omv2 = omv * omv;
    float fres = 0.02 + 0.98 * (omv2 * omv2 * omv);

    // Rich California Pacific cobalt-teal body + turquoise sunlit wave crests
    vec3 deepWater = vec3(0.007, 0.072, 0.178);
    vec3 shallowTint = vec3(0.015, 0.235, 0.315);
    float sunWrap = max(dot(N, L) * 0.5 + 0.5, 0.0);
    vec3 bodyCol = mix(deepWater, shallowTint, clamp(crest * 0.52 * sunWrap + 0.14, 0.0, 0.72));

    // Sky reflection biased toward rich coastal zenith blue
    vec3 R = reflect(-V, N);
    float rh = clamp(R.y, 0.0, 1.0);
    vec3 skyRefl = mix(uSkyHorizon * 0.62, uSkyZenith * 1.25, pow(max(rh, 1e-5), 0.38));
    float rl = max(dot(R, L), 0.0);
    skyRefl += uSkySunGlow * exp2(14.0 * (rl - 1.0)) * 0.30;

    // Sparkling GGX sun glints (Bug B fix: safeNorm(L + V)!)
    vec3 H = safeNorm(L + V, N);
    float NdotH = max(dot(N, H), 0.0);
    float NdotL = max(dot(N, L), 0.0);
    float rough = (uWaterQuality == 0) ? 0.11 : 0.068;
    float a2 = rough * rough * rough * rough;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    float D = a2 / max(3.14159265 * denom * denom, 1e-5);
    vec3 sunGlint = uSunColor * min(D * 0.105, 18.0) * NdotL * (0.35 + 0.65 * fres);

    float reflWeight = clamp(fres * 0.58, 0.06, 0.54);
    vec3 col = mix(bodyCol, skyRefl, reflWeight) + sunGlint;

    // Animated shoreline foam along seawall (zero procedural wnoise -> uses wave sin + crest!)
    if (uWaterQuality >= 1) {
        float shoreDist = abs(vWorld.z - uShoreZ);
        if (shoreDist < 6.0) {
            float waveEdge = 0.5 + 0.5 * sin(vWorld.x * 0.35 + uTime * 1.6 + crest * 4.2);
            float shoreFoam = smoothstep(5.5, 0.0, shoreDist) * smoothstep(0.28, 0.78, waveEdge * 0.65 + crest * 0.55);
            vec3 foamCol = vec3(0.75, 0.86, 0.92) * (0.35 + 0.075 * length(uSunColor));
            col = mix(col, foamCol, shoreFoam * 0.52);
        }
    }

    // Coastal ocean fog
    float fog = clamp(1.0 - exp(-dist * uFogDensity * 0.55), 0.0, 0.68);
    float sunDot = max(dot(-V, L), 0.0);
    float sd2 = sunDot * sunDot;
    float sd4 = sd2 * sd2;
    vec3 fogCol = mix(uFogColor, uFogSunColor, sd4 * sd4 * 0.42);
    col = mix(col, fogCol, fog);

    if (any(isnan(col)) || any(isinf(col))) col = fogCol;
    col = clamp(col, vec3(0.0), vec3(32.0));
    fragColor = vec4(col, 1.0);
}
)";

// ============================================================================
// 5. Projected Soft Contact Shadow under Skateboard & Skater
// ============================================================================
static const char* CONTACT_VS = R"(
layout(location=0) in vec3 aPos;
layout(location=2) in vec2 aUV;
uniform mat4 uMVP;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

static const char* CONTACT_FS = R"(
in vec2 vUV;
uniform float uOpacity;
uniform float uSoftness;
out vec4 fragColor;
void main() {
    vec2 d = vUV * 2.0 - 1.0;
    vec2 bd = vec2(max(abs(d.x) - 0.32, 0.0) / 0.52, d.y / 0.42);
    float rBoard = length(bd);
    float boardSh = 1.0 - smoothstep(0.35, 1.0 + uSoftness, rBoard);

    float rBody = length(d * vec2(1.05, 1.25));
    float bodySh = (1.0 - smoothstep(0.15, 1.0, rBody)) * 0.48;

    float a = clamp(max(boardSh, bodySh) * uOpacity, 0.0, 0.72);
    if (a < 0.005) discard;
    fragColor = vec4(0.02, 0.025, 0.04, a);
}
)";

// ============================================================================
// 6. Soft / Additive Point-Sprite Particles (dust, wax chips, sparks)
// ============================================================================
static const char* POINT_VS = R"(
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in float aSize;

uniform mat4 uVP;
uniform float uViewportH;

out vec4 vColor;

void main() {
    vec4 c = uVP * vec4(aPos, 1.0);
    gl_Position = c;
    float ps = aSize * uViewportH * 0.65 / max(c.w, 0.15);
    gl_PointSize = clamp(ps, 1.5, 96.0);
    vColor = aColor;
}
)";

static const char* POINT_FS = R"(
in vec4 vColor;
uniform float uCoreBoost;
out vec4 fragColor;
void main() {
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(d, d);
    if (r2 > 1.0) discard;
    float soft = 1.0 - r2;
    soft = soft * soft;
    float core = exp(-r2 * 5.0);
    vec3 col = clamp(vColor.rgb * (1.0 + core * uCoreBoost), vec3(0.0), vec3(16.0));
    fragColor = vec4(col, soft * vColor.a);
}
)";

// ============================================================================
// 7. Fullscreen Triangle + 5-Tap Karis NaN-Safe Dual-Kawase Bloom
// ============================================================================
static const char* FSQ_VS = R"(
layout(location=0) in vec2 aPos;
out vec2 vUV;
void main() {
    vUV = aPos * 0.5 + 0.5;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

// Single-fetch 5-tap Karis average + NaN/Inf armor (5 taps total instead of 10!)
static const char* BLOOM_PREFILTER_FS = R"(
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uTexelSize;
uniform float uThreshold;
uniform float uKnee;
out vec4 fragColor;

float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

vec3 safeHDR(vec3 c) {
    if (any(isnan(c)) || any(isinf(c))) return vec3(0.0);
    return clamp(c, vec3(0.0), vec3(32.0));
}

void main() {
    vec2 o = uTexelSize * 0.5;
    vec3 c0 = safeHDR(texture(uTex, vUV).rgb);
    vec3 c1 = safeHDR(texture(uTex, vUV + vec2(-o.x, -o.y)).rgb);
    vec3 c2 = safeHDR(texture(uTex, vUV + vec2( o.x, -o.y)).rgb);
    vec3 c3 = safeHDR(texture(uTex, vUV + vec2(-o.x,  o.y)).rgb);
    vec3 c4 = safeHDR(texture(uTex, vUV + vec2( o.x,  o.y)).rgb);

    float w0 = 2.0 / (1.0 + luma(c0));
    float w1 = 1.0 / (1.0 + luma(c1));
    float w2 = 1.0 / (1.0 + luma(c2));
    float w3 = 1.0 / (1.0 + luma(c3));
    float w4 = 1.0 / (1.0 + luma(c4));

    vec3 sum = c0 * w0 + c1 * w1 + c2 * w2 + c3 * w3 + c4 * w4;
    float wSum = w0 + w1 + w2 + w3 + w4;
    vec3 c = sum / max(wSum, 1e-4);

    float br = max(c.r, max(c.g, c.b));
    float rq = clamp(br - uThreshold + uKnee, 0.0, 2.0 * uKnee);
    rq = (rq * rq) / max(4.0 * uKnee, 1e-4);
    float contrib = max(rq, br - uThreshold) / max(br, 1e-4);
    vec3 outCol = clamp(c * contrib, vec3(0.0), vec3(16.0));
    fragColor = vec4(outCol, 1.0);
}
)";

// Dual-Kawase 5-tap Downsample (NaN-safe)
static const char* BLOOM_DOWN_FS = R"(
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uHalfPixel;
out vec4 fragColor;
void main() {
    vec3 sum = texture(uTex, vUV).rgb * 4.0;
    sum += texture(uTex, vUV - uHalfPixel).rgb;
    sum += texture(uTex, vUV + uHalfPixel).rgb;
    sum += texture(uTex, vUV + vec2(uHalfPixel.x, -uHalfPixel.y)).rgb;
    sum += texture(uTex, vUV - vec2(uHalfPixel.x, -uHalfPixel.y)).rgb;
    vec3 col = clamp(sum * 0.125, vec3(0.0), vec3(16.0));
    fragColor = vec4(col, 1.0);
}
)";

// Dual-Kawase 8-tap Tent Upsample (blended additively onto next finer mip)
static const char* BLOOM_UP_FS = R"(
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uHalfPixel;
uniform float uWeight;
out vec4 fragColor;
void main() {
    vec2 hp = uHalfPixel;
    vec3 sum = vec3(0.0);
    sum += texture(uTex, vUV + vec2(-hp.x * 2.0, 0.0)).rgb;
    sum += texture(uTex, vUV + vec2( hp.x * 2.0, 0.0)).rgb;
    sum += texture(uTex, vUV + vec2(0.0, -hp.y * 2.0)).rgb;
    sum += texture(uTex, vUV + vec2(0.0,  hp.y * 2.0)).rgb;
    sum += texture(uTex, vUV + vec2(-hp.x,  hp.y)).rgb * 2.0;
    sum += texture(uTex, vUV + vec2( hp.x,  hp.y)).rgb * 2.0;
    sum += texture(uTex, vUV + vec2(-hp.x, -hp.y)).rgb * 2.0;
    sum += texture(uTex, vUV + vec2( hp.x, -hp.y)).rgb * 2.0;
    vec3 col = clamp(sum * (uWeight / 12.0), vec3(0.0), vec3(16.0));
    fragColor = vec4(col, 1.0);
}
)";

// ============================================================================
// 8. Fused Single-Pass Post-FX -> Default Framebuffer (Zero m_postFbo!)
//    Combines VX1000 Fisheye (zero-border) + CA + Inline HDR-Luma FXAA +
//    Bloom + ACES Filmic + Skate 3 Color Grading + Vignette + Flash + sRGB Gamma.
// ============================================================================
static const char* POSTFX_FUSED_FS = R"(
in vec2 vUV;

uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform vec2 uSceneInvSize;
uniform int uFxaaEnabled;
uniform float uBloomAmt;
uniform float uDistort;
uniform float uChromatic;
uniform float uVignette;
uniform float uExposure;
uniform float uFlash;
uniform vec3 uGradeShadows;
uniform vec3 uGradeHighlights;

out vec4 fragColor;

vec3 safeHDR(vec3 c) {
    if (any(isnan(c)) || any(isinf(c))) return vec3(0.0);
    return clamp(c, vec3(0.0), vec3(32.0));
}

float tmLuma(vec3 hdr) {
    float l = dot(hdr * uExposure, vec3(0.299, 0.587, 0.114));
    return l / (1.0 + max(l, 0.0));
}

vec3 acesFilmic(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / max(x * (c * x + d) + e, vec3(1e-5)), 0.0, 1.0);
}

vec2 barrelUV(vec2 ndc, float k, float invCornerScale) {
    float r2 = dot(ndc, ndc);
    vec2 warped = ndc * invCornerScale * (1.0 + k * r2 + k * 0.25 * r2 * r2);
    return clamp(warped * 0.5 + 0.5, vec2(0.0005), vec2(0.9995));
}

void main() {
    vec2 ndc = vUV * 2.0 - 1.0;
    float r2 = dot(ndc, ndc);

    vec2 uvG = vUV;
    vec2 uvR = vUV;
    vec2 uvB = vUV;
    bool hasWarp = (uDistort > 1e-4 || uChromatic > 1e-4);
    if (hasWarp) {
        // Exact edge-to-edge coverage at corners (|ndc|=(1,1), r^2=2): ZERO black borders!
        float kMax = uDistort + uChromatic;
        float invCornerScale = 1.0 / (1.0 + 3.0 * kMax);
        uvG = barrelUV(ndc, uDistort, invCornerScale);
        if (uChromatic > 1e-4) {
            uvR = barrelUV(ndc, uDistort + uChromatic, invCornerScale);
            uvB = barrelUV(ndc, max(0.0, uDistort - uChromatic), invCornerScale);
        } else {
            uvR = uvG;
            uvB = uvG;
        }
    }

    vec3 hdr = safeHDR(texture(uScene, uvG).rgb);

    // Inline single-pass HDR-luma FXAA (early-outs on ~85% of flat pixels, zero extra FBO!)
    if (uFxaaEnabled != 0) {
        vec2 px = uSceneInvSize;
        float lumaM  = tmLuma(hdr);
        float lumaNW = tmLuma(safeHDR(texture(uScene, uvG + vec2(-px.x, -px.y)).rgb));
        float lumaNE = tmLuma(safeHDR(texture(uScene, uvG + vec2( px.x, -px.y)).rgb));
        float lumaSW = tmLuma(safeHDR(texture(uScene, uvG + vec2(-px.x,  px.y)).rgb));
        float lumaSE = tmLuma(safeHDR(texture(uScene, uvG + vec2( px.x,  px.y)).rgb));

        float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
        float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
        float range = lumaMax - lumaMin;

        if (range >= max(0.032, lumaMax * 0.125)) {
            vec2 dir;
            dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
            dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));

            float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.03125, 1.0 / 128.0);
            float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
            dir = clamp(dir * rcpDirMin, vec2(-6.0), vec2(6.0)) * px;

            vec3 rgbA = 0.5 * (
                safeHDR(texture(uScene, uvG + dir * (1.0 / 3.0 - 0.5)).rgb) +
                safeHDR(texture(uScene, uvG + dir * (2.0 / 3.0 - 0.5)).rgb)
            );
            vec3 rgbB = rgbA * 0.5 + 0.25 * (
                safeHDR(texture(uScene, uvG - dir * 0.5).rgb) +
                safeHDR(texture(uScene, uvG + dir * 0.5).rgb)
            );
            float lumaB = tmLuma(rgbB);
            hdr = (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
        }
    }

    // Subtle VX1000 radial chromatic aberration (only when enabled)
    if (uChromatic > 1e-4) {
        float rC = safeHDR(texture(uScene, uvR).rgb).r;
        float bC = safeHDR(texture(uScene, uvB).rgb).b;
        hdr.r = mix(hdr.r, rC, 0.80);
        hdr.b = mix(hdr.b, bC, 0.80);
    }

    // Add sanitized HDR bloom
    if (uBloomAmt > 1e-4) {
        vec3 bloom = safeHDR(texture(uBloom, uvG).rgb);
        hdr += bloom * uBloomAmt;
    }

    // Exposure + ACES Filmic tone mapping
    vec3 col = acesFilmic(max(hdr * uExposure, vec3(0.0)));

    // Skate 3 warm highlights / cool shadows color grading + vibrance
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    vec3 grade = mix(uGradeShadows, uGradeHighlights, smoothstep(0.12, 0.85, lum));
    col *= grade;
    col = mix(vec3(lum), col, 1.08);
    col = clamp(col, 0.0, 1.0);

    // Speed-scaled subtle VX1000 vignette
    if (uVignette > 1e-4) {
        float vg = 1.0 - uVignette * smoothstep(0.35, 1.75, r2);
        col *= clamp(vg, 0.0, 1.0);
    }

    // Impact / teleport white flash
    if (uFlash > 1e-4) {
        col = mix(col, vec3(1.0), clamp(uFlash, 0.0, 0.85));
    }

    // Linear -> sRGB gamma 2.2 (strictly positive base -> ZERO NaN!)
    vec3 srgb = pow(max(col, vec3(1e-5)), vec3(1.0 / 2.2));
    fragColor = vec4(clamp(srgb, 0.0, 1.0), 1.0);
}
)";
