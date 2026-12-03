// All GLSL shader sources (GLSL 330 core).
#pragma once

static const char* LIT_VS = R"(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec3 aNormal;
layout(location=2) in vec2 aUV;
layout(location=3) in vec4 aColor;
uniform mat4 uMVP;
uniform mat4 uModel;
uniform mat3 uNormalMat;
uniform mat4 uShadowVP;
uniform float uTexScale;
uniform float uNormalOffset;   // world-space shadow normal offset (about 1.5 shadow texels)
out vec3 vWorld;
out vec3 vNormal;
out vec2 vUV;
out vec4 vColor;
out vec4 vShadow;
void main(){
    vec4 w = uModel * vec4(aPos,1.0);
    vWorld = w.xyz;
    vNormal = normalize(uNormalMat * aNormal);
    vUV = aUV * uTexScale;
    vColor = aColor;
    vShadow = uShadowVP * vec4(w.xyz + vNormal * uNormalOffset, 1.0);
    gl_Position = uMVP * vec4(aPos,1.0);
}
)";

// Main surface shader: hemisphere ambient, baked vertex AO (vColor.a), sun with
// PCF / Poisson shadows, normalised Blinn-Phong, fresnel rim, sky sheen,
// world-space dirt + wet patches, distance + height fog with sun scattering.
static const char* LIT_FS = R"(
#version 330 core
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
in vec4 vShadow;
uniform sampler2D uTex;
uniform sampler2D uShadowMap;
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uCamPos;
uniform vec3 uAmbientTop;
uniform vec3 uAmbientBottom;
uniform vec3 uFogColor;
uniform vec3 uFogSun;          // fog colour towards the sun (scattering)
uniform float uFogDensity;
uniform float uHeightFog;      // strength of the low-lying haze
uniform float uSpecular;
uniform float uShininess;
uniform float uAO;
uniform float uMetal;
uniform float uEmissive;
uniform float uUseTex;
uniform float uGrime;          // >0.5: concrete/asphalt dirt + wet patches
uniform float uRim;            // fresnel rim strength
uniform float uShadowQuality;  // 0 off, 1 PCF 3x3, 2 rotated Poisson
uniform float uShadowTexel;    // 1 / shadow map size
out vec4 fragColor;

float hash12(vec2 p){ return fract(sin(dot(p, vec2(127.1,311.7)))*43758.5453); }
float vnoise(vec2 p){
    vec2 i=floor(p), f=fract(p);
    f=f*f*(3.0-2.0*f);
    return mix(mix(hash12(i),hash12(i+vec2(1,0)),f.x),
               mix(hash12(i+vec2(0,1)),hash12(i+vec2(1,1)),f.x),f.y);
}

const vec2 POISSON[12] = vec2[12](
    vec2(-0.326,-0.406), vec2(-0.840,-0.074), vec2(-0.696, 0.457), vec2(-0.203, 0.621),
    vec2( 0.962,-0.195), vec2( 0.473,-0.480), vec2( 0.519, 0.767), vec2( 0.185,-0.893),
    vec2( 0.507, 0.064), vec2( 0.896, 0.412), vec2(-0.322,-0.933), vec2(-0.792,-0.598));

float shadowFactor(vec4 sc, float ndl){
    if(uShadowQuality < 0.5) return 1.0;
    vec3 p = sc.xyz / sc.w * 0.5 + 0.5;
    if(p.z > 1.0 || p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0) return 1.0;
    float bias = max(0.0006, 0.0018 * (1.0 - ndl));
    // fade the shadow out over the outer 10% of the shadow box
    vec2 e = min(p.xy, 1.0 - p.xy);
    float fade = smoothstep(0.0, 0.1, min(e.x, e.y));
    float sum = 0.0;
    if(uShadowQuality < 1.5){
        for(int x=-1;x<=1;x++)
        for(int y=-1;y<=1;y++){
            float d = texture(uShadowMap, p.xy + vec2(x,y)*uShadowTexel).r;
            sum += (p.z - bias) > d ? 0.0 : 1.0;
        }
        return mix(1.0, sum / 9.0, fade);
    }
    float ang = hash12(gl_FragCoord.xy) * 6.2831853;
    float cs = cos(ang), sn = sin(ang);
    mat2 rot = mat2(cs, sn, -sn, cs);
    for(int i=0;i<12;i++){
        vec2 o = rot * POISSON[i] * uShadowTexel * 2.2;
        float d = texture(uShadowMap, p.xy + o).r;
        sum += (p.z - bias) > d ? 0.0 : 1.0;
    }
    return mix(1.0, sum / 12.0, fade);
}

