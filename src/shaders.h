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
uniform vec2 uWind;             // time, strength (0 for everything but foliage)

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec4 vTangent;
out vec4 vShadow0;
out vec4 vShadow1;

void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    vec3 sway = vec3(0.0);
    if (uWind.y > 0.0) {
        float phase = dot(w.xz, vec2(0.31, 0.23)), gust = 0.55 + 0.45 * sin(uWind.x * 0.37 + phase * 0.25);
        float slow = sin(uWind.x * 1.25 + phase) * 0.042, quick = sin(uWind.x * 4.9 + w.x * 3.3 + w.y * 2.7 + w.z * 2.9) * 0.013;
        sway = vec3(slow + quick, quick * 0.6, slow * 0.55 - quick) * gust * uWind.y;
        w.xyz += sway;
    }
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

    gl_Position = uMVP * vec4(aPos + sway, 1.0);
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
uniform int uGrain;            // -1 moving things, 0 static, 1 road, 2 plain asphalt, 3 skin, 4 clear glass, 5 foliage, 6 horizon, 7 lawn, 8 car, 9 sand
uniform float uWorldScale;     // > 0: laid out in world space, tiles per metre
uniform sampler2D uRoadC;
uniform sampler2D uRoadN;
uniform sampler2D uRoadO;
uniform sampler2D uWear;       // sealant and patches, cracks, stains: 16 m of street, see make_surfaces.py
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

float vhash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}
float vnoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(vhash(i), vhash(i + vec2(1.0, 0.0)), f.x),
               mix(vhash(i + vec2(0.0, 1.0)), vhash(i + vec2(1.0, 1.0)), f.x), f.y);
}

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