void main(){
    vec3 base = vColor.rgb;
    if(uUseTex > 0.5) base *= texture(uTex, vUV).rgb;
    vec3 N = normalize(vNormal);
    vec3 L = normalize(uSunDir);
    vec3 toCam = uCamPos - vWorld;
    float dist = length(toCam);
    vec3 V = toCam / max(dist, 1e-4);
    float ndl = max(dot(N,L), 0.0);
    float sh = shadowFactor(vShadow, ndl);

    // dirt and wet patches in world space (no tiling repeat visible)
    float shin = uShininess;
    float specAmt = uSpecular;
    float wet = 0.0;
    if(uGrime > 0.5){
        float up = smoothstep(0.6, 0.95, N.y);
        float lo  = vnoise(vWorld.xz * 0.16);
        float mid = vnoise(vWorld.xz * 1.1 + 7.3);
        float hi  = vnoise(vWorld.xz * 7.0);
        float dirt = mid * 0.6 + hi * 0.4;
        base *= 0.86 + 0.26 * dirt;
        wet = smoothstep(0.60, 0.80, lo * 0.75 + mid * 0.25) * up;
        base = mix(base, base * vec3(0.55,0.53,0.52), wet * 0.8);
        shin = mix(shin, 160.0, wet);
        specAmt = specAmt + wet * 0.7;
    }

    vec3 amb = mix(uAmbientBottom, uAmbientTop, N.y*0.5+0.5);
    vec3 H = normalize(L+V);
    float ndh = max(dot(N,H), 0.0);
    float spec = pow(ndh, shin) * specAmt * (0.6 + shin * 0.01) * ndl * sh;

    // sky sheen + rim
    vec3 R = reflect(-V, N);
    float ndv = max(dot(N,V), 0.0);
    float fres = pow(1.0 - ndv, 3.0);
    vec3 env = mix(uAmbientBottom * 1.6, uAmbientTop * 2.4, smoothstep(-0.2, 0.6, R.y))
             + uSunColor * 0.18 * pow(max(dot(R,L),0.0), 24.0);
    float fresRefl = uMetal + wet * 0.6;
    float rim = pow(1.0 - ndv, 3.0) * uRim * (0.35 + 0.65 * max(dot(N, -L) * 0.5 + 0.5, 0.0));

    float bakedAO = vColor.a;
    vec3 col = base * (amb * uAO * bakedAO + uSunColor * ndl * sh)
             + uSunColor * spec
             + env * fres * fresRefl * (0.35 + 0.65*sh)
             + uAmbientTop * rim * bakedAO * 1.6
             + base * uEmissive;

    // distance + height fog, tinted towards the sun
    vec3 vd = -V;
    float fogD = 1.0 - exp(-uFogDensity * uFogDensity * dist * dist);
    float hf = uHeightFog * exp(-max(vWorld.y, 0.0) * 0.12) * (1.0 - exp(-dist * 0.012));
    float fog = 1.0 - (1.0 - fogD) * (1.0 - clamp(hf, 0.0, 0.85));
    float scat = pow(max(dot(vd, L), 0.0), 6.0);
    col = mix(col, mix(uFogColor, uFogSun, scat), fog);
    fragColor = vec4(col, 1.0);
}
)";

static const char* DEPTH_VS = R"(
#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 uMVP;
void main(){ gl_Position = uMVP * vec4(aPos,1.0); }
)";

static const char* DEPTH_FS = R"(
#version 330 core
void main(){}
)";

// Procedural golden-hour sky: gradient, sun disc + halo, two cloud layers lit from the
// sun side, horizon haze that matches the scene fog colour.
static const char* SKY_VS = R"(
#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 uMVP;
out vec3 vDir;
void main(){
    vDir = aPos;
    vec4 p = uMVP * vec4(aPos,1.0);
    gl_Position = p.xyww; // depth = far
}
)";