vec3 perturbNormal(vec3 geoN, vec3 mapN, float strength, vec2 uv, vec3 worldT, vec3 worldB) {
    mapN = mapN * 2.0 - 1.0;
    mapN.xy *= strength;
    mapN = safeNorm(mapN, vec3(0.0, 0.0, 1.0));
    if (uWorldScale > 0.0) return safeNorm(worldT * mapN.x + worldB * mapN.y + geoN * mapN.z, geoN);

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
    // Surfaces of the city are laid out in world space, so a brick is a brick everywhere: seen from
    // above on the ground, along the wall on walls. Explicit gradients keep the seams clean.
    vec2 uv = vUV, gx = dFdx(vUV), gy = dFdy(vUV);
    vec3 dx = dFdx(vWorld), dy = dFdy(vWorld), worldT = vec3(1.0, 0.0, 0.0), worldB = vec3(0.0, 1.0, 0.0);
    if (uWorldScale > 0.0) {
        vec3 flatN = cross(dx, dy);
        flatN = dot(flatN, flatN) > 1e-14 ? normalize(flatN) : normalize(vNormal);
        if (dot(flatN, vNormal) < 0.0) flatN = -flatN;
        if (abs(flatN.y) > 0.62) { worldT = vec3(1.0, 0.0, 0.0); worldB = vec3(0.0, 0.0, -1.0); }
        else {
            worldT = cross(vec3(0.0, 1.0, 0.0), flatN);
            worldT = dot(worldT, worldT) > 1e-6 ? normalize(worldT) : vec3(1.0, 0.0, 0.0);
            if (abs(worldT.x) > 0.985) worldT = vec3(sign(worldT.x), 0.0, 0.0);
            else if (abs(worldT.z) > 0.985) worldT = vec3(0.0, 0.0, sign(worldT.z));
            worldB = vec3(0.0, 1.0, 0.0);
        }
        uv = vec2(dot(vWorld, worldT), dot(vWorld, worldB)) * uWorldScale;
        gx = vec2(dot(dx, worldT), dot(dx, worldB)) * uWorldScale;
        gy = vec2(dot(dy, worldT), dot(dy, worldB)) * uWorldScale;
    }
    vec4 texSample = (uHasAlbedo != 0) ? textureGrad(uAlbedoTex, uv, gx, gy) : vec4(1.0);
    float alpha = texSample.a * uAlpha;
    if (uAlphaCutout != 0 && alpha < 0.45) discard;
    float paint = 0.0;
    vec2 roadUV = vWorld.xz * vec2(1.0, -1.0) * 0.476;
    if (uGrain == 1) {
        // Markings come from the road picture, everything between them is real asphalt. Paint is a
        // wide bright area, a pale stone is bright only for itself, and paint wears off the stones.
        vec3 soft = texture(uAlbedoTex, vUV, 3.2).rgb, road = texture(uRoadC, roadUV).rgb;
        paint = smoothstep(0.36, 0.52, texSample.r) * smoothstep(0.15, 0.26, soft.r) * smoothstep(0.02, 0.075, road.r + 0.02);
        texSample.rgb = mix(road * 1.85, texSample.rgb * (0.72 + 3.2 * road.r), paint);
    }

    // Albedo textures are uploaded as GL_SRGB8_ALPHA8 (hardware linear decode = 0 ALU!).
    // Vertex tint * uColor uses fast sRGB->linear square (zero pow() ALU & zero NaN).
    vec3 tintSrgb = max(vColor.rgb * uColor, vec3(0.0));
    // On cars only the paint takes the colour, the blue channel of the relief says where it is
    float lacquer = uGrain == 8 ? smoothstep(0.35, 0.65, texture(uNormalTex, vUV).b) : 0.0;
    if (uGrain == 8) tintSrgb = mix(vec3(1.0), tintSrgb, lacquer);
    vec3 albedo = max(texSample.rgb, vec3(0.0)) * (tintSrgb * tintSrgb);

    vec3 toCam = uCamPos - vWorld;
    float dist2 = dot(toCam, toCam);
    float dist = sqrt(max(dist2, 1e-8));
    vec3 V = toCam / dist;
    vec3 Lsun = safeNorm(uSunDir, vec3(0.0, 1.0, 0.0));

    // Precompute atmospheric fog terms (zero pow()!)
    float hFac = exp(-max(vWorld.y + 1.0, 0.0) * uFogHeightFalloff);
    float fog = clamp((1.0 - exp(-max(dist - 25.0, 0.0) * uFogDensity)) * mix(0.42, 1.0, hFac), 0.0, 0.80);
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
    // Cutout cards (foliage) carry transferred canopy normals: keep them on back faces too
    if (!gl_FrontFacing && uAlphaCutout == 0) geoN = -geoN;
    vec3 N = geoN;
    if (uUseNormalMaps != 0 && uGrain == 1) {
        vec3 r = texture(uRoadN, roadUV).xyz * 2.0 - 1.0;
        N = safeNorm(geoN + vec3(r.x, 0.0, -r.y) * mix(0.9, 0.55, paint), geoN);
    } else if (uUseNormalMaps != 0 && uHasNormal != 0 && uNormalStrength > 0.001) {
        vec3 bump = textureGrad(uNormalTex, uv, gx, gy).xyz;
        if (uGrain == 8) { vec2 q = bump.xy * 2.0 - 1.0; bump.z = sqrt(max(1.0 - dot(q, q), 0.0)) * 0.5 + 0.5; }
        N = perturbNormal(geoN, bump, uNormalStrength, uv, worldT, worldB);
    }

    float ao = clamp(vColor.a, 0.0, 1.0);
    float rough = clamp(uRoughness, 0.05, 1.0);
    float metal = clamp(uMetallic, 0.0, 1.0);
    if (uHasOrm != 0) {
        vec3 orm = uGrain == 1 ? texture(uRoadO, roadUV).rgb : textureGrad(uOrmTex, uv, gx, gy).rgb;
        if (uGrain == 1) orm.g = mix(orm.g, 0.62, paint);
        ao *= orm.r;
        rough = clamp(orm.g, 0.05, 1.0);
        metal = clamp(orm.b, 0.0, 1.0);
    }

    // Weathering in world space: breaks up the tiling of big mineral surfaces with patches,
    // stains and streaks (rain runs down walls, dirt collects flat on the ground)
    if (uGrain == 7) { // no lawn is one colour: dry spots, clover, worn earth
        vec2 p = vWorld.xz;
        float a = vnoise(p * 0.031 + 3.7), b = vnoise(p * 0.14 + 9.1), c = vnoise(p * 0.75), near = 1.0 - smoothstep(60.0, 220.0, dist) * 0.5;
        float dry = smoothstep(0.42, 0.78, a * 0.62 + b * 0.38 + (c - 0.5) * 0.14);
        albedo *= mix(vec3(0.80, 0.92, 0.80), vec3(1.62, 1.30, 1.02), dry) * (0.80 + 0.40 * b) * (1.0 + (c - 0.5) * 0.30 * near);
        float bare = smoothstep(0.70, 0.86, b * 0.55 + c * 0.30 + a * 0.25);
        albedo = mix(albedo, vec3(0.150, 0.112, 0.074) * (0.7 + 0.6 * c), bare * 0.75);
    }
    if (uGrain >= 0 && uGrain < 3 && rough > 0.55 && metal < 0.2 && uAlphaCutout == 0 && uHasAlbedo != 0) {
        float up = abs(geoN.y);
        vec2 wp = (up > 0.55) ? vWorld.xz : vec2(vWorld.x + vWorld.z, vWorld.y * 0.32);
        float big = vnoise(wp * 0.11) * 0.60 + vnoise(wp * 0.37 + 11.7) * 0.40;
        float mid = vnoise(wp * 1.35 + 5.1);
        float amt = 1.0 - smoothstep(120.0, 320.0, dist);
        float w = (big - 0.5) * 0.44 + (mid - 0.5) * 0.12;
        float stain = smoothstep(0.66, 0.84, vnoise(wp * 0.62 + 31.0)) * smoothstep(0.35, 0.75, mid);
        albedo *= clamp(1.0 + w * amt - stain * 0.20 * amt, 0.55, 1.30);
        rough = clamp(rough - stain * 0.16 + (big - 0.5) * 0.10, 0.05, 1.0);
        if (up > 0.80 && (uWorldScale > 0.0 || uGrain == 1)) {
            // Traces of use. Where they show at all changes over tens of metres, so the picture never repeats visibly
            vec2 p = vWorld.xz * 0.0625;
            vec3 tr = textureGrad(uWear, p, dx.xz * 0.0625, dy.xz * 0.0625).rgb;
            float street = uGrain > 0 ? 1.0 : 0.0;
            float here = smoothstep(0.36, 0.52, vnoise(vWorld.xz * 0.043 + 2.3)), there = smoothstep(0.34, 0.56, vnoise(vWorld.xz * 0.057 + 17.0));
            float tar = smoothstep(0.50, 0.80, tr.r) * street * here, patched = smoothstep(0.12, 0.30, tr.r) * street * here;
            float crack = tr.g * mix(0.42, 1.0, street) * there, spot = tr.b > 0.01 ? (tr.b - 0.5) * 2.0 : 0.0;
            albedo *= (1.0 - 0.26 * patched) * (1.0 - 0.62 * crack) * clamp(1.0 + spot * mix(0.75, 1.05, street) * mix(0.55, 1.0, there), 0.3, 1.2);
            albedo = mix(albedo, vec3(0.0125), tar * 0.86);
            rough = mix(rough, 0.56, tar);
            N = normalize(mix(N, geoN, tar * 0.75));
        }
    }

    if (uGrain == 9) { // sand: trampled above, dark and smooth where the last wave has been
        vec2 p = vWorld.xz;
        float a = vnoise(p * 0.045 + 1.9), b = vnoise(p * 0.31 + 7.3), y = vWorld.y + 0.65;
        float wet = 1.0 - smoothstep(0.16, 0.46, y + (b - 0.5) * 0.10), damp = 1.0 - smoothstep(0.42, 0.66, y + (a - 0.5) * 0.16);
        albedo *= (0.88 + 0.26 * a) * (0.94 + 0.12 * b);
        albedo *= mix(vec3(1.0), vec3(0.80, 0.77, 0.73), damp) * mix(vec3(1.0), vec3(0.68, 0.66, 0.65), wet);
        N = normalize(mix(N, geoN, damp * 0.45 + wet * 0.42));
        rough = mix(rough, 0.20, wet);
    }
    vec3 F0 = mix(vec3(0.04 + 0.035 * lacquer), albedo, metal);

    // 1. Directional Sun Light + Quality-Tiered HW CSM Shadows
    float geoNdotL = max(dot(geoN, Lsun), 0.0);
    float sh = computeShadowCSM(geoNdotL);
    vec3 Lo = (sh > 0.001)
            ? (evalDirectLight(N, V, Lsun, uSunColor, albedo, F0, rough, metal) * sh)
            : vec3(0.0);

    if (uGrain == 3) { // light bleeding round the terminator, red first
        float wrap = clamp((dot(geoN, Lsun) + 0.42) / 1.42, 0.0, 1.0) - max(dot(geoN, Lsun), 0.0);
        Lo += albedo * uSunColor * vec3(0.30, 0.095, 0.055) * wrap * mix(0.35, 1.0, sh);
    }

    if (uGrain == 5) { // sun through the leaves, strongest when you look towards it
        float through = 0.55 * max(dot(-geoN, Lsun), 0.0) + 0.20 + 0.75 * pow(max(dot(-V, Lsun), 0.0), 5.0);
        Lo += albedo * vec3(1.10, 1.18, 0.42) * uSunColor * (through * 0.30 * sh * mix(0.45, 1.0, vColor.a));
    }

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
    // Sunlit ground and walls throw warm light back into the shade, most of it from below
    hemiIrr += uSunColor * vec3(0.060, 0.053, 0.044) * (1.0 - 0.45 * N.y);
    vec3 diffIBL = kD_ibl * albedo * hemiIrr * 0.80;

    vec3 R = reflect(-V, N);
    vec3 envSpec = sampleAnalyticalEnv(R, Lsun, rough);
    float specEnergy = mix(1.0, 0.25, rough * rough);
    vec3 specIBL = envSpec * F_ibl * specEnergy * mix(0.45, 1.0, sh);

    if (uGrain == -1 || uGrain == 3) {
        // People stay readable against the light: soft fill from the camera side, sun along the outline
        float facing = clamp(dot(N, V) * 0.6 + 0.4, 0.0, 1.0), against = max(dot(-V, Lsun), 0.0);
        diffIBL += kD_ibl * albedo * (uSkyHorizon * 0.34 + uSunColor * 0.045) * facing * (0.55 + 0.75 * against);
        Lo += (albedo * 0.7 + 0.03) * uSunColor * (pow(1.0 - NdotV, 3.0) * smoothstep(0.1, 0.9, against) * 0.42 * mix(0.25, 1.0, sh));
    }
    vec3 ambient = (diffIBL + specIBL) * ao;
    vec3 col = ambient + Lo + albedo * uEmissive;

    // 4. Coastal Atmospheric Fog + NaN/Inf HDR Armor [0, 32]
    col = mix(col, fogCol, fog);
    if (any(isnan(col)) || any(isinf(col))) col = fogCol;
    col = clamp(col, vec3(0.0), vec3(32.0));

    if (uGrain == 4) { // clear pane: reflections cover what lies behind, more so at grazing angles
        float glance = pow(1.0 - NdotV, 4.0);
        alpha = clamp(uAlpha + 0.75 * glance + dot(Lo, vec3(0.25)), 0.0, 1.0);
        col = mix(col, envSpec * 0.75, 0.55);
    }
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
uniform sampler2D uShore;
uniform int uHasShore;

out vec3 vWorld;
out vec2 vUV;

void main() {
    vec4 w = uModel * vec4(aPos, 1.0);
    float swell = sin(w.x * 0.09 + uTime * 0.85) * 0.06
                + cos(w.z * 0.07 - uTime * 0.65) * 0.05;
    if (uHasShore != 0) {   // calm over the sand, or the coarse mesh would cut a jagged edge into the beach
        vec2 s = textureLod(uShore, w.xz / 960.0 + 0.5, 0.0).rg;
        swell *= mix(1.0, smoothstep(0.35, 0.95, s.r), s.g);
    }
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
uniform sampler2D uShore;      // see shore.h: distance to the waterline, sand
uniform int uHasShore;
uniform vec4 uWake[6];         // boats under way: x, z, heading, speed
uniform int uWakes;
uniform vec4 uSplash;          // somebody fell in: x, z, age, force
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

    // Distance to the waterline and whether it is sand; outside the map there is only open sea
    vec2 su = vWorld.xz / 960.0 + 0.5;
    vec4 sm = (uHasShore != 0 && su.x > 0.0 && su.x < 1.0 && su.y > 0.0 && su.y < 1.0) ? texture(uShore, su) : vec4(1.0, 0.0, 0.0, 0.0);
    float off = sm.x * 32.0, sandy = sm.y;
    float ripple = 0.5, broad = 0.5;
    if (uHasNormal != 0) {
        ripple = texture(uNormalTex, vWorld.xz * 0.21 + vec2(uTime * 0.021, -uTime * 0.017)).x;
        broad = texture(uNormalTex, vWorld.xz * 0.0031 + vec2(uTime * 0.0006, 0.0)).y;
    }

    // Body: deep blue outside, turquoise over the sand bank, green and dark along the walls. The pattern
    // of the waves only shows close by, further out wind draws broad matt and dark fields
    vec3 deepWater = mix(vec3(0.006, 0.058, 0.140), vec3(0.010, 0.088, 0.185), smoothstep(0.32, 0.68, broad));
    vec3 shallowTint = vec3(0.015, 0.215, 0.290);
    float sunWrap = max(dot(N, L) * 0.5 + 0.5, 0.0);
    float close = 1.0 - smoothstep(30.0, 170.0, dist);
    vec3 bodyCol = mix(deepWater, shallowTint, clamp((mix(0.30, crest, close * 0.8 + 0.1)) * 0.46 * sunWrap + 0.10, 0.0, 0.72));
    float bank = sm.a * exp(-off * 0.135), film = sandy * exp(-off * 0.95);
    bodyCol = mix(bodyCol, vec3(0.040, 0.330, 0.335) * (0.75 + 0.5 * sunWrap) * (0.88 + 0.24 * crest), bank * 0.86);
    bodyCol = mix(bodyCol, vec3(0.330, 0.330, 0.235), film * 0.72);
    bodyCol = mix(bodyCol, vec3(0.012, 0.072, 0.075), (1.0 - sm.a) * exp(-off * 0.55) * 0.75);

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

    // Foam: rollers that break on the beach and run out, a restless line along walls, posts and hulls
    if (off < 24.0) {
        vec3 foamCol = vec3(0.80, 0.87, 0.90) * (0.30 + 0.085 * length(uSunColor));
        float along = texture(uNormalTex, vWorld.xz * 0.013).x * 7.0, lace = smoothstep(0.38, 0.62, ripple * 0.62 + crest * 0.38);
        float roll = off * 0.62 + uTime * 0.72 + along, set = fract(roll / 6.2832);
        float breaker = smoothstep(0.62, 0.93, set) * smoothstep(1.0, 0.95, set) * smoothstep(17.0, 5.0, off) * smoothstep(0.0, 1.2, off);
        float wash = smoothstep(2.6 + 0.9 * sin(uTime * 0.55 + along * 1.3), 0.0, off);
        float beach = clamp(breaker * (0.45 + 0.75 * lace) + wash * (0.30 + 0.70 * lace), 0.0, 1.0) * mix(sandy, sm.a, smoothstep(1.0, 4.0, off));
        float wall = smoothstep(0.85 + 0.30 * sin(uTime * 0.9 + along * 2.0), 0.0, off) * (0.25 + 0.75 * lace) * (1.0 - sandy);
        col = mix(col, foamCol, clamp(beach * 0.88 + wall * 0.62, 0.0, 0.92) * (1.0 - smoothstep(160.0, 420.0, dist) * 0.6));
    }

    if (uSplash.z < 4.0) {      // boiling middle, a ring that runs out
        float r = length(vWorld.xz - uSplash.xy), age = uSplash.z, lace3 = smoothstep(0.25, 0.70, ripple * 0.75 + crest * 0.25);
        float ring = smoothstep(0.20 + age * 0.22, 0.0, abs(r - 0.5 - age * 1.9)) * exp(-age * 1.1), boil = smoothstep(0.9 + age * 0.7, 0.2, r) * exp(-age * 0.85);
        col = mix(col, vec3(0.80, 0.87, 0.90) * (0.30 + 0.085 * length(uSunColor)), clamp((ring * (0.15 + 0.75 * lace3) + boil * (0.45 + 0.75 * lace3)) * uSplash.w, 0.0, 0.92));
    }
    for (int i = 0; i < uWakes; i++) {      // bow wave spreading to both sides, churned water behind the stern
        vec2 d = vWorld.xz - uWake[i].xy, dir = vec2(cos(uWake[i].z), sin(uWake[i].z));
        float back = 5.0 - dot(d, dir), side = abs(d.x * dir.y - d.y * dir.x), sp = uWake[i].w, reach = 9.0 + sp * 7.0;
        if (back < 0.0 || back > reach || side > 22.0) continue;
        float fade = 1.0 - back / reach, lace2 = smoothstep(0.30, 0.70, ripple * 0.7 + crest * 0.3);
        float arm = smoothstep(0.55 + back * 0.05, 0.0, abs(side - 0.35 - back * 0.30)) * fade * fade;
        float churn = smoothstep(1.3 + back * 0.03, 0.2, side) * smoothstep(6.0, 10.0, back) * fade * min(sp / 5.0, 1.0);
        col = mix(col, vec3(0.80, 0.87, 0.90) * (0.30 + 0.085 * length(uSunColor)), clamp((arm + churn) * (0.35 + 0.65 * lace2), 0.0, 0.85));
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
    // On sand the last metre is a film that runs up and drains away
    float edge = sm.z > 0.5 ? -off : off;
    fragColor = vec4(col, mix(1.0, smoothstep(0.75, 2.7, edge + 0.55 * sin(uTime * 0.55 + vWorld.x * 0.11) + 0.8 * (ripple - 0.5)), sandy * (1.0 - smoothstep(2.6, 3.6, -edge))));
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
// 6. Soft Volumetric Dust Plumes & Streaked Glowing Metal Grind Sparks
// ============================================================================
static const char* POINT_VS = R"(
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in float aSize;

uniform mat4 uVP;
uniform float uViewportH;

out vec4 vColor;
out float vAngle;

void main() {
    vec4 c = uVP * vec4(aPos, 1.0);
    gl_Position = c;
    float ps = aSize * uViewportH * 0.68 / max(c.w, 0.15);
    gl_PointSize = clamp(ps, 2.0, 108.0);
    vColor = aColor;
    // Deterministic per-particle orientation angle for spark streaks & soft dust lobes
    vAngle = fract(sin(dot(aPos, vec3(12.9898, 78.233, 37.719))) * 43758.5453) * 6.2831853;
}
)";

static const char* POINT_FS = R"(
in vec4 vColor;
in float vAngle;
uniform float uCoreBoost;
out vec4 fragColor;
void main() {
    vec2 d = gl_PointCoord * 2.0 - 1.0;
    float r2 = dot(d, d);
    if (r2 > 1.0) discard;

    float ca = cos(vAngle);
    float sa = sin(vAngle);
    vec2 rd = vec2(d.x * ca - d.y * sa, d.x * sa + d.y * ca);

    if (uCoreBoost > 0.5) {
        // Anisotropic streaked incandescent metal grind sparks (blooms cleanly!)
        vec2 sd = vec2(rd.x * 0.52, rd.y * 2.55);
        float sr2 = dot(sd, sd);
        float streak = exp(-sr2 * 3.8);
        float halo = (1.0 - r2) * (1.0 - r2) * 0.35;
        float core = exp(-sr2 * 13.0);
        float intensity = clamp(streak + halo, 0.0, 1.0);
        vec3 hotCore = mix(vColor.rgb, vec3(1.0, 0.96, 0.84), clamp(core * 0.85, 0.0, 1.0));
        vec3 col = clamp(hotCore * (1.15 + core * uCoreBoost), vec3(0.0), vec3(20.0));
        fragColor = vec4(col, intensity * vColor.a);
    } else {
        // Soft billowing sunlit dust & powerslide smoke puffs
        float aPuff = (r2 > 1e-5) ? atan(rd.y, rd.x) : 0.0;
        float puff = 0.84 + 0.16 * sin(aPuff * 3.0 + vAngle * 2.0) * smoothstep(0.15, 0.85, r2);
        float soft = max(0.0, 1.0 - r2 / max(puff * puff, 0.25));
        soft = soft * soft;
        float topLight = mix(0.84, 1.14, clamp(-d.y * 0.5 + 0.5, 0.0, 1.0));
        vec3 col = clamp(vColor.rgb * topLight, vec3(0.0), vec3(8.0));
        fragColor = vec4(col, soft * vColor.a);
    }
}
)";

// ============================================================================
// 6b. Dynamic World Decals (Skid Marks, Silvery Grind Scrapes & Wet Puddles)
// ============================================================================
static const char* DECAL_VS = R"(
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
layout(location=3) in vec4 aColor;
layout(location=4) in vec2 aMeta; // x = kind (0=skid, 1=grind, 2=puddle), y = age

uniform mat4 uVP;

out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec2 vMeta;

void main() {
    vWorld  = aPos;
    vNormal = aNormal;
    vUV     = aUV;
    vColor  = aColor;
    vMeta   = aMeta;
    gl_Position = uVP * vec4(aPos, 1.0);
}
)";