static const char* SKY_FS = R"(
#version 330 core
in vec3 vDir;
uniform vec3 uSunDir;
uniform vec3 uFogColor;
uniform vec3 uFogSun;
uniform float uTime;
out vec4 fragColor;
float hash(vec2 p){ return fract(sin(dot(p, vec2(127.1,311.7)))*43758.5453); }
float noise(vec2 p){
    vec2 i=floor(p), f=fract(p);
    f=f*f*(3.0-2.0*f);
    return mix(mix(hash(i),hash(i+vec2(1,0)),f.x),
               mix(hash(i+vec2(0,1)),hash(i+vec2(1,1)),f.x),f.y);
}
float fbm(vec2 p){
    float v=0.0,a=0.5;
    for(int i=0;i<5;i++){ v+=a*noise(p); p*=2.03; a*=0.5; }
    return v;
}
void main(){
    vec3 d = normalize(vDir);
    vec3 S = normalize(uSunDir);
    float h = d.y;
    float sd = max(dot(d, S), 0.0);

    // gradient: warm haze at the horizon -> soft blue -> deep zenith
    vec3 mid = vec3(0.42,0.56,0.80);
    vec3 zen = vec3(0.10,0.26,0.58);
    vec3 col = mix(uFogColor, mid, smoothstep(0.0, 0.28, h));
    col = mix(col, zen, smoothstep(0.18, 0.95, h));
    // sunset glow around the sun, strongest near the horizon
    col += uFogSun * pow(sd, 4.0) * 0.55 * (1.0 - clamp(h, 0.0, 1.0) * 0.6);
    col += vec3(1.0,0.80,0.50) * pow(sd, 24.0) * 0.55;

    // sun disc + corona + broad halo
    col += vec3(1.0,0.90,0.70) * pow(sd, 2500.0) * 14.0;
    col += vec3(1.0,0.80,0.50) * pow(sd, 220.0) * 1.1;
    col += vec3(1.0,0.75,0.45) * pow(sd, 10.0) * 0.25;

    if(h > 0.005){
        float fade = smoothstep(0.0, 0.22, h);
        vec2 cuv = d.xz / (h + 0.14);
        vec2 drift = vec2(uTime*0.006, uTime*0.002);
        // low cumulus layer, shaded by sampling towards the sun
        vec2 sdir = normalize(S.xz + vec2(1e-4)) * 0.10;
        float c1  = fbm(cuv*1.3 + drift);
        float c1s = fbm((cuv + sdir)*1.3 + drift);
        float dens = smoothstep(0.50, 0.78, c1);
        float lit = clamp(0.55 + (c1 - c1s) * 4.5, 0.0, 1.0);
        vec3 cc = mix(vec3(0.48,0.50,0.64), vec3(1.0,0.84,0.66), lit);
        cc += uFogSun * pow(sd, 6.0) * 0.45 * (1.0 - dens * 0.5);   // silver lining
        col = mix(col, cc, dens * 0.88 * fade);
        // high cirrus streaks
        vec2 cu2 = cuv * vec2(1.0, 2.6) * 2.4 + vec2(uTime*0.01, 3.0);
        float c2 = fbm(cu2);
        col += uFogSun * smoothstep(0.55, 0.92, c2) * 0.20 * fade * (0.5 + pow(sd, 3.0));
    }
    // horizon haze, same colour as the scene fog so geometry blends into the sky
    col = mix(col, mix(uFogColor, uFogSun, pow(sd, 6.0)), pow(1.0 - clamp(abs(h), 0.0, 1.0), 9.0) * 0.75);
    fragColor = vec4(col, 1.0);
}
)";

// Fullscreen triangle post shaders.
static const char* FSQ_VS = R"(
#version 330 core
layout(location=0) in vec2 aPos;
out vec2 vUV;
void main(){ vUV = aPos*0.5+0.5; gl_Position = vec4(aPos,0.0,1.0); }
)";

static const char* BRIGHT_FS = R"(
#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
out vec4 fragColor;
void main(){
    vec3 c = texture(uTex, vUV).rgb;
    float l = max(c.r, max(c.g, c.b));
    float k = smoothstep(0.95, 1.6, l);
    fragColor = vec4(c*k, 1.0);
}
)";