static const char* DECAL_FS = R"(
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
in vec2 vMeta;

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
    vec2 p = vUV * 2.0 - 1.0;
    int kind = int(vMeta.x + 0.5);

    vec3 toCam = uCamPos - vWorld;
    float dist = sqrt(max(dot(toCam, toCam), 1e-8));
    vec3 V = toCam / dist;
    vec3 L = safeNorm(uSunDir, vec3(0.0, 1.0, 0.0));
    vec3 N = safeNorm(vNormal, vec3(0.0, 1.0, 0.0));

    // Coastal atmospheric fog (matches LIT_FS)
    float fog = clamp(1.0 - exp(-dist * uFogDensity), 0.0, 0.85);
    float sunDot = max(dot(-V, L), 0.0);
    float sd2 = sunDot * sunDot;
    vec3 fogCol = mix(uFogColor, uFogSunColor, sd2 * sd2 * sd2 * 0.50);

    if (kind == 0) {
        // Persistent black urethane powerslide skid marks (dual parallel wheel tracks)
        float endFade = 1.0 - smoothstep(0.55, 1.0, abs(p.y));
        float tl = (p.x + 0.44) * 4.8;
        float tr = (p.x - 0.44) * 4.8;
        float trackL = exp(-(tl * tl));
        float trackR = exp(-(tr * tr));
        float grain = 0.72 + 0.28 * sin(vWorld.x * 19.0 + vWorld.z * 23.0 + p.y * 14.0);
        float mask = max(trackL, trackR) * endFade * grain;
        float alpha = clamp(mask * vColor.a * 0.78, 0.0, 0.82);
        if (alpha < 0.015) discard;
        vec3 baseCol = max(vColor.rgb * vColor.rgb, vec3(0.0)) * vec3(0.06, 0.058, 0.062);
        vec3 col = mix(baseCol, fogCol, fog);
        fragColor = vec4(clamp(col, vec3(0.0), vec3(8.0)), alpha);
        return;
    }

    if (kind == 1) {
        // Silvery-wax aluminum grind scrapes on ledges, curbs & rails
        float endFade = 1.0 - smoothstep(0.50, 1.0, abs(p.y));
        float widthMask = 1.0 - smoothstep(0.20, 0.96, abs(p.x));
        float scratch = 0.58 + 0.42 * sin(p.x * 26.0 + vWorld.x * 11.0 + vWorld.z * 9.0);
        float mask = widthMask * endFade * scratch;
        float alpha = clamp(mask * vColor.a * 0.74, 0.0, 0.84);
        if (alpha < 0.015) discard;

        vec3 H = safeNorm(L + V, N);
        float NdotH = max(dot(N, H), 0.0);
        float NdotL = max(dot(N, L), 0.0);
        float spec = exp2(42.0 * (NdotH - 1.0)) * NdotL;
        vec3 silver = max(vColor.rgb * vColor.rgb, vec3(0.0)) * vec3(0.52, 0.55, 0.60);
        vec3 col = silver * (0.35 + 0.65 * NdotL) + uSunColor * spec * 0.55;
        col = mix(col, fogCol, fog);
        fragColor = vec4(clamp(col, vec3(0.0), vec3(16.0)), alpha);
        return;
    }

    // kind == 2: Reflective coastal / fountain wet puddles (organic contour + sky-mirror Fresnel + ripple)
    float p2 = dot(p, p);
    float ang = (p2 > 1e-5) ? atan(p.y, p.x) : 0.0;
    float seed = dot(floor(vWorld.xz * 0.25), vec2(1.7, 2.9));
    float contour = 0.76
                  + 0.13 * sin(ang * 2.0 + seed)
                  + 0.07 * cos(ang * 3.0 - seed * 1.4)
                  + 0.04 * sin(ang * 5.0 + seed * 0.7);
    float r = length(p) / max(contour, 0.35);
    if (r > 1.08) discard;

    // Damp darkened concrete rim immediately outside puddle water meniscus
    float wetRim = (1.0 - smoothstep(0.84, 1.08, r)) * smoothstep(0.68, 0.94, r);
    float waterMask = 1.0 - smoothstep(0.76, 0.95, r);

    // Subtle wind-driven capillary ripples across puddle surface
    float ph1 = vWorld.x * 6.5 + vWorld.z * 4.2 + uTime * 2.1;
    float ph2 = -vWorld.x * 4.8 + vWorld.z * 7.1 - uTime * 1.6;
    vec3 rippleN = safeNorm(
        N + vec3(cos(ph1) * 0.016 - cos(ph2) * 0.012, 0.0, sin(ph1) * 0.014 + sin(ph2) * 0.015) * waterMask,
        N
    );

    float NdotV = max(dot(rippleN, V), 0.001);
    float omv = 1.0 - NdotV;
    float omv2 = omv * omv;
    float fres = 0.03 + 0.97 * (omv2 * omv2 * omv);

    // Crisp sky-mirror reflection + sun specular sparkle
    vec3 R = reflect(-V, rippleN);
    float rh = clamp(R.y, 0.0, 1.0);
    vec3 skyRefl = mix(uSkyHorizon * 0.95, uSkyZenith * 1.35, pow(max(rh, 1e-5), 0.42));
    float rl = max(dot(R, L), 0.0);
    skyRefl += uSkySunGlow * exp2(16.0 * (rl - 1.0)) * 0.42;

    vec3 H = safeNorm(L + V, rippleN);
    float NdotH = max(dot(rippleN, H), 0.0);
    float NdotL = max(dot(rippleN, L), 0.0);
    vec3 glint = uSunColor * exp2(180.0 * (NdotH - 1.0)) * 0.72 * NdotL;

    vec3 wetBase = vec3(0.035, 0.042, 0.052);
    vec3 puddleCol = mix(wetBase, skyRefl, clamp(fres * 1.15 + 0.14, 0.14, 0.94)) + glint;
    vec3 rimCol = vec3(0.04, 0.045, 0.052);

    vec3 col = mix(rimCol, puddleCol, waterMask);
    col = mix(col, fogCol, fog);
    if (any(isnan(col)) || any(isinf(col))) col = fogCol;
    col = clamp(col, vec3(0.0), vec3(24.0));

    float alpha = clamp((waterMask * mix(0.46, 0.90, fres) + wetRim * 0.34) * vColor.a, 0.0, 0.92);
    if (alpha < 0.01) discard;
    fragColor = vec4(col, alpha);
}
)";

// ============================================================================
// 7. Fullscreen Triangle + Half-Res SSAO + Separable Bilateral Blur + Bloom
// ============================================================================
static const char* FSQ_VS = R"(
layout(location=0) in vec2 aPos;
out vec2 vUV;
void main() {
    vUV = aPos * 0.5 + 0.5;
    gl_Position = vec4(aPos, 0.0, 1.0);
}
)";

// Half-res 8-tap Interleaved-Gradient-Noise hemisphere SSAO (GL 3.3 Core + WebGL2 safe)
// Outputs R = AO [0..1], GB = 16-bit packed linear depth for single-fetch bilateral blur!
static const char* SSAO_FS = R"(
in vec2 vUV;

uniform sampler2D uDepthTex;
uniform vec2 uProjScale; // (tan(fovy*0.5)*aspect, tan(fovy*0.5))
uniform float uNear;
uniform float uFar;
uniform float uStrength;

out vec4 fragColor;

// 8 well-stratified hemisphere offsets (quadratic radial distribution for tight contact crevices)
const vec3 SSAO_KERNEL[8] = vec3[8](
    vec3( 0.16,  0.08, 0.22),
    vec3(-0.24,  0.19, 0.25),
    vec3( 0.11, -0.34, 0.28),
    vec3(-0.42, -0.22, 0.35),
    vec3( 0.52,  0.29, 0.38),
    vec3(-0.28,  0.58, 0.42),
    vec3( 0.64, -0.44, 0.48),
    vec3(-0.68,  0.34, 0.62)
);