// Separable 9-tap gaussian (5 fetches via linear sampling). Used for the multi-pass bloom chain.
static const char* BLUR_FS = R"(
#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uDir; // (1/w,0) or (0,1/h)
out vec4 fragColor;
void main(){
    vec3 c = texture(uTex,vUV).rgb * 0.227027;
    c += (texture(uTex,vUV+uDir*1.3846).rgb + texture(uTex,vUV-uDir*1.3846).rgb)*0.316216;
    c += (texture(uTex,vUV+uDir*3.2308).rgb + texture(uTex,vUV-uDir*3.2308).rgb)*0.070270;
    fragColor = vec4(c,1.0);
}
)";

// Final grade: radial speed blur, chromatic aberration, two-level bloom, ACES tonemap,
// Skate 3 style grade (slightly desaturated, teal shadows, warm highlights), vignette, grain.
static const char* COMPOSITE_FS = R"(
#version 330 core
in vec2 vUV;
uniform sampler2D uScene;
uniform sampler2D uBloom;    // 1/4 res
uniform sampler2D uBloom2;   // 1/16 res, wide glow
uniform float uBloomAmt;
uniform float uDistort;      // barrel distortion strength (fisheye feel)
uniform float uVignette;
uniform float uExposure;
uniform float uFlash;        // bail/impact white flash
uniform float uTime;
uniform float uMotionBlur;   // radial speed blur strength (0 = off)
uniform float uCA;           // chromatic aberration (uv offset at the screen edge)
uniform float uGrain;        // film grain amplitude
uniform float uGrade;        // 0..1 amount of colour grade
uniform float uSlowMo;       // 0..1 slow motion amount: slight desaturation
out vec4 fragColor;

vec3 aces(vec3 x){
    return clamp((x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14), 0.0, 1.0);
}
float hash(vec2 p){ return fract(sin(dot(p, vec2(12.9898,78.233)))*43758.5453); }

vec3 sceneCA(vec2 uv, vec2 off){
    if(uCA < 0.0001) return texture(uScene, uv).rgb;
    return vec3(texture(uScene, uv + off).r, texture(uScene, uv).g, texture(uScene, uv - off).b);
}

void main(){
    vec2 uv = vUV*2.0-1.0;
    float r2 = dot(uv,uv);
    uv *= 1.0 + uDistort*r2 + uDistort*0.4*r2*r2;
    vec2 suv = uv*0.5+0.5;
    vec3 col;
    if(suv.x<0.0||suv.x>1.0||suv.y<0.0||suv.y>1.0){ col = vec3(0.0); }
    else {
        vec2 off = (suv - 0.5) * uCA;
        if(uMotionBlur > 0.001){
            vec2 toC = (vec2(0.5) - suv) * uMotionBlur;
            vec3 acc = vec3(0.0);
            for(int i=0;i<7;i++){
                float t = float(i) / 6.0;
                acc += sceneCA(suv + toC * t, off);
            }
            col = acc / 7.0;
        } else {
            col = sceneCA(suv, off);
        }
        col += (texture(uBloom, suv).rgb * 0.7 + texture(uBloom2, suv).rgb * 1.1) * uBloomAmt;
    }

    // tonemap
    col = aces(col * uExposure);
    col = pow(col, vec3(0.85));

    // colour grade
    float l = dot(col, vec3(0.2126,0.7152,0.0722));
    vec3 graded = mix(vec3(l), col, 0.86);                       // slight desaturation
    vec3 shadowTint = vec3(0.90,1.00,1.07);                      // teal shadows
    vec3 highTint   = vec3(1.08,1.00,0.88);                      // warm highlights
    graded *= mix(shadowTint, highTint, smoothstep(0.12, 0.75, l));
    graded = mix(graded, graded*graded*(3.0-2.0*graded), 0.22);  // gentle S-curve contrast
    col = mix(col, graded, uGrade);
    col = mix(col, vec3(dot(col, vec3(0.2126,0.7152,0.0722))), uSlowMo * 0.45);

    // vignette
    float vg = 1.0 - uVignette*smoothstep(0.3, 1.6, r2);
    col *= vg;
    // film grain (stronger in mid tones)
    float g = hash(gl_FragCoord.xy + fract(uTime) * 91.7) - 0.5;
    col += g * uGrain * (1.0 - abs(l - 0.5));
    col += vec3(uFlash);
    fragColor = vec4(max(col, 0.0),1.0);
}
)";