vec3 safeNorm(vec3 v, vec3 fb) {
    float l2 = dot(v, v);
    return (l2 > 1e-10) ? (v * inversesqrt(l2)) : fb;
}

float linearizeDepth(float d) {
    float ndcZ = d * 2.0 - 1.0;
    float denom = max(uFar + uNear - ndcZ * (uFar - uNear), 1e-4);
    return (2.0 * uNear * uFar) / denom;
}

float interleavedGradientNoise(vec2 p) {
    return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

vec2 packDepth16(float zLin) {
    float zn = clamp(zLin / 180.0, 0.0, 0.9999);
    float s = zn * 255.0;
    return vec2(floor(s) * (1.0 / 255.0), fract(s));
}

void main() {
    float rawD = texture(uDepthTex, vUV).r;
    if (rawD >= 0.99985) {
        // Sky dome: zero occlusion
        fragColor = vec4(1.0, 1.0, 1.0, 1.0);
        return;
    }

    float zLin = linearizeDepth(rawD);
    vec2 zPacked = packDepth16(zLin);
    if (zLin > 160.0) {
        fragColor = vec4(1.0, zPacked.x, zPacked.y, 1.0);
        return;
    }

    vec3 viewPos = vec3((vUV * 2.0 - 1.0) * uProjScale * zLin, -zLin);

    // Fast screen-space normal via dFdx/dFdy + silhouette discontinuity guard (zero dark rings!)
    vec3 dpdx = dFdx(viewPos);
    vec3 dpdy = dFdy(viewPos);
    float dzEdge = max(abs(dpdx.z), abs(dpdy.z));
    float radius = clamp(0.42 + zLin * 0.017, 0.42, 1.35);

    vec3 N = safeNorm(cross(dpdx, dpdy), vec3(0.0, 0.0, 1.0));
    vec3 viewDir = safeNorm(-viewPos, vec3(0.0, 0.0, 1.0));
    if (dot(N, viewDir) < -0.1) N = -N;

    float edgeGuard = 1.0 - smoothstep(radius * 0.9, radius * 2.4, dzEdge);

    // Orthonormal tangent frame rotated per-pixel via Interleaved Gradient Noise
    vec3 refUp = (abs(N.z) < 0.94) ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 T = safeNorm(cross(refUp, N), vec3(1.0, 0.0, 0.0));
    vec3 B = cross(N, T);

    float ang = interleavedGradientNoise(gl_FragCoord.xy) * 6.2831853;
    float ca = cos(ang);
    float sa = sin(ang);
    vec3 rT = T * ca + B * sa;
    vec3 rB = -T * sa + B * ca;

    float bias = 0.028 + zLin * 0.0026;
    float occ = 0.0;
    float valid = 0.0;

    for (int i = 0; i < 8; i++) {
        vec3 k = SSAO_KERNEL[i];
        vec3 sp = viewPos + (rT * k.x + rB * k.y + N * k.z) * radius;
        float expectedZ = -sp.z;
        if (expectedZ <= uNear + 0.01) continue;

        vec2 sNdc = sp.xy / (expectedZ * uProjScale);
        vec2 sUV = sNdc * 0.5 + 0.5;
        if (sUV.x < 0.001 || sUV.x > 0.999 || sUV.y < 0.001 || sUV.y > 0.999) continue;

        float sceneZ = linearizeDepth(texture(uDepthTex, sUV).r);
        float dz = abs(zLin - sceneZ);
        float rangeCheck = smoothstep(radius * 2.1, radius * 0.40, dz);
        float hit = (sceneZ < expectedZ - bias) ? 1.0 : 0.0;
        occ += hit * rangeCheck;
        valid += 1.0;
    }

    float aoRaw = (valid > 0.5) ? (occ / valid) : 0.0;
    float distFade = 1.0 - smoothstep(92.0, 155.0, zLin);
    float ao = clamp(1.0 - aoRaw * uStrength * edgeGuard * distFade, 0.0, 1.0);
    // Gentle contrast curve for crisp grounded contact crevices (zero pow!)
    ao = ao * (0.28 + 0.72 * ao);
    if (isnan(ao) || isinf(ao)) ao = 1.0;

    fragColor = vec4(ao, zPacked.x, zPacked.y, 1.0);
}
)";