// Edge-directed FXAA (Lottes style) on the LDR composite.
static const char* FXAA_FS = R"(
#version 330 core
in vec2 vUV;
uniform sampler2D uTex;
uniform vec2 uTexel;
out vec4 fragColor;
float luma(vec3 c){ return dot(c, vec3(0.299,0.587,0.114)); }
void main(){
    vec3 rgbNW = texture(uTex, vUV + vec2(-1.0,-1.0)*uTexel).rgb;
    vec3 rgbNE = texture(uTex, vUV + vec2( 1.0,-1.0)*uTexel).rgb;
    vec3 rgbSW = texture(uTex, vUV + vec2(-1.0, 1.0)*uTexel).rgb;
    vec3 rgbSE = texture(uTex, vUV + vec2( 1.0, 1.0)*uTexel).rgb;
    vec3 rgbM  = texture(uTex, vUV).rgb;
    float lNW = luma(rgbNW), lNE = luma(rgbNE), lSW = luma(rgbSW), lSE = luma(rgbSE), lM = luma(rgbM);
    float lMin = min(lM, min(min(lNW,lNE), min(lSW,lSE)));
    float lMax = max(lM, max(max(lNW,lNE), max(lSW,lSE)));
    vec2 dir;
    dir.x = -((lNW + lNE) - (lSW + lSE));
    dir.y =  ((lNW + lSW) - (lNE + lSE));
    float dirReduce = max((lNW + lNE + lSW + lSE) * (0.25 * (1.0/8.0)), 1.0/128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * uTexel;
    vec3 rgbA = 0.5 * (texture(uTex, vUV + dir*(1.0/3.0 - 0.5)).rgb +
                       texture(uTex, vUV + dir*(2.0/3.0 - 0.5)).rgb);
    vec3 rgbB = rgbA*0.5 + 0.25 * (texture(uTex, vUV + dir*-0.5).rgb +
                                   texture(uTex, vUV + dir* 0.5).rgb);
    float lB = luma(rgbB);
    fragColor = vec4((lB < lMin || lB > lMax) ? rgbA : rgbB, 1.0);
}
)";

static const char* LINE_VS = R"(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aColor;
uniform mat4 uMVP;
out vec4 vColor;
void main(){ vColor = aColor; gl_Position = uMVP * vec4(aPos,1.0); }
)";

static const char* LINE_FS = R"(
#version 330 core
in vec4 vColor;
out vec4 fragColor;
void main(){ fragColor = vColor; }
)";

static const char* POINT_VS = R"(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aColor;
layout(location=2) in float aSize;
uniform mat4 uVP;
out vec4 vColor;
void main(){
    vec4 c = uVP * vec4(aPos,1.0);
    gl_Position = c;
    gl_PointSize = clamp(aSize * 320.0 / max(c.w, 0.1), 1.0, 96.0);
    vColor = aColor;
}
)";

static const char* POINT_FS = R"(
#version 330 core
in vec4 vColor;
out vec4 fragColor;
void main(){
    vec2 d = gl_PointCoord*2.0-1.0;
    float r2 = dot(d,d);
    if(r2 > 1.0) discard;
    float a = (1.0-r2) * vColor.a;
    fragColor = vec4(vColor.rgb, a);
}
)";

// Unlit textured quad (session marker flag etc.)
static const char* UNLIT_FS = R"(
#version 330 core
in vec3 vWorld;
in vec3 vNormal;
in vec2 vUV;
in vec4 vColor;
in vec4 vShadow;
uniform sampler2D uTex;
uniform vec3 uCamPos;
uniform vec3 uFogColor;
uniform float uFogDensity;
uniform float uUseTex;
out vec4 fragColor;
void main(){
    vec3 col = vColor.rgb;
    if(uUseTex > 0.5) col *= texture(uTex, vUV).rgb;
    float dist = length(uCamPos - vWorld);
    float fog = 1.0 - exp(-uFogDensity*uFogDensity*dist*dist);
    fragColor = vec4(mix(col,uFogColor,fog), vColor.a);
}
)";