// Fast separable 7-tap depth-aware bilateral blur for Half-Res SSAO (H then V)
static const char* SSAO_BLUR_FS = R"(
in vec2 vUV;

uniform sampler2D uTex;
uniform vec2 uTexelDir; // (1/w, 0) for H-pass, (0, 1/h) for V-pass

out vec4 fragColor;

float unpackDepth16(vec2 gb) {
    return (gb.x + gb.y * (1.0 / 255.0)) * 180.0;
}

void main() {
    vec4 center = texture(uTex, vUV);
    float cAo = center.r;
    float cZ  = unpackDepth16(center.gb);

    // Sky / distant passthrough
    if (cZ >= 178.0) {
        fragColor = vec4(1.0, center.g, center.b, 1.0);
        return;
    }

    const float W[4] = float[4](0.26, 0.21, 0.12, 0.04);
    float sumAo = cAo * W[0];
    float sumW  = W[0];
    float depthThresh = max(0.35, cZ * 0.035);
    float invThresh2 = 1.0 / (depthThresh * depthThresh);

    for (int i = 1; i <= 3; i++) {
        vec2 off = uTexelDir * float(i);
        vec4 sPos = texture(uTex, clamp(vUV + off, vec2(0.001), vec2(0.999)));
        vec4 sNeg = texture(uTex, clamp(vUV - off, vec2(0.001), vec2(0.999)));

        float dzP = unpackDepth16(sPos.gb) - cZ;
        float dzN = unpackDepth16(sNeg.gb) - cZ;
        float wP = W[i] * exp(-(dzP * dzP) * invThresh2);
        float wN = W[i] * exp(-(dzN * dzN) * invThresh2);

        sumAo += sPos.r * wP + sNeg.r * wN;
        sumW  += wP + wN;
    }

    float outAo = clamp(sumAo / max(sumW, 1e-4), 0.0, 1.0);
    if (isnan(outAo) || isinf(outAo)) outAo = 1.0;
    fragColor = vec4(outAo, center.g, center.b, 1.0);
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
//    Half-Res SSAO Composite + Peripheral Speed Motion Blur + Golden Sun Shafts +
//    Bloom + ACES Filmic + Film Grade + Slow-Mo Pulse + Vignette + Gamma.
// ============================================================================
static const char* POSTFX_FUSED_FS = R"(
in vec2 vUV;

uniform sampler2D uScene;
uniform sampler2D uBloom;
uniform sampler2D uSsao;
uniform vec2 uSceneInvSize;
uniform int uFxaaEnabled;
uniform int uSsaoEnabled;
uniform float uBloomAmt;
uniform float uDistort;
uniform float uChromatic;
uniform float uVignette;
uniform float uExposure;
uniform float uFlash;
uniform float uMotionBlur;
uniform vec2 uSunScreenPos;
uniform float uSunShaftStrength;
uniform vec3 uSunShaftColor;
uniform float uSlowMo;
uniform float uTime;
uniform vec3 uGradeShadows;
uniform vec3 uGradeHighlights;
uniform int uFilmLook;      // 0=Clean, 1=Film, 2=Tape, 3=Mono
uniform float uGrain;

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

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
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

    // High-speed (>55 km/h) center-anchored 5-tap radial peripheral motion blur (dither-free)
    if (uMotionBlur > 0.005) {
        float edgeMask = smoothstep(0.20, 0.98, sqrt(max(r2, 0.0)));
        float blurAmt = uMotionBlur * edgeMask;
        if (blurAmt > 0.004) {
            vec2 radDir = (uvG - vec2(0.5)) * (blurAmt * 0.048);
            vec3 acc = hdr * 0.34;
            acc += safeHDR(texture(uScene, clamp(uvG - radDir * 0.25, vec2(0.001), vec2(0.999))).rgb) * 0.24;
            acc += safeHDR(texture(uScene, clamp(uvG - radDir * 0.50, vec2(0.001), vec2(0.999))).rgb) * 0.18;
            acc += safeHDR(texture(uScene, clamp(uvG - radDir * 0.75, vec2(0.001), vec2(0.999))).rgb) * 0.14;
            acc += safeHDR(texture(uScene, clamp(uvG - radDir * 1.00, vec2(0.001), vec2(0.999))).rgb) * 0.10;
            hdr = acc;
        }
    }

    // Half-Res SSAO composite (preserves bright direct sun/emissives while grounding crevices!)
    if (uSsaoEnabled != 0) {
        float ao = clamp(texture(uSsao, uvG).r, 0.0, 1.0);
        float lumH = dot(hdr, vec3(0.2126, 0.7152, 0.0722));
        float aoProtect = smoothstep(0.95, 2.75, lumH);
        float aoFactor = mix(mix(0.30, 1.0, ao), 1.0, aoProtect * 0.78);
        hdr *= aoFactor;
    }

    // Add sanitized HDR bloom
    if (uBloomAmt > 1e-4) {
        vec3 bloom = safeHDR(texture(uBloom, uvG).rgb);
        hdr += bloom * uBloomAmt;
    }

    // Smooth dither-free screen-space golden-hour crepuscular sun shafts & warm lens glare
    if (uSunShaftStrength > 0.002) {
        vec2 toSun = uSunScreenPos - uvG;
        float sunDist = length(toSun);
        float sunMask = exp(-sunDist * 2.8);
        vec2 stepUV = toSun * 0.105;
        vec2 marchUV = uvG;
        vec3 shaftAcc = vec3(0.0);
        float decay = 1.0;
        for (int i = 0; i < 8; i++) {
            marchUV += stepUV;
            vec2 cUV = clamp(marchUV, vec2(0.002), vec2(0.998));
            shaftAcc += safeHDR(texture(uBloom, cUV).rgb) * decay;
            decay *= 0.80;
        }
        float shaftLum = min(dot(shaftAcc * (1.0 / 8.0), vec3(0.25, 0.55, 0.20)), 1.6);
        vec3 glare = uSunShaftColor * (shaftLum * 0.34 + sunMask * (0.06 + 0.14 * shaftLum));
        hdr += clamp(glare * uSunShaftStrength, vec3(0.0), vec3(0.65));
    }

    // Exposure + ACES Filmic tone mapping
    vec3 col = acesFilmic(max(hdr * uExposure, vec3(0.0)));

    // Richer warm-gold highlights / cool-indigo shadows color grading + vibrance
    float lum = dot(col, vec3(0.2126, 0.7152, 0.0722));
    vec3 grade = mix(uGradeShadows, uGradeHighlights, smoothstep(0.10, 0.84, lum));
    col = clamp(col * grade, 0.0, 1.0);
    // Saturation compression: calm colours stay, loud ones are pulled in
    float mx = max(col.r, max(col.g, col.b));
    float mn = min(col.r, min(col.g, col.b));
    float satN = (mx > 1e-4) ? (mx - mn) / mx : 0.0;
    float keep = (uFilmLook == 0) ? 1.04 : mix(1.02, 0.66, smoothstep(0.35, 0.95, satN));
    col = mix(vec3(lum), col, keep);
    // Print curve: firm midtones
    col = mix(col, col * col * (3.0 - 2.0 * col), 0.34);

    if (uFilmLook == 1) {
        // Negative film: soft toe with a warm-grey base, green shadows, creamy shoulder
        float l = dot(col, vec3(0.2126, 0.7152, 0.0722));
        col = mix(col, col * vec3(0.965, 1.015, 0.985), 1.0 - smoothstep(0.0, 0.30, l));
        col = mix(col, col * vec3(1.03, 1.0, 0.94), smoothstep(0.35, 0.95, l));
        col = vec3(0.0072, 0.0070, 0.0064) + col * 0.972;
    } else if (uFilmLook == 2) {
        // Camcorder tape: smeared chroma, clipped highlights, a slight magenta cast
        vec2 cx = vec2(uSceneInvSize.x * 3.0, 0.0);
        vec3 s0 = acesFilmic(safeHDR(texture(uScene, clamp(uvG - cx, vec2(0.001), vec2(0.999))).rgb) * uExposure);
        vec3 s1 = acesFilmic(safeHDR(texture(uScene, clamp(uvG - cx * 2.4, vec2(0.001), vec2(0.999))).rgb) * uExposure);
        vec3 chroma = (s0 + s1) * 0.5;
        float cl = dot(chroma, vec3(0.2126, 0.7152, 0.0722));
        float l = dot(col, vec3(0.2126, 0.7152, 0.0722));
        col = clamp(vec3(l) + (chroma - vec3(cl)) * 0.92, 0.0, 1.0);
        col = clamp(col * vec3(1.05, 0.985, 1.045) * 1.05 + 0.008, 0.0, 1.0);
        float lines = floor(vUV.y * 480.0);
        col *= 0.965 + 0.035 * sin(vUV.y * 480.0 * 6.2831853);
        col += (hash12(vec2(lines, floor(uTime * 25.0))) - 0.5) * 0.010;
    } else if (uFilmLook == 3) {
        // Pushed black-and-white stock through an orange filter
        float l = dot(col, vec3(0.42, 0.50, 0.08));
        l = mix(l, l * l * (3.0 - 2.0 * l), 0.45);
        col = vec3(l) * vec3(1.0, 0.985, 0.955) + 0.005;
    }

    // Subtle dramatic Slow-Mo film desaturation + cool rim contrast pulse
    if (uSlowMo > 0.005) {
        float smLum = dot(col, vec3(0.2126, 0.7152, 0.0722));
        float pulse = 0.88 + 0.12 * sin(uTime * 4.5);
        vec3 slowTint = mix(vec3(smLum) * vec3(0.92, 0.98, 1.06), col, 0.68);
        col = mix(col, slowTint, clamp(uSlowMo * pulse, 0.0, 1.0));
    }
    col = clamp(col, 0.0, 1.0);

    // Speed-scaled + Slow-Mo subtle VX1000 vignette
    float vigAmt = uVignette + uSlowMo * 0.22;
    if (vigAmt > 1e-4) {
        float vg = 1.0 - vigAmt * smoothstep(0.32, 1.72, r2);
        col *= clamp(vg, 0.0, 1.0);
    }

    // Impact / teleport white flash
    if (uFlash > 1e-4) {
        col = mix(col, vec3(1.0), clamp(uFlash, 0.0, 0.85));
    }

    // Linear -> sRGB gamma 2.2
    vec3 srgb = pow(max(col, vec3(1e-5)), vec3(1.0 / 2.2));
    if (uFilmLook != 0 && uGrain > 0.001) {
        // Grain sits in the midtones and changes at film cadence
        vec2 gp = floor(gl_FragCoord.xy / 1.35);
        float f = floor(uTime * 24.0);
        float n = hash12(gp + f * vec2(17.3, 9.1)) + hash12(gp * 0.5 + f * vec2(3.7, 29.9)) - 1.0;
        float gl = dot(srgb, vec3(0.299, 0.587, 0.114));
        float amp = (uFilmLook == 3) ? 0.120 : 0.070;
        srgb += n * uGrain * amp * (0.30 + 0.70 * (1.0 - abs(gl * 2.0 - 1.0)));
    }
    fragColor = vec4(clamp(srgb, 0.0, 1.0), 1.0);
}
)";
