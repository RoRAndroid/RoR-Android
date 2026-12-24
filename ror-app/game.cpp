/*
    This file is part of RoR Android (Android port of Rigs of Rods).
    Copyright 2005-2012 Pierre-Michel Ricordel
    Copyright 2007-2012 Thomas Fischer
    Copyright 2013-2026 Petr Ohlidal & Rigs of Rods Contributors
    Copyright 2025-2026 RoR Android Contributors
    Modified / ported for Android (C++17 / OpenGL ES 2.0 / NDK), 2025-2026.

    RoR Android is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    RoR Android is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with RoR Android. If not, see <https://www.gnu.org/licenses/>.
*/

#define ROR_TEX_IMPLEMENTATION
#define STB_TRUETYPE_IMPLEMENTATION
#include "game.h"
#include <dirent.h>
#include "rig_loader.h"
#include <GLES2/gl2.h>
#include <algorithm>
#include <chrono>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>

#include "third_party/stb_easy_font.h"

namespace {

const float kIdentMat4[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

const char* kVS3D =
    "attribute vec3 aPos; attribute vec3 aCol; uniform mat4 uMVP; varying vec3 vCol; varying vec3 vWorldPos;\n"
    "void main(){ vWorldPos = aPos; gl_Position = uMVP * vec4(aPos,1.0); vCol = aCol; }\n";
const char* kFS3D =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform vec3 uAmbCol; uniform vec3 uCamPos; uniform vec3 uFogCol; uniform float uFogDist;\n"
    "uniform vec3 uHeadPos; uniform vec3 uHeadDir; uniform float uHeadRange; uniform float uHeadPow;\n"
    "varying vec3 vCol; varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  vec3 lit = uAmbCol;\n"
    "  if (uHeadPow > 0.01) { vec3 toF = vWorldPos - uHeadPos; float dist = length(toF);\n"
    "    if (dist > 0.1 && dist < uHeadRange) { float cone = clamp((dot(toF/dist, uHeadDir)-0.78)/0.18,0.0,1.0); float att = 1.0 - dist/uHeadRange; lit += vec3(1.0,0.96,0.85)*(uHeadPow*cone*att*att); } }\n"
    "  vec3 col = vCol * min(lit, vec3(1.6));\n"
    "  float fog = clamp((length(vWorldPos-uCamPos)-uFogDist*0.45)/max(1.0,uFogDist*0.55), 0.0, 1.0);\n"
    "  gl_FragColor = vec4(mix(col, uFogCol, fog*fog), 1.0);\n"
    "}\n";

const char* kVSTex =
    "attribute vec3 aPos; attribute vec3 aNorm; attribute vec2 aUV; attribute vec4 aVertCol;\n"
    "uniform mat4 uMVP; uniform mat4 uModel; uniform vec2 uUVScroll; uniform vec3 uLightDir;\n"
    "varying vec2 vUV; varying vec4 vVertCol; varying float vNdL; varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  vWorldPos = (uModel * vec4(aPos,1.0)).xyz; gl_Position = uMVP * vec4(aPos,1.0); vUV = aUV + uUVScroll; vVertCol = aVertCol;\n"
    "  vec3 wn = (uModel * vec4(aNorm,0.0)).xyz; float nl = length(wn);\n"
    "  float d = dot((nl>1e-4)?(wn/nl):vec3(0.0,1.0,0.0), normalize(uLightDir));\n"
    "  vNdL = 0.78 * max(d, 0.0) + 0.22 * abs(d);\n"
    "}\n";

const char* kFSTex =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform sampler2D uTex; uniform sampler2D uDmgTex; uniform float uHasDmgTex; uniform vec4 uColor; uniform float uEmissive; uniform float uUseVertCol; uniform float uAlphaBlend;\n"
    "uniform vec3 uLightCol; uniform vec3 uAmbCol; uniform vec3 uHeadPos; uniform vec3 uHeadDir; uniform float uHeadRange; uniform float uHeadPow;\n"
    "uniform vec3 uCamPos; uniform vec3 uFogCol; uniform float uFogDist;\n"
    "varying vec2 vUV; varying vec4 vVertCol; varying float vNdL; varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  mediump vec4 t = texture2D(uTex, vUV); if (uHasDmgTex > 0.5) { t = mix(t, texture2D(uDmgTex, vUV), clamp(vVertCol.a, 0.0, 1.0)); }\n"
    "  mediump vec4 vc = (uUseVertCol>0.5) ? vVertCol : vec4(1.0);\n"
    "  mediump float vcA = (uHasDmgTex > 0.5) ? 1.0 : vc.a;\n"
    "  mediump float a = (uAlphaBlend > 0.5 || uColor.a < 0.99 || vcA < 0.99) ? (t.a * uColor.a * vcA) : 1.0;\n"
    "  if (uEmissive > 0.5) { gl_FragColor = vec4(t.rgb * uColor.rgb * vc.rgb, a); return; }\n"
    "  mediump vec3 lit = uAmbCol + uLightCol * vNdL;\n"
    "  if (uHeadPow > 0.01) { vec3 toF = vWorldPos - uHeadPos; float dist = length(toF);\n"
    "    if (dist > 0.1 && dist < uHeadRange) { mediump float cone = clamp((dot(toF/dist, uHeadDir)-0.78)/0.18,0.0,1.0); mediump float att = 1.0 - dist/uHeadRange; lit += vec3(1.0,0.96,0.85)*(uHeadPow*cone*att*att); } }\n"
    "  mediump vec3 col = t.rgb * uColor.rgb * vc.rgb * min(lit, vec3(1.65));\n"
    "  mediump float fog = clamp((length(vWorldPos-uCamPos)-uFogDist*0.45)/max(1.0,uFogDist*0.55), 0.0, 1.0);\n"
    "  gl_FragColor = vec4(mix(col, uFogCol, fog*fog), a);\n"
    "}\n";

const char* kFSTexAlpha =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform sampler2D uTex; uniform sampler2D uDmgTex; uniform float uHasDmgTex; uniform vec4 uColor; uniform float uEmissive; uniform float uUseVertCol; uniform float uAlphaCut;\n"
    "uniform vec3 uLightCol; uniform vec3 uAmbCol; uniform vec3 uHeadPos; uniform vec3 uHeadDir; uniform float uHeadRange; uniform float uHeadPow;\n"
    "uniform vec3 uCamPos; uniform vec3 uFogCol; uniform float uFogDist;\n"
    "varying vec2 vUV; varying vec4 vVertCol; varying float vNdL; varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  mediump vec4 t = texture2D(uTex, vUV); if (uHasDmgTex > 0.5) { t = mix(t, texture2D(uDmgTex, vUV), clamp(vVertCol.a, 0.0, 1.0)); }\n"
    "  if (t.a < uAlphaCut) discard;\n"
    "  mediump vec4 vc = (uUseVertCol>0.5) ? vVertCol : vec4(1.0);\n"
    "  mediump float vcA = (uHasDmgTex > 0.5) ? 1.0 : vc.a;\n"
    "  mediump float a = (uColor.a < 0.99 || vcA < 0.99) ? (t.a * uColor.a * vcA) : 1.0;\n"
    "  if (uEmissive > 0.5) { gl_FragColor = vec4(t.rgb * uColor.rgb * vc.rgb, a); return; }\n"
    "  mediump vec3 lit = uAmbCol + uLightCol * vNdL;\n"
    "  if (uHeadPow > 0.01) { vec3 toF = vWorldPos - uHeadPos; float dist = length(toF);\n"
    "    if (dist > 0.1 && dist < uHeadRange) { mediump float cone = clamp((dot(toF/dist, uHeadDir)-0.78)/0.18,0.0,1.0); mediump float att = 1.0 - dist/uHeadRange; lit += vec3(1.0,0.96,0.85)*(uHeadPow*cone*att*att); } }\n"
    "  mediump vec3 col = t.rgb * uColor.rgb * vc.rgb * min(lit, vec3(1.65));\n"
    "  mediump float fog = clamp((length(vWorldPos-uCamPos)-uFogDist*0.45)/max(1.0,uFogDist*0.55), 0.0, 1.0);\n"
    "  gl_FragColor = vec4(mix(col, uFogCol, fog*fog), a);\n"
    "}\n";

const char* kFSTexObj =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform sampler2D uTex; uniform vec4 uColor; uniform float uUseVertCol;\n"
    "uniform vec3 uLightCol; uniform vec3 uAmbCol; uniform vec3 uHeadPos; uniform vec3 uHeadDir; uniform float uHeadRange; uniform float uHeadPow;\n"
    "uniform vec3 uCamPos; uniform vec3 uFogCol; uniform float uFogDist;\n"
    "varying vec2 vUV; varying vec4 vVertCol; varying float vNdL; varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  mediump vec4 t = texture2D(uTex, vUV);\n"
    "  mediump vec4 vc = (uUseVertCol>0.5) ? vVertCol : vec4(1.0);\n"
    "  mediump float a = (uColor.a < 0.99 || vc.a < 0.99) ? (t.a * uColor.a * vc.a) : 1.0;\n"
    "  mediump vec3 lit = uAmbCol + uLightCol * vNdL;\n"
    "  if (uHeadPow > 0.01) { vec3 toF = vWorldPos - uHeadPos; float dist = length(toF);\n"
    "    if (dist > 0.1 && dist < uHeadRange) { mediump float cone = clamp((dot(toF/dist, uHeadDir)-0.78)/0.18,0.0,1.0); mediump float att = 1.0 - dist/uHeadRange; lit += vec3(1.0,0.96,0.85)*(uHeadPow*cone*att*att); } }\n"
    "  mediump vec3 col = t.rgb * uColor.rgb * vc.rgb * min(lit, vec3(1.65));\n"
    "  mediump float fog = clamp((length(vWorldPos-uCamPos)-uFogDist*0.45)/max(1.0,uFogDist*0.55), 0.0, 1.0);\n"
    "  gl_FragColor = vec4(mix(col, uFogCol, fog*fog), a);\n"
    "}\n";

const char* kVSTexRefl =
    "attribute vec3 aPos; attribute vec3 aNorm; attribute vec2 aUV; attribute vec4 aVertCol;\n"
    "uniform mat4 uMVP; uniform mat4 uModel; uniform vec2 uUVScroll; uniform vec3 uLightDir;\n"
    "varying vec2 vUV; varying vec4 vVertCol; varying float vNdL; varying vec3 vWorldPos; varying vec3 vWorldNorm;\n"
    "void main(){\n"
    "  vWorldPos = (uModel * vec4(aPos,1.0)).xyz; gl_Position = uMVP * vec4(aPos,1.0); vUV = aUV + uUVScroll; vVertCol = aVertCol;\n"
    "  vec3 wn = (uModel * vec4(aNorm,0.0)).xyz; float nl = length(wn);\n"
    "  vWorldNorm = (nl>1e-4)?(wn/nl):vec3(0.0,1.0,0.0);\n"
    "  float d = dot(vWorldNorm, normalize(uLightDir));\n"
    "  vNdL = 0.78 * max(d, 0.0) + 0.22 * abs(d);\n"
    "}\n";

const char* kFSTexRefl =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform sampler2D uTex; uniform sampler2D uDmgTex; uniform float uHasDmgTex; uniform sampler2D uSpecTex; uniform float uHasSpecTex; uniform vec3 uSpecParams;\n"
    "uniform vec4 uColor; uniform float uAlphaTest; uniform float uEmissive; uniform float uUseVertCol; uniform float uAlphaBlend;\n"
    "uniform vec3 uLightCol; uniform vec3 uAmbCol; uniform vec3 uHeadPos; uniform vec3 uHeadDir; uniform float uHeadRange; uniform float uHeadPow;\n"
    "uniform vec3 uCamPos; uniform vec3 uFogCol; uniform float uFogDist; uniform vec3 uSkyTop; uniform vec3 uSkyHor; uniform vec3 uSunDir;\n"
    "varying vec2 vUV; varying vec4 vVertCol; varying float vNdL; varying vec3 vWorldPos; varying vec3 vWorldNorm;\n"
    "void main(){\n"
    "  mediump vec4 t = texture2D(uTex, vUV); if (uHasDmgTex > 0.5) { t = mix(t, texture2D(uDmgTex, vUV), clamp(vVertCol.a, 0.0, 1.0)); }\n"
    "  mediump vec4 vc = (uUseVertCol>0.5) ? vVertCol : vec4(1.0);\n"
    "  mediump float vcA = (uHasDmgTex > 0.5) ? 1.0 : vc.a;\n"
    "  mediump float a = (uAlphaBlend > 0.5 || uColor.a < 0.99 || vcA < 0.99) ? (t.a * uColor.a * vcA) : 1.0;\n"
    "  mediump vec3 lit = uAmbCol + uLightCol * vNdL;\n"
    "  mediump vec3 col = t.rgb * uColor.rgb * vc.rgb * min(lit, vec3(1.65));\n"
    "  vec3 dCam = uCamPos - vWorldPos;\n"
    "  mediump vec3 N = normalize(vWorldNorm); mediump vec3 V = normalize(dCam);\n"
    "  mediump float ndv = dot(N, V); if (ndv < 0.0) { N = -N; ndv = -ndv; }\n"
    "  mediump float sMask = (uHasSpecTex > 0.5) ? clamp(0.20 + dot(texture2D(uSpecTex, vUV).rgb, vec3(0.3333)) * 1.25, 0.0, 1.0) : 1.0;\n"
    "  mediump vec3 H = normalize(uSunDir + V);\n"
    "  mediump float sp = pow(max(dot(N, H), 0.0), max(4.0, uSpecParams.z)) * uSpecParams.x * sMask;\n"
    "  mediump vec3 R = reflect(-V, N);\n"
    "  mediump float om = 1.0 - ndv; mediump float fres = 0.24 + 0.76 * (om * om * om);\n"
    "  mediump vec3 envC = (R.y >= 0.0) ? mix(uSkyHor, uSkyTop, sqrt(clamp(R.y, 0.0, 1.0))) : mix(uSkyHor * 0.60, vec3(0.16, 0.17, 0.18), clamp(-R.y * 2.5, 0.0, 1.0));\n"
    "  col += uLightCol * (sp * 1.15) + envC * (uSpecParams.y * fres * sMask * 1.10);\n"
    "  mediump float fog = clamp((length(dCam)-uFogDist*0.45)/max(1.0,uFogDist*0.55), 0.0, 1.0);\n"
    "  gl_FragColor = vec4(mix(col, uFogCol, fog*fog), a);\n"
    "}\n";

const char* kVSTerr =
    "attribute vec3 aPos; attribute vec3 aNorm; attribute vec2 aUV;\n"
    "uniform mat4 uMVP; uniform vec2 uWorldSize; uniform vec3 uLightDir; uniform vec3 uCamPos; uniform float uFogDist;\n"
    "varying vec2 vUV; varying vec2 vSplatUV; varying vec2 vWorldXZ; varying float vNdL; varying vec3 vWorldPos; varying float vFog;\n"
    "void main(){\n"
    "  vWorldPos = aPos; vWorldXZ = aPos.xz; vSplatUV = aPos.xz / max(uWorldSize, vec2(1.0)); gl_Position = uMVP * vec4(aPos,1.0); vUV = aUV;\n"
    "  float nl = length(aNorm); float d = dot((nl>1e-4)?(aNorm/nl):vec3(0.0,1.0,0.0), normalize(uLightDir));\n"
    "  vNdL = 0.78 * max(d, 0.0) + 0.22 * abs(d);\n"
    "  float fg = clamp((length(aPos - uCamPos) - uFogDist * 0.45) / max(1.0, uFogDist * 0.55), 0.0, 1.0); vFog = fg * fg;\n"
    "}\n";

const char* kFSTerr =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform sampler2D uSplat; uniform sampler2D uLayer0; uniform sampler2D uLayer1; uniform sampler2D uLayer2; uniform sampler2D uLayer3; uniform sampler2D uLayer4;\n"
    "uniform vec3 uScales012; uniform vec2 uScales34; uniform float uHasSplat; uniform float uNumDetails;\n"
    "uniform vec3 uLightCol; uniform vec3 uAmbCol; uniform vec3 uHeadPos; uniform vec3 uHeadDir; uniform float uHeadRange; uniform float uHeadPow;\n"
    "uniform vec3 uFogCol;\n"
    "varying vec2 vUV; varying vec2 vSplatUV; varying vec2 vWorldXZ; varying float vNdL; varying vec3 vWorldPos; varying float vFog;\n"
    "void main(){\n"
    "  mediump vec3 base = (uHasSplat>0.5) ? texture2D(uLayer0, vWorldXZ*uScales012.x).rgb : texture2D(uLayer0, vUV).rgb;\n"
    "  if (uHasSplat > 0.5) { mediump vec4 sp = texture2D(uSplat, clamp(vSplatUV,0.0,1.0));\n"
    "    if (uNumDetails > 0.5 && sp.r > 0.004) base = mix(base, texture2D(uLayer1, vWorldXZ*uScales012.y).rgb, sp.r);\n"
    "    if (uNumDetails > 1.5 && sp.g > 0.004) base = mix(base, texture2D(uLayer2, vWorldXZ*uScales012.z).rgb, sp.g);\n"
    "    if (uNumDetails > 2.5 && sp.b > 0.004) base = mix(base, texture2D(uLayer3, vWorldXZ*uScales34.x).rgb, sp.b);\n"
    "    if (uNumDetails > 3.5 && sp.a > 0.004) base = mix(base, texture2D(uLayer4, vWorldXZ*uScales34.y).rgb, sp.a); }\n"
    "  mediump vec3 lit = uAmbCol + uLightCol * vNdL;\n"
    "  if (uHeadPow > 0.01) { vec3 toF = vWorldPos - uHeadPos; float dist = length(toF);\n"
    "    if (dist > 0.1 && dist < uHeadRange) { mediump float cone = clamp((dot(toF/dist, uHeadDir)-0.78)/0.18,0.0,1.0); mediump float att = 1.0 - dist/uHeadRange; lit += vec3(1.0,0.96,0.85)*(uHeadPow*cone*att*att); } }\n"
    "  mediump vec3 col = base * min(lit, vec3(1.65));\n"
    "  gl_FragColor = vec4(mix(col, uFogCol, vFog), 1.0);\n"
    "}\n";

const char* kVSSky = "attribute vec3 aPos; uniform mat4 uMVP; varying vec3 vDir;\nvoid main(){ vDir = aPos; vec4 p = uMVP * vec4(aPos,1.0); gl_Position = p.xyww; }\n";
const char* kFSSky =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform vec3 uSkyTop; uniform vec3 uSkyHor; uniform vec3 uSunDir; uniform vec3 uSunCol; uniform float uTime; varying vec3 vDir;\n"
    "float h21(vec2 p){ return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }\n"
    "float vn(vec2 p){ vec2 i=floor(p), f=fract(p); vec2 u=f*f*(3.0-2.0*f);\n"
    "  return mix(mix(h21(i),h21(i+vec2(1.0,0.0)),u.x), mix(h21(i+vec2(0.0,1.0)),h21(i+vec2(1.0,1.0)),u.x), u.y); }\n"
    "float fbm(vec2 p){ float v=0.0, a=0.5; for(int k=0;k<4;k++){ v+=a*vn(p); p=p*2.07+vec2(1.7,9.2); a*=0.5; } return v; }\n"
    "void main(){\n"
    "  vec3 d = normalize(vDir); vec3 sky = mix(uSkyHor, uSkyTop, pow(clamp(d.y,0.0,1.0), 0.55));\n"
    "  if (d.y < 0.0) sky = mix(uSkyHor, uSkyHor*0.42, clamp(-d.y*4.0,0.0,1.0));\n"
    "  float sd = max(dot(d, normalize(uSunDir)), 0.0);\n"
    "  sky += uSunCol * (pow(sd,14.0)*0.30 + smoothstep(0.9982,0.9995,sd)*1.35);\n"
    "  if (d.y > 0.025) {\n"
    "    vec2 cuv = d.xz / (d.y + 0.14) * 1.45 + vec2(uTime * 0.004, uTime * 0.0018);\n"
    "    float n = fbm(cuv);\n"
    "    float cl = smoothstep(0.46, 0.78, n) * smoothstep(0.025, 0.22, d.y);\n"
    "    vec3 clCol = mix(uSkyHor * 0.92 + vec3(0.14), vec3(0.98, 0.99, 1.0) * (0.45 + 0.55 * clamp(uSunCol.r + 0.2, 0.0, 1.0)), smoothstep(0.48, 0.85, n));\n"
    "    sky = mix(sky, clCol, cl * 0.78);\n"
    "  }\n"
    "  gl_FragColor = vec4(sky, 1.0);\n"
    "}\n";

const char* kVSShadowCast =
    "precision highp float;\n"
    "attribute vec3 aPos; uniform mat4 uMVP; varying float vZ;\n"
    "void main(){ vec4 p = uMVP * vec4(aPos, 1.0); gl_Position = p; vZ = (p.z / max(p.w, 1e-4)) * 0.5 + 0.5; }\n";
const char* kFSShadowCast =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "varying float vZ;\n"
    "void main(){ float zv = clamp(vZ, 0.0, 0.99999) * 255.0; float r = floor(zv); float g = zv - r; gl_FragColor = vec4(r / 255.0, g, 0.0, 0.0); }\n";

const char* kVSShadowRecv =
    "precision highp float;\n"
    "attribute vec3 aPos; uniform mat4 uMVP; uniform mat4 uModel; uniform mat4 uShadowMat; varying vec4 vShPos;\n"
    "void main(){ vec4 wp = uModel * vec4(aPos, 1.0); gl_Position = uMVP * vec4(aPos, 1.0); vShPos = uShadowMat * wp; }\n";
const char* kFSShadowRecv =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform sampler2D uShadowTex; uniform float uTexel; varying vec4 vShPos;\n"
    "float shTap(vec2 uv, float zr){ vec4 s = texture2D(uShadowTex, uv); if (s.a >= 0.5) return 0.0; float sz = s.r + s.g * (1.0 / 255.0); return (zr > sz + 0.0055) ? 1.0 : 0.0; }\n"
    "void main(){\n"
    "  vec3 sc = vShPos.xyz / max(vShPos.w, 1e-4) * 0.5 + 0.5;\n"
    "  if (sc.x < 0.01 || sc.x > 0.99 || sc.y < 0.01 || sc.y > 0.99 || sc.z < 0.0 || sc.z > 1.0) discard;\n"
    "  vec2 tp = sc.xy * (1.0 / uTexel) - 0.5;\n"
    "  vec2 f = fract(tp);\n"
    "  vec2 b = (floor(tp) + 0.5) * uTexel;\n"
    "  float hit = mix(mix(shTap(b, sc.z), shTap(b + vec2(uTexel, 0.0), sc.z), f.x),\n"
    "                  mix(shTap(b + vec2(0.0, uTexel), sc.z), shTap(b + vec2(uTexel, uTexel), sc.z), f.x), f.y);\n"
    "  if (hit < 0.01) discard;\n"
    "  float edge = smoothstep(0.01, 0.14, min(min(sc.x, 1.0 - sc.x), min(sc.y, 1.0 - sc.y)));\n"
    "  float k = mix(1.0, 0.44, hit * edge);\n"
    "  gl_FragColor = vec4(k, k * 1.01, k * 1.05, 1.0);\n"
    "}\n";

const char* kVSWater = "attribute vec3 aPos; uniform mat4 uMVP; varying vec3 vWorldPos;\nvoid main(){ vWorldPos = aPos; gl_Position = uMVP * vec4(aPos,1.0); }\n";
const char* kFSWater =
    "#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n"
    "uniform vec3 uCamPos; uniform float uTime; uniform vec3 uSunDir; uniform vec3 uSkyCol; uniform vec3 uLightCol; uniform vec3 uFogCol; uniform float uFogDist;\n"
    "varying vec3 vWorldPos;\n"
    "void main(){\n"
    "  vec2 p = vWorldPos.xz; float w1 = sin(p.x*0.19+uTime*1.8)+cos(p.y*0.23-uTime*1.4), w2 = sin((p.x+p.y)*0.41-uTime*2.5);\n"
    "  float gx = 0.19*cos(p.x*0.19+uTime*1.8)+0.205*cos((p.x+p.y)*0.41-uTime*2.5), gz = -0.23*sin(p.y*0.23-uTime*1.4)+0.205*cos((p.x+p.y)*0.41-uTime*2.5);\n"
    "  vec3 N = normalize(vec3(-gx*0.16, 1.0, -gz*0.16)), V = normalize(uCamPos - vWorldPos); if (V.y < 0.0) N = -N;\n"
    "  float fres = pow(1.0 - max(dot(N,V),0.0), 3.0);\n"
    "  vec3 base = mix(vec3(0.04,0.20,0.30)*max(vec3(0.25),uLightCol+vec3(0.2)), vec3(0.10,0.38,0.48)*max(vec3(0.30),uLightCol+vec3(0.25)), 0.35+0.15*clamp(w1+w2,-1.0,1.0));\n"
    "  vec3 col = mix(base, uSkyCol, clamp(0.18+fres*0.72,0.0,0.90)) + uLightCol * (pow(max(dot(reflect(-V,N), normalize(uSunDir)),0.0),48.0)*1.15);\n"
    "  float fog = clamp((length(vWorldPos-uCamPos)-uFogDist*0.45)/max(1.0,uFogDist*0.55), 0.0, 1.0);\n"
    "  gl_FragColor = vec4(mix(col, uFogCol, fog*fog), clamp(0.68+fres*0.26, 0.65, 0.96));\n"
    "}\n";
const char* kVSTexUI =
    "attribute vec2 aPos; attribute vec2 aUV; attribute vec4 aCol; uniform vec2 uScr; uniform float uFlipY;\n"
    "varying vec2 vUV; varying vec4 vCol;\n"
    "void main(){ gl_Position = vec4(aPos.x/uScr.x*2.0-1.0, (1.0-aPos.y/uScr.y*2.0)*uFlipY, 0.0, 1.0); vUV = aUV; vCol = aCol; }\n";
const char* kFSTexUI =
    "precision mediump float; uniform sampler2D uTex; varying vec2 vUV; varying vec4 vCol;\n"
    "void main(){ vec4 t = texture2D(uTex, vUV); gl_FragColor = vec4(t.rgb * vCol.rgb, t.a * vCol.a); }\n";
const char* kVSUI =
    "attribute vec2 aPos; attribute vec4 aCol; uniform vec2 uScr; varying vec4 vCol;\n"
    "void main(){ gl_Position = vec4(aPos.x/uScr.x*2.0-1.0, 1.0-aPos.y/uScr.y*2.0, 0.0, 1.0); vCol = aCol; }\n";
const char* kFSUI =
    "precision mediump float; varying vec4 vCol;\n"
    "void main(){ gl_FragColor = vCol; }\n";

unsigned compileShader(unsigned type, const char* src, std::string& err)
{
    unsigned s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    int ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char log[512]; int n = 0; glGetShaderInfoLog(s, sizeof(log) - 1, &n, log); log[n] = 0;
        err += std::string("shader: ") + log + "\n";
        glDeleteShader(s); return 0;
    }
    return s;
}

unsigned linkProgram(const char* vs, const char* fs, std::string& err)
{
    unsigned v = compileShader(GL_VERTEX_SHADER, vs, err), f = compileShader(GL_FRAGMENT_SHADER, fs, err);
    if (!v || !f) return 0;
    unsigned p = glCreateProgram();
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    int ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { err += "program link failed\n"; return 0; }
    return p;
}

void mul4(const float* a, const float* b, float* o)
{
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
        {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
            o[c * 4 + r] = s;
        }
}
void perspective(float fovy, float aspect, float n, float f, float* m)
{
    float t = 1.0f / std::tan(fovy * 0.5f);
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = t / aspect; m[5] = t; m[10] = (f + n) / (n - f); m[11] = -1; m[14] = 2 * f * n / (n - f);
}
void lookAt(const float* e, const float* c, const float* up_in, float* m)
{
    float z[3] = {e[0] - c[0], e[1] - c[1], e[2] - c[2]};
    float zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
    if (zl > 1e-6f) for (float& v : z) v /= zl; else { z[0] = 0; z[1] = 0; z[2] = 1; }
    float up[3] = {up_in[0], up_in[1], up_in[2]};
    float x[3] = {up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0]};
    float xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    if (xl < 1e-6f)
    {
        float alt[3] = {0, 0, 1};
        x[0] = alt[1] * z[2] - alt[2] * z[1]; x[1] = alt[2] * z[0] - alt[0] * z[2]; x[2] = alt[0] * z[1] - alt[1] * z[0];
        xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
    }
    if (xl > 1e-6f) for (float& v : x) v /= xl;
    float y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
    m[0] = x[0]; m[1] = y[0]; m[2] = z[0]; m[3] = 0;
    m[4] = x[1]; m[5] = y[1]; m[6] = z[1]; m[7] = 0;
    m[8] = x[2]; m[9] = y[2]; m[10] = z[2]; m[11] = 0;
    m[12] = -(x[0] * e[0] + x[1] * e[1] + x[2] * e[2]);
    m[13] = -(y[0] * e[0] + y[1] * e[1] + y[2] * e[2]);
    m[14] = -(z[0] * e[0] + z[1] * e[1] + z[2] * e[2]);
    m[15] = 1;
}

float sunShade(const float* a, const float* b, const float* c)
{
    float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    float l = std::sqrt(nx * nx + ny * ny + nz * nz);
    if (l < 1e-7f) return 0.7f;
    float d = (nx * 0.45f + ny * 0.82f + nz * 0.35f) / l;
    return 0.48f + 0.52f * std::fabs(d);
}

double nowSec()
{
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

float wrapPi(float a)
{
    if (!std::isfinite(a)) return 0.0f;
    a = std::fmod(a + 3.14159265f, 6.2831853f);
    if (a < 0.0f) a += 6.2831853f;
    return a - 3.14159265f;
}

std::string SanitizeAscii(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s)
    {
        if (c == '\n' || c == '\t' || c >= 32) out.push_back((char)c);
    }
    return out;
}

struct BtnSwatch { float br, bg, bb, ar, ag, ab; const char* en; const char* ru; };
static constexpr int kNumBtnSwatches = 13;
static const BtnSwatch kBtnSwatches[kNumBtnSwatches] = {
    {0.15f, 0.19f, 0.24f, 0.46f, 0.55f, 0.68f, "Default", "Станд."},
    {0.10f, 0.34f, 0.22f, 0.24f, 0.88f, 0.52f, "Emerald", "Изумруд"},
    {0.38f, 0.12f, 0.16f, 0.94f, 0.30f, 0.36f, "Crimson", "Красный"},
    {0.38f, 0.24f, 0.08f, 0.96f, 0.62f, 0.18f, "Amber",   "Янтарь"},
    {0.16f, 0.26f, 0.34f, 0.38f, 0.82f, 0.96f, "Cyan",    "Голубой"},
    {0.12f, 0.24f, 0.34f, 0.28f, 0.74f, 0.96f, "Blue",    "Синий"},
    {0.32f, 0.14f, 0.16f, 0.88f, 0.34f, 0.34f, "Red",     "Алый"},
    {0.26f, 0.13f, 0.38f, 0.76f, 0.42f, 0.98f, "Violet",  "Фиолет."},
    {0.36f, 0.11f, 0.26f, 0.95f, 0.34f, 0.68f, "Pink",    "Розовый"},
    {0.35f, 0.29f, 0.06f, 0.96f, 0.82f, 0.22f, "Gold",    "Золото"},
    {0.18f, 0.34f, 0.08f, 0.56f, 0.94f, 0.24f, "Lime",    "Лайм"},
    {0.07f, 0.08f, 0.11f, 0.32f, 0.36f, 0.44f, "Stealth", "Тёмный"},
    {0.30f, 0.34f, 0.40f, 0.86f, 0.90f, 0.96f, "Frost",   "Светлый"}
};
static const int kThemeStyleMap[7][7] = {
    {0, 0, 0, 0, 0, 0, 0},
    {0, 1, 2, 3, 4, 5, 6},
    {11, 4, 8, 7, 4, 5, 8},
    {11, 1, 2, 9, 6, 3, 2},
    {11, 10, 3, 9, 1, 1, 6},
    {7, 4, 8, 7, 5, 7, 2},
    {11, 11, 11, 11, 11, 11, 6}
};
const char* BtnThemeName(int th, bool ru)
{
    static const char* en[8] = {"Classic", "Vivid", "Cyber", "Racing", "Forest", "Purple", "Stealth", "Custom"};
    static const char* r[8]  = {"Класс.", "Яркая", "Кибер", "Гоночн.", "Лесная", "Фиолет.", "Тёмная", "Своя"};
    return (ru ? r : en)[th & 7];
}
const char* BtnTextColName(int tc, bool ru)
{
    static const char* en[5] = {"White", "Cyan", "Gold", "Green", "Pink"};
    static const char* r[5]  = {"Белый", "Голубой", "Золотой", "Зелёный", "Розовый"};
    return (ru ? r : en)[(tc >= 0 && tc < 5) ? tc : 0];
}
bool ParseHexColor(const std::string& s, uint32_t& outHex)
{
    std::string h;
    for (unsigned char c : s) {
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))
            h.push_back((c >= 'a' && c <= 'f') ? (char)(c - 32) : (char)c);
    }
    if (h.size() == 3) { char b[7] = {h[0],h[0],h[1],h[1],h[2],h[2],0}; h = b; }
    if (h.size() != 6) return false;
    uint32_t v = (uint32_t)std::strtoul(h.c_str(), nullptr, 16);
    outHex = 0x01000000u | (v & 0xFFFFFFu);
    return true;
}
std::string FormatHexColor(uint32_t hv)
{
    char b[16]; std::snprintf(b, sizeof(b), "#%06X", (unsigned)(hv & 0xFFFFFFu));
    return std::string(b);
}
static constexpr float kSlowMoVals[6] = {0.75f, 0.5f, 0.25f, 0.1f, 0.05f, 0.02f};
static constexpr const char* kSlowMoLabels[6] = {"0.75x", "0.5x", "0.25x", "0.1x", "0.05x", "0.02x"};

const char* KeyActionName(int a)
{
    static const char* kNames[Game::KA_COUNT] = {
        "Gas / Throttle", "Brake / Reverse", "Steer Left", "Steer Right",
        "Handbrake (Hold)", "Park Brake Toggle", "Horn / Siren", "Starter (Hold)",
        "Ignition On/Off", "Gearbox Mode", "Shift Up / +", "Shift Down / -", "Clutch (Hold)",
        "Headlights", "Blink Left", "Blink Right", "Hazard Lights", "Beacons",
        "Diff Lock", "Transfer Case", "Hook/Tie Lock", "Switch Camera", "Center Camera",
        "Next Vehicle", "Wireframe", "Reset Vehicle", "Node Grabber", "Survey Map", "Repair / Move (Hold)"
    };
    return (a >= 0 && a < Game::KA_COUNT) ? kNames[a] : "?";
}

std::string KeyCodeName(int kc)
{
    if (kc >= 29 && kc <= 54) return std::string(1, (char)('A' + (kc - 29)));
    if (kc >= 7 && kc <= 16) return std::string(1, (char)('0' + (kc - 7)));
    if (kc >= 131 && kc <= 142) return "F" + std::to_string(kc - 130);
    switch (kc)
    {
    case 19: return "UP"; case 20: return "DOWN"; case 21: return "LEFT"; case 22: return "RIGHT";
    case 55: return ","; case 56: return "."; case 59: return "LSHIFT"; case 60: return "RSHIFT";
    case 61: return "TAB"; case 62: return "SPACE"; case 57: return "LALT"; case 58: return "RALT"; case 66: return "ENTER"; case 67: return "BACKSPACE"; case 112: return "DEL";
    case 69: return "-"; case 70: return "="; case 71: return "["; case 72: return "]";
    case 73: return "\\"; case 74: return ";"; case 75: return "'"; case 76: return "/";
    case 113: return "LCTRL"; case 114: return "RCTRL";
    default: return "KEY#" + std::to_string(kc);
    }
}

void MpColorRGB(int colIdx, float& r, float& g, float& b)
{
    static const float kPal[][3] = {
        {0.10f,0.88f,0.20f}, {0.15f,0.55f,0.95f}, {1.00f,0.55f,0.10f}, {1.00f,0.85f,0.15f},
        {0.80f,1.00f,0.15f}, {1.00f,0.25f,0.25f}, {0.72f,0.72f,0.75f}, {0.20f,0.75f,0.25f},
        {0.88f,0.45f,0.15f}, {0.88f,0.68f,0.15f}, {0.65f,0.85f,0.15f}, {0.88f,0.22f,0.22f},
        {0.85f,0.85f,0.88f}, {0.55f,1.00f,0.55f}, {0.55f,0.82f,1.00f}, {1.00f,0.78f,0.55f},
        {1.00f,0.92f,0.55f}, {0.70f,0.55f,1.00f}, {0.95f,0.25f,0.85f}, {1.00f,0.55f,0.55f}
    };
    const int n = (int)(sizeof(kPal) / sizeof(kPal[0]));
    int i = (colIdx >= 0 && colIdx < n) ? colIdx : (std::abs(colIdx) % n);
    r = kPal[i][0]; g = kPal[i][1]; b = kPal[i][2];
}

void uploadStaticMeshGPU(const std::vector<ogremesh::MeshVert>& lv, const std::vector<uint16_t>& idx,
                         unsigned& outVbo, unsigned& outIbo, int& outIdxCount)
{
    outVbo = 0; outIbo = 0; outIdxCount = 0;
    if (lv.empty() || idx.empty()) return;
    std::vector<float> buf(lv.size() * 12);
    for (size_t i = 0; i < lv.size(); i++)
    {
        float* d = &buf[i * 12];
        d[0]=lv[i].x; d[1]=lv[i].y; d[2]=lv[i].z; d[3]=lv[i].nx; d[4]=lv[i].ny; d[5]=lv[i].nz;
        d[6]=lv[i].u; d[7]=lv[i].v; d[8]=lv[i].r; d[9]=lv[i].g; d[10]=lv[i].b; d[11]=lv[i].a;
    }
    glGenBuffers(1, &outVbo);
    glBindBuffer(GL_ARRAY_BUFFER, outVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(buf.size() * sizeof(float)), buf.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    glGenBuffers(1, &outIbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, outIbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(uint16_t)), idx.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    outIdxCount = (int)idx.size();
}

void syncDynMeshGPU(const std::vector<float>& verts, const std::vector<uint16_t>& idx,
                    unsigned& vbo, unsigned& ibo, bool& inited)
{
    if (verts.empty() || idx.empty()) return;
    if (!inited || !vbo || !ibo)
    {
        if (!vbo) glGenBuffers(1, &vbo);
        if (!ibo) glGenBuffers(1, &ibo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(float)), verts.data(), GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * sizeof(uint16_t)), idx.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        inited = true;
    }
    else
    {
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(verts.size() * sizeof(float)), verts.data(), GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
}

} // namespace
extern "C" { double g_rorProfSwapMs = 0.0, g_rorProfPreSwapSec = 0.0; }

// ------------------------------------------------------------------ настройки
void Game::setModDirs(const std::vector<std::string>& dirs)
{
    dirs_ = dirs;
    loadSettings();
    sound_.setEnabled(cfg_.enableSound);
    sound_.setMenuMusicEnabled(cfg_.menuMusic);
    sound_.setEngineVolume(cfg_.engineVolPct / 100.0f);
    sound_.setImpactVolume(cfg_.impactVolPct / 100.0f);
    if (!dirs_.empty()) repo_.setThumbCacheDir(dirs_.back() + "/repo_thumbs");
}

void Game::setAssetManager(AAssetManager* mgr)
{
    SetModAssetManager(mgr);
    sound_.init(mgr);
}

void Game::setAudioPaused(bool p)
{
    sound_.setPaused(p);
}

void Game::loadSettings()
{
    for (const std::string& d : dirs_)
    {
        std::ifstream f(d + "/ror_settings.cfg");
        if (!f) continue;
        std::string line;
        bool hasBtnTheme = false;
        while (std::getline(f, line))
        {
            size_t eq = line.find('=');
            if (eq == std::string::npos) continue;
            std::string k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "btnScale") cfg_.btnScale = std::min(1.4f, std::max(0.6f, (float)std::atof(v.c_str())));
            else if (k == "btnOpacity") cfg_.btnOpacity = std::min(1.0f, std::max(0.2f, (float)std::atof(v.c_str())));
            else if (k == "fov1st") cfg_.fov1stDeg = std::min(95.0f, std::max(35.0f, (float)std::atof(v.c_str())));
            else if (k == "fov3rd") cfg_.fov3rdDeg = std::min(85.0f, std::max(40.0f, (float)std::atof(v.c_str())));
            else if (k == "fpsLimit") { int lim = std::atoi(v.c_str()); cfg_.fpsLimit = (lim <= 0) ? 0 : std::min(240, std::max(15, lim)); }
            else if (k == "timeOfDay") { cfg_.timeOfDay = std::min(2, std::max(0, std::atoi(v.c_str()))); if (!cfg_.timeHoursLoaded) cfg_.timeOfDayHours = (cfg_.timeOfDay==0)?13.f:(cfg_.timeOfDay==1?19.25f:23.f); }
            else if (k == "timeHours") { cfg_.timeOfDayHours = std::fmod(std::max(0.f, (float)std::atof(v.c_str())), 24.f); cfg_.timeHoursLoaded = true; }
            else if (k == "timeSpeed") cfg_.timeSpeed = std::max(0.f, std::min(3600.f, (float)std::atof(v.c_str())));
            else if (k == "timeInMenu") cfg_.timeInMenu = (std::atoi(v.c_str()) != 0);
            else if (k == "gfxPreset") cfg_.gfxPreset = std::max(0, std::min(4, std::atoi(v.c_str())));
            else if (k == "classicAutoGear") cfg_.classicAutoGear = (v == "1");
            else if (k == "showHudDebug") cfg_.hudFpsMode = (v == "1") ? 1 : 0;
            else if (k == "hudFpsMode") cfg_.hudFpsMode = std::max(0, std::min(3, std::atoi(v.c_str())));
            else if (k == "showHudBeams") cfg_.showHudBeams = (std::atoi(v.c_str()) != 0);
            else if (k == "showHudProf") cfg_.showHudProf = (std::atoi(v.c_str()) != 0);
            else if (k == "enableCharacter") cfg_.enableCharacter = (v == "1");
            else if (k == "showBgBtn") cfg_.showBgSwitchBtn = (v == "1");
            else if (k == "repoUseModsDir") cfg_.repoUseModsDir = (v == "1");
            else if (k == "raceResetPenalty") cfg_.raceResetPenalty = (std::atoi(v.c_str()) != 0);
            else if (k == "camInvertX") cfg_.camInvertX = (std::atoi(v.c_str()) != 0);
            else if (k == "camInvertY") cfg_.camInvertY = (std::atoi(v.c_str()) != 0);
            else if (k == "steerMode") cfg_.steerMode = std::min(2, std::max(0, std::atoi(v.c_str())));
            else if (k == "steerPreset") cfg_.steerPreset = std::min(4, std::max(0, std::atoi(v.c_str())));
            else if (k == "steerSpeedPct") { int sp = std::atoi(v.c_str()); cfg_.steerSpeedPct = (sp <= 0) ? 0 : std::min(200, std::max(40, sp)); }
            else if (k == "steerReturnPct") { int rp = std::atoi(v.c_str()); cfg_.steerReturnPct = (rp <= 0) ? 0 : std::min(200, std::max(50, rp)); }
            else if (k == "steerSensPct") cfg_.steerSensPct = std::min(150, std::max(50, std::atoi(v.c_str())));
            else if (k == "btnVisualStyle") cfg_.btnVisualStyle = std::min(4, std::max(0, std::atoi(v.c_str())));
            else if (k == "btnIconPack") cfg_.btnIconPack = std::min(4, std::max(0, std::atoi(v.c_str())));
            else if (k == "btnIconBoxMode") cfg_.btnIconBoxMode = std::min(2, std::max(0, std::atoi(v.c_str())));
            else if (k == "btnIconLabels") cfg_.btnIconLabels = (std::atoi(v.c_str()) != 0);
            else if (k == "btnScaleW") cfg_.btnScaleW = std::min(1.60f, std::max(0.50f, (float)std::atof(v.c_str())));
            else if (k == "btnScaleH") cfg_.btnScaleH = std::min(1.60f, std::max(0.50f, (float)std::atof(v.c_str())));
            else if (k == "smoothScroll") cfg_.smoothScroll = (std::atoi(v.c_str()) != 0);
            else if (k == "splitSettings") cfg_.splitSettings = (std::atoi(v.c_str()) != 0);
            else if (k == "autoSlowMo") cfg_.autoSlowMo = (std::atoi(v.c_str()) != 0);
            else if (k == "slowMoCycle") cfg_.slowMoCycle = (std::atoi(v.c_str()) != 0);
            else if (k == "slowMoSingle") cfg_.slowMoSingleIdx = std::max(0, std::min(5, std::atoi(v.c_str())));
            else if (k == "slowMoMask") { int m = std::atoi(v.c_str()) & 0x3F; cfg_.slowMoMask = m ? m : (1 << 2); }
            else if (k == "btnTextHex") cfg_.textHex = (uint32_t)std::strtoul(v.c_str(), nullptr, 16);
            else if (k == "btnStyleHex") {
                unsigned int hs[7] = {0};
                if (std::sscanf(v.c_str(), "%x,%x,%x,%x,%x,%x,%x", &hs[0],&hs[1],&hs[2],&hs[3],&hs[4],&hs[5],&hs[6]) == 7)
                    for (int i = 0; i < 7; i++) cfg_.styleHex[i] = hs[i];
            }
            else if (k == "originalCam") cfg_.originalCam = (std::atoi(v.c_str()) != 0);
            else if (k == "hudPreset") cfg_.hudPreset = std::min(3, std::max(0, std::atoi(v.c_str())));
            else if (k.rfind("hud_", 0) == 0)
            {
                int pi = -1, si = -1, cidx = 0, hid = 0; unsigned int hx = 0; float cx = 0.5f, cy = 0.5f, sc = 1.0f;
                int nf = std::sscanf(v.c_str(), "%f,%f,%f,%d,%x,%d", &cx, &cy, &sc, &cidx, &hx, &hid);
                if (std::sscanf(k.c_str() + 4, "%d_%d", &pi, &si) == 2 &&
                    pi >= 0 && pi < 4 && si >= 0 && si < HS_COUNT && nf >= 3)
                {
                    cfg_.hudPresets[pi][si].custom = true;
                    cfg_.hudPresets[pi][si].cx = std::min(0.98f, std::max(0.02f, cx));
                    cfg_.hudPresets[pi][si].cy = std::min(0.98f, std::max(0.02f, cy));
                    cfg_.hudPresets[pi][si].scale = std::min(2.2f, std::max(0.45f, sc));
                    cfg_.hudPresets[pi][si].colorIdx = std::max(0, std::min(kNumBtnSwatches, cidx));
                    if (nf >= 5) cfg_.hudPresets[pi][si].hexColor = hx;
                    if (nf >= 6) cfg_.hudPresets[pi][si].hidden = (hid != 0);
                }
            }
            else if (k == "course") cfg_.enableCourse = (std::atoi(v.c_str()) != 0);
            else if (k == "rorDrag") cfg_.rorDrag = (std::atoi(v.c_str()) != 0);
            else if (k == "vividTheme") cfg_.vividTheme = (std::atoi(v.c_str()) != 0);
            else if (k == "btnTheme") { cfg_.btnTheme = std::max(0, std::min(7, std::atoi(v.c_str()))); hasBtnTheme = true; }
            else if (k == "btnTextCol") cfg_.btnTextColor = std::max(0, std::min(4, std::atoi(v.c_str())));
            else if (k == "btnStyleCol") {
                int scs[7]{};
                if (std::sscanf(v.c_str(), "%d,%d,%d,%d,%d,%d,%d", &scs[0],&scs[1],&scs[2],&scs[3],&scs[4],&scs[5],&scs[6]) == 7)
                    for (int i = 0; i < 7; i++) cfg_.styleColors[i] = std::max(0, std::min(kNumBtnSwatches - 1, scs[i]));
            }
            else if (k == "enableSound") cfg_.enableSound = (std::atoi(v.c_str()) != 0);
            else if (k == "menuMusic") cfg_.menuMusic = (std::atoi(v.c_str()) != 0);
        else if (k == "engineVolPct") cfg_.engineVolPct = std::max(0, std::min(100, std::atoi(v.c_str())));
        else if (k == "impactVolPct") cfg_.impactVolPct = std::max(0, std::min(100, std::atoi(v.c_str())));
            else if (k == "lang") cfg_.langRu = (v == "ru" || v == "1");
            else if (k == "rorDash") cfg_.dashMode = std::max(0, std::min(2, std::atoi(v.c_str())));
            else if (k == "radialHud") cfg_.radialHud = (std::atoi(v.c_str()) != 0);
            else if (k == "renderScale") { int rs = std::atoi(v.c_str()); cfg_.renderScalePct = (rs<=20)?15:((rs<=30)?25:((rs<=42)?35:((rs<=57)?50:((rs<=70)?65:((rs<=80)?75:((rs<=92)?85:100)))))); }
            else if (k == "gfxDist") cfg_.gfxDistMode = std::max(0, std::min(4, std::atoi(v.c_str())));
            else if (k == "gfxSplat") cfg_.gfxSplat = (std::atoi(v.c_str()) != 0);
            else if (k == "gfxLights") cfg_.gfxLights = (std::atoi(v.c_str()) != 0);
            else if (k == "gfxParticles") cfg_.gfxParticles = (std::atoi(v.c_str()) != 0);
            else if (k == "gfxMirrors") cfg_.gfxMirrors = (std::atoi(v.c_str()) != 0);
            else if (k == "gfxMirrors3rd") cfg_.gfxMirrors3rd = (std::atoi(v.c_str()) != 0);
            else if (k == "gfxRefl") cfg_.gfxReflections = (std::atoi(v.c_str()) != 0);
            else if (k == "gfxShadows") cfg_.gfxShadows = (std::atoi(v.c_str()) != 0);
            else if (k == "gfxSkidLim") cfg_.gfxSkidLimitIdx = std::max(0, std::min(5, std::atoi(v.c_str())));
            else if (k == "menuBgMode") cfg_.menuBgMode = std::max(0, std::min(2, std::atoi(v.c_str())));
            else if (k == "autoUpd") cfg_.autoUpdate = (std::atoi(v.c_str()) != 0);
            else if (k == "spawnEngineOn") cfg_.spawnEngineOn = (std::atoi(v.c_str()) != 0);
            else if (k == "enableKeyboard") cfg_.enableKeyboard = (std::atoi(v.c_str()) != 0);
            else if (k == "mpHost") cfg_.mpHost = v;
            else if (k == "mpPort") { cfg_.mpPort = std::max(1, std::min(65535, std::atoi(v.c_str()))); mpPortStr_ = std::to_string(cfg_.mpPort); }
            else if (k == "mpUser") cfg_.mpUser = v;
            else if (k == "mpPass") cfg_.mpPass = v;
            else if (k == "mpToken") cfg_.mpToken = v;
            else if (k == "mpCollisions") cfg_.mpCollisions = (std::atoi(v.c_str()) != 0);
            else if (k.rfind("bind_", 0) == 0)
            {
                int idx = std::atoi(k.c_str() + 5), kc = std::atoi(v.c_str());
                if (idx >= 0 && idx < KA_COUNT && kc > 0 && kc < 256) cfg_.keyBinds[idx] = kc;
            }
        }
        if (!hasBtnTheme) {
            cfg_.btnTheme = cfg_.vividTheme ? 0 : 1;
            for (int i = 0; i < 7; i++) cfg_.styleColors[i] = kThemeStyleMap[cfg_.btnTheme][i];
        }
        return;
    }
}

void Game::saveSettings() const
{
    for (auto it = dirs_.rbegin(); it != dirs_.rend(); ++it)
    {
        std::ofstream f(*it + "/ror_settings.cfg");
        if (!f) continue;
        f << "btnScale=" << cfg_.btnScale << "\n"
          << "btnOpacity=" << cfg_.btnOpacity << "\n"
          << "fov1st=" << cfg_.fov1stDeg << "\n"
          << "fov3rd=" << cfg_.fov3rdDeg << "\n"
          << "fpsLimit=" << cfg_.fpsLimit << "\n"
          << "timeOfDay=" << cfg_.timeOfDay << "\n"
          << "timeHours=" << cfg_.timeOfDayHours << "\n"
          << "timeSpeed=" << cfg_.timeSpeed << "\n"
          << "timeInMenu=" << (cfg_.timeInMenu ? 1 : 0) << "\n"
          << "gfxPreset=" << cfg_.gfxPreset << "\n"
          << "classicAutoGear=" << (cfg_.classicAutoGear ? 1 : 0) << "\n"
          << "hudFpsMode=" << cfg_.hudFpsMode << "\n"
          << "showHudBeams=" << (cfg_.showHudBeams ? 1 : 0) << "\n"
          << "showHudProf=" << (cfg_.showHudProf ? 1 : 0) << "\n"
          << "enableCharacter=" << (cfg_.enableCharacter ? 1 : 0) << "\n"
          << "showBgBtn=" << (cfg_.showBgSwitchBtn ? 1 : 0) << "\n"
          << "repoUseModsDir=" << (cfg_.repoUseModsDir ? 1 : 0) << "\n"
          << "raceResetPenalty=" << (cfg_.raceResetPenalty ? 1 : 0) << "\n"
          << "camInvertX=" << (cfg_.camInvertX ? 1 : 0) << "\n"
          << "camInvertY=" << (cfg_.camInvertY ? 1 : 0) << "\n"
          << "steerMode=" << cfg_.steerMode << "\n"
          << "steerPreset=" << cfg_.steerPreset << "\n"
          << "steerSpeedPct=" << cfg_.steerSpeedPct << "\n"
          << "steerReturnPct=" << cfg_.steerReturnPct << "\n"
          << "steerSensPct=" << cfg_.steerSensPct << "\n"
          << "btnVisualStyle=" << cfg_.btnVisualStyle << "\n"
          << "btnIconPack=" << cfg_.btnIconPack << "\n"
          << "btnIconBoxMode=" << cfg_.btnIconBoxMode << "\n"
          << "btnIconLabels=" << (cfg_.btnIconLabels ? 1 : 0) << "\n"
          << "btnScaleW=" << cfg_.btnScaleW << "\n"
          << "btnScaleH=" << cfg_.btnScaleH << "\n"
          << "smoothScroll=" << (cfg_.smoothScroll ? 1 : 0) << "\n"
          << "splitSettings=" << (cfg_.splitSettings ? 1 : 0) << "\n"
          << "autoSlowMo=" << (cfg_.autoSlowMo ? 1 : 0) << "\n"
          << "slowMoCycle=" << (cfg_.slowMoCycle ? 1 : 0) << "\n"
          << "slowMoSingle=" << cfg_.slowMoSingleIdx << "\n"
          << "slowMoMask=" << cfg_.slowMoMask << "\n"
          << "originalCam=" << (cfg_.originalCam ? 1 : 0) << "\n"
          << "hudPreset=" << cfg_.hudPreset << "\n"
          << "course=" << (cfg_.enableCourse ? 1 : 0) << "\n"
          << "rorDrag=" << (cfg_.rorDrag ? 1 : 0) << "\n"
          << "vividTheme=" << (cfg_.vividTheme ? 1 : 0) << "\n"
          << "btnTheme=" << cfg_.btnTheme << "\n"
          << "btnTextCol=" << cfg_.btnTextColor << "\n"
          << "btnTextHex=" << std::hex << cfg_.textHex << std::dec << "\n"
          << "btnStyleHex=" << std::hex << cfg_.styleHex[0]<<","<<cfg_.styleHex[1]<<","<<cfg_.styleHex[2]<<","<<cfg_.styleHex[3]<<","<<cfg_.styleHex[4]<<","<<cfg_.styleHex[5]<<","<<cfg_.styleHex[6] << std::dec << "\n"
          << "btnStyleCol=" << cfg_.styleColors[0]<<","<<cfg_.styleColors[1]<<","<<cfg_.styleColors[2]<<","<<cfg_.styleColors[3]<<","<<cfg_.styleColors[4]<<","<<cfg_.styleColors[5]<<","<<cfg_.styleColors[6] << "\n"
          << "enableSound=" << (cfg_.enableSound ? 1 : 0) << "\n"
          << "menuMusic=" << (cfg_.menuMusic ? 1 : 0) << "\n"
          << "engineVolPct=" << cfg_.engineVolPct << "\n"
          << "impactVolPct=" << cfg_.impactVolPct << "\n"
          << "lang=" << (cfg_.langRu ? "ru" : "en") << "\n"
          << "rorDash=" << cfg_.dashMode << "\n"
          << "radialHud=" << (cfg_.radialHud ? 1 : 0) << "\n"
          << "renderScale=" << cfg_.renderScalePct << "\n"
          << "gfxDist=" << cfg_.gfxDistMode << "\n"
          << "gfxSplat=" << (cfg_.gfxSplat ? 1 : 0) << "\n"
          << "gfxLights=" << (cfg_.gfxLights ? 1 : 0) << "\n"
          << "gfxParticles=" << (cfg_.gfxParticles ? 1 : 0) << "\n"
          << "gfxMirrors=" << (cfg_.gfxMirrors ? 1 : 0) << "\n"
          << "gfxMirrors3rd=" << (cfg_.gfxMirrors3rd ? 1 : 0) << "\n"
          << "gfxRefl=" << (cfg_.gfxReflections ? 1 : 0) << "\n"
          << "gfxShadows=" << (cfg_.gfxShadows ? 1 : 0) << "\n"
          << "gfxSkidLim=" << cfg_.gfxSkidLimitIdx << "\n"
          << "menuBgMode=" << cfg_.menuBgMode << "\n"
          << "autoUpd=" << (cfg_.autoUpdate ? 1 : 0) << "\n"
          << "spawnEngineOn=" << (cfg_.spawnEngineOn ? 1 : 0) << "\n"
          << "enableKeyboard=" << (cfg_.enableKeyboard ? 1 : 0) << "\n"
          << "mpHost=" << cfg_.mpHost << "\n"
          << "mpPort=" << cfg_.mpPort << "\n"
          << "mpUser=" << cfg_.mpUser << "\n"
          << "mpPass=" << cfg_.mpPass << "\n"
          << "mpToken=" << cfg_.mpToken << "\n"
          << "mpCollisions=" << (cfg_.mpCollisions ? 1 : 0) << "\n";
        for (int i = 0; i < KA_COUNT; i++) f << "bind_" << i << "=" << cfg_.keyBinds[i] << "\n";
        for (int pi = 0; pi < 4; pi++)
            for (int si = 0; si < HS_COUNT; si++)
                if (cfg_.hudPresets[pi][si].custom || cfg_.hudPresets[pi][si].hidden)
                    f << "hud_" << pi << "_" << si << "=" << cfg_.hudPresets[pi][si].cx << "," << cfg_.hudPresets[pi][si].cy << "," << cfg_.hudPresets[pi][si].scale << "," << cfg_.hudPresets[pi][si].colorIdx << "," << std::hex << cfg_.hudPresets[pi][si].hexColor << std::dec << "," << (cfg_.hudPresets[pi][si].hidden ? 1 : 0) << "\n";
        if (f.good()) return;
    }
}

// ------------------------------------------------------------------ графика и текстуры
void Game::gfxInit()
{
    gfxError_.clear();
    prog3d_ = linkProgram(kVS3D, kFS3D, gfxError_); progUI_ = linkProgram(kVSUI, kFSUI, gfxError_);
    progTexUI_ = linkProgram(kVSTexUI, kFSTexUI, gfxError_); progTex_ = linkProgram(kVSTex, kFSTex, gfxError_);
    progTexRefl_ = linkProgram(kVSTexRefl, kFSTexRefl, gfxError_);
    progTerr_ = linkProgram(kVSTerr, kFSTerr, gfxError_); progSky_ = linkProgram(kVSSky, kFSSky, gfxError_);
    progWater_ = linkProgram(kVSWater, kFSWater, gfxError_);
    if (!prog3d_ || !progUI_ || !progTexUI_ || !progTex_ || !progTerr_ || !progSky_ || !progWater_) { gfxReady_ = false; PlatformLog(gfxError_.c_str()); return; }

    loc3Pos_ = glGetAttribLocation(prog3d_, "aPos"); loc3Col_ = glGetAttribLocation(prog3d_, "aCol");
    loc3Mvp_ = glGetUniformLocation(prog3d_, "uMVP"); loc3AmbCol_ = glGetUniformLocation(prog3d_, "uAmbCol");
    loc3CamPos_ = glGetUniformLocation(prog3d_, "uCamPos"); loc3FogCol_ = glGetUniformLocation(prog3d_, "uFogCol"); loc3FogDist_ = glGetUniformLocation(prog3d_, "uFogDist");
    loc3HeadPos_ = glGetUniformLocation(prog3d_, "uHeadPos"); loc3HeadDir_ = glGetUniformLocation(prog3d_, "uHeadDir");
    loc3HeadRange_ = glGetUniformLocation(prog3d_, "uHeadRange"); loc3HeadPow_ = glGetUniformLocation(prog3d_, "uHeadPow");

    locUIPos_ = glGetAttribLocation(progUI_, "aPos"); locUICol_ = glGetAttribLocation(progUI_, "aCol"); locUIScr_ = glGetUniformLocation(progUI_, "uScr");
    locTUIPos_ = glGetAttribLocation(progTexUI_, "aPos"); locTUIUV_ = glGetAttribLocation(progTexUI_, "aUV"); locTUICol_ = glGetAttribLocation(progTexUI_, "aCol");
    locTUIScr_ = glGetUniformLocation(progTexUI_, "uScr"); locTUITex_ = glGetUniformLocation(progTexUI_, "uTex"); locTUIFlipY_ = glGetUniformLocation(progTexUI_, "uFlipY");

    locTexPos_ = glGetAttribLocation(progTex_, "aPos"); locTexNorm_ = glGetAttribLocation(progTex_, "aNorm");
    locTexUV_ = glGetAttribLocation(progTex_, "aUV"); locTexVertCol_ = glGetAttribLocation(progTex_, "aVertCol");
    locTexMvp_ = glGetUniformLocation(progTex_, "uMVP"); locTexModel_ = glGetUniformLocation(progTex_, "uModel"); locTexSamp_ = glGetUniformLocation(progTex_, "uTex");
    locTexCol_ = glGetUniformLocation(progTex_, "uColor"); locTexAlpha_ = glGetUniformLocation(progTex_, "uAlphaTest"); locTexAlphaBlend_ = glGetUniformLocation(progTex_, "uAlphaBlend");
    locTexUseVertCol_ = glGetUniformLocation(progTex_, "uUseVertCol"); locTexDmgSamp_ = glGetUniformLocation(progTex_, "uDmgTex"); locTexHasDmg_ = glGetUniformLocation(progTex_, "uHasDmgTex"); locTexUVScroll_ = glGetUniformLocation(progTex_, "uUVScroll");
    locTexLightDir_ = glGetUniformLocation(progTex_, "uLightDir"); locTexLightCol_ = glGetUniformLocation(progTex_, "uLightCol");
    locTexAmbCol_ = glGetUniformLocation(progTex_, "uAmbCol"); locTexEmissive_ = glGetUniformLocation(progTex_, "uEmissive");
    locTexHeadPos_ = glGetUniformLocation(progTex_, "uHeadPos"); locTexHeadDir_ = glGetUniformLocation(progTex_, "uHeadDir");
    locTexHeadRange_ = glGetUniformLocation(progTex_, "uHeadRange"); locTexHeadPow_ = glGetUniformLocation(progTex_, "uHeadPow");
    locTexCamPos_ = glGetUniformLocation(progTex_, "uCamPos"); locTexFogCol_ = glGetUniformLocation(progTex_, "uFogCol"); locTexFogDist_ = glGetUniformLocation(progTex_, "uFogDist");
    locTexSpecSamp_ = glGetUniformLocation(progTex_, "uSpecTex"); locTexHasSpec_ = glGetUniformLocation(progTex_, "uHasSpecTex");
    locTexSpecParams_ = glGetUniformLocation(progTex_, "uSpecParams"); locTexSkyTop_ = glGetUniformLocation(progTex_, "uSkyTop");
    locTexSkyHor_ = glGetUniformLocation(progTex_, "uSkyHor"); locTexSunDir_ = glGetUniformLocation(progTex_, "uSunDir");
    if (progTexRefl_) {
        locRPos_ = glGetAttribLocation(progTexRefl_, "aPos"); locRNorm_ = glGetAttribLocation(progTexRefl_, "aNorm");
        locRUV_ = glGetAttribLocation(progTexRefl_, "aUV"); locRVertCol_ = glGetAttribLocation(progTexRefl_, "aVertCol");
        locRMvp_ = glGetUniformLocation(progTexRefl_, "uMVP"); locRModel_ = glGetUniformLocation(progTexRefl_, "uModel"); locRSamp_ = glGetUniformLocation(progTexRefl_, "uTex");
        locRCol_ = glGetUniformLocation(progTexRefl_, "uColor"); locRAlpha_ = glGetUniformLocation(progTexRefl_, "uAlphaTest"); locRAlphaBlend_ = glGetUniformLocation(progTexRefl_, "uAlphaBlend");
        locRUseVC_ = glGetUniformLocation(progTexRefl_, "uUseVertCol"); locRDmgSamp_ = glGetUniformLocation(progTexRefl_, "uDmgTex"); locRHasDmg_ = glGetUniformLocation(progTexRefl_, "uHasDmgTex"); locRUVScroll_ = glGetUniformLocation(progTexRefl_, "uUVScroll");
        locRLightDir_ = glGetUniformLocation(progTexRefl_, "uLightDir"); locRLightCol_ = glGetUniformLocation(progTexRefl_, "uLightCol"); locRAmbCol_ = glGetUniformLocation(progTexRefl_, "uAmbCol");
        locRCamPos_ = glGetUniformLocation(progTexRefl_, "uCamPos"); locRFogCol_ = glGetUniformLocation(progTexRefl_, "uFogCol"); locRFogDist_ = glGetUniformLocation(progTexRefl_, "uFogDist");
        locRSpecSamp_ = glGetUniformLocation(progTexRefl_, "uSpecTex"); locRHasSpec_ = glGetUniformLocation(progTexRefl_, "uHasSpecTex"); locRSpecParams_ = glGetUniformLocation(progTexRefl_, "uSpecParams");
        locRSkyTop_ = glGetUniformLocation(progTexRefl_, "uSkyTop"); locRSkyHor_ = glGetUniformLocation(progTexRefl_, "uSkyHor"); locRSunDir_ = glGetUniformLocation(progTexRefl_, "uSunDir");
    }

    auto fillTexLocs = [](unsigned pr, TexALocs& L) {
        if (!pr) return;
        L.pos = glGetAttribLocation(pr, "aPos"); L.norm = glGetAttribLocation(pr, "aNorm");
        L.uv = glGetAttribLocation(pr, "aUV"); L.vc = glGetAttribLocation(pr, "aVertCol");
        L.mvp = glGetUniformLocation(pr, "uMVP"); L.mod = glGetUniformLocation(pr, "uModel"); L.samp = glGetUniformLocation(pr, "uTex");
        L.col = glGetUniformLocation(pr, "uColor"); L.useVC = glGetUniformLocation(pr, "uUseVertCol");
        L.dmgSamp = glGetUniformLocation(pr, "uDmgTex"); L.hasDmg = glGetUniformLocation(pr, "uHasDmgTex"); L.uvs = glGetUniformLocation(pr, "uUVScroll");
        L.lDir = glGetUniformLocation(pr, "uLightDir"); L.lCol = glGetUniformLocation(pr, "uLightCol");
        L.amb = glGetUniformLocation(pr, "uAmbCol"); L.em = glGetUniformLocation(pr, "uEmissive");
        L.hPos = glGetUniformLocation(pr, "uHeadPos"); L.hDir = glGetUniformLocation(pr, "uHeadDir");
        L.hRng = glGetUniformLocation(pr, "uHeadRange"); L.hPow = glGetUniformLocation(pr, "uHeadPow");
        L.cam = glGetUniformLocation(pr, "uCamPos"); L.fogC = glGetUniformLocation(pr, "uFogCol"); L.fogD = glGetUniformLocation(pr, "uFogDist");
    };
    progTexObj_ = linkProgram(kVSTex, kFSTexObj, gfxError_);
    fillTexLocs(progTexObj_, texObjLoc_);
    progTexAlpha_ = linkProgram(kVSTex, kFSTexAlpha, gfxError_);
    if (progTexAlpha_) {
        texALoc_.pos = glGetAttribLocation(progTexAlpha_, "aPos"); texALoc_.norm = glGetAttribLocation(progTexAlpha_, "aNorm");
        texALoc_.uv = glGetAttribLocation(progTexAlpha_, "aUV"); texALoc_.vc = glGetAttribLocation(progTexAlpha_, "aVertCol");
        texALoc_.mvp = glGetUniformLocation(progTexAlpha_, "uMVP"); texALoc_.mod = glGetUniformLocation(progTexAlpha_, "uModel"); texALoc_.samp = glGetUniformLocation(progTexAlpha_, "uTex");
        texALoc_.col = glGetUniformLocation(progTexAlpha_, "uColor"); texALoc_.useVC = glGetUniformLocation(progTexAlpha_, "uUseVertCol");
        texALoc_.dmgSamp = glGetUniformLocation(progTexAlpha_, "uDmgTex"); texALoc_.hasDmg = glGetUniformLocation(progTexAlpha_, "uHasDmgTex"); texALoc_.uvs = glGetUniformLocation(progTexAlpha_, "uUVScroll");
        texALoc_.lDir = glGetUniformLocation(progTexAlpha_, "uLightDir"); texALoc_.lCol = glGetUniformLocation(progTexAlpha_, "uLightCol");
        texALoc_.amb = glGetUniformLocation(progTexAlpha_, "uAmbCol"); texALoc_.em = glGetUniformLocation(progTexAlpha_, "uEmissive");
        texALoc_.hPos = glGetUniformLocation(progTexAlpha_, "uHeadPos"); texALoc_.hDir = glGetUniformLocation(progTexAlpha_, "uHeadDir");
        texALoc_.hRng = glGetUniformLocation(progTexAlpha_, "uHeadRange"); texALoc_.hPow = glGetUniformLocation(progTexAlpha_, "uHeadPow");
        texALoc_.cam = glGetUniformLocation(progTexAlpha_, "uCamPos"); texALoc_.fogC = glGetUniformLocation(progTexAlpha_, "uFogCol"); texALoc_.fogD = glGetUniformLocation(progTexAlpha_, "uFogDist"); texALoc_.aCut = glGetUniformLocation(progTexAlpha_, "uAlphaCut");
    }

    locTerrPos_ = glGetAttribLocation(progTerr_, "aPos"); locTerrNorm_ = glGetAttribLocation(progTerr_, "aNorm"); locTerrUV_ = glGetAttribLocation(progTerr_, "aUV");
    locTerrMvp_ = glGetUniformLocation(progTerr_, "uMVP"); locTerrWorld_ = glGetUniformLocation(progTerr_, "uWorldSize"); locTerrSplat_ = glGetUniformLocation(progTerr_, "uSplat");
    for (int i=0;i<5;i++) { char u[16]; std::snprintf(u,sizeof(u),"uLayer%d",i); locTerrLayers_[i]=glGetUniformLocation(progTerr_, u); }
    locTerrScales012_ = glGetUniformLocation(progTerr_, "uScales012"); locTerrScales34_ = glGetUniformLocation(progTerr_, "uScales34");
    locTerrHasSplat_ = glGetUniformLocation(progTerr_, "uHasSplat"); locTerrNumDet_ = glGetUniformLocation(progTerr_, "uNumDetails");
    locTerrLightDir_ = glGetUniformLocation(progTerr_, "uLightDir"); locTerrLightCol_ = glGetUniformLocation(progTerr_, "uLightCol"); locTerrAmbCol_ = glGetUniformLocation(progTerr_, "uAmbCol");
    locTerrHeadPos_ = glGetUniformLocation(progTerr_, "uHeadPos"); locTerrHeadDir_ = glGetUniformLocation(progTerr_, "uHeadDir");
    locTerrHeadRange_ = glGetUniformLocation(progTerr_, "uHeadRange"); locTerrHeadPow_ = glGetUniformLocation(progTerr_, "uHeadPow");
    locTerrCamPos_ = glGetUniformLocation(progTerr_, "uCamPos"); locTerrFogCol_ = glGetUniformLocation(progTerr_, "uFogCol"); locTerrFogDist_ = glGetUniformLocation(progTerr_, "uFogDist");

    locSkyPos_ = glGetAttribLocation(progSky_, "aPos"); locSkyMvp_ = glGetUniformLocation(progSky_, "uMVP");
    locSkyTop_ = glGetUniformLocation(progSky_, "uSkyTop"); locSkyHor_ = glGetUniformLocation(progSky_, "uSkyHor");
    locSkySunDir_ = glGetUniformLocation(progSky_, "uSunDir"); locSkySunCol_ = glGetUniformLocation(progSky_, "uSunCol"); locSkyTime_ = glGetUniformLocation(progSky_, "uTime");
    progShadowCast_ = linkProgram(kVSShadowCast, kFSShadowCast, gfxError_);
    progShadowRecv_ = linkProgram(kVSShadowRecv, kFSShadowRecv, gfxError_);
    if (progShadowCast_) { locSCPos_ = glGetAttribLocation(progShadowCast_, "aPos"); locSCMvp_ = glGetUniformLocation(progShadowCast_, "uMVP"); }
    if (progShadowRecv_) { locSRPos_ = glGetAttribLocation(progShadowRecv_, "aPos"); locSRMvp_ = glGetUniformLocation(progShadowRecv_, "uMVP"); locSRModel_ = glGetUniformLocation(progShadowRecv_, "uModel"); locSRShMat_ = glGetUniformLocation(progShadowRecv_, "uShadowMat"); locSRShTex_ = glGetUniformLocation(progShadowRecv_, "uShadowTex"); locSRTexel_ = glGetUniformLocation(progShadowRecv_, "uTexel"); }
    shadowFbo_ = shadowTex_ = shadowRbo_ = 0;

    locWatPos_ = glGetAttribLocation(progWater_, "aPos"); locWatMvp_ = glGetUniformLocation(progWater_, "uMVP");
    locWatCam_ = glGetUniformLocation(progWater_, "uCamPos"); locWatTime_ = glGetUniformLocation(progWater_, "uTime");
    locWatSunDir_ = glGetUniformLocation(progWater_, "uSunDir"); locWatSkyCol_ = glGetUniformLocation(progWater_, "uSkyCol");
    locWatLightCol_ = glGetUniformLocation(progWater_, "uLightCol"); locWatFogCol_ = glGetUniformLocation(progWater_, "uFogCol"); locWatFogDist_ = glGetUniformLocation(progWater_, "uFogDist");

    std::vector<uint8_t> white = {255, 255, 255, 255};
    whiteTex_ = tex::UploadTextureGL(1, 1, white);
    {
        static const char* kSkid[6] = {"ror_res/textures/Box1.png","ror_res/textures/Box2.png","ror_res/textures/Box3.png","ror_res/textures/BoxA1.png","ror_res/textures/BoxA2.png","ror_res/textures/BoxA3.png"};
        for (int i = 0; i < 6; i++) {
            skidTex_[i] = 0; std::string raw; int w = 0, h = 0; bool a = false; std::vector<uint8_t> rgba;
            if (ReadBuiltinAsset(kSkid[i], raw) && tex::DecodeImage(raw.data(), raw.size(), w, h, a, rgba))
                skidTex_[i] = tex::UploadTextureGL(w, h, rgba);
        }
    }
    std::vector<uint8_t> dash(128 * 128 * 4);
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
        size_t i = (size_t)(y * 128 + x) * 4;
        uint8_t r = 18, g = 22, b = 28;
        float d1 = std::hypot((float)x - 40.0f, (float)y - 44.0f);
        float d2 = std::hypot((float)x - 88.0f, (float)y - 44.0f);
        if ((d1 > 14.0f && d1 < 17.0f) || (d2 > 14.0f && d2 < 17.0f)) { r = 135; g = 180; b = 215; }
        if (d1 < 3.0f || d2 < 3.0f) { r = 210; g = 75; b = 55; }
        dash[i]=r; dash[i+1]=g; dash[i+2]=b; dash[i+3]=255;
    }
    renderdashTex_ = tex::UploadTextureGL(128, 128, dash);
    {
        const int GS = 64; std::vector<uint8_t> glow(GS * GS * 4);
        for (int y = 0; y < GS; y++) for (int x = 0; x < GS; x++) {
            float r = std::hypot(((float)x + 0.5f) / GS * 2.0f - 1.0f, ((float)y + 0.5f) / GS * 2.0f - 1.0f);
            float core = std::max(0.0f, 1.0f - r * 2.2f), halo = std::max(0.0f, 1.0f - r);
            float a = std::min(1.0f, core * core * 0.9f + halo * halo * halo * 0.65f);
            size_t i = (size_t)(y * GS + x) * 4;
            glow[i+0] = glow[i+1] = glow[i+2] = 255; glow[i+3] = (uint8_t)(a * 255.0f);
        }
        glowTex_ = tex::UploadTextureGL(GS, GS, glow);
    }
    glGenBuffers(1, &dynVbo_);
    glGenBuffers(1, &dynIbo_);
    dynVboCap_ = dynIboCap_ = 0;
    font_.initFromBuiltin();
    menuBgTex_ = 0; menuBgTried_ = false; bobTex_ = 0; bobVbo_ = 0; bobIbo_ = 0;
    {
        std::string raw;
        if (ReadBuiltinAsset("ror_res/textures/character.dds", raw) || ReadBuiltinAsset("ror_res/textures/character-alpha.png", raw)) {
            int w = 0, h = 0; bool a = false; std::vector<uint8_t> rgba;
            if (tex::DecodeImage(raw.data(), raw.size(), w, h, a, rgba)) {
                while (w > 512 || h > 512) tex::Downsample2x(w, h, rgba);
                bobTex_ = tex::UploadTextureGL(w, h, rgba);
            }
        }
        if (!bobModel_.loaded) {
            std::string mraw, sraw;
            if (ReadBuiltinAsset("ror_res/meshes/character.mesh", mraw) &&
                ReadBuiltinAsset("ror_res/meshes/character.skeleton", sraw)) {
                bool mok = bobModel_.loadMesh((const uint8_t*)mraw.data(), mraw.size());
                bool sok = mok && bobModel_.loadSkeleton((const uint8_t*)sraw.data(), sraw.size());
                char cb[128];
                std::snprintf(cb, sizeof(cb), "BOB: mesh=%d skel=%d bones=%zu anims=%zu verts=%zu idx=%zu",
                              mok ? 1 : 0, sok ? 1 : 0, bobModel_.bones.size(), bobModel_.anims.size(),
                              bobModel_.basePos.size() / 3, bobModel_.indices.size());
                PlatformLog(cb);
            }
        }
    }
    gfxReady_ = true;
    for (Actor& a : actors_) a.assetsDirty = true;
    if (selectedMapIdx_ >= 0) terrainDirty_ = true;
}

Game::~Game()
{
    stopPhysThread();
    if (mapThread_.joinable()) mapThread_.join();
}

void Game::onPause()
{
    clearKeys();
    waitPhysics();
    if (physNeedsSync_) { syncActorsAfterPhysics(); physNeedsSync_ = false; }
}

void Game::gfxLost()
{
    waitPhysics();
    if (physNeedsSync_) { syncActorsAfterPhysics(); physNeedsSync_ = false; }
    if (!gfxLostPreserve_ && terrain_.loaded && !actors_.empty()) {
        gfxLostSaved_.clear();
        gfxLostSaved_.resize(actors_.size());
        for (size_t i = 0; i < actors_.size(); i++) {
            const Actor& a = actors_[i];
            if (a.isRemote || a.unstable) continue;
            auto& sa = gfxLostSaved_[i];
            const auto& nds = a.sim.nodes();
            const auto& bms = a.sim.beams();
            sa.npos.reserve(nds.size() * 6);
            for (const auto& n : nds) {
                sa.npos.push_back(n.pos.x); sa.npos.push_back(n.pos.y); sa.npos.push_back(n.pos.z);
                sa.npos.push_back(n.vel.x); sa.npos.push_back(n.vel.y); sa.npos.push_back(n.vel.z);
            }
            sa.bL.reserve(bms.size()); sa.bBrk.reserve(bms.size()); sa.bDis.reserve(bms.size());
            for (const auto& b : bms) {
                sa.bL.push_back(b.L); sa.bBrk.push_back(b.broken ? 1 : 0); sa.bDis.push_back(b.disabled ? 1 : 0);
            }
            sa.gearMode = a.gearMode;
            sa.engContact = a.sim.engineContact();
            sa.engRun = a.sim.engineRunning();
            sa.engRpm = a.sim.engineRpm();
            sa.gear = a.sim.gear();
            sa.gbMode = a.sim.gearboxMode();
            sa.valid = true;
        }
        gfxLostPreserve_ = true;
    }
    gfxReady_ = false;
    whiteTex_ = 0; renderdashTex_ = 0; glowTex_ = 0; menuBgTex_ = 0; menuBgTried_ = false; bobTex_ = 0; bobVbo_ = 0; bobIbo_ = 0; font_.lostGL();
    for (int i = 0; i < 6; i++) skidTex_[i] = 0;
    dash_ = DashTexSet(); localThumbs_.clear(); repoThumbs_.clear();
    progSky_ = 0; progWater_ = 0; sceneFbo_ = 0; sceneTex_ = 0; sceneRbo_ = 0; sceneFboW_ = 0; sceneFboH_ = 0;
    dynVbo_ = 0; dynIbo_ = 0; dynVboCap_ = 0; dynIboCap_ = 0;
    for (Actor& a : actors_)
    {
        a.submeshTex = 0; a.submeshVbo = 0; a.submeshIbo = 0; a.submeshGpuInited = false;
        for (auto& fl : a.flexes) for (auto& fs : fl.subs) { fs.vbo = 0; fs.ibo = 0; fs.gpuInited = false; }
        for (auto& pr : a.props) {
            for (auto& ps : pr.subs) { ps.vbo = 0; ps.ibo = 0; }
            for (auto& ws : pr.wheelSubs) { ws.vbo = 0; ws.ibo = 0; }
        }
        for (auto& wm : a.wheelMeshes) {
            for (auto& rs : wm.rimSubs) { rs.vbo = 0; rs.ibo = 0; }
            wm.tireVbo = 0; wm.tireIbo = 0; wm.tireGpuInited = false;
        }
        for (auto& wg : a.wingMeshes) { wg.vbo = 0; wg.ibo = 0; wg.gpuInited = false; }
        for (auto& ab : a.airbrakeMeshes) { ab.vbo = 0; ab.ibo = 0; ab.gpuInited = false; }
        a.renderdashFboTex = 0; a.rdTachoBgTex = 0; a.rdSpeedoBgTex = 0;
        a.vcamTex.clear();
        for (auto& kv : a.texCache) kv.second.glTex = 0;
        a.texCache.clear();
        a.assetsDirty = true;
    }
    shadowFbo_ = 0; shadowTex_ = 0; shadowRbo_ = 0; shadowRes_ = 0; progShadowCast_ = 0; progShadowRecv_ = 0; progTexAlpha_ = 0; progTexObj_ = 0; vcamFbo_ = 0; vcamRbo_ = 0; renderdashFbo_ = 0;
    terrain_.vbo = 0; terrain_.ibo = 0; terrain_.groundTex = 0; terrain_.splatTex = 0;
    for (int i = 0; i < 4; i++) terrain_.detailTex[i] = 0; terrain_.useSplat = false; terrain_.surveyTex = 0;
    terrain_.texIds.clear(); terrain_.protos.clear(); terrain_.loaded = false;
    uploadState_.reset(); mapUploading_ = false;
    if (selectedMapIdx_ >= 0) terrainDirty_ = true;
}

void Game::resize(int w, int h)
{
    W_ = std::max(w, 1); H_ = std::max(h, 1);
    sc_ = std::max(1.0f, std::min(W_, H_) / 400.0f);
    cursorX_ = std::min(std::max(cursorX_, 0.0f), (float)W_);
    cursorY_ = std::min(std::max(cursorY_, 0.0f), (float)H_);
}

void Game::clearActorAssets(Actor& a, bool keepAudio)
{
    if (!keepAudio && a.audioId >= 0) { sound_.unregisterActor(a.audioId); a.audioId = -1; }
    if (gfxReady_)
    {
        auto delBuf = [](unsigned& b) { if (b) { glDeleteBuffers(1, &b); b = 0; } };
        delBuf(a.submeshVbo); delBuf(a.submeshIbo); a.submeshGpuInited = false;
        for (auto& fl : a.flexes) for (auto& fs : fl.subs) { delBuf(fs.vbo); delBuf(fs.ibo); fs.gpuInited = false; }
        for (auto& pr : a.props) {
            for (auto& ps : pr.subs) { delBuf(ps.vbo); delBuf(ps.ibo); }
            for (auto& ws : pr.wheelSubs) { delBuf(ws.vbo); delBuf(ws.ibo); }
        }
        for (auto& wm : a.wheelMeshes) {
            for (auto& rs : wm.rimSubs) { delBuf(rs.vbo); delBuf(rs.ibo); }
            delBuf(wm.tireVbo); delBuf(wm.tireIbo); wm.tireGpuInited = false;
        }
        for (auto& wg : a.wingMeshes) { delBuf(wg.vbo); delBuf(wg.ibo); wg.gpuInited = false; }
        for (auto& ab : a.airbrakeMeshes) { delBuf(ab.vbo); delBuf(ab.ibo); ab.gpuInited = false; }
        if (a.renderdashFboTex) { glDeleteTextures(1, &a.renderdashFboTex); a.renderdashFboTex = 0; }
        for (unsigned vt : a.vcamTex) if (vt) glDeleteTextures(1, &vt);
        a.vcamTex.clear();
        for (auto& kv : a.texCache)
            if (kv.second.glTex) glDeleteTextures(1, &kv.second.glTex);
    }
    a.materials.clear();
    a.texCache.clear();
    a.flexes.clear();
    a.props.clear();
    a.wheelMeshes.clear();
    a.wheelHasMesh.clear();
    a.wingMeshes.clear();
    a.airbrakeMeshes.clear();
    a.submeshDynVerts.clear();
    a.submeshIndices.clear();
    a.submeshTex = 0;
    a.drawSubmesh = false;
}

unsigned Game::loadTexByName(Actor& a, const std::string& texName, bool& outAlpha)
{
    outAlpha = false;
    if (texName.empty() || !gfxReady_) return 0;
    std::string key = tex::LowerStr(texName);
    auto it = a.texCache.find(key);
    if (it != a.texCache.end()) { outAlpha = it->second.hasAlpha; return it->second.glTex; }

    tex::LoadedTex lt;
    std::string raw;
    bool ok = ReadModAsset(a.entry, texName, raw);
    if (!ok)
    {
        size_t dotPos = texName.find_last_of('.');
        std::string stem = (dotPos == std::string::npos) ? texName : texName.substr(0, dotPos);
        static const char* exts[] = {".dds", ".png", ".jpg", ".jpeg", ".tga"};
        for (const char* ex : exts)
            if (ReadModAsset(a.entry, stem + ex, raw)) { ok = true; break; }
    }
    if (ok)
    {
        std::vector<uint8_t> rgba;
        if (tex::DecodeImage(raw.data(), raw.size(), lt.w, lt.h, lt.hasAlpha, rgba))
        {
            while (lt.w > 512 || lt.h > 512) tex::Downsample2x(lt.w, lt.h, rgba);
            lt.glTex = tex::UploadTextureGL(lt.w, lt.h, rgba);
        }
    }
    a.texCache[key] = lt;
    outAlpha = lt.hasAlpha;
    return lt.glTex;
}

bool Game::isFlareActive(const mini::RigSim& sim, int flareIdx) const
{
    const auto& fls = sim.flares();
    if (flareIdx < 0 || flareIdx >= (int)fls.size()) return false;
    const auto& fl = fls[flareIdx];
    int hl = sim.headlightMode(), bl = sim.blinkMode();
    bool brk = (sim.brakeInput() > 0.05f || sim.controls.brake > 0.05f);
    bool rev = (sim.hasEngine() && sim.gear() < 0 && sim.engineRunning());
    bool on = false;
    switch (fl.type)
    {
    case mini::SimFlare::HEADLIGHT:     on = (hl >= 1); break;
    case mini::SimFlare::HIGH_BEAM:     on = (hl >= 2); break;
    case mini::SimFlare::FOG_LIGHT:     on = sim.foglights(); break;
    case mini::SimFlare::SIDELIGHT:     on = (hl >= 1); break;
    case mini::SimFlare::TAIL_LIGHT:    on = (hl >= 1); break;
    case mini::SimFlare::BRAKE_LIGHT:   on = brk; break;
    case mini::SimFlare::REVERSE_LIGHT: on = rev; break;
    case mini::SimFlare::BLINKER_LEFT:  on = (bl == 1 || bl == 3); break;
    case mini::SimFlare::BLINKER_RIGHT: on = (bl == 2 || bl == 3); break;
    case mini::SimFlare::USER:          on = (hl >= 1); break;
    case mini::SimFlare::DASHBOARD:     on = (hl >= 1); break;
    }
    if (!on) return false;
    if (fl.blink_delay > 0.01f && std::fmod(lightAnimSec_, (double)fl.blink_delay * 2.0) >= (double)fl.blink_delay) return false;
    return true;
}

ogremesh::SubMatInfo Game::resolveMaterial(Actor& a, const std::string& matName,
                                           const std::vector<std::pair<std::string, std::string>>& texAliases)
{
    ogremesh::SubMatInfo sm;
    if (matName.empty()) return sm;
    std::string effMat = matName;
    for (const auto& rm : a.skin.replaceMaterials)
        if (tex::LowerStr(rm.first) == tex::LowerStr(effMat)) { effMat = rm.second; break; }
    std::string key = tex::LowerStr(effMat);
    for (size_t vi = 0; vi < a.model.videocameras.size(); vi++)
    {
        if (tex::LowerStr(a.model.videocameras[vi].material_name) == key)
        {
            if (vi >= a.vcamTex.size()) a.vcamTex.resize(vi + 1, 0);
            sm.vcamIdx = (int)vi;
            sm.hasEmissive = true;
            sm.texId = a.vcamTex[vi] ? a.vcamTex[vi] : whiteTex_;
            return sm;
        }
    }
    if (key.find("renderdash") != std::string::npos)
    {
        a.usesRenderdash = true;
        sm.isRenderdash = true;
        sm.hasEmissive = true;
        sm.texId = a.renderdashFboTex ? a.renderdashFboTex : renderdashTex_;
        return sm;
    }
    if (key == "invisible" || key == "tracks/invisible" || key == "tracks/trans" || key.find("gavrilinvis") != std::string::npos)
    { sm.transparent = true; sm.ca = 0.0f; return sm; }

    for (const auto& mf : a.model.material_flares)
        if (tex::LowerStr(mf.material_name) == key) { sm.flareIdx = mf.flare_idx; break; }

    std::string texFile, texFileOn, texFileDmg, texFileSpec;
    auto it = a.materials.find(key);
    if (it != a.materials.end()) {
        texFile = it->second.diffuseTex; texFileOn = it->second.diffuseTexOn; texFileDmg = it->second.damagedTex; texFileSpec = it->second.specTex;
        sm.transparent = it->second.transparent; sm.alphaTest = it->second.alphaTest; sm.alphaCut = it->second.alphaCut; sm.doubleSided = it->second.doubleSided;
        sm.vertexColor = it->second.vertexColor; sm.scrollU = it->second.scrollU; sm.scrollV = it->second.scrollV;
        if (it->second.hasDiffuse) { sm.cr = it->second.dr; sm.cg = it->second.dg; sm.cb = it->second.db; sm.ca = it->second.da; }
        sm.hasEmissive = it->second.hasEmissive;
    } else {
        texFile = effMat;
        for (const char* mk : {"/texface/", "/solid/tex/", "/alpha/tex/", "/tex/"}) {
            size_t mp = key.find(mk);
            if (mp != std::string::npos) {
                texFile = effMat.substr(mp + std::strlen(mk));
                size_t sl = texFile.find('/'); if (sl != std::string::npos) texFile = texFile.substr(0, sl);
                break;
            }
        }
    }

    if (!texAliases.empty())
    {
        std::string lt = tex::LowerStr(texFile);
        std::string lda = (it != a.materials.end()) ? tex::LowerStr(it->second.diffuseAlias) : "";
        for (const auto& al : texAliases)
        {
            std::string la = tex::LowerStr(al.first);
            if (tex::IsNonDiffAliasOrUnit(la)) continue;
            if ((!lda.empty() && la == lda) || (!lt.empty() && la == lt) || tex::IsDiffAliasOrUnit(la) || (texFile.empty() && !la.empty()))
            { texFile = al.second; break; }
        }
    }

    auto baseOfTex = [](const std::string& p) { size_t sl = p.find_last_of("/\\"); return sl == std::string::npos ? p : p.substr(sl + 1); };
    auto applySkinTex = [&](std::string& tf) {
        if (tf.empty() || a.skin.replaceTextures.empty()) return;
        std::string lt = tex::LowerStr(tf), ltN = (!lt.empty() && lt[0] == '#') ? lt.substr(1) : lt, ltB = baseOfTex(ltN);
        for (const auto& rt : a.skin.replaceTextures) {
            std::string rk = tex::LowerStr(rt.first), rkN = (!rk.empty() && rk[0] == '#') ? rk.substr(1) : rk, rkB = baseOfTex(rkN);
            if (lt == rk || ltN == rkN || ltB == rkB) { tf = rt.second; break; }
        }
    };
    applySkinTex(texFile);
    applySkinTex(texFileOn);
    applySkinTex(texFileDmg);
    applySkinTex(texFileSpec);
    bool texAlpha = false;
    sm.texId = loadTexByName(a, texFile, texAlpha);
    if (!texFileDmg.empty()) { bool taDmg = false; sm.dmgTexId = loadTexByName(a, texFileDmg, taDmg); }
    if (!texFileSpec.empty()) { bool taSp = false; sm.specTexId = loadTexByName(a, texFileSpec, taSp); }
    if (sm.specTexId != 0) { sm.specStr = 0.85f; sm.envStr = 0.42f; sm.shininess = 48.0f; }
    if (it != a.materials.end()) {
        if (it->second.hasEnvMap) { sm.envStr = std::max(sm.envStr, 0.55f); sm.specStr = std::max(sm.specStr, 0.70f); sm.shininess = 64.0f; }
        if (it->second.hasSpecular) {
            float lum = (it->second.sr + it->second.sg + it->second.sb) / 3.0f;
            sm.specStr = std::max(sm.specStr, std::min(1.0f, lum));
            sm.shininess = std::max(8.0f, it->second.shininess);
            if (lum > 0.25f) sm.envStr = std::max(sm.envStr, 0.28f * std::min(1.0f, lum));
        }
    }
    if (!sm.hasEmissive && sm.specStr <= 0.01f && sm.envStr <= 0.01f) {
        if (key.find("chrome") != std::string::npos || key.find("mirror") != std::string::npos) {
            sm.specStr = 1.0f; sm.envStr = 0.80f; sm.shininess = 96.0f;
        } else if (key.find("window") != std::string::npos || key.find("glass") != std::string::npos || key.find("wind") != std::string::npos) {
            sm.specStr = 0.90f; sm.envStr = 0.65f; sm.shininess = 96.0f;
        } else if (key.find("body") != std::string::npos || key.find("paint") != std::string::npos || key.find("chassis") != std::string::npos ||
                   key.find("door") != std::string::npos || key.find("hood") != std::string::npos || key.find("bumper") != std::string::npos ||
                   key.find("metal") != std::string::npos || key.find("rim") != std::string::npos || key.find("roof") != std::string::npos ||
                   key.find("fender") != std::string::npos || key.find("trunk") != std::string::npos || key.find("spoiler") != std::string::npos ||
                   key.find("gloss") != std::string::npos || key.find("lacquer") != std::string::npos) {
            if (key.find("interior") == std::string::npos && key.find("carpet") == std::string::npos &&
                key.find("tire") == std::string::npos && key.find("rubber") == std::string::npos &&
                key.find("seat") == std::string::npos && key.find("matte") == std::string::npos) {
                sm.specStr = 0.55f; sm.envStr = 0.30f; sm.shininess = 44.0f;
            }
        }
    }
    if (!texFileOn.empty())
    {
        bool ta2 = false;
        sm.texIdOn = loadTexByName(a, texFileOn, ta2);
    }
    if (sm.texId == 0 && !texFile.empty() && texFileOn.empty())
    {
        // Если anim_texture _0 не нашёлся, пробуем базовое имя без _0
        size_t p0 = texFile.rfind("_0.");
        if (p0 != std::string::npos)
            sm.texId = loadTexByName(a, texFile.substr(0, p0) + texFile.substr(p0 + 2), texAlpha);
    }
    bool dwForceOn = (it != a.materials.end() && it->second.depthWriteExplicit && it->second.depthWriteOn);
    if (!sm.transparent && !sm.alphaTest && !dwForceOn && texAlpha &&
        (key.find("glass") != std::string::npos || key.find("window") != std::string::npos || key.find("wind") != std::string::npos))
        sm.transparent = true;
    return sm;
}

void Game::loadActorAssets(Actor& a)
{
    clearActorAssets(a, true);
    if (!gfxReady_) { a.assetsDirty = true; return; }

    std::vector<std::string> scripts;
    ReadModMaterials(a.entry, scripts);
    for (const std::string& sc : scripts) tex::ParseOgreMaterialScript(sc, a.materials);

    for (const mini::ManagedMat& mm : a.model.managed_materials)
    {
        tex::MaterialInfo mi; mi.name = mm.name; mi.diffuseTex = mm.diffuse; mi.damagedTex = mm.damaged; mi.specTex = mm.spec; mi.hasOwnSpecTex = !mm.spec.empty();
        mi.transparent = mm.transparent; mi.doubleSided = mm.double_sided;
        mi.hasOwnDiffuseTex = !mm.diffuse.empty(); mi.hasOwnBlend = true; mi.hasOwnCull = mm.double_sided;
        if (mi.diffuseTex.empty() && mi.transparent) { mi.da = 0.0f; mi.hasDiffuse = true; }
        a.materials[tex::LowerStr(mm.name)] = mi;
    }
    tex::ResolveMaterialInheritance(a.materials);

    std::map<std::string, ogremesh::RawMesh> meshCache;
    auto getMesh = [&](const std::string& mname) -> const ogremesh::RawMesh* {
        if (mname.empty()) return nullptr;
        std::string key = tex::LowerStr(mname);
        auto it = meshCache.find(key);
        if (it != meshCache.end()) return it->second.subs.empty() ? nullptr : &it->second;
        ogremesh::RawMesh rm;
        std::string raw;
        if (ReadModAsset(a.entry, mname, raw) && !raw.empty())
            ogremesh::ParseOgreMesh((const uint8_t*)raw.data(), raw.size(), rm);
        meshCache[key] = std::move(rm);
        return meshCache[key].subs.empty() ? nullptr : &meshCache[key];
    };

    const auto& nodes = a.sim.nodes();
    const auto& bindNodes = a.restNodes.empty() ? nodes : a.restNodes;
    for (const mini::SimFlexbody& fb : a.model.flexbodies)
    {
        const ogremesh::RawMesh* rm = getMesh(fb.mesh_name);
        if (!rm) continue;
        std::vector<ogremesh::SubMatInfo> smats(rm->subs.size());
        for (size_t si = 0; si < rm->subs.size(); si++)
            smats[si] = resolveMaterial(a, rm->subs[si].material, rm->subs[si].texAliases);
        ogremesh::FlexRuntime fr;
        fr.build(*rm, fb, bindNodes, smats);
        a.flexes.push_back(std::move(fr));
    }

    for (const mini::SimProp& pr : a.model.props)
    {
        const ogremesh::RawMesh* rm = getMesh(pr.mesh_name);
        const ogremesh::RawMesh* wrm = pr.has_dashboard ? getMesh(pr.wheel_mesh) : nullptr;
        if (!rm && !wrm) continue;
        std::vector<ogremesh::SubMatInfo> smats, wmats;
        if (rm)
        {
            smats.resize(rm->subs.size());
            for (size_t si = 0; si < rm->subs.size(); si++)
                smats[si] = resolveMaterial(a, rm->subs[si].material, rm->subs[si].texAliases);
        }
        if (wrm)
        {
            wmats.resize(wrm->subs.size());
            for (size_t si = 0; si < wrm->subs.size(); si++)
                wmats[si] = resolveMaterial(a, wrm->subs[si].material, wrm->subs[si].texAliases);
        }
        ogremesh::PropRuntime prt;
        prt.build(pr, rm, smats, wrm, wmats);
        a.props.push_back(std::move(prt));
    }

    a.wheelMeshes.resize(a.sim.wheelCount());
    a.wheelHasMesh.assign(a.sim.wheelCount(), false);
    for (size_t wi = 0; wi < a.sim.wheelCount() && wi < a.model.wheel_list.size(); wi++)
    {
        const auto& sw = a.model.wheel_list[wi];
        const ogremesh::RawMesh* rm = getMesh(sw.mesh_name);
        if (!sw.is_flexwheel && !rm && sw.material_name.empty()) continue;
        std::vector<ogremesh::SubMatInfo> rimMats;
        if (rm)
        {
            rimMats.resize(rm->subs.size());
            for (size_t si = 0; si < rm->subs.size(); si++)
                rimMats[si] = resolveMaterial(a, rm->subs[si].material, rm->subs[si].texAliases);
        }
        ogremesh::SubMatInfo tireM = sw.is_flexwheel ? ogremesh::SubMatInfo{} : resolveMaterial(a, sw.material_name);
        a.wheelMeshes[wi].build((int)wi, a.sim.wheels()[wi], sw.side_left, sw.rim_radius, rm, rimMats, tireM, !sw.is_flexwheel);
        a.wheelHasMesh[wi] = true;

        if (sw.is_flexwheel && !sw.tyre_mesh_name.empty())
        {
            std::string lt = tex::LowerStr(sw.tyre_mesh_name);
            if (lt != "blank.mesh" && lt != "none" && lt != "-")
            {
                const ogremesh::RawMesh* trm = getMesh(sw.tyre_mesh_name);
                if (trm)
                {
                    std::vector<ogremesh::SubMatInfo> tmats(trm->subs.size());
                    for (size_t si = 0; si < trm->subs.size(); si++)
                        tmats[si] = resolveMaterial(a, trm->subs[si].material, trm->subs[si].texAliases);
                    ogremesh::FlexRuntime tfr;
                    tfr.buildWheelTyre(*trm, sw, bindNodes, tmats);
                    a.flexes.push_back(std::move(tfr));
                }
            }
        }
    }

    std::string lsub = tex::LowerStr(a.model.submesh_material);
    ogremesh::SubMatInfo subM = resolveMaterial(a, a.model.submesh_material);
    a.submeshTex = subM.texId;
    a.submeshAlphaTest = subM.alphaTest;
    a.submeshTransp = subM.transparent;
    bool isHiddenMat = lsub.empty() || lsub.find("tracks/semi") != std::string::npos ||
                       lsub == "tracks/trans" || lsub == "tracks/invisible" || lsub.find("invisible") != std::string::npos ||
                       lsub.find("gavrilinvis") != std::string::npos;
    if (subM.ca <= 0.01f) isHiddenMat = true;
    a.drawSubmesh = a.model.has_cab_visual && !a.sim.submeshTris().empty() && !isHiddenMat && (a.flexes.empty() || a.submeshTex != 0);

    if (!a.sim.submeshTris().empty())
    {
        size_t maxTris = std::min(a.sim.submeshTris().size(), (size_t)21000);
        a.submeshDynVerts.resize(maxTris * 3 * 8, 0.0f);
        a.submeshIndices.resize(maxTris * 3);
        for (size_t ti = 0; ti < maxTris; ti++)
        {
            const auto& t = a.sim.submeshTris()[ti];
            size_t b = ti * 3;
            a.submeshDynVerts[(b + 0) * 8 + 6] = t.u0; a.submeshDynVerts[(b + 0) * 8 + 7] = t.v0;
            a.submeshDynVerts[(b + 1) * 8 + 6] = t.u1; a.submeshDynVerts[(b + 1) * 8 + 7] = t.v1;
            a.submeshDynVerts[(b + 2) * 8 + 6] = t.u2; a.submeshDynVerts[(b + 2) * 8 + 7] = t.v2;
            a.submeshIndices[b + 0] = (uint16_t)(b + 0);
            a.submeshIndices[b + 1] = (uint16_t)(b + 1);
            a.submeshIndices[b + 2] = (uint16_t)(b + 2);
        }
    }
    for (auto& pr : a.props)
    {
        for (auto& ps : pr.subs) uploadStaticMeshGPU(ps.localVerts, ps.indices, ps.vbo, ps.ibo, ps.idxCount);
        for (auto& ws : pr.wheelSubs) uploadStaticMeshGPU(ws.localVerts, ws.indices, ws.vbo, ws.ibo, ws.idxCount);
    }
    for (size_t wi = 0; wi < a.wheelMeshes.size(); wi++)
    {
        if (!a.wheelHasMesh[wi]) continue;
        auto& wm = a.wheelMeshes[wi];
        for (auto& rs : wm.rimSubs) uploadStaticMeshGPU(rs.localVerts, rs.indices, rs.vbo, rs.ibo, rs.idxCount);
        if (wm.hasProcTire && !wm.tireVerts.empty() && !wm.tireIndices.empty())
            syncDynMeshGPU(wm.tireVerts, wm.tireIndices, wm.tireVbo, wm.tireIbo, wm.tireGpuInited);
    }
    for (auto& fl : a.flexes)
        for (auto& fs : fl.subs)
            syncDynMeshGPU(fs.dynVerts, fs.indices, fs.vbo, fs.ibo, fs.gpuInited);
    if (a.drawSubmesh)
        syncDynMeshGPU(a.submeshDynVerts, a.submeshIndices, a.submeshVbo, a.submeshIbo, a.submeshGpuInited);

    {
        const auto& ws = a.sim.wingStates();
        if (a.sim.isAircraft() && !ws.empty() && !isHiddenMat && subM.ca > 0.01f && subM.texId != 0)
        {
            a.wingMeshes.resize(ws.size());
            for (size_t wi = 0; wi < ws.size(); wi++)
            {
                a.wingMeshes[wi].build((int)wi, ws[wi], subM);
                a.wingMeshes[wi].update(ws[wi], nodes);
                syncDynMeshGPU(a.wingMeshes[wi].dynVerts, a.wingMeshes[wi].indices, a.wingMeshes[wi].vbo, a.wingMeshes[wi].ibo, a.wingMeshes[wi].gpuInited);
            }
        }
        else
        {
            a.wingMeshes.clear();
        }

        const auto& abs = a.sim.airbrakeStates();
        if (a.sim.isAircraft() && !abs.empty() && !isHiddenMat && subM.ca > 0.01f && subM.texId != 0)
        {
            a.airbrakeMeshes.resize(abs.size());
            for (size_t ai = 0; ai < abs.size(); ai++)
            {
                a.airbrakeMeshes[ai].build((int)ai, abs[ai].def, subM);
                a.airbrakeMeshes[ai].update(abs[ai], nodes);
                syncDynMeshGPU(a.airbrakeMeshes[ai].dynVerts, a.airbrakeMeshes[ai].indices, a.airbrakeMeshes[ai].vbo, a.airbrakeMeshes[ai].ibo, a.airbrakeMeshes[ai].gpuInited);
            }
        }
        else
        {
            a.airbrakeMeshes.clear();
        }
    }
    if (a.usesRenderdash)
    {
        if (!a.sim.tachoMaterial().empty())
            a.rdTachoBgTex = resolveMaterial(a, a.sim.tachoMaterial()).texId;
        if (!a.sim.speedoMaterial().empty())
            a.rdSpeedoBgTex = resolveMaterial(a, a.sim.speedoMaterial()).texId;
        updateRenderdashFBO(a);
    }
    a.assetsDirty = false;
}

void Game::uploadDynVBO(const void* data, size_t bytes)
{
    glBindBuffer(GL_ARRAY_BUFFER, dynVbo_);
    if (bytes > dynVboCap_)
    {
        dynVboCap_ = std::max(bytes, dynVboCap_ * 2);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)dynVboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, data);
}

void Game::uploadDynIBO(const void* data, size_t bytes)
{
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, dynIbo_);
    if (bytes > dynIboCap_)
    {
        dynIboCap_ = std::max(bytes, dynIboCap_ * 2);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)dynIboCap_, nullptr, GL_DYNAMIC_DRAW);
    }
    glBufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, data);
}

Game::SkyState Game::computeSkyState() const
{
    SkyState s{}; float h = std::fmod(std::max(0.f, cfg_.timeOfDayHours), 24.f), ang = (h - 6.f) * (3.14159265f / 12.f);
    float sx = std::cos(ang) * 0.88f, sy = std::sin(ang), sz = -0.45f, sl = std::sqrt(sx*sx+sy*sy+sz*sz);
    s.sunDir[0]=sx/sl; s.sunDir[1]=sy/sl; s.sunDir[2]=sz/sl; float el = s.sunDir[1];
    auto lerp3 = [](float o[3], const float a[3], const float b[3], float t) {
        t = std::max(0.f, std::min(1.f, t)); for (int i=0;i<3;i++) o[i] = a[i] + (b[i]-a[i])*t;
    };
    static const float kNT[3]={0.015f,0.025f,0.065f}, kNH[3]={0.045f,0.065f,0.13f}, kDT[3]={0.18f,0.20f,0.40f}, kDH[3]={0.90f,0.45f,0.25f}, kYT[3]={0.22f,0.50f,0.86f}, kYH[3]={0.68f,0.84f,0.98f};
    static const float kNL[3]={0.16f,0.20f,0.30f}, kDL[3]={0.88f,0.52f,0.30f}, kYL[3]={0.88f,0.86f,0.80f};
    static const float kNA[3]={0.14f,0.16f,0.24f}, kDA[3]={0.30f,0.24f,0.28f}, kYA[3]={0.44f,0.48f,0.54f};
    static const float kSD[3]={1.f,0.48f,0.18f}, kSY[3]={1.f,0.96f,0.86f}, kMC[3]={0.55f,0.65f,0.90f};
    if (el >= 0.20f) {
        float t = (el - 0.20f) / 0.70f;
        lerp3(s.skyTop,kDT,kYT,t); lerp3(s.skyHor,kDH,kYH,t); lerp3(s.lightCol,kDL,kYL,t); lerp3(s.ambCol,kDA,kYA,t); lerp3(s.sunCol,kSD,kSY,t);
        for (int i=0;i<3;i++) s.lightDir[i] = s.sunDir[i]; s.headBoost = 0.35f;
    } else if (el >= -0.10f) {
        float t = (el + 0.10f) / 0.30f;
        lerp3(s.skyTop,kNT,kDT,t); lerp3(s.skyHor,kNH,kDH,t); lerp3(s.lightCol,kNL,kDL,t); lerp3(s.ambCol,kNA,kDA,t); lerp3(s.sunCol,kMC,kSD,t);
        for (int i=0;i<3;i++) s.lightDir[i] = (el>=0) ? s.sunDir[i] : -s.sunDir[i];
        s.lightDir[1] = std::max(0.18f, s.lightDir[1]); s.headBoost = 1.0f - 0.45f * t;
    } else {
        std::memcpy(s.skyTop,kNT,12); std::memcpy(s.skyHor,kNH,12); std::memcpy(s.lightCol,kNL,12); std::memcpy(s.ambCol,kNA,12); std::memcpy(s.sunCol,kMC,12);
        s.sunDir[0]=-s.sunDir[0]; s.sunDir[1]=std::max(0.20f,-s.sunDir[1]); s.sunDir[2]=-s.sunDir[2];
        std::memcpy(s.lightDir, s.sunDir, 12); s.headBoost = 1.15f;
    }
    if (terrain_.loaded && terrain_.hasCustomAmbient) {
        float dayK = std::max(0.0f, std::min(1.0f, (el + 0.05f) / 0.45f));
        float mixK = 0.45f * dayK;
        s.ambCol[0] = s.ambCol[0] * (1.0f - mixK) + (s.ambCol[0] * terrain_.ambR * 1.1f) * mixK;
        s.ambCol[1] = s.ambCol[1] * (1.0f - mixK) + (s.ambCol[1] * terrain_.ambG * 1.1f) * mixK;
        s.ambCol[2] = s.ambCol[2] * (1.0f - mixK) + (s.ambCol[2] * terrain_.ambB * 1.1f) * mixK;
    }
    std::memcpy(s.fogCol, s.skyHor, 12);
    static const float kFogs[5] = {320.f, 750.f, 1650.f, 3600.f, 11000.f}; s.fogDist = kFogs[std::min(4, std::max(0, cfg_.gfxDistMode))];
    if (terrain_.loaded && terrain_.field.hasWater && camEye_[1] < terrain_.field.waterY) {
        s.fogCol[0]=0.04f; s.fogCol[1]=0.22f; s.fogCol[2]=0.30f; s.fogDist=55.f;
    }
    return s;
}

void Game::applyGfxPreset(int preset)
{
    cfg_.gfxPreset = preset;
    if (preset==0) { cfg_.renderScalePct=65; cfg_.gfxDistMode=0; cfg_.gfxSplat=false; cfg_.gfxLights=false; cfg_.gfxParticles=false; cfg_.gfxMirrors=false; cfg_.gfxReflections=false; cfg_.gfxShadows=false; cfg_.gfxSkidLimitIdx=0; }
    else if (preset==1) { cfg_.renderScalePct=100; cfg_.gfxDistMode=1; cfg_.gfxSplat=true; cfg_.gfxLights=true; cfg_.gfxParticles=true; cfg_.gfxMirrors=false; cfg_.gfxReflections=true; cfg_.gfxShadows=true; cfg_.gfxSkidLimitIdx=2; }
    else if (preset==2) { cfg_.renderScalePct=100; cfg_.gfxDistMode=2; cfg_.gfxSplat=true; cfg_.gfxLights=true; cfg_.gfxParticles=true; cfg_.gfxMirrors=true; cfg_.gfxReflections=true; cfg_.gfxShadows=true; cfg_.gfxSkidLimitIdx=4; }
    else if (preset==3) { cfg_.renderScalePct=100; cfg_.gfxDistMode=4; cfg_.gfxSplat=true; cfg_.gfxLights=true; cfg_.gfxParticles=true; cfg_.gfxMirrors=true; cfg_.gfxReflections=true; cfg_.gfxShadows=true; cfg_.gfxSkidLimitIdx=5; }
    saveSettings();
}

void Game::ensureSceneFbo(int w, int h)
{
    if (!gfxReady_ || (sceneFbo_ && sceneFboW_ == w && sceneFboH_ == h)) return;
    if (sceneFbo_) { glDeleteFramebuffers(1,&sceneFbo_); sceneFbo_=0; }
    if (sceneTex_) { glDeleteTextures(1,&sceneTex_); sceneTex_=0; }
    if (sceneRbo_) { glDeleteRenderbuffers(1,&sceneRbo_); sceneRbo_=0; }
    glGenTextures(1, &sceneTex_); glBindTexture(GL_TEXTURE_2D, sceneTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenRenderbuffers(1, &sceneRbo_); glBindRenderbuffer(GL_RENDERBUFFER, sceneRbo_);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, w, h); glBindRenderbuffer(GL_RENDERBUFFER, 0);
    glGenFramebuffers(1, &sceneFbo_); glBindFramebuffer(GL_FRAMEBUFFER, sceneFbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, sceneTex_, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, sceneRbo_);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0); glDeleteFramebuffers(1,&sceneFbo_); sceneFbo_=0;
        glDeleteRenderbuffers(1,&sceneRbo_); sceneRbo_=0; glDeleteTextures(1,&sceneTex_); sceneTex_=0;
    } else { sceneFboW_=w; sceneFboH_=h; glBindFramebuffer(GL_FRAMEBUFFER, 0); }
}

void Game::renderVehicleShadowFBO(const SkyState& sky, const Actor& a, int restoreFbo, int restoreW, int restoreH)
{
    hasActiveShadow_ = false;
    if (!gfxReady_ || !cfg_.gfxShadows || !progShadowCast_) return;
    const int S = (cfg_.gfxPreset <= 1) ? 512 : 1024;
    if (shadowFbo_ && shadowRes_ != S) {
        glDeleteFramebuffers(1, &shadowFbo_); glDeleteTextures(1, &shadowTex_); glDeleteRenderbuffers(1, &shadowRbo_);
        shadowFbo_ = shadowTex_ = shadowRbo_ = 0; shadowRes_ = 0;
    }
    if (!shadowFbo_) {
        glGenTextures(1, &shadowTex_); glBindTexture(GL_TEXTURE_2D, shadowTex_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, S, S, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        glGenRenderbuffers(1, &shadowRbo_); glBindRenderbuffer(GL_RENDERBUFFER, shadowRbo_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, S, S); glBindRenderbuffer(GL_RENDERBUFFER, 0);
        glGenFramebuffers(1, &shadowFbo_); glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, shadowTex_, 0);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, shadowRbo_);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            glDeleteFramebuffers(1, &shadowFbo_); glDeleteTextures(1, &shadowTex_); glDeleteRenderbuffers(1, &shadowRbo_);
            shadowFbo_ = shadowTex_ = shadowRbo_ = 0; shadowRes_ = 0;
            glBindFramebuffer(GL_FRAMEBUFFER, restoreFbo); glViewport(0, 0, restoreW, restoreH);
            return;
        }
        shadowRes_ = S;
    }
    mini::Stats st = a.sim.stats();
    if (!st.finite) return;
    float cx = st.com_x, cy = st.com_y, cz = st.com_z;
    float lx = sky.lightDir[0], ly = std::max(0.32f, sky.lightDir[1]), lz = sky.lightDir[2];
    float ll = std::sqrt(lx*lx + ly*ly + lz*lz); lx /= ll; ly /= ll; lz /= ll;
    float up[3]  = {0.0f, 1.0f, 0.0f};
    if (std::fabs(ly) > 0.96f) { up[0] = 0.0f; up[1] = 0.0f; up[2] = 1.0f; }
    float zero[3] = {0.0f, 0.0f, 0.0f}, eye0[3] = {lx, ly, lz}, V[16], P[16];
    lookAt(eye0, zero, up, V);
    const float R = 10.5f, zn = 2.0f, zf = 52.0f;
    const float texelWorld = (2.0f * R) / (float)S, depthStep = (zf - zn) / 65535.0f;
    float lsx = std::floor((V[0]*cx + V[4]*cy + V[8]*cz) / texelWorld + 0.5f) * texelWorld;
    float lsy = std::floor((V[1]*cx + V[5]*cy + V[9]*cz) / texelWorld + 0.5f) * texelWorld;
    float lsz = std::floor((V[2]*cx + V[6]*cy + V[10]*cz) / depthStep + 0.5f) * depthStep;
    V[12] = -lsx; V[13] = -lsy; V[14] = -lsz - 24.0f;
    std::memset(P, 0, sizeof(P));
    P[0] = 1.0f / R; P[5] = 1.0f / R; P[10] = -2.0f / (zf - zn); P[14] = -(zf + zn) / (zf - zn); P[15] = 1.0f;
    mul4(P, V, shadowMat_);

    glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
    glViewport(0, 0, S, S);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE);
    glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
    glUseProgram(progShadowCast_);
    glEnableVertexAttribArray(locSCPos_);

    unsigned shLastVbo = 0xFFFFFFFFu, shLastIbo = 0xFFFFFFFFu; int shLastStride = -1;
    auto castSub = [&](unsigned vbo, unsigned ibo, int ic, const float* matMvp, int stride) {
        if (!vbo || !ibo || ic <= 0) return;
        glUniformMatrix4fv(locSCMvp_, 1, GL_FALSE, matMvp);
        if (vbo != shLastVbo || ibo != shLastIbo || stride != shLastStride) {
            shLastVbo = vbo; shLastIbo = ibo; shLastStride = stride;
            glBindBuffer(GL_ARRAY_BUFFER, vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
            glVertexAttribPointer(locSCPos_, 3, GL_FLOAT, GL_FALSE, stride, (void*)0);
        }
        glDrawElements(GL_TRIANGLES, ic, GL_UNSIGNED_SHORT, (void*)0);
    };
    for (const Actor& act : actors_) {
        if (act.unstable) continue;
        if (&act != &a) {
            mini::Stats ast = act.sim.stats();
            if (!ast.finite) continue;
            float sdx = ast.com_x - cx, sdz = ast.com_z - cz;
            float sr = 18.0f + act.spawnCamRad;
            if (sdx * sdx + sdz * sdz > sr * sr) continue;
        }
        mini::Stats as = act.sim.stats();
        if (!as.finite) continue;
        float dx = as.com_x - cx, dy = as.com_y - cy, dz = as.com_z - cz;
        if (dx*dx + dy*dy + dz*dz > 18.0f * 18.0f) continue;
        if (act.drawSubmesh && act.submeshVbo && act.submeshIbo && !act.submeshIndices.empty())
            castSub(act.submeshVbo, act.submeshIbo, (int)act.submeshIndices.size(), shadowMat_, 8*4);
        for (const auto& wg : act.wingMeshes)
            if (!wg.mat.transparent && wg.vbo && wg.ibo && !wg.indices.empty()) castSub(wg.vbo, wg.ibo, (int)wg.indices.size(), shadowMat_, 12*4);
        for (const auto& ab : act.airbrakeMeshes)
            if (ab.vbo && ab.ibo && !ab.indices.empty()) castSub(ab.vbo, ab.ibo, (int)ab.indices.size(), shadowMat_, 12*4);
        for (size_t wi = 0; wi < act.wheelMeshes.size(); wi++) if (act.wheelHasMesh[wi]) {
            const auto& wm = act.wheelMeshes[wi]; float rM[16]; mul4(shadowMat_, wm.rimModelMat, rM);
            for (const auto& rs : wm.rimSubs) if (!rs.mat.transparent) castSub(rs.vbo, rs.ibo, rs.idxCount, rM, 12*4);
            if (wm.hasProcTire && !wm.tireIndices.empty()) castSub(wm.tireVbo, wm.tireIbo, (int)wm.tireIndices.size(), shadowMat_, 8*4);
        }
        auto isVis = [&](int cm) { return cm==-3 ? false : (cm==-1 ? (camMode_!=CAM_CINE) : (cm>=0 ? (camMode_==CAM_CINE && (int)cineIdx_==cm) : true)); };
        bool skipInt = (actors_.size() >= 2);
        for (const auto& fl : act.flexes) if (isVis(fl.camMode) && !(skipInt && fl.camMode >= 0))
            for (const auto& fs : fl.subs) if (!fs.mat.transparent && fs.mat.ca > 0.5f) castSub(fs.vbo, fs.ibo, (int)fs.indices.size(), shadowMat_, 12*4);
        for (const auto& pr : act.props) if (pr.visible && isVis(pr.def.cam_mode) && !(skipInt && pr.def.cam_mode >= 0)) {
            float pM[16]; mul4(shadowMat_, pr.modelMat, pM);
            for (const auto& ps : pr.subs) if (!ps.mat.transparent && ps.mat.ca > 0.5f) castSub(ps.vbo, ps.ibo, ps.idxCount, pM, 12*4);
            if (pr.isWheel) {
                float wM[16]; mul4(shadowMat_, pr.wheelModelMat, wM);
                for (const auto& ws : pr.wheelSubs) if (!ws.mat.transparent) castSub(ws.vbo, ws.ibo, ws.idxCount, wM, 12*4);
            }
        }
    }
    glDisableVertexAttribArray(locSCPos_);
    glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, restoreFbo);
    glViewport(0, 0, restoreW, restoreH);
    hasActiveShadow_ = true;
}

void Game::drawSkyDome(const SkyState& sky, const float* P)
{
    if (!progSky_ || !dynVbo_ || !dynIbo_) return;
    float zero[3]={0,0,0}, look[3]={camFwd_[0],camFwd_[1],camFwd_[2]}, Vs[16], ms[16];
    lookAt(zero, look, camUp_, Vs); mul4(P, Vs, ms);
    static const float S=50.f, bV[24]={-S,-S,-S, S,-S,-S, S,S,-S, -S,S,-S, -S,-S,S, S,-S,S, S,S,S, -S,S,S};
    static const uint16_t bI[36]={0,1,2,0,2,3, 5,4,7,5,7,6, 4,0,3,4,3,7, 1,5,6,1,6,2, 3,2,6,3,6,7, 4,5,1,4,1,0};
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glUseProgram(progSky_); glUniformMatrix4fv(locSkyMvp_, 1, GL_FALSE, ms);
    glUniform3fv(locSkyTop_,1,sky.skyTop); glUniform3fv(locSkyHor_,1,sky.skyHor);
    glUniform3fv(locSkySunDir_,1,sky.sunDir); glUniform3fv(locSkySunCol_,1,sky.sunCol);
    if (locSkyTime_ >= 0) glUniform1f(locSkyTime_, (float)lightAnimSec_);
    uploadDynVBO(bV, sizeof(bV)); uploadDynIBO(bI, sizeof(bI));
    glEnableVertexAttribArray(locSkyPos_); glVertexAttribPointer(locSkyPos_, 3, GL_FLOAT, GL_FALSE, 12, (void*)0);
    glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_SHORT, (void*)0);
    glDisableVertexAttribArray(locSkyPos_); glBindBuffer(GL_ARRAY_BUFFER,0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST);
}

void Game::drawWaterSurface(const SkyState& sky, float wx, float wz, float wy)
{
    if (!progWater_ || !dynVbo_ || !dynIbo_) return;
    const int G = 16; float x0=-600, x1=wx+600, z0=-600, z1=wz+600;
    batchVerts_.resize((G+1)*(G+1)*3); batchIdx_.resize(G*G*6);
    for (int j=0;j<=G;j++) for (int i=0;i<=G;i++) {
        size_t b = (size_t)(j*(G+1)+i)*3;
        batchVerts_[b]=x0+(x1-x0)*i/G; batchVerts_[b+1]=wy; batchVerts_[b+2]=z0+(z1-z0)*j/G;
    }
    size_t p=0; for (int j=0;j<G;j++) for (int i=0;i<G;i++) {
        uint16_t a=j*(G+1)+i, b=a+1, c=a+G+1, d=c+1;
        batchIdx_[p++]=a; batchIdx_[p++]=c; batchIdx_[p++]=b; batchIdx_[p++]=b; batchIdx_[p++]=c; batchIdx_[p++]=d;
    }
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glUseProgram(progWater_); glUniformMatrix4fv(locWatMvp_,1,GL_FALSE,mvp_); glUniform3fv(locWatCam_,1,camEye_);
    glUniform1f(locWatTime_, (float)std::fmod(lightAnimSec_, 1000.0));
    glUniform3fv(locWatSunDir_,1,sky.sunDir); glUniform3fv(locWatSkyCol_,1,sky.skyHor);
    glUniform3fv(locWatLightCol_,1,sky.lightCol); glUniform3fv(locWatFogCol_,1,sky.fogCol); glUniform1f(locWatFogDist_,sky.fogDist);
    uploadDynVBO(batchVerts_.data(), batchVerts_.size()*4); uploadDynIBO(batchIdx_.data(), batchIdx_.size()*2);
    glEnableVertexAttribArray(locWatPos_); glVertexAttribPointer(locWatPos_,3,GL_FLOAT,GL_FALSE,12,(void*)0);
    glDrawElements(GL_TRIANGLES, (int)batchIdx_.size(), GL_UNSIGNED_SHORT, (void*)0);
    glDisableVertexAttribArray(locWatPos_); glBindBuffer(GL_ARRAY_BUFFER,0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}

void Game::drawColoredTexBatch(const float* v12, int vc, const uint16_t* idx, int ic, unsigned texId, bool emissive)
{
    if (!v12 || vc<=0 || !idx || ic<=0 || !dynVbo_ || !dynIbo_) return;
    glUseProgram(progTex_); glUniformMatrix4fv(locTexMvp_,1,GL_FALSE,mvp_); glUniformMatrix4fv(locTexModel_,1,GL_FALSE,kIdentMat4);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texId?texId:whiteTex_); glUniform1i(locTexSamp_,0);
    glUniform4f(locTexCol_,1,1,1,1); glUniform1f(locTexAlpha_,0); glUniform1f(locTexEmissive_,emissive?1.f:0.f);
    if (locTexUseVertCol_>=0) glUniform1f(locTexUseVertCol_,1.f); if (locTexUVScroll_>=0) glUniform2f(locTexUVScroll_,0,0);
    uploadDynVBO(v12, (size_t)vc*48); uploadDynIBO(idx, (size_t)ic*2);
    glEnableVertexAttribArray(locTexPos_); glEnableVertexAttribArray(locTexNorm_); glEnableVertexAttribArray(locTexUV_);
    if (locTexVertCol_>=0) glEnableVertexAttribArray(locTexVertCol_);
    glVertexAttribPointer(locTexPos_,3,GL_FLOAT,GL_FALSE,48,(void*)0); glVertexAttribPointer(locTexNorm_,3,GL_FLOAT,GL_FALSE,48,(void*)12);
    glVertexAttribPointer(locTexUV_,2,GL_FLOAT,GL_FALSE,48,(void*)24);
    if (locTexVertCol_>=0) glVertexAttribPointer(locTexVertCol_,4,GL_FLOAT,GL_FALSE,48,(void*)32);
    glDrawElements(GL_TRIANGLES, ic, GL_UNSIGNED_SHORT, (void*)0);
    glDisableVertexAttribArray(locTexPos_); glDisableVertexAttribArray(locTexNorm_); glDisableVertexAttribArray(locTexUV_);
    if (locTexVertCol_>=0) { glDisableVertexAttribArray(locTexVertCol_); glVertexAttrib4f(locTexVertCol_,1,1,1,1); }
    glBindBuffer(GL_ARRAY_BUFFER,0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    if (locTexUseVertCol_>=0) glUniform1f(locTexUseVertCol_,0.f); if (emissive) glUniform1f(locTexEmissive_,0.f);
}

void Game::drawStaticSub(unsigned vbo, unsigned ibo, int ic, unsigned texId, const float* matMvp,
                         float r, float g, float b, float a, bool alphaTest, const float* modelMat,
                         bool hasVC, bool useVC, float scU, float scV, bool bindProg,
                         bool emissive, float alphaCut, unsigned dmgTexId, bool alphaBlend)
{
    if (!vbo || !ibo || ic<=0) return;
    const bool useA = (alphaTest && progTexAlpha_ != 0);
    int uSamp = useA ? texALoc_.samp : locTexSamp_, uMvp = useA ? texALoc_.mvp : locTexMvp_, uMod = useA ? texALoc_.mod : locTexModel_;
    int uCol = useA ? texALoc_.col : locTexCol_, uUVC = useA ? texALoc_.useVC : locTexUseVertCol_, uUVS = useA ? texALoc_.uvs : locTexUVScroll_;
    int uEm = useA ? texALoc_.em : locTexEmissive_, uDmgS = useA ? texALoc_.dmgSamp : locTexDmgSamp_, uHDmg = useA ? texALoc_.hasDmg : locTexHasDmg_;
    int pPos = useA ? texALoc_.pos : locTexPos_, pNorm = useA ? texALoc_.norm : locTexNorm_, pUV = useA ? texALoc_.uv : locTexUV_, pVC = useA ? texALoc_.vc : locTexVertCol_;
    if (useA) { glUseProgram(progTexAlpha_); glUniform1i(uSamp, 0); if (texALoc_.aCut>=0) glUniform1f(texALoc_.aCut, alphaCut); }
    else if (bindProg) { glUseProgram(progTex_); glUniform1i(uSamp, 0); }
    if (!useA && locTexAlphaBlend_ >= 0) glUniform1f(locTexAlphaBlend_, alphaBlend ? 1.f : 0.f);
    if (uEm >= 0) glUniform1f(uEm, emissive ? 1.f : 0.f);
    bool hd = (dmgTexId != 0 && hasVC && uDmgS >= 0 && uHDmg >= 0);
    if (uHDmg >= 0) glUniform1f(uHDmg, hd ? 1.f : 0.f);
    if (hd) { glUniform1i(uDmgS, 1); glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, dmgTexId); }
    glUniformMatrix4fv(uMvp,1,GL_FALSE,matMvp); glUniformMatrix4fv(uMod,1,GL_FALSE,modelMat?modelMat:kIdentMat4);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texId?texId:whiteTex_);
    glUniform4f(uCol,r,g,b,a);
    if (uUVC>=0) glUniform1f(uUVC, (hasVC && useVC)?1.f:0.f);
    if (uUVS>=0) glUniform2f(uUVS, scU!=0.f?std::fmod((float)lightAnimSec_*scU,1.f):0.f, scV!=0.f?std::fmod((float)lightAnimSec_*scV,1.f):0.f);
    glBindBuffer(GL_ARRAY_BUFFER, vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    const int st = (hasVC?12:8)*4;
    glEnableVertexAttribArray(pPos); glEnableVertexAttribArray(pNorm); glEnableVertexAttribArray(pUV);
    glVertexAttribPointer(pPos,3,GL_FLOAT,GL_FALSE,st,(void*)0); glVertexAttribPointer(pNorm,3,GL_FLOAT,GL_FALSE,st,(void*)12); glVertexAttribPointer(pUV,2,GL_FLOAT,GL_FALSE,st,(void*)24);
    if (pVC>=0) { if (hasVC) { glEnableVertexAttribArray(pVC); glVertexAttribPointer(pVC,4,GL_FLOAT,GL_FALSE,st,(void*)32); }
        else { glDisableVertexAttribArray(pVC); glVertexAttrib4f(pVC,1,1,1,1); } }
    glDrawElements(GL_TRIANGLES, ic, GL_UNSIGNED_SHORT, (void*)0);
    glDisableVertexAttribArray(pPos); glDisableVertexAttribArray(pNorm); glDisableVertexAttribArray(pUV);
    if (pVC>=0 && hasVC) glDisableVertexAttribArray(pVC);
    glBindBuffer(GL_ARRAY_BUFFER,0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    if (hd) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, whiteTex_); glActiveTexture(GL_TEXTURE0); if (uHDmg >= 0) glUniform1f(uHDmg, 0.f); }
    if (emissive && uEm >= 0) glUniform1f(uEm, 0.f);
    if (useA && !bindProg) glUseProgram(progTex_);
}

void Game::drawTexturedBatch(const float* verts, const uint16_t* idx, int ic, unsigned texId,
                             float r, float g, float b, float a, bool alphaTest, int vc, const float* modelMat)
{
    if (!verts || !idx || ic<=0 || !dynVbo_ || !dynIbo_) return;
    if (vc <= 0) { uint16_t mx=0; for (int i=0;i<ic;i++) if (idx[i]>mx) mx=idx[i]; vc=(int)mx+1; }
    if (vc <= 0) return;
    glUseProgram(progTex_); glUniformMatrix4fv(locTexMvp_,1,GL_FALSE,mvp_); glUniformMatrix4fv(locTexModel_,1,GL_FALSE,modelMat?modelMat:kIdentMat4);
    glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, texId?texId:whiteTex_); glUniform1i(locTexSamp_,0);
    glUniform4f(locTexCol_,r,g,b,a); glUniform1f(locTexAlpha_,alphaTest?1.f:0.f);
    if (locTexUseVertCol_>=0) glUniform1f(locTexUseVertCol_,0.f); if (locTexUVScroll_>=0) glUniform2f(locTexUVScroll_,0,0);
    uploadDynVBO(verts, (size_t)vc*32); uploadDynIBO(idx, (size_t)ic*2);
    glEnableVertexAttribArray(locTexPos_); glEnableVertexAttribArray(locTexNorm_); glEnableVertexAttribArray(locTexUV_);
    if (locTexVertCol_>=0) { glDisableVertexAttribArray(locTexVertCol_); glVertexAttrib4f(locTexVertCol_,1,1,1,1); }
    glVertexAttribPointer(locTexPos_,3,GL_FLOAT,GL_FALSE,32,(void*)0); glVertexAttribPointer(locTexNorm_,3,GL_FLOAT,GL_FALSE,32,(void*)12); glVertexAttribPointer(locTexUV_,2,GL_FLOAT,GL_FALSE,32,(void*)24);
    glDrawElements(GL_TRIANGLES, ic, GL_UNSIGNED_SHORT, (void*)0);
    glDisableVertexAttribArray(locTexPos_); glDisableVertexAttribArray(locTexNorm_); glDisableVertexAttribArray(locTexUV_);
    glBindBuffer(GL_ARRAY_BUFFER,0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
}
void Game::drawTerrainSurface(const float* matMvp, const SkyState& sky, float headPow)
{
    if (!terrain_.loaded || !terrain_.vbo || !terrain_.ibo || terrain_.idxCount <= 0) return;
    int drawIdxStart = 0, drawIdxCnt = terrain_.idxCount;
    if (terrFrustumClip_ && terrain_.field.worldX > 1.f && terrain_.field.worldZ > 1.f) {
        int gw = std::min(terrain_.field.gridW, 241), gh = std::min(terrain_.field.gridH, 241);
        if (gw >= 2 && gh >= 2 && terrain_.idxCount == (gw - 1) * (gh - 1) * 6) {
            const float aspect = (float)W_ / (float)std::max(H_, 1);
            const float fovRad = (camMode_ == CAM_CINE ? cfg_.fov1stDeg : cfg_.fov3rdDeg) * 3.14159265f / 180.f;
            const float tanV = std::tan(fovRad * 0.5f), tanH = tanV * aspect;
            const float D = 9000.0f;
            float cz0 = camEye_[2], cz1 = camEye_[2] + camFwd_[2] * D;
            float spreadZ = std::fabs(camRight_[2]) * (D * tanH) + std::fabs(camUp_[2]) * (D * tanV) + 80.0f;
            float minZ = std::min(cz0 - 40.0f, cz1 - spreadZ), maxZ = std::max(cz0 + 40.0f, cz1 + spreadZ);
            float sz = terrain_.field.worldZ / (float)(gh - 1);
            int j0 = std::max(0, (int)std::floor(minZ / sz) - 1);
            int j1 = std::min(gh - 2, (int)std::ceil(maxZ / sz));
            if (j0 > j1) return;
            int rowIdx = (gw - 1) * 6;
            drawIdxStart = j0 * rowIdx;
            drawIdxCnt = (j1 - j0 + 1) * rowIdx;
        }
    }
    const int stride = 8 * sizeof(float);
    glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
    if (terrain_.useSplat && cfg_.gfxSplat && progTerr_)
    {
        glUseProgram(progTerr_); glUniformMatrix4fv(locTerrMvp_,1,GL_FALSE,matMvp);
        glUniform2f(locTerrWorld_, std::max(1.f,terrain_.field.worldX), std::max(1.f,terrain_.field.worldZ));
        glUniform3f(locTerrScales012_, 1.f/std::max(terrain_.layerScales[0],0.5f), 1.f/std::max(terrain_.layerScales[1],0.5f), 1.f/std::max(terrain_.layerScales[2],0.5f));
        glUniform2f(locTerrScales34_, 1.f/std::max(terrain_.layerScales[3],0.5f), 1.f/std::max(terrain_.layerScales[4],0.5f));
        glUniform1f(locTerrHasSplat_,1.f); glUniform1f(locTerrNumDet_,(float)terrain_.numDetails);
        glUniform3fv(locTerrLightDir_,1,sky.lightDir); glUniform3fv(locTerrLightCol_,1,sky.lightCol); glUniform3fv(locTerrAmbCol_,1,sky.ambCol);
        glUniform3fv(locTerrCamPos_,1,camEye_); glUniform3fv(locTerrFogCol_,1,sky.fogCol); glUniform1f(locTerrFogDist_,sky.fogDist);
        glUniform1f(locTerrHeadPow_,headPow);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, terrain_.splatTex?terrain_.splatTex:whiteTex_); glUniform1i(locTerrSplat_,0);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, terrain_.groundTex?terrain_.groundTex:whiteTex_); glUniform1i(locTerrLayers_[0],1);
        for (int i=0;i<4;i++) { glActiveTexture(GL_TEXTURE2+i); glBindTexture(GL_TEXTURE_2D, terrain_.detailTex[i]?terrain_.detailTex[i]:whiteTex_); glUniform1i(locTerrLayers_[1+i],2+i); }
        glActiveTexture(GL_TEXTURE0);
        glBindBuffer(GL_ARRAY_BUFFER, terrain_.vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, terrain_.ibo);
        glEnableVertexAttribArray(locTerrPos_); glEnableVertexAttribArray(locTerrNorm_); glEnableVertexAttribArray(locTerrUV_);
        glVertexAttribPointer(locTerrPos_,3,GL_FLOAT,GL_FALSE,stride,(void*)0); glVertexAttribPointer(locTerrNorm_,3,GL_FLOAT,GL_FALSE,stride,(void*)12); glVertexAttribPointer(locTerrUV_,2,GL_FLOAT,GL_FALSE,stride,(void*)24);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.f, 4.f);
        glDrawElements(GL_TRIANGLES, drawIdxCnt, GL_UNSIGNED_SHORT, (void*)((size_t)drawIdxStart * sizeof(uint16_t)));
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisableVertexAttribArray(locTerrPos_); glDisableVertexAttribArray(locTerrNorm_); glDisableVertexAttribArray(locTerrUV_);
        glBindBuffer(GL_ARRAY_BUFFER,0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    }
    else
    {
        glUseProgram(progTex_); glUniformMatrix4fv(locTexMvp_,1,GL_FALSE,matMvp); glUniformMatrix4fv(locTexModel_,1,GL_FALSE,kIdentMat4);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, terrain_.groundTex?terrain_.groundTex:whiteTex_); glUniform1i(locTexSamp_,0);
        glUniform4f(locTexCol_,1,1,1,1); glUniform1f(locTexAlpha_,0); glUniform1f(locTexEmissive_,0);
        if (locTexUseVertCol_>=0) glUniform1f(locTexUseVertCol_,0); if (locTexUVScroll_>=0) glUniform2f(locTexUVScroll_,0,0);
        glUniform3fv(locTexLightDir_,1,sky.lightDir); glUniform3fv(locTexLightCol_,1,sky.lightCol); glUniform3fv(locTexAmbCol_,1,sky.ambCol);
        glUniform3fv(locTexCamPos_,1,camEye_); glUniform3fv(locTexFogCol_,1,sky.fogCol); glUniform1f(locTexFogDist_,sky.fogDist);
        glUniform1f(locTexHeadPow_,headPow);
        glBindBuffer(GL_ARRAY_BUFFER, terrain_.vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, terrain_.ibo);
        glEnableVertexAttribArray(locTexPos_); glEnableVertexAttribArray(locTexNorm_); glEnableVertexAttribArray(locTexUV_);
        if (locTexVertCol_>=0) { glDisableVertexAttribArray(locTexVertCol_); glVertexAttrib4f(locTexVertCol_,1,1,1,1); }
        glVertexAttribPointer(locTexPos_,3,GL_FLOAT,GL_FALSE,stride,(void*)0); glVertexAttribPointer(locTexNorm_,3,GL_FLOAT,GL_FALSE,stride,(void*)12); glVertexAttribPointer(locTexUV_,2,GL_FLOAT,GL_FALSE,stride,(void*)24);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.f, 4.f);
        glDrawElements(GL_TRIANGLES, drawIdxCnt, GL_UNSIGNED_SHORT, (void*)((size_t)drawIdxStart * sizeof(uint16_t)));
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisableVertexAttribArray(locTexPos_); glDisableVertexAttribArray(locTexNorm_); glDisableVertexAttribArray(locTexUV_);
        glBindBuffer(GL_ARRAY_BUFFER,0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
    }
}
void Game::renderSurveyMapFBO()
{
    if (!gfxReady_ || !terrain_.loaded || !terrain_.vbo || !terrain_.ibo || terrain_.idxCount <= 0) return;

    const int S = 512;
    GLint prevVp[4] = {0, 0, W_, H_};
    glGetIntegerv(GL_VIEWPORT, prevVp);
    GLint prevFbo = 0;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);

    GLuint tex = 0, rbo = 0, fbo = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, S, S, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);

    glGenRenderbuffers(1, &rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, rbo);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, S, S);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);

    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rbo);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prevFbo);
        glDeleteFramebuffers(1, &fbo);
        glDeleteRenderbuffers(1, &rbo);
        glDeleteTextures(1, &tex);
        return;
    }

    float maxH = 200.0f;
    for (float h : terrain_.field.heights) if (h > maxH) maxH = h;
    float minY = -200.0f, maxY = maxH + 400.0f;
    float wx = std::max(10.0f, terrain_.field.worldX);
    float wz = std::max(10.0f, terrain_.field.worldZ);
    float ortho[16] = {
        2.0f / wx, 0, 0, 0,
        0, 0, -2.0f / (maxY - minY), 0,
        0, 2.0f / wz, 0, 0,
        -1.0f, -1.0f, (maxY + minY) / (maxY - minY), 1.0f
    };

    glViewport(0, 0, S, S);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glClearColor(0.14f, 0.22f, 0.14f, 1.0f);
    thumbLoadsThisFrame_ = 0;
    {
        int tid = 0; std::string tbytes;
        int dec = 0;
        while (dec < 2 && repo_.popReadyThumb(tid, tbytes))
        {
            int w = 0, h = 0; bool a = false; std::vector<uint8_t> rgba;
            unsigned gtex = 0;
            if (tex::DecodeImage(tbytes.data(), tbytes.size(), w, h, a, rgba))
            {
                while (w > 128 || h > 128) tex::Downsample2x(w, h, rgba);
                gtex = tex::UploadTextureGL(w, h, rgba);
            }
            if (repoThumbs_.size() > 64) repoThumbs_.clear();
            repoThumbs_[tid] = gtex;
            dec++;
        }
    }
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    SkyState mSky = computeSkyState(); mSky.lightDir[0]=0.4f; mSky.lightDir[1]=0.85f; mSky.lightDir[2]=0.3f;
    mSky.lightCol[0]=mSky.lightCol[1]=mSky.lightCol[2]=0.65f; mSky.ambCol[0]=mSky.ambCol[1]=mSky.ambCol[2]=0.45f; mSky.fogDist=1e9f;
    glFrontFace(GL_CW);
    drawTerrainSurface(ortho, mSky, 0.0f);
    glUseProgram(progTex_); glUniform3fv(locTexLightDir_,1,mSky.lightDir); glUniform3fv(locTexLightCol_,1,mSky.lightCol);
    glUniform3fv(locTexAmbCol_,1,mSky.ambCol); glUniform1f(locTexFogDist_,1e9f); glUniform1f(locTexEmissive_,0); glUniform1f(locTexHeadPow_,0);
    if (locTexHasDmg_ >= 0) glUniform1f(locTexHasDmg_, 0.0f);
    if (progTexAlpha_) { glUseProgram(progTexAlpha_); glUniform3fv(texALoc_.lDir,1,mSky.lightDir); glUniform3fv(texALoc_.lCol,1,mSky.lightCol); glUniform3fv(texALoc_.amb,1,mSky.ambCol); glUniform1f(texALoc_.fogD,1e9f); glUniform1f(texALoc_.em,0); glUniform1f(texALoc_.hPow,0); if (texALoc_.hasDmg>=0) glUniform1f(texALoc_.hasDmg,0.f); if (texALoc_.aCut>=0) glUniform1f(texALoc_.aCut,0.35f); glUseProgram(progTex_); }
    for (const auto& inst : terrain_.objects) {
        if (inst.protoIdx < 0 || inst.protoIdx >= (int)terrain_.protos.size()) continue;
        float objMvp[16]; mul4(ortho, inst.modelMat, objMvp);
        for (const auto& sub : terrain_.protos[inst.protoIdx].subs) {
            if (!sub.vbo || !sub.ibo || sub.idxCount <= 0 || sub.transparent) continue;
            if (sub.doubleSided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
            drawStaticSub(sub.vbo, sub.ibo, sub.idxCount, sub.texId?sub.texId:whiteTex_, objMvp, sub.cr, sub.cg, sub.cb, sub.ca, sub.alphaTest, inst.modelMat, true, sub.vertexColor, 0, 0);
        }
    }
    glDisable(GL_CULL_FACE);

    if (terrain_.field.hasWater)
    {
        float wy = terrain_.field.waterY;
        float wv[4 * 8] = {
            -400.0f, wy, -400.0f,    0, 1, 0, 0, 0,
            wx + 400, wy, -400.0f,   0, 1, 0, 1, 0,
            wx + 400, wy, wz + 400,  0, 1, 0, 1, 1,
            -400.0f, wy, wz + 400,   0, 1, 0, 0, 1
        };
        uint16_t wi[6] = {0, 3, 1, 1, 3, 2};
        float savedMvp[16];
        std::memcpy(savedMvp, mvp_, sizeof(mvp_));
        std::memcpy(mvp_, ortho, sizeof(mvp_));
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        drawTexturedBatch(wv, wi, 6, whiteTex_, 0.12f, 0.38f, 0.68f, 0.62f, false, 4);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
        std::memcpy(mvp_, savedMvp, sizeof(mvp_));
    }

    glFrontFace(GL_CCW);
    glDisable(GL_DEPTH_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prevFbo);
    glDeleteFramebuffers(1, &fbo);
    glDeleteRenderbuffers(1, &rbo);
    glViewport(prevVp[0], prevVp[1], prevVp[2], prevVp[3]);

    if (terrain_.surveyTex) glDeleteTextures(1, &terrain_.surveyTex);
    terrain_.surveyTex = tex;
    terrain_.surveyIsFbo = true;
}

void Game::drawTerrain(const SkyState& sky, const float* skyProjP)
{
    if (!terrain_.loaded || !terrain_.vbo || !terrain_.ibo || terrain_.idxCount <= 0) return;
    float hPos[3]={0,0,0}, hDir[3]={0,0,-1}, hRange=80.f, hPow=0.f;
    if (cfg_.gfxLights && !actors_.empty()) { actors_[activeActor_].sim.computeHeadlightBeam(hPos,hDir,hRange,hPow); hPow*=sky.headBoost; }
    auto drawSurf = [&]() {
        if (terrain_.useSplat && cfg_.gfxSplat && progTerr_) { glUseProgram(progTerr_); glUniform3fv(locTerrHeadPos_,1,hPos); glUniform3fv(locTerrHeadDir_,1,hDir); glUniform1f(locTerrHeadRange_,hRange); }
        double _tTs0 = cfg_.showHudProf ? nowSec() : 0.0;
        terrFrustumClip_ = true;
        drawTerrainSurface(mvp_, sky, hPow);
        terrFrustumClip_ = false;
        if (cfg_.showHudProf) { double _tTs1 = nowSec(); profTsMs_ = profTsMs_*0.9 + (_tTs1-_tTs0)*100.0; }
    };

    if (terrain_.objects.empty()) { drawSurf(); if (skyProjP) drawSkyDome(sky, skyProjP); }
    else
    {
        const float aspect = (float)W_ / (float)std::max(H_,1);
        const float fovRad = (camMode_==CAM_CINE?cfg_.fov1stDeg:cfg_.fov3rdDeg)*3.14159265f/180.f;
        const float tanV = std::tan(fovRad*0.5f), tanH = tanV*aspect, secV = std::sqrt(1.f+tanV*tanV), secH = std::sqrt(1.f+tanH*tanH);
        static const float kDistCaps[5] = {280.f, 650.f, 1400.f, 3000.f, 8000.f};
        int dm = std::min(4, std::max(0, cfg_.gfxDistMode));
        float distCap = kDistCaps[dm];
        const int stride = 12 * sizeof(float);

        visOpaque_.clear(); visTransp_.clear();
        for (int oi=0; oi<(int)terrain_.objects.size(); oi++)
        {
            const auto& inst = terrain_.objects[oi];
            if (inst.protoIdx < 0 || inst.protoIdx >= (int)terrain_.protos.size()) continue;
            float dx=inst.cx-camEye_[0], dy=inst.cy-camEye_[1], dz=inst.cz-camEye_[2], d2=dx*dx+dy*dy+dz*dz;
            float rSafe = std::max(4.f, inst.boundR * 1.15f);
            float lim = (dm >= 3) ? (std::max(distCap, rSafe * 20.f) + rSafe)
                      : ((dm == 2) ? (std::max(distCap * 0.72f, std::min(distCap, 420.f + rSafe * 26.f)) + rSafe)
                                   : (std::min(distCap, (dm == 1 ? 300.f : 150.f) + rSafe * 18.f) + rSafe));
            if (d2 > lim*lim) continue;
            float dotF = dx*camFwd_[0]+dy*camFwd_[1]+dz*camFwd_[2]; if (dotF < -(rSafe + 35.f) || dotF > lim) continue;
            if (dm < 4 && dotF > 120.f && inst.boundR > 0.f && inst.boundR < 15.f && inst.boundR * (float)H_ < dotF * tanV * 2.4f) continue;
            float dotR = dx*camRight_[0]+dy*camRight_[1]+dz*camRight_[2]; if (std::fabs(dotR) > std::max(0.f,dotF)*tanH + rSafe*secH + 24.f) continue;
            float dotU = dx*camUp_[0]+dy*camUp_[1]+dz*camUp_[2]; if (std::fabs(dotU) > std::max(0.f,dotF)*tanV + rSafe*secV + 24.f) continue;
            const auto& subs = terrain_.protos[inst.protoIdx].subs;
            for (int si=0; si<(int)subs.size(); si++) {
                const auto& sub = subs[si]; if (!sub.vbo || !sub.ibo || sub.idxCount<=0) continue;
                unsigned useTex = (si == 0 && inst.overrideTexId) ? inst.overrideTexId : (sub.texId ? sub.texId : whiteTex_);
                VisTerrSub vs{oi, si, useTex, sub.vbo, d2, sub.alphaTest, sub.doubleSided};
                if (sub.transparent) visTransp_.push_back(vs); else visOpaque_.push_back(vs);
            }
        }
        std::sort(visOpaque_.begin(), visOpaque_.end(), [](const VisTerrSub& a, const VisTerrSub& b){
            if (a.alphaTest!=b.alphaTest) return a.alphaTest<b.alphaTest;
            if (a.texId!=b.texId) return a.texId<b.texId;
            if (a.doubleSided!=b.doubleSided) return a.doubleSided<b.doubleSided; return a.vbo<b.vbo;
        });
        size_t alphaSplit = 0;
        while (alphaSplit < visOpaque_.size() && !visOpaque_[alphaSplit].alphaTest) alphaSplit++;

        auto drawRange = [&](const std::vector<VisTerrSub>& L, size_t bIdx, size_t eIdx, bool tr, bool useA) {
            if (bIdx >= eIdx) return;
            const bool useO = (!useA && progTexObj_ != 0);
            unsigned p = useA ? progTexAlpha_ : (useO ? progTexObj_ : progTex_);
            int pPos = useA ? texALoc_.pos : (useO ? texObjLoc_.pos : locTexPos_), pNorm = useA ? texALoc_.norm : (useO ? texObjLoc_.norm : locTexNorm_);
            int pUV = useA ? texALoc_.uv : (useO ? texObjLoc_.uv : locTexUV_), pVC = useA ? texALoc_.vc : (useO ? texObjLoc_.vc : locTexVertCol_);
            int uSamp = useA ? texALoc_.samp : (useO ? texObjLoc_.samp : locTexSamp_), uMvp = useA ? texALoc_.mvp : (useO ? texObjLoc_.mvp : locTexMvp_), uMod = useA ? texALoc_.mod : (useO ? texObjLoc_.mod : locTexModel_);
            int uCol = useA ? texALoc_.col : (useO ? texObjLoc_.col : locTexCol_), uUVC = useA ? texALoc_.useVC : (useO ? texObjLoc_.useVC : locTexUseVertCol_), uUVS = useA ? texALoc_.uvs : (useO ? texObjLoc_.uvs : locTexUVScroll_);
            glUseProgram(p); glActiveTexture(GL_TEXTURE0); glUniform1i(uSamp, 0);
            glEnableVertexAttribArray(pPos); glEnableVertexAttribArray(pNorm); glEnableVertexAttribArray(pUV);
            if (pVC >= 0) glEnableVertexAttribArray(pVC);
            unsigned lastTex = 0xFFFFFFFFu, lastVbo = 0xFFFFFFFFu, lastIbo = 0xFFFFFFFFu;
            int lastCull = -1, lastInst = -1, lastUseVC = -1; float lastACut = -99.f;
            float lastCR = -99.f, lastCG = -99.f, lastCB = -99.f, lastCA = -99.f, lastSU = -99.f, lastSV = -99.f;
            float om[16];
            for (size_t idx = bIdx; idx < eIdx; idx++) {
                const auto& vs = L[idx];
                const auto& inst = terrain_.objects[vs.instIdx]; const auto& sub = terrain_.protos[inst.protoIdx].subs[vs.subIdx];
                int wc = sub.doubleSided ? 0 : 1;
                if (wc != lastCull) { if (wc) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); } else glDisable(GL_CULL_FACE); lastCull = wc; }
                if (vs.texId != lastTex) { glBindTexture(GL_TEXTURE_2D, vs.texId); lastTex = vs.texId; }
                if (useA && texALoc_.aCut >= 0 && sub.alphaCut != lastACut) { lastACut = sub.alphaCut; glUniform1f(texALoc_.aCut, sub.alphaCut); }
                if (vs.instIdx != lastInst) {
                    lastInst = vs.instIdx;
                    mul4(mvp_, inst.modelMat, om);
                    glUniformMatrix4fv(uMvp,1,GL_FALSE,om); glUniformMatrix4fv(uMod,1,GL_FALSE,inst.modelMat);
                }
                float cr = sub.cr * inst.tintR, cg = sub.cg * inst.tintG, cb = sub.cb * inst.tintB;
                float ca = tr ? std::min(sub.ca, 0.985f) : sub.ca;
                if (cr != lastCR || cg != lastCG || cb != lastCB || ca != lastCA) {
                    lastCR = cr; lastCG = cg; lastCB = cb; lastCA = ca;
                    glUniform4f(uCol, cr, cg, cb, ca);
                }
                int uvc = sub.vertexColor ? 1 : 0;
                if (pVC >= 0 && uUVC >= 0 && uvc != lastUseVC) { lastUseVC = uvc; glUniform1f(uUVC, uvc ? 1.f : 0.f); }
                if (uUVS >= 0) {
                    float su = (sub.scrollU != 0.f) ? std::fmod((float)lightAnimSec_ * sub.scrollU, 1.f) : 0.f;
                    float sv = (sub.scrollV != 0.f) ? std::fmod((float)lightAnimSec_ * sub.scrollV, 1.f) : 0.f;
                    if (su != lastSU || sv != lastSV) { lastSU = su; lastSV = sv; glUniform2f(uUVS, su, sv); }
                }
                if (sub.vbo != lastVbo || sub.ibo != lastIbo) {
                    lastVbo = sub.vbo; lastIbo = sub.ibo;
                    glBindBuffer(GL_ARRAY_BUFFER, sub.vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sub.ibo);
                    glVertexAttribPointer(pPos,3,GL_FLOAT,GL_FALSE,stride,(void*)0); glVertexAttribPointer(pNorm,3,GL_FLOAT,GL_FALSE,stride,(void*)12); glVertexAttribPointer(pUV,2,GL_FLOAT,GL_FALSE,stride,(void*)24);
                    if (pVC >= 0) glVertexAttribPointer(pVC,4,GL_FLOAT,GL_FALSE,stride,(void*)32);
                }
                glDrawElements(GL_TRIANGLES, sub.idxCount, GL_UNSIGNED_SHORT, (void*)0);
            }
            glBindBuffer(GL_ARRAY_BUFFER,0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,0);
            glDisableVertexAttribArray(pPos); glDisableVertexAttribArray(pNorm); glDisableVertexAttribArray(pUV);
            if (pVC >= 0) { glDisableVertexAttribArray(pVC); glVertexAttrib4f(pVC,1,1,1,1); }
            if (uUVC >= 0) glUniform1f(uUVC,0.f); if (uUVS >= 0) glUniform2f(uUVS,0,0);
        };

        drawRange(visOpaque_, 0, alphaSplit, false, false);
        drawSurf();
        drawRange(visOpaque_, alphaSplit, visOpaque_.size(), false, progTexAlpha_ != 0);
        if (skyProjP) drawSkyDome(sky, skyProjP);
        if (!visTransp_.empty()) {
            std::sort(visTransp_.begin(), visTransp_.end(), [](const VisTerrSub& a, const VisTerrSub& b){ return a.dist2 > b.dist2; });
            glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
            drawRange(visTransp_, 0, visTransp_.size(), true, false);
            glDepthMask(GL_TRUE); glDisable(GL_BLEND);
        }
        glEnable(GL_CULL_FACE);
    }
    if (terrain_.field.hasWater) drawWaterSurface(sky, terrain_.field.worldX, terrain_.field.worldZ, terrain_.field.waterY);
}
void Game::rect(float x, float y, float w, float h, float r, float g, float b, float a)
{
    float v[6][6] = {
        {x, y, r, g, b, a}, {x + w, y, r, g, b, a}, {x + w, y + h, r, g, b, a},
        {x, y, r, g, b, a}, {x + w, y + h, r, g, b, a}, {x, y + h, r, g, b, a}};
    uiVerts_.insert(uiVerts_.end(), &v[0][0], &v[0][0] + 36);
}

void Game::drawOutlineRect(float x, float y, float w, float h, float th, float r, float g, float b, float a)
{
    rect(x, y, w, th, r, g, b, a);
    rect(x, y + h - th, w, th, r, g, b, a);
    rect(x, y + th, th, std::max(0.0f, h - 2 * th), r, g, b, a);
    rect(x + w - th, y + th, th, std::max(0.0f, h - 2 * th), r, g, b, a);
}

float Game::textWidth(const std::string& raw, float scale)
{
    if (font_.ready()) return font_.measureWidth(raw, scale);
    std::string s = SanitizeAscii(raw);
    return (float)stb_easy_font_width(const_cast<char*>(s.c_str())) * scale;
}

void Game::text(float x, float y, const std::string& raw, float scale, float r, float g, float b, float a)
{
    if (font_.ready())
    {
        font_.appendQuads(x, y, raw, scale, r, g, b, a, fontVerts_);
        return;
    }
    std::string s = SanitizeAscii(raw);
    static char buf[200000];
    unsigned char col[4] = {255, 255, 255, 255};
    size_t start = 0; float yy = y;
    while (start <= s.size())
    {
        size_t nl = s.find('\n', start);
        std::string line = s.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        if (!line.empty())
        {
            int quads = stb_easy_font_print(0, 0, const_cast<char*>(line.c_str()), col, buf, sizeof(buf));
            struct SV { float x, y, z; unsigned char c[4]; };
            const SV* v = (const SV*)buf;
            for (int q = 0; q < quads; q++)
            {
                const SV* p = v + q * 4;
                const int idx[6] = {0, 1, 2, 0, 2, 3};
                for (int k = 0; k < 6; k++)
                {
                    float vv[6] = {x + p[idx[k]].x * scale, yy + p[idx[k]].y * scale, r, g, b, a};
                    uiVerts_.insert(uiVerts_.end(), vv, vv + 6);
                }
            }
        }
        yy += 12.0f * scale;
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
}

std::string Game::fit(const std::string& s, float maxw, float scale)
{
    if (textWidth(s, scale) <= maxw) return s;
    std::string t = s;
    while (TtfFont::utf8Len(t) > 2 && textWidth(t + "...", scale) > maxw) TtfFont::popUtf8Char(t);
    return t + "...";
}

void Game::drawUiTex(unsigned texId, float x, float y, float w, float h,
                     float r, float g, float b, float a, float u0, float v0, float u1, float v1)
{
    if (!texId || !progTexUI_ || !dynVbo_) return;
    float q[6][8] = {
        {x,     y,     u0, v0, r, g, b, a},
        {x + w, y,     u1, v0, r, g, b, a},
        {x + w, y + h, u1, v1, r, g, b, a},
        {x,     y,     u0, v0, r, g, b, a},
        {x + w, y + h, u1, v1, r, g, b, a},
        {x,     y + h, u0, v1, r, g, b, a}
    };
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(progTexUI_);
    glUniform2f(locTUIScr_, (float)W_, (float)H_);
    if (locTUIFlipY_ >= 0) glUniform1f(locTUIFlipY_, uiFlipY_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texId);
    glUniform1i(locTUITex_, 0);
    uploadDynVBO(&q[0][0], sizeof(q));
    glEnableVertexAttribArray(locTUIPos_);
    glEnableVertexAttribArray(locTUIUV_);
    glEnableVertexAttribArray(locTUICol_);
    glVertexAttribPointer(locTUIPos_, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)0);
    glVertexAttribPointer(locTUIUV_,  2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)(2 * sizeof(float)));
    glVertexAttribPointer(locTUICol_, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)(4 * sizeof(float)));
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(locTUIPos_);
    glDisableVertexAttribArray(locTUIUV_);
    glDisableVertexAttribArray(locTUICol_);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_BLEND);
}


void Game::drawUiTexRot(unsigned texId, float cx, float cy, float w, float h, float angleDeg, float r, float g, float b, float a)
{
    if (!texId || !progTexUI_ || !dynVbo_) return;
    float rad = angleDeg * 3.14159265359f / 180.0f;
    float cs = std::cos(rad), sn = std::sin(rad);
    float hw = w * 0.5f, hh = h * 0.5f;
    auto rotPt = [&](float lx, float ly, float u, float v, float out[8]) {
        out[0] = cx + lx * cs - ly * sn;
        out[1] = cy + lx * sn + ly * cs;
        out[2] = u; out[3] = v;
        out[4] = r; out[5] = g; out[6] = b; out[7] = a;
    };
    float p0[8], p1[8], p2[8], p3[8];
    rotPt(-hw, -hh, 0, 0, p0);
    rotPt( hw, -hh, 1, 0, p1);
    rotPt( hw,  hh, 1, 1, p2);
    rotPt(-hw,  hh, 0, 1, p3);
    float q[6][8];
    std::memcpy(q[0], p0, 32); std::memcpy(q[1], p1, 32); std::memcpy(q[2], p2, 32);
    std::memcpy(q[3], p0, 32); std::memcpy(q[4], p2, 32); std::memcpy(q[5], p3, 32);

    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(progTexUI_);
    glUniform2f(locTUIScr_, (float)W_, (float)H_);
    if (locTUIFlipY_ >= 0) glUniform1f(locTUIFlipY_, uiFlipY_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texId);
    glUniform1i(locTUITex_, 0);
    uploadDynVBO(&q[0][0], sizeof(q));
    glEnableVertexAttribArray(locTUIPos_);
    glEnableVertexAttribArray(locTUIUV_);
    glEnableVertexAttribArray(locTUICol_);
    glVertexAttribPointer(locTUIPos_, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)0);
    glVertexAttribPointer(locTUIUV_,  2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)(2 * sizeof(float)));
    glVertexAttribPointer(locTUICol_, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)(4 * sizeof(float)));
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glDisableVertexAttribArray(locTUIPos_);
    glDisableVertexAttribArray(locTUIUV_);
    glDisableVertexAttribArray(locTUICol_);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDisable(GL_BLEND);
}

void Game::ensureDashAssets()
{
    if (!gfxReady_ || dash_.tried) return;
    dash_.tried = true;
    auto ld = [](const char* name) -> unsigned {
        std::string raw;
        if (!ReadBuiltinAsset(std::string("ror_res/dashboards/") + name, raw)) return 0;
        int w = 0, h = 0; bool a = false; std::vector<uint8_t> rgba;
        if (!tex::DecodeImage(raw.data(), raw.size(), w, h, a, rgba)) return 0;
        return tex::UploadTextureGL(w, h, rgba);
    };
    dash_.speedo    = ld("speedo200_analog.png");
    dash_.tacho4k   = ld("rpm_gauge_4000.png");
    dash_.tacho8k   = ld("rpm_gauge_8000.png");
    dash_.needle    = ld("redneedle_v2.png");
    dash_.needleCap = ld("needle_prt2.png");
    dash_.rddBg       = ld("rdd_dash_bg.png");
    dash_.rddOriginal = ld("rdd_original.png");
    dash_.rddTacho4k  = ld("rdd_tacho_3k.png");
    dash_.rddTacho7k  = ld("rdd_tacho_7k.png");
    dash_.rddSpeedo   = ld("rdd_speedo_140kph.png");
    dash_.rddNeedle   = ld("rdd_needle.png");
    dash_.pbrakeOff = ld("pbrake_v2-off.png");        dash_.pbrakeOn = ld("pbrake_v2-on.png");
    dash_.battOff   = ld("batt_v2-off.png");          dash_.battOn   = ld("batt_v2-on.png");
    dash_.ignOff    = ld("ign_v2-off.png");           dash_.ignOn    = ld("ign_v2-on.png");
    dash_.hlOff     = ld("headlights-off.png");       dash_.hlOn     = ld("headlights-on.png");
    dash_.hbOff     = ld("highbeams-off.png");        dash_.hbOn     = ld("highbeams-on.png");
    dash_.fogOff    = ld("foglights_front-off.png");  dash_.fogOn    = ld("foglights_front-on.png");
    dash_.blLOff    = ld("turn_signal_left-off.png"); dash_.blLOn    = ld("turn_signal_left-on.png");
    dash_.blROff    = ld("turn_signal_right-off.png");dash_.blROn    = ld("turn_signal_right-on.png");
    dash_.absOff    = ld("antilockbrake_v2-0.png");   dash_.absOn    = ld("antilockbrake_v2-2.png");
    dash_.tcOff     = ld("tractioncontrol-0.png");    dash_.tcOn     = ld("tractioncontrol-2.png");
    dash_.lockOff   = ld("locked_v2-0.png");          dash_.lockOn   = ld("locked_v2-1.png");
    dash_.digTacho4k = ld("tacho4000_digital_v2.png"); dash_.digTacho8k = ld("tacho8000_digital_v2.png");
    dash_.autoGears  = ld("autogears.png");            dash_.turboGauge = ld("turbo_v4.png");
    dash_.sideOff    = ld("sidelights-off.png");       dash_.sideOn    = ld("sidelights-on.png");
    dash_.cruiseOff  = ld("cruisecontrol-off.png");    dash_.cruiseOn  = ld("cruisecontrol-on.png");
    dash_.clutchOff  = ld("clutch_v2-off.png");        dash_.clutchOn  = ld("clutch_v2-on.png");
    dash_.lopressOff = ld("lopress_v2-off.png");       dash_.lopressOn = ld("lopress_v2-on.png");
}

unsigned Game::getModThumb(const ModEntry& e)
{
    if (!gfxReady_ || e.miniImage.empty()) return 0;
    std::string key = e.source + "|" + e.miniImage;
    auto it = localThumbs_.find(key);
    if (it != localThumbs_.end()) return it->second;
    if (thumbLoadsThisFrame_ >= 2) return 0;
    thumbLoadsThisFrame_++;
    if (localThumbs_.size() > 64) localThumbs_.clear();
    std::string raw;
    unsigned tid = 0;
    if (ReadModAsset(e, e.miniImage, raw))
    {
        int w = 0, h = 0; bool a = false; std::vector<uint8_t> rgba;
        if (tex::DecodeImage(raw.data(), raw.size(), w, h, a, rgba))
        {
            while (w > 128 || h > 128) tex::Downsample2x(w, h, rgba);
            tid = tex::UploadTextureGL(w, h, rgba);
        }
    }
    localThumbs_[key] = tid;
    return tid;
}

unsigned Game::getRepoThumb(int itemId, const std::string& url)
{
    if (!gfxReady_ || itemId <= 0 || url.empty()) return 0;
    auto it = repoThumbs_.find(itemId);
    if (it != repoThumbs_.end()) return it->second;
    repo_.requestThumb(itemId, url);
    return 0;
}


void Game::updateRenderdashFBO(Actor& a)
{
    if (!gfxReady_ || !a.usesRenderdash || !progTexUI_ || !dynVbo_) return;
    rdFrameCtr_++;
    if (a.renderdashFboTex && ((rdFrameCtr_ & (camMode_ == CAM_CINE ? 1 : 3)) != 0)) return;
    ensureDashAssets();

    const int W = 1024, H = 512;
    if (!a.renderdashFboTex)
    {
        glGenTextures(1, &a.renderdashFboTex);
        glBindTexture(GL_TEXTURE_2D, a.renderdashFboTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    if (!renderdashFbo_)
    {
        glGenFramebuffers(1, &renderdashFbo_);
        glBindFramebuffer(GL_FRAMEBUFFER, renderdashFbo_);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a.renderdashFboTex, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &renderdashFbo_);
            renderdashFbo_ = 0;
            return;
        }
    }
    else { glBindFramebuffer(GL_FRAMEBUFFER, renderdashFbo_); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a.renderdashFboTex, 0); }

    int savedW = W_, savedH = H_; float savedFlip = uiFlipY_;
    W_ = W; H_ = H; uiFlipY_ = -1.0f;
    glViewport(0, 0, W, H);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0.06f, 0.06f, 0.08f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (dash_.rddOriginal)
        drawUiTex(dash_.rddOriginal, 0, 0, (float)W, (float)H, 1, 1, 1, 1);
    if (dash_.rddBg)
        drawUiTex(dash_.rddBg, 0, 256, 512, 256, 1, 1, 1, 1);

    unsigned tBg = a.rdTachoBgTex ? a.rdTachoBgTex : ((a.sim.hasEngine() && a.sim.engineMaxRpm() <= 4500.0f && dash_.rddTacho4k) ? dash_.rddTacho4k : dash_.rddTacho7k);
    unsigned sBg = a.rdSpeedoBgTex ? a.rdSpeedoBgTex : dash_.rddSpeedo;
    if (tBg) drawUiTex(tBg, 51.0f, 261.0f, 184.0f, 184.0f, 1, 1, 1, 1);
    if (sBg) drawUiTex(sBg, 256.5f, 261.0f, 184.0f, 184.0f, 1, 1, 1, 1);

    unsigned ndl = dash_.rddNeedle ? dash_.rddNeedle : dash_.needle;
    if (ndl)
    {
        float maxRpm = a.sim.hasEngine() ? std::max(1000.0f, a.sim.engineMaxRpm()) : 7950.0f;
        float rpmFrac = a.sim.hasEngine() ? std::max(0.0f, std::min(1.0f, a.sim.engineRpm() / maxRpm)) : 0.0f;
        float rAng = -121.5f + (118.0f + 121.5f) * rpmFrac;
        drawUiTexRot(ndl, 51.0f + 92.0f, 261.0f + 92.0f, 153.0f, 153.0f, rAng);

        float spdMax = std::max(20.0f, a.sim.speedoMaxKph());
        const auto& st = a.sim.stats();
        float spKmh = std::sqrt(st.vel_x * st.vel_x + st.vel_z * st.vel_z) * 3.6f;
        float spFrac = std::max(0.0f, std::min(1.0f, spKmh / spdMax));
        float sAng = -140.0f + (137.0f + 140.0f) * spFrac;
        drawUiTexRot(ndl, 256.5f + 92.0f, 261.0f + 92.0f, 153.0f, 153.0f, sAng);
    }

    W_ = savedW; H_ = savedH; uiFlipY_ = savedFlip;
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, W_, H_);
}


void Game::updateVideoCamerasFBO(Actor& a)
{
    if (!cfg_.gfxMirrors || !gfxReady_ || a.model.videocameras.empty() || !progTex_) return;
    if (camMode_ != CAM_CINE && !cfg_.gfxMirrors3rd) return;
    const auto& nodes = a.sim.nodes();
    if (nodes.empty()) return;
    if (a.vcamTex.size() < a.model.videocameras.size()) a.vcamTex.resize(a.model.videocameras.size(), 0);

    vcamFrameCtr_++;
    bool anyVcam = false;
    float savedMvp[16]; std::memcpy(savedMvp, mvp_, sizeof(mvp_));

    for (size_t vi = 0; vi < a.model.videocameras.size(); vi++)
    {
        const auto& vc = a.model.videocameras[vi];
        if (vc.cam_mode == -3) continue;
        if (vc.cam_mode == -1 && camMode_ == CAM_CINE) continue;
        if (vc.cam_mode >= 0 && !cfg_.gfxMirrors3rd && (camMode_ != CAM_CINE || (int)cineIdx_ != vc.cam_mode)) continue;
        if (((vcamFrameCtr_ + (int)vi) & 1) != 0 && a.vcamTex[vi] != 0) continue;
        if (vc.ref < 0 || vc.left < 0 || vc.bottom < 0 || vc.alt_ref < 0) continue;

        const int VW = 256, VH = 128;
        if (!a.vcamTex[vi])
        {
            glGenTextures(1, &a.vcamTex[vi]);
            glBindTexture(GL_TEXTURE_2D, a.vcamTex[vi]);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, VW, VH, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, 0);
        }

        if (!vcamFbo_)
        {
            glGenRenderbuffers(1, &vcamRbo_); glBindRenderbuffer(GL_RENDERBUFFER, vcamRbo_);
            glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, VW, VH);
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
            glGenFramebuffers(1, &vcamFbo_); glBindFramebuffer(GL_FRAMEBUFFER, vcamFbo_);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a.vcamTex[vi], 0);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, vcamRbo_);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glDeleteFramebuffers(1, &vcamFbo_); glDeleteRenderbuffers(1, &vcamRbo_);
                vcamFbo_ = 0; vcamRbo_ = 0;
                continue;
            }
        }
        else { glBindFramebuffer(GL_FRAMEBUFFER, vcamFbo_); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a.vcamTex[vi], 0); }
        anyVcam = true;

        mini::V3 pC = nodes[vc.ref].pos, pZ = nodes[vc.left].pos, pY = nodes[vc.bottom].pos;
        mini::V3 dz = pC - pZ, dy = pC - pY;
        mini::V3 nrm = mini::norm(mini::cross(dz * -1.0f, dy * -1.0f));
        mini::V3 up  = mini::norm(dy);
        mini::V3 pos = nodes[vc.alt_ref].pos + nrm * vc.ox + dy * vc.oy + dz * vc.oz;
        if (vc.rx != 0.0f || vc.ry != 0.0f || vc.rz != 0.0f)
        {
            ogremesh::M3 rm = ogremesh::EulerDegZYX(vc.rx, vc.ry, vc.rz);
            mini::V3 right = mini::norm(mini::cross(nrm, up));
            ogremesh::M3 base{right, up, nrm};
            mini::V3 d2 = base.mul(rm.mul({0, 0, 1}));
            nrm = mini::norm(d2);
            up  = mini::norm(base.mul(rm.mul({0, 1, 0})));
        }

        mini::V3 lookDir = nrm;
        if (vc.role == 1 || vc.role == 2)
        {
            mini::V3 camP{camEye_[0], camEye_[1], camEye_[2]};
            mini::V3 inc = mini::norm(pos - camP);
            lookDir = mini::norm(inc - nrm * (2.0f * mini::dot(inc, nrm)));
        }

        float P[16], V[16];
        perspective(vc.fov * 3.14159265f / 180.0f, (float)VW / (float)VH, vc.near_clip, vc.far_clip, P);
        P[5] = -P[5];
        if (vc.role == 1) P[0] = -P[0];
        float eyeV[3] = {pos.x, pos.y, pos.z};
        float ctrV[3] = {pos.x + lookDir.x * 10.0f, pos.y + lookDir.y * 10.0f, pos.z + lookDir.z * 10.0f};
        float upV[3]  = {up.x, up.y, up.z};
        lookAt(eyeV, ctrV, upV, V);
        mul4(P, V, mvp_);

        SkyState vcSky = computeSkyState();
        glViewport(0, 0, VW, VH); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
        glClearColor(vcSky.skyHor[0], vcSky.skyHor[1], vcSky.skyHor[2], 1.f); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        glUseProgram(prog3d_); glUniform3fv(loc3AmbCol_,1,vcSky.ambCol); glUniform3fv(loc3CamPos_,1,eyeV);
        glUniform3fv(loc3FogCol_,1,vcSky.fogCol); glUniform1f(loc3FogDist_,vcSky.fogDist); glUniform1f(loc3HeadPow_,0);
        if (terrain_.loaded) drawTerrainSurface(mvp_, vcSky, 0.0f);
        else
        {
            float R = 600.0f;
            float g[6][6] = {
                {-R,0,-R,0.30f,0.46f,0.28f}, {R,0,-R,0.30f,0.46f,0.28f}, {R,0,R,0.30f,0.46f,0.28f},
                {-R,0,-R,0.30f,0.46f,0.28f}, {R,0,R,0.30f,0.46f,0.28f}, {-R,0,R,0.30f,0.46f,0.28f}
            };
            glUseProgram(prog3d_);
            glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
            uploadDynVBO(&g[0][0], sizeof(g));
            glEnableVertexAttribArray(loc3Pos_); glEnableVertexAttribArray(loc3Col_);
            glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)0);
            glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)(3 * sizeof(float)));
            glDrawArrays(GL_TRIANGLES, 0, 6);
            glDisableVertexAttribArray(loc3Pos_); glDisableVertexAttribArray(loc3Col_);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
        }

    }
    if (anyVcam) { glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0); glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, W_, H_); }
    std::memcpy(mvp_, savedMvp, sizeof(mvp_));
}

static constexpr size_t kSkidLimits[6] = {0, 250, 600, 1200, 1800, 3000};
static constexpr const char* kSkidLimLbl[6] = {"OFF", "250", "600", "1200", "1800", "3000"};
size_t Game::maxSkidQuads() const { return kSkidLimits[std::max(0, std::min(5, cfg_.gfxSkidLimitIdx))]; }
void Game::enforceSkidLimit()
{
    size_t lim = maxSkidQuads();
    if (lim == 0) { clearSkidmarks(); return; }
    if (skidQuads_.size() <= lim) return;
    std::vector<SkidQuad> keep; keep.reserve(lim);
    uint8_t mask = 0; size_t n = skidQuads_.size(), start = (skidHead_ + n - lim) % n;
    for (size_t i = 0; i < lim; i++) {
        const auto& q = skidQuads_[(start + i) % n];
        keep.push_back(q); mask |= (uint8_t)(1u << q.bucket);
    }
    skidQuads_.swap(keep); skidHead_ = 0; skidBucketMask_ = mask;
}
void Game::clearSkidmarks(bool keepGeometry)
{
    if (!keepGeometry) { skidQuads_.clear(); skidHead_ = 0; skidBucketMask_ = 0; }
    for (Actor& a : actors_) for (auto& ws : a.wheelSkids) ws.hasLast = false;
}

void Game::updateSkidmarks()
{
    size_t lim = maxSkidQuads();
    if (lim == 0) { if (!skidQuads_.empty()) clearSkidmarks(); return; }
    for (Actor& a : actors_) {
        if (a.unstable) continue;
        const auto& whs = a.sim.wheels();
        if (a.wheelSkids.size() != whs.size()) a.wheelSkids.assign(whs.size(), Actor::WheelSkid{});
        for (size_t wi = 0; wi < whs.size(); wi++) {
            const auto& w = whs[wi]; auto& ws = a.wheelSkids[wi];
            if (w.detached) { ws.hasLast = false; continue; }
            if (!w.skid_active) { if (ws.offFrames < 4) ws.offFrames++; else ws.hasLast = false; continue; }
            ws.offFrames = 0;
            int bucket = (w.skid_kind == 1) ? ((w.skid_slip < 0.1f) ? 3 : ((w.skid_slip < 3.3f) ? 4 : 5))
                                            : ((w.skid_slip < 0.1f) ? 0 : ((w.skid_slip < 3.5f) ? 1 : 2));
            mini::V3 axis = (w.skid_node_parity & 1) ? (w.skid_axis * -1.0f) : w.skid_axis;
            mini::V3 av = w.skid_pos + axis * 0.5f;
            mini::V3 pL = w.skid_pos - axis * 0.2f; pL.y += 0.018f;
            mini::V3 pR = w.skid_pos + axis * 1.2f; pR.y += 0.018f;
            if (ws.hasLast) {
                float dx = av.x - ws.lastAv.x, dy = av.y - ws.lastAv.y, dz = av.z - ws.lastAv.z;
                float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dist < 0.25f) continue;
                float maxDist = std::max(0.65f, w.skid_width * 1.5f);
                if (dist > maxDist || ws.lastBucket != bucket) {
                    ws.lastAv = av; ws.pL = pL; ws.pR = pR; ws.lastBucket = bucket; ws.u = 0.0f; continue;
                }
                float du = dist / 0.25f, alpha = std::min(0.90f, 0.42f + std::max(0.0f, w.skid_slip - 3.5f) * 0.035f);
                float r = 0.95f, g = 0.95f, b = 0.95f;
                if (w.skid_kind == 2) { r = 0.78f; g = 0.72f; b = 0.62f; alpha *= 0.85f; }
                else if (w.skid_kind == 3) { r = 0.84f; g = 0.90f; b = 0.96f; alpha *= 0.85f; }
                SkidQuad q{(uint8_t)bucket, ws.pL, ws.pR, pL, pR, ws.u, ws.u + du, r, g, b, alpha};
                if (skidQuads_.size() < lim) skidQuads_.push_back(q);
                else { skidQuads_[skidHead_ % lim] = q; skidHead_ = (skidHead_ + 1) % lim; }
                skidBucketMask_ |= (uint8_t)(1u << bucket);
                ws.u = std::fmod(ws.u + du, 64.0f); ws.lastAv = av; ws.pL = pL; ws.pR = pR;
            } else {
                ws.hasLast = true; ws.lastAv = av; ws.pL = pL; ws.pR = pR; ws.lastBucket = bucket; ws.u = 0.0f;
            }
        }
    }
}

void Game::drawSkidmarks()
{
    if (!gfxReady_ || skidQuads_.empty() || maxSkidQuads() == 0) return;
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-2.0f, -2.0f);
    const float maxD2 = 220.0f * 220.0f;
    for (int bi = 0; bi < 6; bi++) {
        if (!(skidBucketMask_ & (1u << bi))) continue;
        unsigned tid = skidTex_[bi]; if (!tid) continue;
        batchVerts_.clear(); batchIdx_.clear();
        if (batchVerts_.capacity() < skidQuads_.size() * 48) batchVerts_.reserve(skidQuads_.size() * 48);
        if (batchIdx_.capacity() < skidQuads_.size() * 6) batchIdx_.reserve(skidQuads_.size() * 6);
        for (const SkidQuad& q : skidQuads_) {
            if (q.bucket != bi) continue;
            float dx = q.a0.x - camEye_[0], dy = q.a0.y - camEye_[1], dz = q.a0.z - camEye_[2];
            if (dx * dx + dy * dy + dz * dz > maxD2) continue;
            uint16_t bv = (uint16_t)(batchVerts_.size() / 12); if (bv + 4 > 65000) break;
            size_t vo = batchVerts_.size(); batchVerts_.resize(vo + 48); float* f = batchVerts_.data() + vo;
            f[0]=q.a0.x; f[1]=q.a0.y; f[2]=q.a0.z; f[3]=0; f[4]=1; f[5]=0; f[6]=q.u0; f[7]=0; f[8]=q.r; f[9]=q.g; f[10]=q.b; f[11]=q.a;
            f[12]=q.a1.x; f[13]=q.a1.y; f[14]=q.a1.z; f[15]=0; f[16]=1; f[17]=0; f[18]=q.u0; f[19]=1; f[20]=q.r; f[21]=q.g; f[22]=q.b; f[23]=q.a;
            f[24]=q.b1.x; f[25]=q.b1.y; f[26]=q.b1.z; f[27]=0; f[28]=1; f[29]=0; f[30]=q.u1; f[31]=1; f[32]=q.r; f[33]=q.g; f[34]=q.b; f[35]=q.a;
            f[36]=q.b0.x; f[37]=q.b0.y; f[38]=q.b0.z; f[39]=0; f[40]=1; f[41]=0; f[42]=q.u1; f[43]=0; f[44]=q.r; f[45]=q.g; f[46]=q.b; f[47]=q.a;
            size_t io = batchIdx_.size(); batchIdx_.resize(io + 6); uint16_t* ip = batchIdx_.data() + io;
            ip[0]=bv; ip[1]=bv+1; ip[2]=bv+2; ip[3]=bv; ip[4]=bv+2; ip[5]=bv+3;
        }
        if (!batchIdx_.empty())
            drawColoredTexBatch(batchVerts_.data(), (int)(batchVerts_.size()/12), batchIdx_.data(), (int)batchIdx_.size(), tid, false);
    }
    glDisable(GL_POLYGON_OFFSET_FILL); glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}

void Game::stepAndDrawParticles(double dt)
{
    if (!cfg_.gfxParticles) { particles_.clear(); return; }
    if (!glowTex_) return;
    float fdt = (float)std::min(dt, 0.05);
    static uint32_t rng = 424242u;
    auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return (float)(rng >> 8) / 16777216.0f; };

    for (Actor& a : actors_)
    {
        if (a.unstable) continue;
        const auto& nodes = a.sim.nodes();
        if (!a.model.exhausts.empty() && a.sim.hasEngine() && a.sim.engineRunning())
        {
            a.exhaustAccum += fdt * (12.0f + 22.0f * a.sim.injectorRatio());
            while (a.exhaustAccum >= 1.0f)
            {
                a.exhaustAccum -= 1.0f;
                if (particles_.size() >= 180) break;
                for (const auto& ex : a.model.exhausts)
                {
                    if (ex.ref < 0 || ex.dir < 0 || ex.ref >= (int)nodes.size() || ex.dir >= (int)nodes.size()) continue;
                    mini::V3 p = nodes[ex.ref].pos;
                    mini::V3 d = mini::norm(p - nodes[ex.dir].pos);
                    float sp = 1.4f + 2.4f * a.sim.injectorRatio();
                    particles_.push_back({
                        p.x, p.y, p.z,
                        d.x * sp + (rnd() - 0.5f) * 0.45f, d.y * sp + 0.45f + rnd() * 0.35f, d.z * sp + (rnd() - 0.5f) * 0.45f,
                        0.0f, 0.85f + rnd() * 0.55f, 0.24f + 0.16f * a.sim.injectorRatio(),
                        0.28f, 0.30f, 0.33f, 0.24f + 0.22f * a.sim.injectorRatio()
                    });
                }
            }
        }
        if (!a.model.particles.empty())
        {
            a.particleAccum += fdt * 10.0f;
            while (a.particleAccum >= 1.0f)
            {
                a.particleAccum -= 1.0f;
                if (particles_.size() >= 180) break;
                for (const auto& pt : a.model.particles)
                {
                    if (pt.emitter < 0 || pt.ref < 0 || pt.emitter >= (int)nodes.size() || pt.ref >= (int)nodes.size()) continue;
                    mini::V3 p = nodes[pt.emitter].pos;
                    mini::V3 d = mini::norm(p - nodes[pt.ref].pos);
                    particles_.push_back({
                        p.x, p.y, p.z,
                        d.x * 2.0f + (rnd() - 0.5f) * 0.5f, d.y * 2.0f + 0.6f, d.z * 2.0f + (rnd() - 0.5f) * 0.5f,
                        0.0f, 1.0f, 0.35f, 0.65f, 0.65f, 0.68f, 0.28f
                    });
                }
            }
        }
        for (const auto& w : a.sim.wheels()) {
            if (!w.skid_active || w.detached || particles_.size() >= 180 || rnd() > std::min(0.65f, fdt * 26.0f)) continue;
            float cr=0.85f, cg=0.86f, cb=0.88f, ca=0.24f;
            if (w.skid_kind == 2) { cr=0.68f; cg=0.60f; cb=0.45f; ca=0.26f; }
            else if (w.skid_kind == 3) { cr=0.90f; cg=0.94f; cb=0.98f; ca=0.28f; }
            particles_.push_back({w.skid_pos.x+(rnd()-0.5f)*0.22f, w.skid_pos.y+0.08f, w.skid_pos.z+(rnd()-0.5f)*0.22f,
                (rnd()-0.5f)*1.1f, 0.45f+rnd()*0.55f, (rnd()-0.5f)*1.1f, 0.0f, 0.75f+rnd()*0.55f,
                0.28f+std::min(0.30f,std::max(0.0f,w.skid_slip-3.5f)*0.018f), cr, cg, cb, ca});
        }
    }

    if (terrain_.loaded && !terrain_.emitters.empty() && particles_.size() < 180)
    {
        terrEmitAccum_ += fdt * 8.0f;
        if (terrEmitAccum_ >= 1.0f)
        {
            terrEmitAccum_ = std::fmod(terrEmitAccum_, 1.0f);
            for (const auto& em : terrain_.emitters)
            {
                if (particles_.size() >= 180) break;
                float dx = em.x - camEye_[0], dy = em.y - camEye_[1], dz = em.z - camEye_[2];
                if (dx*dx + dy*dy + dz*dz > 180.0f * 180.0f) continue;
                std::string lt = tex::LowerStr(em.templateName);
                float cr = 0.52f, cg = 0.54f, cb = 0.56f, ca = 0.24f, vy = 1.6f;
                if (lt.find("fire") != std::string::npos || lt.find("flame") != std::string::npos)
                { cr = 1.0f; cg = 0.48f + rnd() * 0.25f; cb = 0.12f; ca = 0.45f; vy = 2.2f; }
                else if (lt.find("steam") != std::string::npos || lt.find("water") != std::string::npos || lt.find("splash") != std::string::npos)
                { cr = 0.88f; cg = 0.92f; cb = 0.96f; ca = 0.26f; vy = 1.8f; }
                float sc = std::max(0.25f, std::min(4.0f, em.scale));
                particles_.push_back({
                    em.x + (rnd() - 0.5f) * 0.35f * sc, em.y, em.z + (rnd() - 0.5f) * 0.35f * sc,
                    (rnd() - 0.5f) * 0.55f, vy + rnd() * 0.6f, (rnd() - 0.5f) * 0.55f,
                    0.0f, 1.1f + rnd() * 0.9f, 0.55f * sc, cr, cg, cb, ca
                });
            }
        }
    }

    for (size_t i = 0; i < particles_.size(); )
    {
        auto& p = particles_[i];
        p.life += fdt;
        if (p.life >= p.maxLife) { particles_[i] = particles_.back(); particles_.pop_back(); continue; }
        p.x += p.vx * fdt; p.y += p.vy * fdt; p.z += p.vz * fdt;
        p.vx *= 0.985f; p.vz *= 0.985f; p.vy += 0.35f * fdt;
        i++;
    }
    if (particles_.empty()) return;

    batchVerts_.clear(); batchIdx_.clear(); batchVerts_.reserve(particles_.size()*48); batchIdx_.reserve(particles_.size()*6);
    for (const auto& pt : particles_) {
        float t = pt.life/pt.maxLife, hs = pt.sz*(1.f+t*2.2f)*0.5f, al = pt.a*(1.f-t);
        float rx=camRight_[0]*hs, ry=camRight_[1]*hs, rz=camRight_[2]*hs, ux=camUp_[0]*hs, uy=camUp_[1]*hs, uz=camUp_[2]*hs;
        uint16_t bv = (uint16_t)(batchVerts_.size()/12);
        auto pV = [&](float x, float y, float z, float u, float v){ float d[12]={x,y,z,0,1,0,u,v,pt.r,pt.g,pt.b,al}; batchVerts_.insert(batchVerts_.end(),d,d+12); };
        pV(pt.x-rx-ux,pt.y-ry-uy,pt.z-rz-uz,0,0); pV(pt.x+rx-ux,pt.y+ry-uy,pt.z+rz-uz,1,0);
        pV(pt.x+rx+ux,pt.y+ry+uy,pt.z+rz+uz,1,1); pV(pt.x-rx+ux,pt.y-ry+uy,pt.z-rz+uz,0,1);
        uint16_t qi[6]={bv,(uint16_t)(bv+1),(uint16_t)(bv+2),bv,(uint16_t)(bv+2),(uint16_t)(bv+3)}; batchIdx_.insert(batchIdx_.end(),qi,qi+6);
    }
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    drawColoredTexBatch(batchVerts_.data(), (int)(batchVerts_.size()/12), batchIdx_.data(), (int)batchIdx_.size(), glowTex_, true);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}
void Game::drawTerrainLights(const SkyState& sky)
{
    if (!gfxReady_ || !cfg_.gfxLights || !glowTex_ || !terrain_.loaded || terrain_.lights.empty()) return;
    batchVerts_.clear(); batchIdx_.clear();
    float boost = 0.55f + 0.65f * std::max(0.0f, std::min(1.2f, sky.headBoost));
    for (const auto& lt : terrain_.lights)
    {
        float dx = lt.x - camEye_[0], dy = lt.y - camEye_[1], dz = lt.z - camEye_[2];
        float d2 = dx*dx + dy*dy + dz*dz;
        if (d2 > 360.0f * 360.0f) continue;
        float dotF = dx*camFwd_[0] + dy*camFwd_[1] + dz*camFwd_[2];
        if (dotF < -4.0f) continue;
        float hs = std::max(0.2f, std::min(2.0f, lt.range / 10.0f)) * 1.4f;
        float dist = std::sqrt(d2);
        float fade = std::max(0.0f, std::min(1.0f, 1.0f - dist / 360.0f));
        float al = std::min(0.92f, 0.52f * boost * fade);
        if (al < 0.02f) continue;
        float rx = camRight_[0]*hs, ry = camRight_[1]*hs, rz = camRight_[2]*hs;
        float ux = camUp_[0]*hs, uy = camUp_[1]*hs, uz = camUp_[2]*hs;
        uint16_t bv = (uint16_t)(batchVerts_.size() / 12);
        if (bv + 4 > 60000) break;
        auto pV = [&](float x, float y, float z, float u, float v) {
            float d[12] = {x,y,z, 0,1,0, u,v, lt.r,lt.g,lt.b,al};
            batchVerts_.insert(batchVerts_.end(), d, d + 12);
        };
        pV(lt.x-rx-ux, lt.y-ry-uy, lt.z-rz-uz, 0, 0);
        pV(lt.x+rx-ux, lt.y+ry-uy, lt.z+rz-uz, 1, 0);
        pV(lt.x+rx+ux, lt.y+ry+uy, lt.z+rz+uz, 1, 1);
        pV(lt.x-rx+ux, lt.y-ry+uy, lt.z-rz+uz, 0, 1);
        uint16_t qi[6] = {bv, (uint16_t)(bv+1), (uint16_t)(bv+2), bv, (uint16_t)(bv+2), (uint16_t)(bv+3)};
        batchIdx_.insert(batchIdx_.end(), qi, qi + 6);
    }
    if (batchIdx_.empty()) return;
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    drawColoredTexBatch(batchVerts_.data(), (int)(batchVerts_.size() / 12), batchIdx_.data(), (int)batchIdx_.size(), glowTex_, true);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}

void Game::spawnPredefinedMapActors()
{
    if (!terrain_.loaded || terrain_.predefinedActors.empty()) return;
    if (net_.state() == rornet::NetClient::ST_CONNECTED) return;
    int keepActive = activeActor_;
    int spawned = 0;
    const int kMaxPredef = 6;
    auto baseOf = [](const std::string& p) {
        size_t s = p.find_last_of("/\\:");
        return tex::LowerStr(s == std::string::npos ? p : p.substr(s + 1));
    };
    for (const auto& pa : terrain_.predefinedActors)
    {
        if (spawned >= kMaxPredef) break;
        if (pa.type == 4 && !terrain_.field.hasWater) continue; // boats require water
        std::string want = baseOf(pa.filename);
        if (want.empty()) continue;
        int foundIdx = -1;
        for (size_t i = 0; i < scan_.entries.size(); i++)
        {
            if (baseOf(scan_.entries[i].inner.empty() ? scan_.entries[i].source : scan_.entries[i].inner) == want)
            { foundIdx = (int)i; break; }
        }
        if (foundIdx < 0) continue;
        hasSpawnOv_ = true;
        spawnOvX_ = pa.x; spawnOvY_ = pa.y; spawnOvZ_ = pa.z; spawnOvYaw_ = pa.yawDeg;
        bool ok = spawnVehicle((size_t)foundIdx, true);
        hasSpawnOv_ = false;
        if (ok) spawned++;
    }
    if (keepActive >= 0 && keepActive < (int)actors_.size()) activeActor_ = keepActive;
}

void Game::updateTerrainEventBoxes()
{
    if (!terrain_.loaded || terrain_.eventBoxes.empty() || actors_.empty()) { lastEventBoxIdx_ = -1; return; }
    const Actor& a = actors_[std::min(activeActor_, (int)actors_.size() - 1)];
    if (a.unstable || a.sim.nodes().empty()) return;
    mini::V3 p = a.sim.nodes()[0].pos;
    int hit = -1;
    for (size_t i = 0; i < terrain_.eventBoxes.size(); i++)
    {
        const auto& eb = terrain_.eventBoxes[i];
        float lx = p.x - eb.x, ly = p.y - eb.y, lz = p.z - eb.z;
        if (lx >= eb.minX && lx <= eb.maxX && ly >= eb.minY && ly <= eb.maxY && lz >= eb.minZ && lz <= eb.maxZ)
        { hit = (int)i; break; }
    }
    if (hit != lastEventBoxIdx_)
    {
        lastEventBoxIdx_ = hit;
        if (hit >= 0)
        {
            const auto& eb = terrain_.eventBoxes[hit];
            status_ = "Zone: " + eb.eventName + (eb.instanceName.empty() ? "" : (" (" + eb.instanceName + ")"));
        }
    }
}

const rorterr::TerrainLocalizer* Game::nearestLocalizer(int type, float x, float z) const
{
    if (!terrain_.loaded) return nullptr;
    const rorterr::TerrainLocalizer* best = nullptr;
    float bestD2 = 1e18f;
    for (const auto& loc : terrain_.localizers)
    {
        if (type >= 0 && loc.type != type) continue;
        float dx = loc.x - x, dz = loc.z - z, d2 = dx*dx + dz*dz;
        if (d2 < bestD2) { bestD2 = d2; best = &loc; }
    }
    return best;
}

void Game::drawTuneOverlay()
{
    if (tuneVehIdx_ < 0 || tuneVehIdx_ >= (int)scan_.entries.size()) { tuneVehIdx_ = -1; return; }
    bool ru = cfg_.langRu;
    float m = 24.0f * sc_;
    float pw = std::min(560.0f * sc_, W_ - 2 * m);
    float ph = std::min(380.0f * sc_, H_ - 2 * m);
    float px = (W_ - pw) * 0.5f, py = (H_ - ph) * 0.5f;

    rect(0, 0, (float)W_, (float)H_, 0.02f, 0.03f, 0.05f, 0.65f);
    rect(px, py, pw, ph, 0.06f, 0.09f, 0.14f, 0.97f);
    drawOutlineRect(px, py, pw, ph, 1.8f * sc_, 0.25f, 0.72f, 0.95f, 0.92f);

    const ModEntry& me = scan_.entries[tuneVehIdx_];
    text(px + 14 * sc_, py + 12 * sc_, fit(me.title.empty() ? me.label : me.title, pw - 120 * sc_, 1.55f * sc_), 1.55f * sc_, 1, 1, 1);

    float ry = py + 52 * sc_;
    if (!me.sectionConfigs.empty())
    {
        text(px + 16 * sc_, ry + 7 * sc_, TrStr(ru, "Config / Section:", "Конфигурация:"), 1.35f * sc_, 0.8f, 0.9f, 1.0f);
        ry += 38 * sc_;
    }
    if (!me.skinIndices.empty())
    {
        text(px + 16 * sc_, ry + 7 * sc_, TrStr(ru, "Paint / Skin:", "Скин:"), 1.35f * sc_, 0.8f, 0.9f, 1.0f);
        ry += 38 * sc_;
    }
    if (!me.tuneupIndices.empty())
    {
        text(px + 16 * sc_, ry + 7 * sc_, TrStr(ru, "Tuneup Preset:", "Тюнинг-пресет:"), 1.35f * sc_, 0.8f, 0.9f, 1.0f);
        ry += 38 * sc_;
    }
    if (!me.addonIndices.empty())
    {
        text(px + 16 * sc_, ry + 4 * sc_, TrStr(ru, "Addon Parts (tap to toggle):", "Детали AddonParts:"), 1.3f * sc_, 0.45f, 0.88f, 0.96f);
    }
}

void Game::drawRorDashboard()
{
    if (actors_.empty() || showMap_) return;
    ensureDashAssets();
    if (!dash_.speedo || !dash_.needle) return;

    const Actor& cur = actors_[activeActor_];
    float m = 12.0f * sc_;
    float bs = cfg_.btnScale;
    float pad = 10.0f * sc_;
    float S = std::min(90.0f * sc_ * bs, std::min(W_ * 0.14f, H_ * 0.25f));
    float gh = S * 1.65f, bh = S * 1.15f;
    float gearTop = H_ - m - bh - pad * 0.8f - S * 0.68f;
    float gasTop = H_ - m - gh;

    float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, bs));
    float row2y = m + topH + pad * 0.55f;
    float topLim = row2y + topH + 8.0f * sc_;
    float botLim = std::min(gearTop, gasTop) - 8.0f * sc_;
    float availH = std::max(54.0f * sc_, botLim - topLim);

    float spSz = std::min(106.0f * sc_, std::min(W_ * 0.16f, availH * 0.96f));
    float rpmSz = spSz * 0.82f;
    float gap = 6.0f * sc_;
    float cmdOff = showCmdPanel_ ? (std::min(W_ * 0.40f, 225.0f * sc_) + 12.0f * sc_) : 0.0f;
    float spX = std::max(W_ * 0.42f, W_ - m - spSz - cmdOff);
    float spY = topLim + (availH - spSz) * 0.5f;
    float rpmX = spX - gap - rpmSz;
    float rpmY = spY + (spSz - rpmSz) * 0.5f;
    float rdScale = 1.0f;
    {
        const int hp = std::min(3, std::max(0, cfg_.hudPreset));
        if (cfg_.hudPresets[hp][HS_HUD_SPEEDO].custom) {
            Rect defR{rpmX, spY, (spX + spSz) - rpmX, spSz};
            Rect r = applyHudSlot(HS_HUD_SPEEDO, defR);
            rdScale = r.w / std::max(1.0f, defR.w);
            spSz *= rdScale; rpmSz *= rdScale; gap *= rdScale;
            rpmX = r.x; spY = r.y; spX = rpmX + rpmSz + gap;
            rpmY = spY + (spSz - rpmSz) * 0.5f;
        }
    }

    flushUI();

    bool hasEng = cur.sim.hasEngine();
    bool lowRpm = hasEng && (cur.sim.engineMaxRpm() <= 4500.0f);
    unsigned tachoTex = (lowRpm && dash_.tacho4k) ? dash_.tacho4k : dash_.tacho8k;
    float maxRpmScale = lowRpm ? 4000.0f : 8000.0f;
    if (tachoTex)
    {
        drawUiTex(tachoTex, rpmX, rpmY, rpmSz, rpmSz, 1, 1, 1, 0.94f);
        float rpmFrac = hasEng ? std::max(0.0f, std::min(1.0f, cur.sim.engineRpm() / maxRpmScale)) : 0.0f;
        float rAng = -130.0f + 260.0f * rpmFrac;
        drawUiTexRot(dash_.needle, rpmX + rpmSz * 0.5f, rpmY + rpmSz * 0.5f, rpmSz * 0.96f, rpmSz * 0.96f, rAng);
        if (dash_.needleCap)
        {
            float cs = rpmSz * 0.12f;
            drawUiTex(dash_.needleCap, rpmX + (rpmSz - cs) * 0.5f, rpmY + (rpmSz - cs) * 0.5f, cs, cs);
        }

        float lsz = rpmSz * 0.14f;
        int hl = cur.sim.headlightMode();
        if (dash_.hbOff)  drawUiTex(hl >= 2 ? dash_.hbOn : dash_.hbOff, rpmX + rpmSz * 0.49f, rpmY + rpmSz * 0.24f, lsz, lsz);
        if (dash_.fogOff) drawUiTex(cur.sim.foglights() ? dash_.fogOn : dash_.fogOff, rpmX + rpmSz * 0.32f, rpmY + rpmSz * 0.24f, lsz, lsz);
        if (dash_.lockOff)drawUiTex((cur.sim.anyDiffLocked() || cur.sim.anyLinkLocked()) ? dash_.lockOn : dash_.lockOff, rpmX + rpmSz * 0.25f, rpmY + rpmSz * 0.41f, lsz, lsz);
        if (dash_.absOff) drawUiTex(cur.sim.albActive() ? dash_.absOn : dash_.absOff, rpmX + rpmSz * 0.53f, rpmY + rpmSz * 0.65f, lsz, lsz);
        if (dash_.tcOff)  drawUiTex(cur.sim.tcActive() ? dash_.tcOn : dash_.tcOff, rpmX + rpmSz * 0.33f, rpmY + rpmSz * 0.65f, lsz, lsz);
    }

    drawUiTex(dash_.speedo, spX, spY, spSz, spSz, 1, 1, 1, 0.94f);
    {
        float spFrac = std::max(0.0f, std::min(1.0f, speedKmh_ / 200.0f));
        float sAng = -128.4f + (128.7f + 128.4f) * spFrac;
        drawUiTexRot(dash_.needle, spX + spSz * 0.5f, spY + spSz * 0.5f, spSz * 0.98f, spSz * 0.98f, sAng);
        if (dash_.needleCap)
        {
            float cs = spSz * 0.13f;
            drawUiTex(dash_.needleCap, spX + (spSz - cs) * 0.5f, spY + (spSz - cs) * 0.5f, cs, cs);
        }

        float lsz = spSz * 0.14f;
        int bl = cur.sim.blinkMode();
        bool blPulse = std::fmod(lightAnimSec_, 0.8) < 0.4;
        bool blL = (bl == 1 || bl == 3) && blPulse;
        bool blR = (bl == 2 || bl == 3) && blPulse;
        if (dash_.pbrakeOff) drawUiTex(cur.sim.controls.handbrake ? dash_.pbrakeOn : dash_.pbrakeOff, spX + spSz * 0.40f, spY + spSz * 0.17f, lsz * 1.2f, lsz * 1.2f);
        if (dash_.battOff)   drawUiTex((hasEng && cur.sim.engineContact() && !cur.sim.engineRunning()) ? dash_.battOn : dash_.battOff, spX + spSz * 0.43f, spY + spSz * 0.30f, lsz, lsz);
        if (dash_.blLOff)    drawUiTex(blL ? dash_.blLOn : dash_.blLOff, spX + spSz * 0.27f, spY + spSz * 0.30f, lsz * 0.9f, lsz * 1.1f);
        if (dash_.blROff)    drawUiTex(blR ? dash_.blROn : dash_.blROff, spX + spSz * 0.61f, spY + spSz * 0.30f, lsz * 0.9f, lsz * 1.1f);
        if (dash_.hlOff)     drawUiTex(cur.sim.headlightMode() >= 1 ? dash_.hlOn : dash_.hlOff, spX + spSz * 0.25f, spY + spSz * 0.55f, lsz, lsz);
        if (dash_.ignOff)    drawUiTex((hasEng && cur.sim.engineContact()) ? dash_.ignOn : dash_.ignOff, spX + spSz * 0.62f, spY + spSz * 0.43f, lsz, lsz);
    }

    char sb[24];
    std::snprintf(sb, sizeof(sb), "%.0f", speedKmh_);
    float ts = 1.08f * sc_ * rdScale;
    text(spX + (spSz - textWidth(sb, ts)) * 0.5f, spY + spSz * 0.70f, sb, ts, 0.95f, 0.97f, 1.0f);
    if (hasEng)
    {
        int g = cur.sim.gear();
        std::string gs = g < 0 ? "R" : (g == 0 ? "N" : std::to_string(g));
        float gts = 1.25f * sc_ * rdScale;
        text(rpmX + (rpmSz - textWidth(gs, gts)) * 0.5f, rpmY + rpmSz * 0.72f, gs, gts, 1.0f, 0.85f, 0.25f);
    }
}

void Game::drawComboDashboard()
{
    if (actors_.empty() || showMap_) return;
    ensureDashAssets();
    if (!dash_.digTacho8k || !dash_.needle) { drawRorDashboard(); return; }

    const Actor& cur = actors_[activeActor_];
    float m = 12.0f * sc_;
    float bs = cfg_.btnScale;
    float pad = 10.0f * sc_;
    float S = std::min(90.0f * sc_ * bs, std::min(W_ * 0.14f, H_ * 0.25f));
    float gh = S * 1.65f, bh = S * 1.15f;
    float gearTop = H_ - m - bh - pad * 0.8f - S * 0.68f;
    float gasTop = H_ - m - gh;
    float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, bs));
    float topLim = m + topH + pad * 0.55f + topH + 8.0f * sc_;
    float botLim = std::min(gearTop, gasTop) - 8.0f * sc_;
    float availH = std::max(72.0f * sc_, botLim - topLim);
    float cmdOff = showCmdPanel_ ? (std::min(W_ * 0.40f, 225.0f * sc_) + 12.0f * sc_) : 0.0f;

    float dH = std::min(126.0f * sc_, std::min(H_ * 0.28f, availH * 0.96f));
    float dW = dH * (360.0f / 250.0f);
    float dX = std::max(W_ * 0.42f, W_ - m - dW - cmdOff);
    float dY = topLim + (availH - dH) * 0.5f;
    float ds = dW / 360.0f;
    {
        const int hp = std::min(3, std::max(0, cfg_.hudPreset));
        if (cfg_.hudPresets[hp][HS_HUD_SPEEDO].custom) {
            Rect defR{dX, dY, dW, dH};
            Rect r = applyHudSlot(HS_HUD_SPEEDO, defR);
            float k = r.w / std::max(1.0f, defR.w);
            dX = r.x; dY = r.y; dW *= k; dH *= k; ds = dW / 360.0f;
        }
    }

    flushUI();

    bool hasEng = cur.sim.hasEngine();
    bool lowRpm = hasEng && (cur.sim.engineMaxRpm() <= 4500.0f);
    unsigned dialTex = (lowRpm && dash_.digTacho4k) ? dash_.digTacho4k : dash_.digTacho8k;
    float maxRpmScale = lowRpm ? 4000.0f : 8000.0f;

    drawUiTex(dialTex, dX, dY, dW, dH, 1, 1, 1, 0.96f);

    if (dash_.autoGears) {
        float gx = dX + 69.0f * ds, gy = dY + 14.0f * ds, gw = 26.0f * ds, gh2 = 101.0f * ds;
        drawUiTex(dash_.autoGears, gx, gy, gw, gh2, 1, 1, 1, 0.96f);
        static const char* agLbl[5] = {"R", "N", "D", "2", "1"};
        int g = hasEng ? cur.sim.gear() : 0;
        int gbM = hasEng ? cur.sim.gearboxMode() : 0;
        int activeRow = (g < 0) ? 0 : (g == 0 ? 1 : (gbM == 0 ? 2 : (g == 1 ? 4 : 3)));
        float ats = 14.0f * ds * 0.11f;
        for (int ri = 0; ri < 5; ri++) {
            float ry = gy + (3.0f + ri * 19.6f) * ds;
            bool act = (ri == activeRow);
            float cr = act ? (ri == 0 ? 1.0f : (ri == 1 ? 0.95f : 0.25f)) : 0.62f;
            float cg = act ? (ri == 0 ? 0.28f : (ri == 1 ? 0.25f : 0.98f)) : 0.66f;
            float cb = act ? 0.25f : 0.72f;
            text(gx + (gw - textWidth(agLbl[ri], ats)) * 0.5f, ry, agLbl[ri], ats, cr, cg, cb);
        }
    }

    int hl = cur.sim.headlightMode(), bl = cur.sim.blinkMode();
    bool blPulse = std::fmod(lightAnimSec_, 0.8) < 0.4;
    bool blL = (bl == 1 || bl == 3) && blPulse;
    bool blR = (bl == 2 || bl == 3) && blPulse;
    auto ico = [&](unsigned offT, unsigned onT, bool on, float x, float y, float w, float h) {
        unsigned t = on ? (onT ? onT : offT) : offT;
        if (t) drawUiTex(t, dX + x * ds, dY + y * ds, w * ds, h * ds, 1, 1, 1, 0.96f);
    };
    ico(dash_.pbrakeOff,  dash_.pbrakeOn,  cur.sim.controls.handbrake, 208, 64, 55, 55);
    ico(dash_.blLOff,     dash_.blLOn,     blL, 179, 74, 31, 40);
    ico(dash_.blROff,     dash_.blROn,     blR, 261, 74, 31, 40);
    ico(dash_.tcOff,      dash_.tcOn,      cur.sim.tcActive(), 208, 159, 25, 25);
    ico(dash_.absOff,     dash_.absOn,     cur.sim.albActive(), 238, 159, 25, 25);
    ico(dash_.sideOff,    dash_.sideOn,    hl >= 1, 46, 131, 35, 35);
    ico(dash_.hlOff,      dash_.hlOn,      hl >= 1, 77, 130, 35, 35);
    ico(dash_.hbOff,      dash_.hbOn,      hl >= 2, 13, 171, 35, 35);
    ico(dash_.fogOff,     dash_.fogOn,     cur.sim.foglights(), 41, 170, 35, 35);
    ico(dash_.cruiseOff,  dash_.cruiseOn,  cur.sim.cruiseActive(), 13, 207, 35, 35);
    ico(dash_.lockOff,    dash_.lockOn,    cur.sim.anyLinkLocked(), 73, 176, 25, 25);
    ico(dash_.lockOff,    dash_.lockOn,    cur.sim.anyDiffLocked(), 99, 173, 30, 30);
    ico(dash_.clutchOff,  dash_.clutchOn,  hasEng && cur.sim.clutch() < 0.35f && cur.sim.gear() != 0, 42, 213, 25, 25);
    ico(dash_.lopressOff, dash_.lopressOn, false, 68, 213, 25, 25);
    ico(dash_.battOff,    dash_.battOn,    hasEng && cur.sim.engineContact() && !cur.sim.engineRunning(), 93, 208, 35, 35);
    ico(dash_.ignOff,     dash_.ignOn,     hasEng && cur.sim.engineContact(), 126, 208, 35, 35);

    float rpmFrac = hasEng ? std::max(0.0f, std::min(1.0f, cur.sim.engineRpm() / maxRpmScale)) : 0.0f;
    float rAng = -180.0f + 240.4f * rpmFrac;
    drawUiTexRot(dash_.needle, dX + 235.0f * ds, dY + 125.0f * ds, 248.0f * ds, 248.0f * ds, rAng);
    if (dash_.needleCap) {
        drawUiTex(dash_.needleCap, dX + (235.0f - 16.0f) * ds, dY + (125.0f - 16.0f) * ds, 32.0f * ds, 32.0f * ds);
    }

    if (hasEng && cur.sim.engineTurboRpm() > 1.0f && dash_.turboGauge) {
        float tgSz = 104.0f * ds;
        float tgX = dX + dW - tgSz - 2.0f * ds, tgY = dY - tgSz + 6.0f * ds;
        drawUiTex(dash_.turboGauge, tgX, tgY, tgSz, tgSz, 1, 1, 1, 0.94f);
        float tFrac = std::max(0.0f, std::min(1.0f, (cur.sim.engineTurboRpm() / 10000.0f) / 20.0f));
        drawUiTexRot(dash_.needle, tgX + tgSz * 0.5f, tgY + tgSz * 0.5f, tgSz * 0.88f, tgSz * 0.88f, -130.0f + 260.0f * tFrac);
        if (dash_.needleCap) {
            float cs = 14.0f * ds;
            drawUiTex(dash_.needleCap, tgX + (tgSz - cs) * 0.5f, tgY + (tgSz - cs) * 0.5f, cs, cs);
        }
    }

    char sb[24];
    std::snprintf(sb, sizeof(sb), "%.0f", speedKmh_);
    float sts = std::max(0.8f, 3.2f * ds);
    float sw = textWidth(sb, sts);
    text(dX + (263.0f + 73.0f) * ds - sw - 4.0f * ds, dY + 114.0f * ds, sb, sts, 0.96f, 0.98f, 1.0f);

    if (hasEng) {
        int g = cur.sim.gear();
        char gb[24];
        if (g < 0) std::snprintf(gb, sizeof(gb), "R");
        else if (g == 0) std::snprintf(gb, sizeof(gb), "N");
        else std::snprintf(gb, sizeof(gb), "%d/%d", g, std::max(1, (int)cur.model.engine.gears.size()));
        float gts = std::max(0.65f, 1.45f * ds);
        text(dX + (273.0f + (46.0f * ds - textWidth(gb, gts)) / std::max(1.0f, ds) * 0.5f) * ds, dY + 170.0f * ds, gb, gts, 0.96f, 0.98f, 1.0f);
    }
}

void Game::flushUI()
{
    if (uiVerts_.empty() && fontVerts_.empty()) return;
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!uiVerts_.empty() && dynVbo_)
    {
        glUseProgram(progUI_);
        glUniform2f(locUIScr_, (float)W_, (float)H_);
        uploadDynVBO(uiVerts_.data(), uiVerts_.size() * sizeof(float));
        glEnableVertexAttribArray(locUIPos_);
        glEnableVertexAttribArray(locUICol_);
        glVertexAttribPointer(locUIPos_, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)0);
        glVertexAttribPointer(locUICol_, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)(2 * sizeof(float)));
        glDrawArrays(GL_TRIANGLES, 0, (int)(uiVerts_.size() / 6));
        glDisableVertexAttribArray(locUIPos_);
        glDisableVertexAttribArray(locUICol_);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        uiVerts_.clear();
    }
    if (!fontVerts_.empty() && font_.ready() && progTexUI_ && dynVbo_)
    {
        glUseProgram(progTexUI_);
        glUniform2f(locTUIScr_, (float)W_, (float)H_);
    if (locTUIFlipY_ >= 0) glUniform1f(locTUIFlipY_, uiFlipY_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, font_.tex);
        glUniform1i(locTUITex_, 0);
        uploadDynVBO(fontVerts_.data(), fontVerts_.size() * sizeof(float));
        glEnableVertexAttribArray(locTUIPos_);
        glEnableVertexAttribArray(locTUIUV_);
        glEnableVertexAttribArray(locTUICol_);
        glVertexAttribPointer(locTUIPos_, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)0);
        glVertexAttribPointer(locTUIUV_,  2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)(2 * sizeof(float)));
        glVertexAttribPointer(locTUICol_, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (const void*)(4 * sizeof(float)));
        glDrawArrays(GL_TRIANGLES, 0, (int)(fontVerts_.size() / 8));
        glDisableVertexAttribArray(locTUIPos_);
        glDisableVertexAttribArray(locTUIUV_);
        glDisableVertexAttribArray(locTUICol_);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        fontVerts_.clear();
    }
    glDisable(GL_BLEND);
}

void Game::line3(float x0, float y0, float z0, float x1, float y1, float z1, float r, float g, float b)
{
    float v[12] = {x0, y0, z0, r, g, b, x1, y1, z1, r, g, b};
    lineVerts_.insert(lineVerts_.end(), v, v + 12);
}

void Game::tri3(const float* a, const float* b, const float* c, float r, float g, float bl)
{
    const float* v[3] = {a, b, c};
    for (const float* p : v) { float t[6] = {p[0], p[1], p[2], r, g, bl}; triVerts_.insert(triVerts_.end(), t, t + 6); }
}

void Game::diamond3(float x, float y, float z, float rad, float r, float g, float b)
{
    float top[3] = {x, y + rad, z}, bot[3] = {x, y - rad, z};
    float p[4][3] = {{x + rad, y, z}, {x, y, z + rad}, {x - rad, y, z}, {x, y, z - rad}};
    for (int i = 0; i < 4; i++)
    {
        int j = (i + 1) & 3;
        line3(top[0], top[1], top[2], p[i][0], p[i][1], p[i][2], r, g, b);
        line3(bot[0], bot[1], bot[2], p[i][0], p[i][1], p[i][2], r, g, b);
        line3(p[i][0], p[i][1], p[i][2], p[j][0], p[j][1], p[j][2], r, g, b);
    }
}

void Game::flushTris()
{
    if (triVerts_.empty()) return;
    glUseProgram(prog3d_);
    glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
    if (dynVbo_)
    {
        uploadDynVBO(triVerts_.data(), triVerts_.size() * sizeof(float));
        glEnableVertexAttribArray(loc3Pos_);
        glEnableVertexAttribArray(loc3Col_);
        glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)0);
        glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)(3 * sizeof(float)));
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(1.0f, 1.0f);
        glDrawArrays(GL_TRIANGLES, 0, (int)(triVerts_.size() / 6));
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDisableVertexAttribArray(loc3Pos_);
        glDisableVertexAttribArray(loc3Col_);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    triVerts_.clear();
}

bool Game::projectWorld(float wx, float wy, float wz, float& sx, float& sy, float& dist) const
{
    float cx = mvp_[0] * wx + mvp_[4] * wy + mvp_[8] * wz + mvp_[12];
    float cy = mvp_[1] * wx + mvp_[5] * wy + mvp_[9] * wz + mvp_[13];
    float cw = mvp_[3] * wx + mvp_[7] * wy + mvp_[11] * wz + mvp_[15];
    if (cw <= 0.2f) return false;
    sx = (cx / cw + 1.0f) * 0.5f * (float)W_;
    sy = (1.0f - cy / cw) * 0.5f * (float)H_;
    float dx = wx - camEye_[0], dy = wy - camEye_[1], dz = wz - camEye_[2];
    dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    return true;
}

int Game::pickNode(const Actor& a, float px, float py, float maxRad, float& outSX, float& outSY, float& outDist) const
{
    int best = -1;
    float bestScore = maxRad * maxRad + 1e6f;
    const float maxR2 = maxRad * maxRad;
    const auto& nodes = a.sim.nodes();
    for (size_t i = 0; i < nodes.size(); i++)
    {
        float sx, sy, dist;
        if (!projectWorld(nodes[i].pos.x, nodes[i].pos.y, nodes[i].pos.z, sx, sy, dist)) continue;
        float dx = sx - px, dy = sy - py;
        float d2 = dx * dx + dy * dy;
        if (d2 > maxR2) continue;
        float score = d2 + dist * 3.0f;
        if (score < bestScore)
        {
            bestScore = score;
            best = (int)i;
            outSX = sx; outSY = sy; outDist = dist;
        }
    }
    return best;
}

mini::V3 Game::cursorToWorld(float sx, float sy, float dist) const
{
    float ndcx = (sx / (float)W_) * 2.0f - 1.0f;
    float ndcy = 1.0f - (sy / (float)H_) * 2.0f;
    float fovRad = (camMode_ == CAM_CINE ? cfg_.fov1stDeg : cfg_.fov3rdDeg) * 3.14159265f / 180.0f;
    float tanHalf = std::tan(fovRad * 0.5f);
    float aspect = (float)W_ / (float)H_;
    mini::V3 F{camFwd_[0], camFwd_[1], camFwd_[2]};
    mini::V3 R{camRight_[0], camRight_[1], camRight_[2]};
    mini::V3 U{camUp_[0], camUp_[1], camUp_[2]};
    mini::V3 dir = mini::norm(F + R * (ndcx * tanHalf * aspect) + U * (ndcy * tanHalf));
    mini::V3 eye{camEye_[0], camEye_[1], camEye_[2]};
    mini::V3 res = eye + dir * dist;
    if (!terrain_.loaded && res.y < -0.5f) res.y = -0.5f;
    return res;
}

float Game::grabPowerVal() const
{
    static const float pwrs[3] = {1.0f, 3.0f, 10.0f};
    return pwrs[grabPwrIdx_ % 3];
}

void Game::drawObstacles(const Actor& act)
{
    for (const mini::Obstacle& o : act.sim.obstacles)
    {
        if (o.kind == mini::Obstacle::RAMP)
        {
            const float vx = -o.uz, vz = o.ux;
            float p0[3] = {o.cx + o.ux * o.hu + vx * o.hv, o.height, o.cz + o.uz * o.hu + vz * o.hv};
            float p1[3] = {o.cx + o.ux * o.hu - vx * o.hv, o.height, o.cz + o.uz * o.hu - vz * o.hv};
            float b0[3] = {o.cx + o.ux * o.hu + vx * o.hv, 0.0f,     o.cz + o.uz * o.hu + vz * o.hv};
            float b1[3] = {o.cx + o.ux * o.hu - vx * o.hv, 0.0f,     o.cz + o.uz * o.hu - vz * o.hv};
            float p2[3] = {o.cx - o.ux * o.hu - vx * o.hv, 0.0f,     o.cz - o.uz * o.hu - vz * o.hv};
            float p3[3] = {o.cx - o.ux * o.hu + vx * o.hv, 0.0f,     o.cz - o.uz * o.hu + vz * o.hv};
            float sTop = sunShade(p3, p0, p1);
            tri3(p3, p0, p1, o.r * sTop, o.g * sTop, o.b * sTop);
            tri3(p3, p1, p2, o.r * sTop, o.g * sTop, o.b * sTop);
            float sBack = sunShade(b0, b1, p1);
            tri3(b0, b1, p1, o.r * sBack, o.g * sBack, o.b * sBack);
            tri3(b0, p1, p0, o.r * sBack, o.g * sBack, o.b * sBack);
            float sL = sunShade(p3, b0, p0);
            tri3(p3, b0, p0, o.r * sL, o.g * sL, o.b * sL);
            float sR = sunShade(p2, p1, b1);
            tri3(p2, p1, b1, o.r * sR, o.g * sR, o.b * sR);
            line3(p3[0], p3[1], p3[2], p0[0], p0[1], p0[2], 0.12f, 0.12f, 0.12f);
            line3(p2[0], p2[1], p2[2], p1[0], p1[1], p1[2], 0.12f, 0.12f, 0.12f);
            line3(p0[0], p0[1], p0[2], p1[0], p1[1], p1[2], 0.12f, 0.12f, 0.12f);
            line3(p3[0], p3[1], p3[2], p2[0], p2[1], p2[2], 0.12f, 0.12f, 0.12f);
            continue;
        }

        const int SEG = (o.kind == mini::Obstacle::BOX) ? 4 : 16;
        float px[16], pz[16];
        if (o.kind == mini::Obstacle::BOX)
        {
            const float vx = -o.uz, vz = o.ux;
            const float su[4] = {1, 1, -1, -1}, sv[4] = {1, -1, -1, 1};
            for (int i = 0; i < 4; i++)
            {
                px[i] = o.cx + o.ux * o.hu * su[i] + vx * o.hv * sv[i];
                pz[i] = o.cz + o.uz * o.hu * su[i] + vz * o.hv * sv[i];
            }
        }
        else
            for (int i = 0; i < SEG; i++)
            {
                float a = 6.2831853f * (float)i / (float)SEG;
                px[i] = o.cx + std::cos(a) * o.radius; pz[i] = o.cz + std::sin(a) * o.radius;
            }
        const float y0 = o.cy;
        const float y1 = o.cy + o.height;
        for (int i = 0; i < SEG; i++)
        {
            int j = (i + 1) % SEG;
            float ex = px[j] - px[i], ez = pz[j] - pz[i];
            float nl = std::sqrt(ex * ex + ez * ez); if (nl < 1e-6f) continue;
            float nx = ez / nl, nz = -ex / nl;
            float shade = 0.65f + 0.35f * std::fabs(nx * 0.6f + nz * 0.8f);
            float a[3] = {px[i], y0, pz[i]}, b[3] = {px[j], y0, pz[j]}, c[3] = {px[j], y1, pz[j]}, d[3] = {px[i], y1, pz[i]};
            tri3(a, b, c, o.r * shade, o.g * shade, o.b * shade);
            tri3(a, c, d, o.r * shade, o.g * shade, o.b * shade);
            line3(px[i], y1, pz[i], px[j], y1, pz[j], 0.1f, 0.1f, 0.1f);
            if (o.kind == mini::Obstacle::BOX)
            {
                line3(px[i], y0, pz[i], px[i], y1, pz[i], 0.1f, 0.1f, 0.1f);
                if (o.dynamic) line3(px[i], y0, pz[i], px[j], y0, pz[j], 0.1f, 0.1f, 0.1f);
            }
        }
        for (int i = 1; i + 1 < SEG; i++)
        {
            float a[3] = {px[0], y1, pz[0]}, b[3] = {px[i], y1, pz[i]}, c[3] = {px[i + 1], y1, pz[i + 1]};
            tri3(a, b, c, o.r, o.g, o.b);
        }
    }
}

void Game::drawWheels3D(const Actor& a)
{
    const auto& nodes = a.sim.nodes();
    for (size_t wi = 0; wi < a.sim.wheels().size(); wi++)
    {
        if (wi < a.wheelHasMesh.size() && a.wheelHasMesh[wi]) continue;
        const auto& w = a.sim.wheels()[wi];
        if (w.rays <= 0 || w.base + w.rays * 2 > (int)nodes.size()) continue;
        const auto& c1 = nodes[w.a1].pos;
        const auto& c2 = nodes[w.a2].pos;
        float fc1[3] = {c1.x, c1.y, c1.z};
        float fc2[3] = {c2.x, c2.y, c2.z};

        for (int i = 0; i < w.rays; i++)
        {
            int next = (i + 1) % w.rays;
            const auto& p_o0 = nodes[w.base + i * 2].pos;
            const auto& p_i0 = nodes[w.base + i * 2 + 1].pos;
            const auto& p_o1 = nodes[w.base + next * 2].pos;
            const auto& p_i1 = nodes[w.base + next * 2 + 1].pos;

            float o0[3] = {p_o0.x, p_o0.y, p_o0.z};
            float i0[3] = {p_i0.x, p_i0.y, p_i0.z};
            float o1[3] = {p_o1.x, p_o1.y, p_o1.z};
            float i1[3] = {p_i1.x, p_i1.y, p_i1.z};

            float ro0[3], ro1[3], ri0[3], ri1[3];
            for (int k = 0; k < 3; k++)
            {
                ro0[k] = fc1[k] + (o0[k] - fc1[k]) * 0.58f;
                ro1[k] = fc1[k] + (o1[k] - fc1[k]) * 0.58f;
                ri0[k] = fc2[k] + (i0[k] - fc2[k]) * 0.58f;
                ri1[k] = fc2[k] + (i1[k] - fc2[k]) * 0.58f;
            }

            float shT = sunShade(o0, i0, i1) * ((i & 1) ? 0.92f : 1.0f);
            tri3(o0, i0, i1, 0.16f * shT, 0.16f * shT, 0.18f * shT);
            tri3(o0, i1, o1, 0.16f * shT, 0.16f * shT, 0.18f * shT);

            float shSO = sunShade(ro0, o0, o1);
            tri3(ro0, o0, o1, 0.19f * shSO, 0.19f * shSO, 0.21f * shSO);
            tri3(ro0, o1, ro1, 0.19f * shSO, 0.19f * shSO, 0.21f * shSO);

            float shSI = sunShade(ri0, i1, i0);
            tri3(ri0, i1, i0, 0.19f * shSI, 0.19f * shSI, 0.21f * shSI);
            tri3(ri0, ri1, i1, 0.19f * shSI, 0.19f * shSI, 0.21f * shSI);

            float spoke = (i & 1) ? 1.0f : 0.78f;
            float shRO = sunShade(fc1, ro0, ro1) * spoke;
            tri3(fc1, ro0, ro1, 0.68f * shRO, 0.71f * shRO, 0.76f * shRO);
            float shRI = sunShade(fc2, ri1, ri0) * spoke;
            tri3(fc2, ri1, ri0, 0.62f * shRI, 0.65f * shRI, 0.70f * shRI);
        }
    }
}

void Game::drawSubmesh3D(Actor& a)
{
    if (!a.drawSubmesh || a.submeshIndices.empty()) return;
    const auto& nodes = a.sim.nodes();
    const auto& tris = a.sim.submeshTris();
    size_t maxTris = a.submeshIndices.size() / 3;
    for (size_t ti = 0; ti < maxTris; ti++)
    {
        const auto& t = tris[ti];
        const mini::V3& p0 = nodes[t.n0].pos;
        const mini::V3& p1 = nodes[t.n1].pos;
        const mini::V3& p2 = nodes[t.n2].pos;
        mini::V3 n = mini::norm(mini::cross(p1 - p0, p2 - p0));
        size_t b = ti * 3;
        float* d0 = &a.submeshDynVerts[(b + 0) * 8];
        float* d1 = &a.submeshDynVerts[(b + 1) * 8];
        float* d2 = &a.submeshDynVerts[(b + 2) * 8];
        d0[0] = p0.x; d0[1] = p0.y; d0[2] = p0.z; d0[3] = n.x; d0[4] = n.y; d0[5] = n.z;
        d1[0] = p1.x; d1[1] = p1.y; d1[2] = p1.z; d1[3] = n.x; d1[4] = n.y; d1[5] = n.z;
        d2[0] = p2.x; d2[1] = p2.y; d2[2] = p2.z; d2[3] = n.x; d2[4] = n.y; d2[5] = n.z;
    }
    syncDynMeshGPU(a.submeshDynVerts, a.submeshIndices, a.submeshVbo, a.submeshIbo, a.submeshGpuInited);
    if (a.submeshTex)
        drawStaticSub(a.submeshVbo, a.submeshIbo, (int)a.submeshIndices.size(), a.submeshTex, mvp_, 1, 1, 1, 1, a.submeshAlphaTest, nullptr, false, false, 0, 0, true, false, 0.35f, 0, a.submeshTransp);
    else
        drawStaticSub(a.submeshVbo, a.submeshIbo, (int)a.submeshIndices.size(), whiteTex_, mvp_, 0.34f, 0.50f, 0.74f, 1.0f, false);
}

void Game::drawGrab3D(const Actor& a)
{
    const auto& nodes = a.sim.nodes();
    for (const auto& p : a.sim.pinned_grabs)
    {
        if (p.node < 0 || p.node >= (int)nodes.size()) continue;
        const auto& np = nodes[p.node].pos;
        diamond3(np.x, np.y, np.z, 0.14f, 1.0f, 0.85f, 0.1f);
        diamond3(p.target.x, p.target.y, p.target.z, 0.18f, 1.0f, 0.3f, 0.9f);
        line3(np.x, np.y, np.z, p.target.x, p.target.y, p.target.z, 1.0f, 0.65f, 0.1f);
    }
    if (!grabMode_) return;

    if (grabNode_ >= 0 && grabNode_ < (int)nodes.size())
    {
        const auto& np = nodes[grabNode_].pos;
        const auto& tg = a.sim.active_grab.target;
        float tension = std::min(1.0f, a.sim.activeGrabForce() / std::max(1000.0f, a.sim.totalMass() * 20.0f));
        float lr = std::min(1.0f, tension * 2.0f);
        float lg = std::min(1.0f, (1.0f - tension) * 2.0f);
        diamond3(np.x, np.y, np.z, 0.16f, 1.0f, 0.55f, 0.1f);
        diamond3(tg.x, tg.y, tg.z, 0.22f, 0.2f, 1.0f, 0.35f);
        line3(np.x, np.y, np.z, tg.x, tg.y, tg.z, lr, lg, 0.15f);
    }
    else if (hoverNode_ >= 0 && hoverNode_ < (int)nodes.size())
    {
        const auto& np = nodes[hoverNode_].pos;
        diamond3(np.x, np.y, np.z, 0.15f, 0.2f, 1.0f, 0.6f);
    }
}

void Game::drawGrabCursorUI(const Actor& a)
{
    if (!grabMode_) return;
    float cx = cursorX_, cy = cursorY_;
    float r = 0.95f, g = 0.95f, b = 0.95f;
    if (grabNode_ >= 0) { r = 1.0f; g = 0.45f; b = 0.15f; }
    else if (hoverNode_ >= 0) { r = 0.2f; g = 1.0f; b = 0.45f; }

    float arm = 16 * sc_, gap = 5 * sc_, th = 2.5f * sc_;
    rect(cx - arm, cy - th * 0.5f, arm - gap, th, r, g, b, 0.95f);
    rect(cx + gap, cy - th * 0.5f, arm - gap, th, r, g, b, 0.95f);
    rect(cx - th * 0.5f, cy - arm, th, arm - gap, r, g, b, 0.95f);
    rect(cx - th * 0.5f, cy + gap, th, arm - gap, r, g, b, 0.95f);
    rect(cx - th * 0.5f, cy - th * 0.5f, th, th, 1.0f, 1.0f, 0.2f, 1.0f);

    char info[96] = {0};
    if (grabNode_ >= 0)
    {
        std::snprintf(info, sizeof(info), "PULL #%d: %.1f kN (d=%.1fm)",
                      grabNode_, a.sim.activeGrabForce() * 0.001f, grabDist_);
    }
    else if (hoverNode_ >= 0 && hoverNode_ < (int)a.sim.nodeCount())
    {
        float sx, sy, d;
        if (projectWorld(a.sim.nodes()[hoverNode_].pos.x, a.sim.nodes()[hoverNode_].pos.y, a.sim.nodes()[hoverNode_].pos.z, sx, sy, d))
            rect(sx - 4 * sc_, sy - 4 * sc_, 8 * sc_, 8 * sc_, 0.2f, 1.0f, 0.45f, 0.7f);
        const auto& nd = a.sim.nodes()[hoverNode_];
        if (!nd.name.empty())
            std::snprintf(info, sizeof(info), "node %s (%.0f kg)", nd.name.c_str(), nd.mass);
        else
            std::snprintf(info, sizeof(info), "node #%d (%.0f kg)", hoverNode_, nd.mass);
    }
    else
    {
        std::snprintf(info, sizeof(info), "drag to aim cursor");
    }

    float ts = 1.4f * sc_;
    float tw = textWidth(info, ts);
    float tx = std::min(std::max(cx + 20 * sc_, 8.0f), (float)W_ - tw - 12.0f);
    float ty = std::min(std::max(cy - 22 * sc_, 8.0f), (float)H_ - 24 * sc_);
    rect(tx - 4 * sc_, ty - 3 * sc_, tw + 8 * sc_, 16 * sc_, 0.04f, 0.06f, 0.1f, 0.78f);
    text(tx, ty, info, ts, r, g, b, 1.0f);
}

void Game::flushLines()
{
    if (lineVerts_.empty()) return;
    glUseProgram(prog3d_);
    glUniformMatrix4fv(loc3Mvp_, 1, GL_FALSE, mvp_);
    if (dynVbo_)
    {
        uploadDynVBO(lineVerts_.data(), lineVerts_.size() * sizeof(float));
        glEnableVertexAttribArray(loc3Pos_);
        glEnableVertexAttribArray(loc3Col_);
        glVertexAttribPointer(loc3Pos_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)0);
        glVertexAttribPointer(loc3Col_, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (const void*)(3 * sizeof(float)));
        glDrawArrays(GL_LINES, 0, (int)(lineVerts_.size() / 6));
        glDisableVertexAttribArray(loc3Pos_);
        glDisableVertexAttribArray(loc3Col_);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    lineVerts_.clear();
}

// ------------------------------------------------------------------ моды, карты, мульти-спавн
void Game::rescan(bool force)
{
    if (mapLoading_.load() || mapUploading_) return;
    scan_ = ScanMods(dirs_, force);
    selSkinPerEntry_.assign(scan_.entries.size(), -1);
    vehTuneCfg_.assign(scan_.entries.size(), VehTuneCfg{});
    { scroll_ = 0; scrollVel_ = 0.0f; }
    char b[220];
    std::snprintf(b, sizeof(b), "Found %zu vehicle(s), %zu map(s) in %d archive(s)%s",
                  scan_.entries.size(), scan_.terrains.size(), scan_.zips,
                  scan_.cache_hits > 0 ? " (cached)" : "");
    status_ = b;
    if (!scan_.note.empty()) status_ += "\n" + scan_.note;
    size_t prevWp = customWallpapers_.size();
    customWallpapersScanned_ = false;
    scanCustomWallpapers();
    if (cfg_.menuBgMode != 0 && customWallpapers_.size() != prevWp) {
        if (gfxReady_ && menuBgTex_) { glDeleteTextures(1, &menuBgTex_); menuBgTex_ = 0; }
        menuBgTried_ = false;
    }
}

void Game::rebuildPairCaches()
{
    size_t n = actors_.size();
    size_t pairs = n > 1 ? (n * (n - 1)) / 2 : 0;
    pairCaches_.assign(pairs, mini::ActorPairCache{});
}

void Game::startMapLoadAsync(int mapIdx)
{
    waitPhysics(); physNeedsSync_ = false;
    if (mapIdx < 0) { selectMap(-1); return; }
    if (mapLoading_.load() || mapUploading_) return;
    if (mapIdx >= (int)scan_.terrains.size()) return;
    if (mapThread_.joinable()) mapThread_.join();

    // Сначала полностью освобождаем старую карту (RAM + VRAM), чтобы 2 карты не жили в памяти вместе
    clearSkidmarks();
    sound_.clearTerrainSounds();
    for (Actor& a : actors_) { a.sim.terrain = nullptr; a.unstable = false; }
    terrain_.destroyGL();
#ifdef ROR_USE_ORIG_PHYSICS
    ror_orig::ClearTerrain();
#endif
    terrain_ = rorterr::LoadedTerrain();
    selectedMapIdx_ = -1;
    uploadState_.reset();
    loadingMapIdx_ = mapIdx;
    terrainDirty_ = false;
    pendingMap_ = std::make_unique<rorterr::PreparedTerrain>();
    pendingMapOk_ = false;
    pendingMapErr_.clear();
    mapLoadPct_.store(1);
    mapLoadDone_.store(false);
    mapLoading_.store(true);
    status_ = "Loading map: " + scan_.terrains[mapIdx].label + " ...";

    ModEntry entryCopy = scan_.terrains[mapIdx];
    rorterr::PreparedTerrain* prepPtr = pendingMap_.get();
    mapThread_ = std::thread([this, entryCopy, prepPtr]() {
        pendingMapOk_ = rorterr::PrepareTerrn2Map(entryCopy, *prepPtr, pendingMapErr_, &mapLoadPct_);
        mapLoadDone_.store(true, std::memory_order_release);
    });
}

void Game::pollMapLoad()
{
    if (mapLoading_.load())
    {
        if (!mapLoadDone_.load(std::memory_order_acquire)) return;
        if (mapThread_.joinable()) mapThread_.join();
        mapLoading_.store(false);
        mapLoadDone_.store(false);

        if (!pendingMapOk_ || !pendingMap_)
        {
            status_ = "Map load failed: " + pendingMapErr_;
            pendingMap_.reset();
            return;
        }
        uploadState_.reset();
        uploadState_.prep = std::move(pendingMap_);
        mapUploading_ = true;
        mapLoadPct_.store(85);
    }

    if (!mapUploading_) return;
    bool done = rorterr::StepTerrn2UploadGL(uploadState_, terrain_, 4, 12);
    if (!done && uploadState_.prep)
    {
        size_t tot = std::max<size_t>(1, uploadState_.prep->texList.size() + uploadState_.prep->protos.size());
        size_t cur = uploadState_.texCursor + uploadState_.protoCursor;
        mapLoadPct_.store(85 + (int)((cur * 14) / tot));
        return;
    }

    mapUploading_ = false;
    selectedMapIdx_ = loadingMapIdx_;
    terrainDirty_ = false;
    renderSurveyMapFBO();
    initRaceGates();
    char mb[220];
    std::snprintf(mb, sizeof(mb), "Map: %s (%zu objs, %d mats, %d/%d tex, gTex=%d, %zu col)",
                  terrain_.name.c_str(), terrain_.objects.size(), terrain_.dbgMatsLoaded,
                  terrain_.dbgTexOk, terrain_.dbgTexOk + terrain_.dbgTexFail,
                  terrain_.hasCustomTex ? 1 : 0, terrain_.field.colTris.size());
    status_ = mb;
    PlatformLog(mb);

    waitPhysics(); physNeedsSync_ = false;
    const mini::TerrainField* tf = terrain_.loaded ? &terrain_.field : nullptr;
    float baseX = terrain_.loaded ? terrain_.startX : 0.0f;
    float baseZ = terrain_.loaded ? terrain_.startZ : 0.0f;
    for (size_t i = 0; i < actors_.size(); i++)
    {
        actors_[i].sim.course = cfg_.enableCourse;
        actors_[i].sim.drag_mode = cfg_.rorDrag ? mini::RigSim::DRAG_ROR : mini::RigSim::DRAG_AREA;
        actors_[i].sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
        actors_[i].sim.init(actors_[i].model, tf, baseX + (float)i * 3.8f, baseZ, cfg_.spawnEngineOn, terrain_.loaded ? terrain_.startYaw : 0.0f, terrain_.loaded ? terrain_.startY : -1e9f);
        actors_[i].restNodes = actors_[i].sim.nodes();
        if (gfxLostPreserve_ && i < gfxLostSaved_.size() && gfxLostSaved_[i].valid) {
            const auto& sa = gfxLostSaved_[i];
            actors_[i].sim.applySaveState(sa.npos, sa.bL, sa.bBrk, sa.bDis, sa.engContact, sa.engRun, sa.engRpm, sa.gear, sa.gbMode);
            actors_[i].gearMode = sa.gearMode;
        } else {
            for (auto& fl : actors_[i].flexes) fl.resetDamage();
        }
        { auto s0 = actors_[i].sim.stats(); actors_[i].spawnCamRad = std::min(18.0f, std::max(3.2f, 0.5f * std::sqrt((s0.max_x-s0.min_x)*(s0.max_x-s0.min_x)+(s0.max_y-s0.min_y)*(s0.max_y-s0.min_y)+(s0.max_z-s0.min_z)*(s0.max_z-s0.min_z)))); }
        actors_[i].aeroThrottle = 0.0f; actors_[i].airbrakeState = 0.0f;
        auto loadAfl = [&](const std::string& af) {
            if (af.empty()) return;
            std::string aflTxt;
            if (ReadModAsset(actors_[i].entry, af, aflTxt)) actors_[i].sim.loadAirfoilData(af, aflTxt);
        };
        for (const auto& w : actors_[i].model.wings) loadAfl(w.airfoil_name);
        for (const auto& ap : actors_[i].model.aeroprops) loadAfl(ap.airfoil_name);
        loadAfl(actors_[i].model.fusedrag_airfoil);
        actors_[i].unstable = false;
    }
    bool wasGfxRestore = gfxLostPreserve_;
    gfxLostPreserve_ = false;
    gfxLostSaved_.clear();
    lastEventBoxIdx_ = -1;
    if (!wasGfxRestore) spawnPredefinedMapActors();
    if (!terrain_.objSounds.empty() && loadingMapIdx_ >= 0 && loadingMapIdx_ < (int)scan_.terrains.size())
    {
        std::vector<sound::SoundEngine::TerrSoundSpec> sspecs;
        sspecs.reserve(terrain_.objSounds.size());
        for (const auto& os : terrain_.objSounds) sspecs.push_back({os.x, os.y, os.z, os.name});
        sound_.registerTerrainSounds(scan_.terrains[loadingMapIdx_], sspecs);
    }
    loadMapWaypoints();
}

bool Game::selectMap(int mapIdx)
{
    if (mapLoading_.load() || mapUploading_) return false;
    if (mapIdx < 0)
    {
        clearSkidmarks();
        sound_.clearTerrainSounds();
        for (Actor& a : actors_) { a.sim.terrain = nullptr; a.unstable = false; }
        terrain_.destroyGL();
        terrain_ = rorterr::LoadedTerrain();
        selectedMapIdx_ = -1;
        terrainDirty_ = false;
        status_ = "Map: Flat Test Arena";
        initRaceGates();
    }
    else
    {
        startMapLoadAsync(mapIdx);
        return true;
    }

    const mini::TerrainField* tf = nullptr;
    for (size_t i = 0; i < actors_.size(); i++)
    {
        actors_[i].sim.course = cfg_.enableCourse;
        actors_[i].sim.drag_mode = cfg_.rorDrag ? mini::RigSim::DRAG_ROR : mini::RigSim::DRAG_AREA;
        actors_[i].sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
        actors_[i].sim.init(actors_[i].model, tf, (float)i * 3.8f, 0.0f, cfg_.spawnEngineOn);
        actors_[i].aeroThrottle = 0.0f; actors_[i].airbrakeState = 0.0f;
        auto loadAfl = [&](const std::string& af) {
            if (af.empty()) return;
            std::string aflTxt;
            if (ReadModAsset(actors_[i].entry, af, aflTxt)) actors_[i].sim.loadAirfoilData(af, aflTxt);
        };
        for (const auto& w : actors_[i].model.wings) loadAfl(w.airfoil_name);
        for (const auto& ap : actors_[i].model.aeroprops) loadAfl(ap.airfoil_name);
        loadAfl(actors_[i].model.fusedrag_airfoil);
        actors_[i].unstable = false;
    }
    loadMapWaypoints();
    return true;
}

std::string Game::wpFilePath() const
{
    std::string dir = (storageOk || dirs_.size() < 3) ? (dirs_.empty() ? "." : dirs_[0]) : dirs_[2];
    std::string mname = terrain_.loaded ? terrain_.name : "flat_arena";
    std::string safe;
    for (char c : mname)
        safe.push_back((std::isalnum((unsigned char)c) || c == '_' || c == '-') ? c : '_');
    return dir + "/waypoints_" + safe + ".txt";
}

void Game::loadMapWaypoints()
{
    waypoints_.clear();
    hasLastWp_ = false;
    recWaypoints_ = false;
    rorai::LoadWaypoints(wpFilePath(), waypoints_);
}

void Game::saveMapWaypoints() const
{
    if (!waypoints_.empty()) rorai::SaveWaypoints(wpFilePath(), waypoints_);
}

bool Game::spawnVehicle(size_t index, bool addToScene, rorai::AIMode aiMode, int skinIdx,
                        const std::string& secCfg, const std::vector<int>& addonIdxs, int tuneIdx)
{
    if (index >= scan_.entries.size()) return false;
    const ModEntry& e = scan_.entries[index];
    std::string data, err;
    if (!ReadModEntry(e, data, err)) { status_ = "Load failed: " + err; return false; }
    std::vector<std::string> addonTexts;
    std::vector<std::string> extraPacks;
    for (int ai : addonIdxs)
    {
        if (ai >= 0 && ai < (int)scan_.addons.size())
        {
            std::string atxt;
            if (ReadArchiveOrFile(scan_.addons[ai].source, scan_.addons[ai].inner, atxt))
                addonTexts.push_back(std::move(atxt));
            if (scan_.addons[ai].inner.empty()) extraPacks.push_back(scan_.addons[ai].source.substr(0, scan_.addons[ai].source.find_last_of("/\\")));
            else extraPacks.push_back(scan_.addons[ai].source);
        }
    }
    mini::TuneupOverrides tuOv;
    const mini::TuneupOverrides* tuPtr = nullptr;
    if (tuneIdx >= 0 && tuneIdx < (int)scan_.tuneups.size())
    {
        const auto& tu = scan_.tuneups[tuneIdx];
        tuOv.unwanted_props = tu.unwantedProps;
        tuOv.unwanted_flex = tu.unwantedFlex;
        tuOv.unwanted_exhausts = tu.unwantedExhausts;
        tuPtr = &tuOv;
    }
    LoadedRig r = LoadRigFromMemory(e.inner.empty() ? e.source : e.inner, data, secCfg, addonTexts, tuPtr);
    if (!r.ok) { status_ = "Cannot spawn " + e.label + "\n" + r.error + "\n" + r.log; return false; }

    bool wasOnFoot = onFoot_;
    float spawnX = hasSpawnOv_ ? spawnOvX_ : (terrain_.loaded ? terrain_.startX : 0.0f);
    float spawnZ = hasSpawnOv_ ? spawnOvZ_ : (terrain_.loaded ? terrain_.startZ : 0.0f);
    float spawnY = hasSpawnOv_ ? spawnOvY_ : (terrain_.loaded ? terrain_.startY : -1e9f);
    float spawnYaw = hasSpawnOv_ ? spawnOvYaw_ : (terrain_.loaded ? terrain_.startYaw : 0.0f);
    if (spawnAtHere_)
    {
        if (wasOnFoot)
        {
            spawnX = bobX_ + std::sin(bobYaw_) * 4.5f;
            spawnZ = bobZ_ - std::cos(bobYaw_) * 4.5f;
            spawnY = terrain_.loaded ? (bobY_ + 2.0f) : -1e9f;
            spawnYaw = std::atan2(-std::cos(bobYaw_), -std::sin(bobYaw_)) * 57.2957795f;
        }
        else if (camMode_ == CAM_FREE)
        {
            spawnX = freeCamPos_[0] + camFwd_[0] * 7.0f;
            spawnZ = freeCamPos_[2] + camFwd_[2] * 7.0f;
            spawnYaw = std::atan2(camFwd_[2], -camFwd_[0]) * 57.2957795f;
            if (terrain_.loaded) { float gy = 0.0f; mini::V3 gn; terrain_.field.sample(spawnX, spawnZ, gy, gn); spawnY = std::max(gy, freeCamPos_[1]) + 1.5f; }
            else spawnY = -1e9f;
        }
        else if (!actors_.empty())
        {
            const Actor& ref = actors_[std::max(0, std::min(activeActor_, (int)actors_.size() - 1))];
            mini::Stats st = ref.sim.stats();
            float fx = -1.0f, fz = 0.0f; ref.sim.forward(fx, fz);
            float rx = -fz, rz = fx;
            int k = addToScene ? (int)actors_.size() : 0;
            float distSide = (k == 0) ? 0.0f : (float)((k + 1) / 2) * 4.2f * ((k & 1) ? 1.0f : -1.0f);
            spawnX = st.com_x + rx * distSide;
            spawnZ = st.com_z + rz * distSide;
            spawnY = terrain_.loaded ? (st.max_y + 1.0f) : -1e9f;
            if (std::isfinite(fx) && std::isfinite(fz) && (fx * fx + fz * fz) > 1e-4f)
                spawnYaw = std::atan2(fz, -fx) * 57.2957795f;
        }
    }
    else if (addToScene && !actors_.empty())
    {
        int k = (int)actors_.size();
        float rad = spawnYaw * 3.14159265f / 180.0f;
        float distSide = (float)((k + 1) / 2) * 4.2f * ((k & 1) ? 1.0f : -1.0f);
        spawnX += std::sin(rad) * distSide;
        spawnZ += std::cos(rad) * distSide;
    }

    if (!addToScene)
    {
        for (Actor& a : actors_) { if (!a.isRemote && a.netStreamId) net_.unregisterStream(a.netStreamId); clearActorAssets(a); }
        actors_.clear();
        onFoot_ = false;
    }

    Actor a;
    a.entry = e;
    for (const auto& ep : extraPacks) if (!ep.empty() && ep != a.entry.source) a.entry.assetPacks.push_back(ep);
    a.model = std::move(r.model);
    if (skinIdx < 0 && !a.model.default_skin.empty())
    {
        std::string ld = tex::LowerStr(a.model.default_skin);
        for (int si : e.skinIndices)
            if (si >= 0 && si < (int)scan_.skins.size() && tex::LowerStr(scan_.skins[si].name) == ld) { skinIdx = si; break; }
    }
    if (skinIdx >= 0 && skinIdx < (int)scan_.skins.size())
    {
        a.skin = scan_.skins[skinIdx];
        if (!a.skin.source.empty() && a.skin.source != a.entry.source)
            a.entry.assetPacks.push_back(a.skin.source);
    }
    a.name = a.model.name.empty() ? e.label : a.model.name;
    a.sim.course = cfg_.enableCourse;
    a.sim.drag_mode = cfg_.rorDrag ? mini::RigSim::DRAG_ROR : mini::RigSim::DRAG_AREA;
    a.sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
    a.sim.init(a.model, terrain_.loaded ? &terrain_.field : nullptr, spawnX, spawnZ, cfg_.spawnEngineOn, spawnYaw, spawnY);
    a.restNodes = a.sim.nodes();
    auto loadAfl = [&](const std::string& af) {
        if (af.empty()) return;
        std::string aflTxt;
        if (ReadModAsset(a.entry, af, aflTxt)) a.sim.loadAirfoilData(af, aflTxt);
    };
    for (const auto& w : a.model.wings) loadAfl(w.airfoil_name);
    for (const auto& ap : a.model.aeroprops) loadAfl(ap.airfoil_name);
    loadAfl(a.model.fusedrag_airfoil);
    a.aeroThrottle = 0.0f; a.airbrakeState = 0.0f;
    loadActorAssets(a);
    {
        int dmgMats = 0, dmgSubs = 0;
        for (const auto& mm : a.model.managed_materials) if (!mm.damaged.empty()) dmgMats++;
        for (const auto& fl : a.flexes) for (const auto& fs : fl.subs) if (fs.mat.dmgTexId) dmgSubs++;
        char db[192]; std::snprintf(db, sizeof(db), "DMG %s: mats=%d flexSubsLoaded=%d uDmg=%d uHas=%d", a.name.c_str(), dmgMats, dmgSubs, locTexDmgSamp_, locTexHasDmg_); PlatformLog(db);
    }
    a.audioId = sound_.registerActor(a.entry, a.model);
    a.prevGear = a.sim.gear();
    a.starterTimer = cfg_.spawnEngineOn ? 0.55f : 0.0f;
    if (aiMode != rorai::AI_OFF)
    {
        if (aiMode == rorai::AI_LOOP && waypoints_.empty())
        {
            float fx = -1, fz = 0; a.sim.forward(fx, fz);
            waypoints_ = rorai::MakeDefaultLoop(spawnX, spawnZ, fx, fz);
        }
        a.ai.reset(aiMode, 45.0f);
        if (!a.sim.engineRunning()) a.sim.quickStartEngine();
    }
    showCtrlPanel_ = false; showCmdPanel_ = false; cmdPage_ = 0;
    std::memset(keys_, 0, sizeof(keys_)); handbrakeToggle_ = false;

    if (net_.state() == rornet::NetClient::ST_CONNECTED)
    {
        size_t sl = e.source.find_last_of("/\\");
        std::string bname = (sl == std::string::npos) ? e.source : e.source.substr(sl + 1);
        std::string bq = e.inner.empty() ? bname : (bname + ":" + e.inner);
        a.netStreamId = net_.registerActorStream(bq, a.model.section_config, a.skin.name, rornet::CalcNetBufferSize(a.sim, a.model.net_anim_key_count));
    }

    int prevActive = activeActor_;
    actors_.push_back(std::move(a));
    if (aiMode == rorai::AI_OFF || !addToScene || actors_.size() == 1)
        activeActor_ = (int)actors_.size() - 1;
    else
        activeActor_ = std::max(0, std::min(prevActive, (int)actors_.size() - 1));
    rebuildPairCaches();

    const Actor& cur = actors_[activeActor_];
    showWire_ = cur.flexes.empty() && !cur.drawSubmesh;
    showMap_ = false; mapZoom_ = 1.0f;
    accum_ = 0; rtFactor_ = 1.0;
    { auto s0 = cur.sim.stats(); actors_[activeActor_].spawnCamRad = std::min(18.0f, std::max(3.2f, 0.5f * std::sqrt((s0.max_x-s0.min_x)*(s0.max_x-s0.min_x)+(s0.max_y-s0.min_y)*(s0.max_y-s0.min_y)+(s0.max_z-s0.min_z)*(s0.max_z-s0.min_z)))); }
    rebuildPairCaches();
    onFoot_ = false;
    camMode_ = CAM_CHASE; cineIdx_ = 0;
    grabMode_ = false; holdGrab_ = false; grabTouchId_ = -1; grabNode_ = -1; hoverNode_ = -1;
    cursorX_ = W_ * 0.5f; cursorY_ = H_ * 0.45f;
    float fx, fz; cur.sim.forward(fx, fz);
    chaseYaw_ = std::atan2(fz, fx); camYaw_ = 0; camPitch_ = 0.35f; camSmoothInit_ = false;
    camDist_ = 9.5f;
    state_ = DRIVE;

    char b[220];
    std::snprintf(b, sizeof(b), "%s (#%zu): %zu nodes, %zu beams, %zu flex, %zu props",
                  cur.name.c_str(), actors_.size(), cur.model.nodes.size(), cur.model.beams.size(),
                  cur.flexes.size(), cur.props.size());
    status_ = b;
    PlatformLog(status_.c_str());
    return true;
}

bool Game::loadEntry(size_t i)
{
    return spawnVehicle(i, false);
}

// ------------------------------------------------------------------ редизайн кнопок и меню
int Game::btnIdToHudSlot(int id) const
{
    switch (id)
    {
    case B_LEFT:     return HS_LEFT;
    case B_RIGHT:    return HS_RIGHT;
    case B_GAS:      return HS_GAS;
    case B_BRAKE:    return HS_BRAKE;
    case B_GEAR: case B_SHIFT_DN: case B_SHIFT_UP: return HS_GEAR;
    case B_HAND:     return HS_HAND;
    case B_PARK_TOG: return HS_PARK;
    case B_HORN:     return HS_HORN;
    case B_CLUTCH:   return HS_CLUTCH;
    case B_MENU:     return HS_MENU;
    case B_RESET:    return HS_RESET;
    case B_RESET_POS: return HS_RESET_POS;
    case B_SLOWMO_TOG: return HS_SLOWMO;
    case B_CAM:      return HS_CAM;
    case B_CAM_CTR:  return HS_CAM_CTR;
    case B_WIRE:     return HS_WIRE;
    case B_GRAB:     return HS_GRAB;
    case B_MAP_TOG:  return HS_MAP;
    case B_CTRL_TOG: return HS_CTRL;
    case B_CMD_TOG:  return HS_CMD;
    default: return -1;
    }
}

Game::Rect Game::defaultHudInfoRect(int slot) const
{
    float m = 12.0f * sc_;
    if (slot == HS_HUD_SPEEDO) {
        if (cfg_.dashMode == 2) {
            float bs = cfg_.btnScale, pad = 10.0f * sc_;
            float S = std::min(90.0f * sc_ * bs, std::min(W_ * 0.14f, H_ * 0.25f));
            float gh = S * 1.65f, bh = S * 1.15f;
            float gearTop = H_ - m - bh - pad * 0.8f - S * 0.68f, gasTop = H_ - m - gh;
            float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, bs));
            float topLim = m + topH + pad * 0.55f + topH + 8.0f * sc_;
            float availH = std::max(72.0f * sc_, std::min(gearTop, gasTop) - 8.0f * sc_ - topLim);
            float dH = std::min(126.0f * sc_, std::min(H_ * 0.28f, availH * 0.96f));
            float dW = dH * (360.0f / 250.0f);
            float dX = std::max(W_ * 0.42f, W_ - m - dW), dY = topLim + (availH - dH) * 0.5f;
            return {dX, dY, dW, dH};
        }
        if (cfg_.dashMode == 1) {
            float bs = cfg_.btnScale, pad = 10.0f * sc_;
            float S = std::min(90.0f * sc_ * bs, std::min(W_ * 0.14f, H_ * 0.25f));
            float gh = S * 1.65f, bh = S * 1.15f;
            float gearTop = H_ - m - bh - pad * 0.8f - S * 0.68f, gasTop = H_ - m - gh;
            float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, bs));
            float topLim = m + topH + pad * 0.55f + topH + 8.0f * sc_;
            float availH = std::max(54.0f * sc_, std::min(gearTop, gasTop) - 8.0f * sc_ - topLim);
            float spSz = std::min(106.0f * sc_, std::min(W_ * 0.16f, availH * 0.96f));
            float rpmSz = spSz * 0.82f, gap = 6.0f * sc_;
            float spX = std::max(W_ * 0.42f, W_ - m - spSz);
            float spY = topLim + (availH - spSz) * 0.5f;
            float rpmX = spX - gap - rpmSz;
            return {rpmX, spY, (spX + spSz) - rpmX, spSz};
        }
        return {(W_ - 250.0f * sc_) * 0.5f, m, 250.0f * sc_, 78.0f * sc_};
    }
    if (slot == HS_HUD_AERO_BAR) return {(W_ - 320.0f * sc_) * 0.5f, m + 30.0f * sc_, 320.0f * sc_, 18.0f * sc_};
    if (slot == HS_HUD_AERO_PFD) return {W_ * 0.5f - 37.0f * sc_, m + 54.0f * sc_, 74.0f * sc_, 74.0f * sc_};
    if (slot == HS_HUD_INFO) {
        float topW = std::max(58.0f * sc_, 76.0f * sc_ * std::min(1.1f, cfg_.btnScale));
        float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, cfg_.btnScale));
        float leftE = m + topW * 2.85f + topH + 24.0f * sc_, rightE = W_ - m - 92.0f * sc_;
        float w = std::max(120.0f * sc_, rightE - leftE - 16.0f * sc_);
        return {leftE + std::max(0.0f, (rightE - leftE - w) * 0.5f), m + 4.0f * sc_, std::min(210.0f * sc_, w), 20.0f * sc_};
    }
    if (slot == HS_HUD_CHAT) return {m, m + 132.0f * sc_, std::min(W_ * 0.36f, 290.0f * sc_), 64.0f * sc_};
    return {0, 0, 0, 0};
}

bool Game::isHudSlotHidden(int slot) const
{
    if (slot < 0 || slot >= HS_COUNT) return false;
    return cfg_.hudPresets[std::min(3, std::max(0, cfg_.hudPreset))][slot].hidden;
}

Game::Rect Game::applyHudSlot(int slot, Rect r) const
{
    if (slot < 0 || slot >= HS_COUNT) return r;
    const int p = std::min(3, std::max(0, cfg_.hudPreset));
    const auto& hc = cfg_.hudPresets[p][slot];
    if (!hc.custom) return r;
    float nw = r.w * hc.scale, nh = r.h * hc.scale;
    return {hc.cx * (float)W_ - nw * 0.5f, hc.cy * (float)H_ - nh * 0.5f, nw, nh};
}

void Game::resetHudPreset(int p)
{
    if (p < 0 || p >= 4) return;
    for (int i = 0; i < HS_COUNT; i++) cfg_.hudPresets[p][i] = HudSlotCfg{};
}

static const char* kGithubPortUrl = "https://github.com/RoRAndroid/RoR-Android";
static const char* kGithubOrigUrl = "https://github.com/RigsOfRods/rigs-of-rods";

void Game::performRepairReset(bool softOnly)
{
    waitPhysics(); physNeedsSync_ = false;
    if (actors_.empty()) return;
    Actor& act = actors_[activeActor_];
    if (!act.sim.stats().finite)
    {
        float sx = terrain_.loaded ? terrain_.startX : (float)activeActor_ * 3.8f, sz = terrain_.loaded ? terrain_.startZ : 0.0f;
        float sy = terrain_.loaded ? terrain_.startY : -1e9f, syaw = terrain_.loaded ? terrain_.startYaw : 0.0f;
        findFreeSpawnPos(activeActor_, sx, sz, sy, syaw, act.spawnCamRad, sx, sz);
        act.sim.init(act.model, terrain_.loaded ? &terrain_.field : nullptr, sx, sz, cfg_.spawnEngineOn, syaw, sy);
        for (auto& fl : act.flexes) fl.resetDamage();
    }
    else if (softOnly)
    {
        act.sim.softResetClamp();
    }
    else
    {
        act.sim.resetInPlace(cfg_.spawnEngineOn);
        for (auto& fl : act.flexes) fl.resetDamage();
        handbrakeToggle_ = false;
        act.gearMode = 1;
        act.sim.controls = mini::Controls{};
        act.aeroThrottle = 0.0f;
        act.airbrakeState = 0.0f;
        act.starterTimer = cfg_.spawnEngineOn ? 0.55f : 0.0f;
        btnSteerState_ = 0.0f; lastSteerSec_ = nowSec();
        grabNode_ = -1; hoverNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
    }
    for (auto& ws : act.wheelSkids) ws.hasLast = false;
    act.unstable = false;
    accum_ = 0;
    camSmoothInit_ = false;
    act.prevGear = act.sim.gear();
    if (cfg_.raceResetPenalty && activeRaceIdx_ >= 0)
    {
        activeRaceIdx_ = -1; raceNextIdx_ = 0; prevRaceCpIdx_ = -1; raceTimer_ = 0.0; raceLapTimer_ = 0.0;
        status_ = cfg_.langRu ? "Гонка отменена (штраф за сброс)" : "Race aborted (reset penalty)";
    }
}

void Game::updateRepairMode(float dt)
{
    if (state_ != DRIVE || actors_.empty())
    {
        quickRepairActive_ = false; liveRepairActive_ = false; repairInitDone_ = false;
        liveRepairTimer_ = 0.0f; rposTouchId_ = -1; rposHoldSec_ = 0.0f; rposWasHeld_ = false;
        return;
    }

    if (rposTouchId_ >= 0)
    {
        if (touches_.find(rposTouchId_) == touches_.end())
        {
            rposTouchId_ = -1;
        }
        else
        {
            rposHoldSec_ += dt;
            if (rposHoldSec_ >= 0.16f) rposWasHeld_ = true;
        }
    }

    bool kbdRepair = cfg_.enableKeyboard && keys_[cfg_.keyBinds[KA_REPAIR]];
    quickRepairActive_ = kbdRepair || (rposTouchId_ >= 0 && rposWasHeld_);

    if (quickRepairActive_)
    {
        if (liveRepairTimer_ > 1.0f) liveRepairActive_ = true;
    }
    else
    {
        liveRepairTimer_ = 0.0f;
    }

    if (!isRepairActive())
    {
        repairInitDone_ = false;
        return;
    }

    Actor& act = actors_[activeActor_];
    if (!repairInitDone_)
    {
        performRepairReset(repairSoftMode_);
        repairInitDone_ = true;
    }
    act.sim.zeroMotion();

    bool mvUp = false, mvDn = false, rotL = false, rotR = false;
    bool mvFwd = false, mvBack = false, strL = false, strR = false;

    for (const auto& kv : touches_)
    {
        const Touch& t = kv.second;
        for (const Btn& b : btns_)
        {
            if (!b.r.hit(t.x, t.y)) continue;
            if (b.id == B_REP_UP) mvUp = true;
            else if (b.id == B_REP_DN) mvDn = true;
            else if (b.id == B_REP_ROT_L) rotL = true;
            else if (b.id == B_REP_ROT_R) rotR = true;
            else if (b.id == B_REP_FWD) mvFwd = true;
            else if (b.id == B_REP_BACK) mvBack = true;
            else if (b.id == B_REP_LEFT) strL = true;
            else if (b.id == B_REP_RIGHT) strR = true;
        }
    }

    float scale = (repairSpeedIdx_ == 0) ? 0.1f : (repairSpeedIdx_ == 2 ? 3.0f : (repairSpeedIdx_ == 3 ? 10.0f : 1.0f));
    if (cfg_.enableKeyboard)
    {
        auto isFree = [&](int code) { for (int i = 0; i < KA_COUNT; i++) if (cfg_.keyBinds[i] == code) return false; return true; };
        const int* kb = cfg_.keyBinds;
        if (keys_[kb[KA_GAS]]   || (keys_[19] && isFree(19))) mvUp = true;
        if (keys_[kb[KA_BRAKE]] || (keys_[20] && isFree(20))) mvDn = true;
        if (keys_[kb[KA_LEFT]]  || (keys_[21] && isFree(21))) rotL = true;
        if (keys_[kb[KA_RIGHT]] || (keys_[22] && isFree(22))) rotR = true;
        if ((keys_[51] && isFree(51)) || (keys_[37] && isFree(37))) mvFwd = true;
        if ((keys_[47] && isFree(47)) || (keys_[39] && isFree(39))) mvBack = true;
        if ((keys_[29] && isFree(29)) || (keys_[38] && isFree(38))) strL = true;
        if ((keys_[32] && isFree(32)) || (keys_[40] && isFree(40))) strR = true;
        if (keys_[57] || keys_[58]) scale *= 0.1f;
        if (keys_[59] || keys_[60]) scale *= 3.0f;
        if (keys_[113] || keys_[114]) scale *= 10.0f;
    }

    float fx = 0.0f, fz = -1.0f;
    act.sim.forward(fx, fz);
    float rx = -fz, rz = fx;
    float mFwd = (mvFwd ? 1.0f : 0.0f) - (mvBack ? 1.0f : 0.0f);
    float mStr = (strR ? 1.0f : 0.0f) - (strL ? 1.0f : 0.0f);
    mini::V3 trans{
        (fx * mFwd + rx * mStr) * 2.0f * dt,
        ((mvUp ? 1.0f : 0.0f) - (mvDn ? 1.0f : 0.0f)) * 2.0f * dt,
        (fz * mFwd + rz * mStr) * 2.0f * dt
    };
    float rot = ((rotL ? 1.0f : 0.0f) - (rotR ? 1.0f : 0.0f)) * 0.5f * dt;

    if (std::fabs(trans.x) > 1e-6f || std::fabs(trans.y) > 1e-6f || std::fabs(trans.z) > 1e-6f || std::fabs(rot) > 1e-6f)
    {
        float rScale = std::min(10.0f, std::max(0.1f, scale));
        mini::V3 rc = act.sim.rotationCenter();
        act.sim.rotateYawAround(rot * rScale, rc);
        act.sim.translateAll(trans * scale);
        liveRepairTimer_ = 0.0f;
    }
    else if (quickRepairActive_)
    {
        liveRepairTimer_ += dt;
    }
}

void Game::deleteActiveActor()
{
    waitPhysics(); physNeedsSync_ = false;
    if (actors_.empty()) return;
    int idx = std::max(0, std::min(activeActor_, (int)actors_.size() - 1));
    if (!actors_[idx].isRemote && actors_[idx].netStreamId) net_.unregisterStream(actors_[idx].netStreamId);
    clearActorAssets(actors_[idx]);
    actors_.erase(actors_.begin() + idx);
    if (actors_.empty()) { activeActor_ = 0; state_ = MENU; onFoot_ = false; }
    else activeActor_ = std::max(0, std::min(idx, (int)actors_.size() - 1));
    rebuildPairCaches();
    status_ = actors_.empty() ? "All vehicles deleted" : ("Deleted vehicle, remaining: " + std::to_string(actors_.size()));
}

void Game::initRaceGates()
{
    races_.clear();
    activeRaceIdx_ = -1; raceNextIdx_ = 0; raceLap_ = 0; prevRaceCpIdx_ = -1;
    raceTimer_ = 0.0; raceLapTimer_ = 0.0;
    if (terrain_.loaded) {
        for (const auto& tr : terrain_.races) {
            if (tr.checkpoints.size() >= 2)
                races_.push_back({tr.name, tr.laps, tr.checkpoints, 0.0, 0.0});
        }
    }
}

bool Game::saveGameState()
{
    std::string dir = !writableTerrainsDir_.empty() ? writableTerrainsDir_ : (!writableModsDir_.empty() ? writableModsDir_ : (dirs_.empty() ? "." : dirs_[0]));
    mkdir(dir.c_str(), 0777);
    mkdir(dir.c_str(), 0777);
    std::string path = dir + "/quicksave.rorsave";
    std::ofstream f(path, std::ios::out | std::ios::trunc);
    if (!f) { status_ = "Save failed: cannot write " + path; return false; }
    f << "RORSAVE1\n";
    f << "map=" << (terrain_.loaded ? terrain_.name : "") << "\n";
    f << "tod=" << cfg_.timeOfDayHours << "\n";
    f << "active=" << activeActor_ << "\n";
    f << "onfoot=" << (onFoot_ ? 1 : 0) << " " << bobX_ << " " << bobY_ << " " << bobZ_ << " " << bobYaw_ << "\n";
    int cnt = 0; for (const auto& a : actors_) if (!a.isRemote) cnt++;
    f << "actors=" << cnt << "\n";
    for (const auto& a : actors_) {
        if (a.isRemote) continue;
        f << "ACTOR\n";
        f << "src=" << a.entry.source << "\n";
        f << "inn=" << a.entry.inner << "\n";
        f << "sec=" << a.model.section_config << "\n";
        f << "skin=" << a.skin.name << "\n";
        f << "state=" << a.gearMode << " " << (a.sim.engineContact()?1:0) << " " << (a.sim.engineRunning()?1:0)
          << " " << a.sim.engineRpm() << " " << a.sim.gear() << " " << a.sim.gearboxMode() << " " << a.sim.headlightMode() << "\n";
        const auto& nds = a.sim.nodes();
        f << "nodes=" << nds.size() << "\n";
        for (const auto& n : nds)
            f << n.pos.x << " " << n.pos.y << " " << n.pos.z << " " << n.vel.x << " " << n.vel.y << " " << n.vel.z << "\n";
        const auto& bms = a.sim.beams();
        f << "beams=" << bms.size() << "\n";
        for (const auto& b : bms)
            f << b.L << " " << (b.broken?1:0) << " " << (b.disabled?1:0) << "\n";
    }
    status_ = "Game Saved!";
    return true;
}

bool Game::loadGameState()
{
    waitPhysics(); physNeedsSync_ = false;
    std::string dir = !writableTerrainsDir_.empty() ? writableTerrainsDir_ : (!writableModsDir_.empty() ? writableModsDir_ : (dirs_.empty() ? "." : dirs_[0]));
    std::ifstream f(dir + "/quicksave.rorsave");
    if (!f) { status_ = "No quicksave found"; return false; }
    std::string hdr; std::getline(f, hdr);
    if (hdr.rfind("RORSAVE1", 0) != 0) { status_ = "Invalid save format"; return false; }
    std::string line; int savedActive = 0; bool savedFoot = false; float bx=0,by=0,bz=0,byaw=0;
    struct SavedAct { std::string src, inn, sec, sk; int gm=1, cont=1, run=1, g=1, gbm=0, hl=0; float rpm=800; std::vector<float> npos, bL; std::vector<int> bBrk, bDis; };
    std::vector<SavedAct> list;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("tod=", 0) == 0) cfg_.timeOfDayHours = (float)std::atof(line.substr(4).c_str());
        else if (line.rfind("active=", 0) == 0) savedActive = std::atoi(line.substr(7).c_str());
        else if (line.rfind("onfoot=", 0) == 0) { int of=0; std::sscanf(line.c_str()+7, "%d %f %f %f %f", &of, &bx, &by, &bz, &byaw); savedFoot = (of!=0); }
        else if (line == "ACTOR") {
            SavedAct sa;
            while (std::getline(f, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.rfind("src=",0)==0) sa.src = line.substr(4);
                else if (line.rfind("inn=",0)==0) sa.inn = line.substr(4);
                else if (line.rfind("sec=",0)==0) sa.sec = line.substr(4);
                else if (line.rfind("skin=",0)==0) sa.sk = line.substr(5);
                else if (line.rfind("state=",0)==0) std::sscanf(line.c_str()+6, "%d %d %d %f %d %d %d", &sa.gm, &sa.cont, &sa.run, &sa.rpm, &sa.g, &sa.gbm, &sa.hl);
                else if (line.rfind("nodes=",0)==0) {
                    int nc = std::atoi(line.substr(6).c_str()); sa.npos.resize((size_t)nc*6);
                    for (int i=0;i<nc;i++) f >> sa.npos[i*6] >> sa.npos[i*6+1] >> sa.npos[i*6+2] >> sa.npos[i*6+3] >> sa.npos[i*6+4] >> sa.npos[i*6+5];
                    std::getline(f, line);
                } else if (line.rfind("beams=",0)==0) {
                    int bc = std::atoi(line.substr(6).c_str()); sa.bL.resize(bc); sa.bBrk.resize(bc); sa.bDis.resize(bc);
                    for (int i=0;i<bc;i++) f >> sa.bL[i] >> sa.bBrk[i] >> sa.bDis[i];
                    std::getline(f, line); break;
                }
            }
            list.push_back(std::move(sa));
        }
    }
    if (list.empty()) { status_ = "Save has no vehicles"; return false; }
    for (size_t si = 0; si < list.size(); si++) {
        const auto& sa = list[si];
        int ei = -1, skIdx = -1;
        for (int i=0; i<(int)scan_.entries.size(); i++) if (scan_.entries[i].source == sa.src && scan_.entries[i].inner == sa.inn) { ei = i; break; }
        if (ei < 0) continue;
        for (int k : scan_.entries[ei].skinIndices) if (k >= 0 && k < (int)scan_.skins.size() && scan_.skins[k].name == sa.sk) { skIdx = k; break; }
        if (!spawnVehicle((size_t)ei, si > 0, rorai::AI_OFF, skIdx, sa.sec)) continue;
        Actor& act = actors_.back();
        act.gearMode = sa.gm;
        int wantHl = ((sa.hl % 3) + 3) % 3;
        for (int k = 0; k < 4 && act.sim.headlightMode() != wantHl; k++) act.sim.toggleHeadlights();
        act.sim.applySaveState(sa.npos, sa.bL, sa.bBrk, sa.bDis,
                               sa.cont != 0, sa.run != 0, sa.rpm, sa.g, sa.gbm);
    }
    if (!actors_.empty()) activeActor_ = std::max(0, std::min(savedActive, (int)actors_.size()-1));
    onFoot_ = savedFoot; bobX_ = bx; bobY_ = by; bobZ_ = bz; bobYaw_ = byaw;
    status_ = "Game Loaded!";
    return true;
}

void Game::drawBobAndWorldMarkers(double dt)
{
    auto drawBox3 = [&](float cx, float cy, float cz, float hx, float hy, float hz, float yaw, float r, float g, float b) {
        float c = std::cos(yaw), s = std::sin(yaw);
        auto pt = [&](float lx, float ly, float lz, float out[3]) {
            out[0] = cx + lx * c - lz * s; out[1] = cy + ly; out[2] = cz + lx * s + lz * c;
        };
        float p[8][3];
        pt(-hx,-hy,-hz,p[0]); pt(hx,-hy,-hz,p[1]); pt(hx,hy,-hz,p[2]); pt(-hx,hy,-hz,p[3]);
        pt(-hx,-hy, hz,p[4]); pt(hx,-hy, hz,p[5]); pt(hx,hy, hz,p[6]); pt(-hx,hy, hz,p[7]);
        static const int q[6][4] = {{0,1,2,3},{5,4,7,6},{4,0,3,7},{1,5,6,2},{3,2,6,7},{4,5,1,0}};
        for (int f = 0; f < 6; f++) {
            float sh = sunShade(p[q[f][0]], p[q[f][1]], p[q[f][2]]);
            tri3(p[q[f][0]], p[q[f][1]], p[q[f][2]], r*sh, g*sh, b*sh);
            tri3(p[q[f][0]], p[q[f][2]], p[q[f][3]], r*sh, g*sh, b*sh);
        }
    };
    auto drawCharMesh = [&](float x, float y, float z, float yaw, float ph, float r, float g, float b) {
        float sw = std::sin(ph) * 0.25f;
        drawBox3(x, y + 0.42f, z, 0.10f, 0.42f, 0.10f, yaw, 0.18f, 0.22f, 0.35f);
        drawBox3(x + std::cos(yaw)*0.12f, y + 0.42f + std::fabs(sw)*0.15f, z + std::sin(yaw)*0.12f, 0.08f, 0.40f, 0.09f, yaw, 0.18f, 0.22f, 0.35f);
        drawBox3(x - std::cos(yaw)*0.12f, y + 0.42f + std::fabs(-sw)*0.15f, z - std::sin(yaw)*0.12f, 0.08f, 0.40f, 0.09f, yaw, 0.18f, 0.22f, 0.35f);
        drawBox3(x, y + 1.12f, z, 0.22f, 0.32f, 0.13f, yaw, r, g, b);
        drawBox3(x, y + 1.62f, z, 0.13f, 0.15f, 0.13f, yaw, 0.92f, 0.76f, 0.62f);
        drawBox3(x, y + 1.78f, z, 0.14f, 0.05f, 0.15f, yaw, 0.92f, 0.62f, 0.12f);
    };
    auto drawOrigChar = [&](float x, float y, float z, float yaw, const char* animName, float animT, float cr, float cg, float cb, float fbPhase) {
        if (!bobModel_.loaded || !bobTex_) {
            drawCharMesh(x, y, z, yaw, fbPhase, cr, cg, cb);
            return;
        }
        int ai = bobModel_.findAnim(animName);
        if (ai < 0) ai = bobModel_.findAnim("Idle_sway");
        const float* vptr = bobModel_.skin(ai, animT);
        if (!vptr || bobModel_.indices.empty()) return;
        if (!bobVbo_) glGenBuffers(1, &bobVbo_);
        if (!bobIbo_) {
            glGenBuffers(1, &bobIbo_);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, bobIbo_);
            glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(bobModel_.indices.size() * sizeof(uint16_t)), bobModel_.indices.data(), GL_STATIC_DRAW);
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        }
        glBindBuffer(GL_ARRAY_BUFFER, bobVbo_);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(bobModel_.outVerts.size() * sizeof(float)), vptr, GL_DYNAMIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        float sy = std::sin(yaw), cy = std::cos(yaw);
        float modelM[16] = {
            sy, 0.0f, -cy, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            cy, 0.0f,  sy, 0.0f,
            x, y, z, 1.0f
        };
        float cMvp[16];
        mul4(mvp_, modelM, cMvp);
        glDisable(GL_CULL_FACE);
        drawStaticSub(bobVbo_, bobIbo_, (int)bobModel_.indices.size(), bobTex_, cMvp, cr, cg, cb, 1.0f, false, modelM, false, false, 0.0f, 0.0f);
    };
    if (onFoot_ && camMode_ != CAM_CINE) {
        const char* an = bobSwimming_ ? (bobMoving_ ? "Swim_loop" : "Spot_swim")
                                      : (bobMoving_ ? "Run" : (bobTurning_ ? "Turn" : "Idle_sway"));
        drawOrigChar(bobX_, bobY_, bobZ_, bobYaw_ + camYaw_, an, bobAnimTime_, 1.0f, 1.0f, 1.0f, bobPhase_);
    }
    if (net_.state() == rornet::NetClient::ST_CONNECTED) {
        for (const auto& rc : net_.charsSnapshot()) {
            const char* an = rc.animMode.empty() ? "Idle_sway" : rc.animMode.c_str();
            float cr = 1.0f, cg = 0.85f, cb = 0.72f;
            drawOrigChar(rc.x, rc.y, rc.z, rc.yaw, an, rc.animTime, cr, cg, cb, rc.animTime * 4.0f);
        }
    }
    if (terrain_.loaded) {
        for (size_t ti = 0; ti < terrain_.telepoints.size(); ti++) {
            const auto& tp = terrain_.telepoints[ti];
            for (int k = 0; k < 8; k++) {
                float a0 = k * 0.785398f, a1 = (k + 1) * 0.785398f;
                line3(tp.x + std::cos(a0)*4.f, tp.y + 0.3f, tp.z + std::sin(a0)*4.f, tp.x + std::cos(a1)*4.f, tp.y + 0.3f, tp.z + std::sin(a1)*4.f, 0.25f, 0.85f, 0.98f);
            }
        }
    }
    if (!races_.empty()) {
        float px = onFoot_ ? bobX_ : tgtX_, py = onFoot_ ? bobY_ : tgtY_, pz = onFoot_ ? bobZ_ : tgtZ_;
        auto drawGateRing = [&](float gx, float gy, float gz, float r, float cr, float cg, float cb) {
            for (int k = 0; k < 16; k++) {
                float a0 = k * 0.392699f, a1 = (k + 1) * 0.392699f;
                line3(gx + std::cos(a0)*r, gy + 1.6f, gz + std::sin(a0)*r, gx + std::cos(a1)*r, gy + 1.6f, gz + std::sin(a1)*r, cr, cg, cb);
                if ((k & 3) == 0) line3(gx + std::cos(a0)*r, gy + 0.1f, gz + std::sin(a0)*r, gx + std::cos(a0)*r, gy + 8.0f, gz + std::sin(a0)*r, cr, cg, cb);
            }
        };
        if (activeRaceIdx_ < 0) {
            for (size_t ri = 0; ri < races_.size(); ri++) {
                const auto& cp0 = races_[ri].cps[0];
                drawGateRing(cp0.x, cp0.y, cp0.z, 6.0f, 0.20f, 0.95f, 0.35f);
                float dx = px - cp0.x, dz = pz - cp0.z, dy = std::fabs(py - cp0.y);
                if (dx*dx + dz*dz < 8.5f*8.5f && dy < 7.5f && prevRaceCpIdx_ != (int)ri) {
                    activeRaceIdx_ = (int)ri; raceNextIdx_ = 1; raceLap_ = 0;
                    prevRaceCpIdx_ = 0; raceTimer_ = 0.0; raceLapTimer_ = 0.0;
                    status_ = "RACE: " + races_[ri].name + " STARTED!";
                    break;
                }
            }
            if (prevRaceCpIdx_ >= 0 && prevRaceCpIdx_ < (int)races_.size()) {
                const auto& cp0 = races_[prevRaceCpIdx_].cps[0];
                float dx = px - cp0.x, dz = pz - cp0.z;
                if (dx*dx + dz*dz > 12.0f*12.0f) prevRaceCpIdx_ = -1;
            }
        } else if (activeRaceIdx_ < (int)races_.size()) {
            raceTimer_ += dt; raceLapTimer_ += dt;
            RaceRuntime& rr = races_[activeRaceIdx_];
            const auto& tg = rr.cps[raceNextIdx_ % (int)rr.cps.size()];
            bool isFin = (raceNextIdx_ == 0 || (rr.laps == 0 && raceNextIdx_ == (int)rr.cps.size() - 1));
            drawGateRing(tg.x, tg.y, tg.z, 6.5f, isFin ? 1.0f : 0.25f, isFin ? 0.85f : 1.0f, isFin ? 0.12f : 0.30f);
            float adx = tg.x - px, adz = tg.z - pz, adl = std::hypot(adx, adz);
            if (adl > 1.0f) {
                float ax = adx / adl, az = adz / adl;
                float bx = px + ax * 2.5f, by = py + 2.6f, bz = pz + az * 2.5f;
                line3(px, by, pz, bx, by, bz, 1.0f, 0.88f, 0.15f);
            }
            if (prevRaceCpIdx_ >= 0 && prevRaceCpIdx_ < (int)rr.cps.size() && prevRaceCpIdx_ != raceNextIdx_) {
                const auto& pr = rr.cps[prevRaceCpIdx_];
                if ((px - pr.x)*(px - pr.x) + (pz - pr.z)*(pz - pr.z) > 12.0f*12.0f) prevRaceCpIdx_ = -1;
            }
            float dx = px - tg.x, dz = pz - tg.z, dy = std::fabs(py - tg.y);
            if (dx*dx + dz*dz < 9.0f*9.0f && dy < 8.0f && prevRaceCpIdx_ != raceNextIdx_) {
                prevRaceCpIdx_ = raceNextIdx_;
                if (raceNextIdx_ == 0) {
                    if (rr.bestLap <= 0.0 || raceLapTimer_ < rr.bestLap) rr.bestLap = raceLapTimer_;
                    raceLap_++;
                    if (rr.laps > 0 && raceLap_ >= rr.laps) {
                        if (rr.bestRace <= 0.0 || raceTimer_ < rr.bestRace) rr.bestRace = raceTimer_;
                        char rb[96]; std::snprintf(rb, sizeof(rb), "FINISH! %.2fs (Best %.2fs)", raceTimer_, rr.bestRace);
                        status_ = rb; prevRaceCpIdx_ = activeRaceIdx_; activeRaceIdx_ = -1;
                    } else {
                        char rb[96]; std::snprintf(rb, sizeof(rb), "LAP %d: %.2fs (Best %.2fs)", raceLap_, raceLapTimer_, rr.bestLap);
                        status_ = rb; raceLapTimer_ = 0.0; raceNextIdx_ = 1;
                    }
                } else if (raceNextIdx_ + 1 < (int)rr.cps.size()) {
                    raceNextIdx_++;
                    char rb[96]; std::snprintf(rb, sizeof(rb), "CP %d/%zu | %.1fs", raceNextIdx_, rr.cps.size(), raceTimer_);
                    status_ = rb;
                } else if (rr.laps != 0) {
                    raceNextIdx_ = 0;
                    char rb[96]; std::snprintf(rb, sizeof(rb), "FINAL CHECKPOINT! %.1fs", raceTimer_);
                    status_ = rb;
                } else {
                    if (rr.bestRace <= 0.0 || raceTimer_ < rr.bestRace) rr.bestRace = raceTimer_;
                    char rb[96]; std::snprintf(rb, sizeof(rb), "FINISH! %.2fs (Best %.2fs)", raceTimer_, rr.bestRace);
                    status_ = rb; prevRaceCpIdx_ = activeRaceIdx_; activeRaceIdx_ = -1;
                }
            }
        }
    }
}

static const char* SteerPresetName(int p, bool ru)
{
    static const char* kEn[5] = {"DEFAULT", "SMOOTH", "SPORT", "DRIFT", "CUSTOM"};
    static const char* kRu[5] = {"СТАНДАРТ", "ПЛАВНЫЙ", "СПОРТ", "ДРИФТ", "СВОЙ"};
    int i = std::max(0, std::min(4, p));
    return ru ? kRu[i] : kEn[i];
}

static const char* SettingsCatName(int c, bool ru)
{
    static const char* kEn[6] = {"Controls", "HUD & Style", "GFX & Cam", "Audio", "Physics", "System & UI"};
    static const char* kRu[6] = {"Управление", "HUD и стиль", "Графика", "Звук", "Физика", "Система"};
    int i = std::max(0, std::min(5, c));
    return ru ? kRu[i] : kEn[i];
}

static const float kTimeSpeeds[] = {0.f, 1.f, 5.f, 10.f, 30.f, 60.f, 120.f, 300.f, 600.f, 1200.f, 3600.f};
static const int kNumTimeSpeeds = (int)(sizeof(kTimeSpeeds) / sizeof(kTimeSpeeds[0]));

static int timeSpeedIdxNearest(float s)
{
    int best = 0;
    float bd = 1e9f;
    for (int i = 0; i < kNumTimeSpeeds; i++)
    {
        float d = std::fabs(s - kTimeSpeeds[i]);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static std::string formatTimeSpeedDesc(float s, bool ru)
{
    if (s <= 0.1f) return ru ? "0x (Стоп)" : "0x (Paused)";
    if (std::fabs(s - 1.f) < 0.1f) return ru ? "1x (Реальн.)" : "1x (Real)";
    char buf[48];
    if (s < 60.f)
    {
        float dayMin = 1440.f / s;
        if (dayMin >= 120.f)
            std::snprintf(buf, sizeof(buf), ru ? "%.0fx (%.1fч/сут)" : "%.0fx (%.1fh/day)", s, dayMin / 60.f);
        else
            std::snprintf(buf, sizeof(buf), ru ? "%.0fx (%.0fм/сут)" : "%.0fx (%.0fm/day)", s, dayMin);
    }
    else if (s < 3600.f)
    {
        float mps = s / 60.f;
        if (std::fabs(mps - std::round(mps)) < 0.05f)
            std::snprintf(buf, sizeof(buf), ru ? "%.0fx (1с = %.0fм)" : "%.0fx (1s = %.0fm)", s, mps);
        else
            std::snprintf(buf, sizeof(buf), ru ? "%.0fx (1с = %.1fм)" : "%.0fx (1s = %.1fm)", s, mps);
    }
    else
    {
        std::snprintf(buf, sizeof(buf), ru ? "%.0fx (1с = %.0fч)" : "%.0fx (1s = %.0fh)", s, s / 3600.f);
    }
    return buf;
}

static std::vector<int> buildSettingsOrder(bool split, int cat)
{
    static const std::vector<int> kCats[6] = {
        {16, 37, 38, 39, 40, 17, 18, 19, 20},
        {6, 7, 41, 42, 45, 49, 8, 46, 47, 48, 9, 10, 11},
        {4, 21, 22, 23, 14, 15, 36},
        {0, 1, 2, 3},
        {24, 25, 26, 27, 28, 29},
        {43, 44, 5, 12, 13, 30, 31, 32, 33, 34, 35}
    };
    if (split) return kCats[std::max(0, std::min(5, cat))];
    std::vector<int> all;
    all.reserve(50);
    all.push_back(43); // View toggle right at the top in classic single-list mode
    for (int c = 0; c < 6; c++)
        for (int id : kCats[c])
            if (id != 43) all.push_back(id);
    return all;
}

static const char* BtnVisualStyleName(int s, bool ru)
{
    static const char* kEn[5] = {"CLASSIC", "ROUNDED", "OUTLINE", "GLASS", "TECH"};
    static const char* kRu[5] = {"КЛАССИКА", "СКРУГЛ.", "КОНТУР", "СТЕКЛО", "ТЕХНО"};
    int i = std::max(0, std::min(4, s));
    return ru ? kRu[i] : kEn[i];
}

static const char* BtnIconBoxName(int m, bool ru)
{
    static const char* kEn[3] = {"BOXES", "AUTO", "NO BOX"};
    static const char* kRu[3] = {"С ФОНОМ", "АВТО", "БЕЗ РАМОК"};
    return ru ? kRu[std::max(0, std::min(2, m))] : kEn[std::max(0, std::min(2, m))];
}

static const char* BtnIconPackName(int p, bool ru)
{
    static const char* kEn[5] = {"TEXT", "VECTOR", "ICON+TXT", "RALLY", "CIRCLE"};
    static const char* kRu[5] = {"ТЕКСТ", "ВЕКТОР", "ИКОНКА+", "РАЛЛИ", "КРУГЛЫЕ"};
    int i = std::max(0, std::min(4, p));
    return ru ? kRu[i] : kEn[i];
}

void Game::layout()
{
    btns_.clear();
    float m = 12 * sc_;
    if (state_ == DRIVE && showMap_)
    {
        Rect mr = surveyMapRect();
        float bw = 112 * sc_, bh = 36 * sc_, px = mr.x + mr.w + 10 * sc_;
        if (px + bw > W_ - m) px = W_ - m - bw;
        btns_.push_back({{px, mr.y, bw, bh}, "CLOSE", B_MAP_TOG, ST_DANGER});
        char zLbl[24];
        std::snprintf(zLbl, sizeof(zLbl), "ZOOM: %.0fx", mapZoom_);
        btns_.push_back({{px, mr.y + bh + 8 * sc_, bw, bh}, mapZoom_ <= 1.05f ? "ZOOM: ALL" : zLbl, B_MAP_ZOOM, ST_ACCENT});
        btns_.push_back({{px, mr.y + (bh + 8 * sc_) * 2, bw, bh}, "RESET CAR", B_RESET, ST_HAND});
    }
    else if (state_ == DRIVE || editHudMode_)
    {
        float bs = cfg_.btnScale;
        float S = std::min(90.0f * sc_ * bs, std::min(W_ * 0.14f, H_ * 0.25f));
        float pad = 10 * sc_;

        const Actor* act = actors_.empty() ? nullptr : &actors_[activeActor_];
        int gbMode = act ? act->sim.gearboxMode() : 0;
        if (!editHudMode_ && state_ == DRIVE && isRepairActive())
        {
            float d = std::min(58.0f * sc_ * bs, std::min(W_ * 0.09f, H_ * 0.16f));
            float gap = 6.0f * sc_;
            float bx = m, by = H_ - m - d;
            btns_.push_back({{bx + d + gap, by - d - gap, d, d}, "FWD",  B_REP_FWD,   ST_ACCENT});
            btns_.push_back({{bx + d + gap, by,           d, d}, "BACK", B_REP_BACK,  ST_ACCENT});
            btns_.push_back({{bx,           by,           d, d}, "<",    B_REP_LEFT,  ST_DEFAULT});
            btns_.push_back({{bx + (d + gap) * 2, by,     d, d}, ">",    B_REP_RIGHT, ST_DEFAULT});

            float rx = W_ - m - d;
            btns_.push_back({{rx,           by - d - gap, d, d}, "UP",   B_REP_UP,    ST_GAS});
            btns_.push_back({{rx,           by,           d, d}, "DN",   B_REP_DN,    ST_BRAKE});
            btns_.push_back({{rx - d * 2 - gap * 2, by,   d, d}, "ROT-", B_REP_ROT_L, ST_GEAR});
            btns_.push_back({{rx - d - gap, by,           d, d}, "ROT+", B_REP_ROT_R, ST_GEAR});

            float th = 26 * sc_, tw = 64 * sc_, tgap = 6 * sc_;
            static const char* spLbls[4] = {"0.1x", "1x", "3x", "10x"};
            float totW = tw * 5 + tgap * 4;
            float tx = (W_ - totW) * 0.5f, ty = H_ - m - th;
            btns_.push_back({{tx, ty, tw, th}, "45*", B_REP_SNAP, ST_ACCENT}); tx += tw + tgap;
            btns_.push_back({{tx, ty, tw, th}, spLbls[repairSpeedIdx_ & 3], B_REP_SPD, ST_DEFAULT}); tx += tw + tgap;
            btns_.push_back({{tx, ty, tw, th}, repairSoftMode_ ? "SOFT" : "HARD", B_REP_SOFT, repairSoftMode_ ? ST_HAND : ST_DEFAULT}); tx += tw + tgap;
            btns_.push_back({{tx, ty, tw, th}, "LIVE", B_REP_LIVE, liveRepairActive_ ? ST_HAND : ST_DEFAULT}); tx += tw + tgap;
            btns_.push_back({{tx, ty, tw, th}, "DONE", B_REP_DONE, ST_GAS});
        }
        else
        {
        float btnSW = std::max(0.50f, std::min(1.60f, cfg_.btnScaleW));
        float btnSH = std::max(0.50f, std::min(1.60f, cfg_.btnScaleH));
        float stW = S * btnSW, stH = S * btnSH;
        if (act && act->sim.isAircraft())
        {
            float eh = S * 0.85f * btnSH;
            float ey = H_ - m - stH - pad * 0.7f - eh;
            btns_.push_back({{m, ey, stW, eh}, "DN", B_ELEV_DN, ST_ACCENT});
            btns_.push_back({{m + stW + pad * 0.8f, ey, stW, eh}, "UP", B_ELEV_UP, ST_ACCENT});
            float ry = ey - eh * 0.82f - pad * 0.45f;
            btns_.push_back({{m, ry, stW, eh * 0.78f}, "RUD <", B_RUD_L, ST_GEAR});
            btns_.push_back({{m + stW + pad * 0.8f, ry, stW, eh * 0.78f}, "RUD >", B_RUD_R, ST_GEAR});
        }
        btns_.push_back({applyHudSlot(HS_LEFT,  {m, H_ - m - stH, stW, stH}), "<", B_LEFT, ST_DEFAULT});
        btns_.push_back({applyHudSlot(HS_RIGHT, {m + stW + pad * 0.8f, H_ - m - stH, stW, stH}), ">", B_RIGHT, ST_DEFAULT});

        float gw = S * 1.45f * btnSW, gh = S * 1.65f * btnSH;
        float bw = S * 1.25f * btnSW, bh = S * 1.15f * btnSH;
        float hw = S * 1.05f * btnSW, hh = S * 0.78f * btnSH;
        btns_.push_back({applyHudSlot(HS_GAS,   {W_ - m - gw, H_ - m - gh, gw, gh}), onFoot_ ? "WALK" : "GAS", B_GAS, ST_GAS});
        btns_.push_back({applyHudSlot(HS_BRAKE, {W_ - m - gw - pad - bw, H_ - m - bh, bw, bh}), onFoot_ ? "BACK" : "BRAKE", B_BRAKE, ST_BRAKE});
        if (!onFoot_)
        {
            float gearH = S * 0.68f * btnSH;
            float gearY = H_ - m - bh - pad * 0.8f - gearH;
            Rect gearR = applyHudSlot(HS_GEAR, {W_ - m - gw - pad - bw, gearY, bw, gearH});
            if ((gbMode == 0 && cfg_.classicAutoGear) || (editHudMode_ && cfg_.classicAutoGear))
            {
                const char* gLabel = (act && act->gearMode > 0) ? "D" : ((act && act->gearMode == 0) ? "N" : "R");
                btns_.push_back({gearR, gLabel, B_GEAR, ST_GEAR});
            }
            else
            {
                float shW = (gearR.w - pad * 0.5f) * 0.5f;
                btns_.push_back({{gearR.x, gearR.y, shW, gearR.h}, "G-", B_SHIFT_DN, ST_GEAR});
                btns_.push_back({{gearR.x + shW + pad * 0.5f, gearR.y, shW, gearR.h}, "G+", B_SHIFT_UP, ST_GEAR});
            }
            btns_.push_back({applyHudSlot(HS_HAND, {W_ - m - gw - pad * 2 - bw - hw, H_ - m - hh, hw, hh}), "HAND", B_HAND, ST_HAND});
            if (!topHudCollapsed_ || editHudMode_) {
                btns_.push_back({applyHudSlot(HS_HORN, {W_ - m - gw - pad * 2 - bw - hw, H_ - m - hh * 1.88f - pad * 0.6f, hw, hh * 0.78f}), "HORN", B_HORN, ST_DEFAULT});
                btns_.push_back({applyHudSlot(HS_PARK, {W_ - m - gw - pad * 2 - bw - hw, H_ - m - hh * 2.65f - pad * 1.1f, hw, hh * 0.65f}), handbrakeToggle_ ? "P:ON" : "P.BRK", B_PARK_TOG, handbrakeToggle_ ? ST_DANGER : ST_DEFAULT});
            }
            if (gbMode == 2 || editHudMode_)
                btns_.push_back({applyHudSlot(HS_CLUTCH, {W_ - m - gw - pad * 3 - bw - hw * 2, H_ - m - hh, hw, hh}), "CLUTCH", B_CLUTCH, ST_ACCENT});
        }
        else
        {
            btns_.push_back({applyHudSlot(HS_HAND, {W_ - m - gw - pad * 2 - bw - hw, H_ - m - hh, hw, hh}), "JUMP", B_CHAR_JUMP, ST_HAND});
            btns_.push_back({{W_ - m - gw - pad - bw, H_ - m - bh - pad * 0.8f - S * 0.68f, bw, S * 0.68f}, "ENTER", B_CHAR_TOG, ST_GAS});
        }
        }

        float topWScale = std::max(0.70f, std::min(1.25f, cfg_.btnScaleW));
        float topHScale = std::max(0.70f, std::min(1.25f, cfg_.btnScaleH));
        float topH = std::max(22.0f * sc_, 34.0f * sc_ * std::min(1.1f, bs) * topHScale);
        float topW = std::max(44.0f * sc_, 76.0f * sc_ * std::min(1.1f, bs) * topWScale);
        float row2y = m + topH + pad * 0.55f;
        float row3y = row2y + topH + pad * 0.55f;
        if (cfg_.radialHud && !editHudMode_)
        {
            btns_.push_back({applyHudSlot(HS_MENU, {m, m, topW, topH}), "MENU", B_MENU, ST_DEFAULT});
            btns_.push_back({{m + topW + pad * 0.6f, m, topW * 1.15f, topH}, "ACT *", B_RAD_ACT, ST_ACCENT});
            btns_.push_back({{m + topW * 2.15f + pad * 1.2f, m, topW * 1.15f, topH}, "CAR *", B_RAD_CAR, ST_GEAR});
            if (net_.state() == rornet::NetClient::ST_CONNECTED)
                btns_.push_back({{m, row2y, topW * 0.88f, topH}, "CHAT", B_CHAT_TOG, ST_ACCENT});
        }
        else
        {
            btns_.push_back({applyHudSlot(HS_MENU, {m, m, topW, topH}), "MENU", B_MENU, ST_DEFAULT});
            float cBtnX = m + topW + pad * 0.5f;
            if (!editHudMode_) btns_.push_back({{cBtnX, m, topH, topH}, topHudCollapsed_ ? ">" : "<", B_HUD_COMPACT, ST_GEAR});

            char camLabel[24];
                    if (camMode_ == CAM_CHASE) std::snprintf(camLabel, sizeof(camLabel), "CHASE");
            else if (camMode_ == CAM_CINE)
            {
                size_t cc = act ? act->sim.cinecamCount() : 0;
                if (cc == 0) std::snprintf(camLabel, sizeof(camLabel), "HOOD");
                else if (cineIdx_ == 0) std::snprintf(camLabel, sizeof(camLabel), "1ST CAM");
                else std::snprintf(camLabel, sizeof(camLabel), "CINE %zu", cineIdx_ + 1);
            }
            else if (camMode_ == CAM_WHEEL) std::snprintf(camLabel, sizeof(camLabel), "WHEEL");
            else if (camMode_ == CAM_FREE) std::snprintf(camLabel, sizeof(camLabel), "DRONE");
            else std::snprintf(camLabel, sizeof(camLabel), "TOP");

            if (topHudCollapsed_ && !editHudMode_)
            {
                btns_.push_back({applyHudSlot(HS_CAM, {m, row2y, topW, topH}), camLabel, B_CAM, ST_ACCENT});
                if (cfg_.enableCharacter)
                    btns_.push_back({{m + topW + pad * 0.5f, row2y, topW * 0.78f, topH}, onFoot_ ? "ENTER" : "EXIT", B_CHAR_TOG, ST_HAND});
            }
            else
            {
                float r1x = cBtnX + topH + pad * 0.5f;
                btns_.push_back({applyHudSlot(HS_RESET,     {r1x, m, topW, topH}), "RESET", B_RESET, ST_DANGER});
                btns_.push_back({applyHudSlot(HS_RESET_POS, {r1x + topW + pad * 0.6f, m, topW * 0.85f, topH}), "R.POS", B_RESET_POS, ST_HAND});
                btns_.push_back({applyHudSlot(HS_CAM,     {m, row2y, topW, topH}), camLabel, B_CAM, ST_ACCENT});
                btns_.push_back({applyHudSlot(HS_CAM_CTR, {m + topW + pad * 0.6f, row2y, topW * 0.68f, topH}), "CTR", B_CAM_CTR, ST_ACCENT});
                btns_.push_back({applyHudSlot(HS_WIRE,    {m + topW * 1.68f + pad * 1.2f, row2y, topW, topH}), "WIRE", B_WIRE, ST_DEFAULT});
                if (!editHudMode_ && cfg_.enableCharacter)
                    btns_.push_back({{m + topW * 2.68f + pad * 1.8f, row2y, topW * 0.78f, topH}, onFoot_ ? "ENTER" : "EXIT", B_CHAR_TOG, ST_HAND});

                float r3x = m;
                if (!editHudMode_ && actors_.size() > 1)
                {
                    char carLbl[24];
                    std::snprintf(carLbl, sizeof(carLbl), "CAR %d/%zu", activeActor_ + 1, actors_.size());
                    btns_.push_back({{r3x, row3y, topW, topH}, carLbl, B_NEXT_CAR, ST_ACCENT});
                    r3x += topW + pad * 0.6f;
                }
                if (!editHudMode_)
                {
                    btns_.push_back({{r3x, row3y, topW * 0.78f, topH}, "+CAR", B_ADD_CAR, ST_ACCENT});
                    r3x += topW * 0.78f + pad * 0.6f;
                    btns_.push_back({{r3x, row3y, topW * 0.66f, topH}, "DEL", B_DEL_CAR, ST_DANGER});
                    r3x += topW * 0.66f + pad * 0.6f;
                }
                btns_.push_back({applyHudSlot(HS_CTRL, {r3x, row3y, topW * 0.78f, topH}), "CTRL", B_CTRL_TOG, ST_GEAR});
                r3x += topW * 0.78f + pad * 0.6f;
                btns_.push_back({applyHudSlot(HS_MAP,  {r3x, row3y, topW * 0.72f, topH}), "MAP", B_MAP_TOG, ST_ACCENT});
                r3x += topW * 0.72f + pad * 0.6f;
                if (editHudMode_ || (act && !act->sim.commandPairs().empty()))
                {
                    btns_.push_back({applyHudSlot(HS_CMD, {r3x, row3y, topW * 0.78f, topH}), "CMD", B_CMD_TOG, ST_HAND});
                    r3x += topW * 0.78f + pad * 0.6f;
                }
                if (!editHudMode_ && net_.state() == rornet::NetClient::ST_CONNECTED)
                {
                    btns_.push_back({{r3x, row3y, topW * 0.85f, topH}, "CHAT", B_CHAT_TOG, ST_ACCENT});
                }
            }
        }

        if (!editHudMode_) {
            btns_.erase(std::remove_if(btns_.begin(), btns_.end(), [&](const Btn& bt) {
                int sl = btnIdToHudSlot(bt.id);
                return sl >= 0 && isHudSlotHidden(sl);
            }), btns_.end());
        }
        if (editHudMode_)
        {
            float th = 26 * sc_, gap = 4 * sc_, tw = std::min(64.0f * sc_, (W_ - 2 * m - gap * 7) / 6.95f);
            float totW = tw * 6.95f + gap * 7;
            float tx = (W_ - totW) * 0.5f, ty = H_ * 0.52f;
            editHudBarY_ = ty;
            static const char* pNames[4] = {"PRESET: DEF", "PRESET: P1", "PRESET: P2", "PRESET: P3"};
            bool selHid = (editHudSel_ >= 0 && editHudSel_ < HS_COUNT && isHudSlotHidden(editHudSel_));
            btns_.push_back({{tx, ty, tw * 1.15f, th}, pNames[cfg_.hudPreset % 4], B_HUD_PRESET, ST_ACCENT});
            tx += tw * 1.15f + gap;
            btns_.push_back({{tx, ty, tw * 0.80f, th}, "SIZE -", B_HUD_SZ_M, ST_DEFAULT});
            tx += tw * 0.80f + gap;
            btns_.push_back({{tx, ty, tw * 0.80f, th}, "SIZE +", B_HUD_SZ_P, ST_DEFAULT});
            tx += tw * 0.80f + gap;
            btns_.push_back({{tx, ty, tw * 0.85f, th}, selHid ? "SHOW" : "HIDE", B_HUD_HIDE, selHid ? ST_GAS : ST_DANGER});
            tx += tw * 0.85f + gap;
            btns_.push_back({{tx, ty, tw * 0.85f, th}, "COLOR", B_HUD_COLOR, ST_HAND});
            tx += tw * 0.85f + gap;
            btns_.push_back({{tx, ty, tw * 0.70f, th}, "HEX", B_HUD_HEX, ST_GEAR});
            tx += tw * 0.70f + gap;
            btns_.push_back({{tx, ty, tw * 0.85f, th}, "RESET", B_HUD_RESET, ST_DANGER});
            tx += tw * 0.85f + gap;
            btns_.push_back({{tx, ty, tw * 0.95f, th}, "SAVE", B_HUD_DONE, ST_GAS});
        }
        else if (showCtrlPanel_ && act)
        {
            float py = row3y + topH + pad * 0.65f;
            float pw = topW * 1.48f, ph = topH * 0.90f, px = m;
            auto addCtrl = [&](const std::string& lbl, int bid, int stl) {
                if (py + ph > H_ - m - S - 10 * sc_) { py = row3y + topH + pad * 0.65f; px += pw + pad * 0.5f; }
                btns_.push_back({{px, py, pw, ph}, lbl, bid, stl});
                py += ph + pad * 0.45f;
            };
            if (act->sim.hasEngine())
            {
                addCtrl(act->sim.engineContact() ? "IGN: ON" : "IGN: OFF", B_ENG_IGN, act->sim.engineContact() ? ST_GAS : ST_DANGER);
                if (act->sim.engineContact() && !act->sim.engineRunning()) addCtrl("START", B_ENG_START, ST_HAND);
                addCtrl(gbMode == 0 ? "GB: AUTO" : (gbMode == 1 ? "GB: SEMI" : "GB: MAN"), B_GB_MODE, ST_ACCENT);
                if (act->sim.hasCruiseControl()) addCtrl(act->sim.cruiseActive() ? "CRUISE: ON" : "CRUISE: OFF", B_CRUISE, act->sim.cruiseActive() ? ST_GAS : ST_DEFAULT);
            }
            {
                int hl = act->sim.headlightMode(), bl = act->sim.blinkMode();
                addCtrl(hl == 0 ? "LIGHTS: OFF" : (hl == 1 ? "LIGHTS: LOW" : "LIGHTS: HI"), B_LIGHTS, hl > 0 ? ST_HAND : ST_DEFAULT);
                addCtrl(bl == 0 ? "BLINK: OFF" : (bl == 1 ? "BLINK: L" : (bl == 2 ? "BLINK: R" : "HAZARD")), B_BLINK, bl > 0 ? ST_HAND : ST_DEFAULT);
                addCtrl(act->sim.beacons() ? "BEACON: ON" : "BEACON: OFF", B_BEACON, act->sim.beacons() ? ST_HAND : ST_DEFAULT);
            }
            if (act->sim.hasWheelDiffs() || act->sim.hasAxleDiffs())
                addCtrl(std::string("DIFF: ") + act->sim.wheelDiffName(), B_DIFF_TOG, act->sim.anyDiffLocked() ? ST_HAND : ST_DEFAULT);
            if (act->sim.hasTransferCase())
            {
                addCtrl(act->sim.transferCaseName(), B_TCASE_4WD, ST_ACCENT);
                addCtrl("HI / LO", B_TCASE_LO, ST_DEFAULT);
            }
            if (act->sim.isAircraft()) {
                addCtrl(act->sim.aeroIgnition() ? "AERO IGN: ON" : "AERO IGN: OFF", B_AERO_IGN, act->sim.aeroIgnition() ? ST_GAS : ST_DANGER);
                char flLbl[24]; std::snprintf(flLbl, sizeof(flLbl), "FLAPS: %d", act->sim.controls.flap_step);
                addCtrl(flLbl, B_FLAPS, act->sim.controls.flap_step > 0 ? ST_ACCENT : ST_DEFAULT);
                addCtrl(act->airbrakeState > 0.1f ? "AIRBRK: ON" : "AIRBRK: OFF", B_AIRBRAKE, act->airbrakeState > 0.1f ? ST_HAND : ST_DEFAULT);
                addCtrl(act->sim.controls.reverser ? "REV THR: ON" : "REV THR: OFF", B_REVERSER, act->sim.controls.reverser ? ST_DANGER : ST_DEFAULT);
            }
            if (act->sim.hasHooks()) addCtrl("HOOK LOCK", B_LINK_HOOK, act->sim.anyLinkLocked() ? ST_GAS : ST_HAND);
            if (act->sim.hasTies())  addCtrl("TIE LOCK",  B_LINK_TIE,  act->sim.anyLinkLocked() ? ST_GAS : ST_HAND);
            if (act->sim.hasRopes()) addCtrl("ROPE LOCK", B_LINK_ROPE, act->sim.anyLinkLocked() ? ST_GAS : ST_HAND);
            const char* aiLbl = act->ai.mode == rorai::AI_LOOP ? "AI: LOOP" : (act->ai.mode == rorai::AI_CHASE ? "AI: CHASE" : "AI: OFF");
            addCtrl(aiLbl, B_AI_TOG, act->ai.mode != rorai::AI_OFF ? ST_GAS : ST_DEFAULT);
            addCtrl(recWaypoints_ ? "REC WP: ON" : "REC WP", B_WP_REC, recWaypoints_ ? ST_DANGER : ST_ACCENT);
            if (!waypoints_.empty()) addCtrl("CLR WP", B_WP_CLR, ST_DANGER);
            if (!terrain_.telepoints.empty()) addCtrl("TP / GARAGE", B_TP_NEXT, ST_ACCENT);
            addCtrl("SAVE STATE", B_SAVE_STATE, ST_ACCENT);
            addCtrl("LOAD STATE", B_LOAD_STATE, ST_HAND);
            addCtrl("DEL CAR", B_DEL_CAR, ST_DANGER);
            addCtrl("EDIT HUD", B_SET_HUD_EDIT, ST_ACCENT);
        }

        if (!editHudMode_ && showCmdPanel_ && act && !act->sim.commandPairs().empty())
        {
            const auto& pairs = act->sim.commandPairs();
            const int perPage = 4;
            int totalPages = ((int)pairs.size() + perPage - 1) / perPage;
            if (cmdPage_ >= totalPages) cmdPage_ = std::max(0, totalPages - 1);
            int start = cmdPage_ * perPage, end = std::min((int)pairs.size(), start + perPage);

            float cw = std::min(W_ * 0.40f, 225.0f * sc_), ch = topH * 0.88f, bsq = ch * 1.15f;
            float cx = W_ - m - cw, cy = row3y + (grabMode_ ? (topH * 1.85f) : 0.0f);
            for (int pi = start; pi < end; pi++)
            {
                const auto& cp = pairs[pi];
                float bx = cx + cw - bsq * 2 - pad * 0.4f;
                btns_.push_back({{bx, cy, bsq, ch}, "-", B_CMD_HOLD_BASE + cp.key1, ST_ACCENT});
                btns_.push_back({{bx + bsq + pad * 0.4f, cy, bsq, ch}, "+", B_CMD_HOLD_BASE + cp.key2, ST_ACCENT});
                cy += ch + pad * 0.45f;
            }
            if (totalPages > 1)
            {
                float pw2 = (cw - pad * 0.5f) * 0.5f;
                btns_.push_back({{cx, cy, pw2, ch * 0.85f}, "< PREV", B_CMD_PREV, ST_DEFAULT});
                btns_.push_back({{cx + pw2 + pad * 0.5f, cy, pw2, ch * 0.85f}, "NEXT >", B_CMD_NEXT, ST_DEFAULT});
            }
        }

        // Верхний правый блок
        float sq = topH;
        if (!editHudMode_)
        {
            btns_.push_back({{W_ - m - sq, m, sq, sq}, "+", B_ZOOMIN, ST_DEFAULT});
            btns_.push_back({{W_ - m - sq * 2 - pad * 0.5f, m, sq, sq}, "-", B_ZOOMOUT, ST_DEFAULT});
        }
        if ((!cfg_.radialHud && !topHudCollapsed_) || editHudMode_)
        {
            btns_.push_back({applyHudSlot(HS_SLOWMO, {grabMode_ ? (W_ - m - topW * 2.95f - pad * 1.2f) : (W_ - m - topW * 1.90f - pad * 0.6f), row2y, topW * 0.90f, topH}), (slowMoIdx_ >= 0 && slowMoIdx_ < 6) ? kSlowMoLabels[slowMoIdx_] : "SLOW", B_SLOWMO_TOG, (slowMoIdx_ >= 0) ? ST_GEAR : ST_DEFAULT});
            btns_.push_back({applyHudSlot(HS_GRAB, {W_ - m - topW, row2y, topW, topH}), "GRAB", B_GRAB, ST_HAND});
        }

        if (grabMode_)
        {
            btns_.push_back({{W_ - m - topW * 2 - pad * 0.6f, row2y, topW, topH}, "PIN", B_GRAB_PIN, ST_ACCENT});
            static const char* pwrNames[] = {"PWR x1", "PWR x3", "PWR x10"};
            btns_.push_back({{W_ - m - topW, row3y, topW, topH}, pwrNames[grabPwrIdx_ % 3], B_GRAB_PWR, ST_HAND});
            float holdY = row3y + topH + pad * 0.55f;
            btns_.push_back({{m, holdY, topW * 1.4f, topH * 1.25f}, "HOLD", B_GRAB_HOLD, ST_HAND});
        }
        if (act && !act->sim.pinned_grabs.empty())
        {
            float clrX = grabMode_ ? (W_ - m - topW * 2 - pad * 0.6f) : (W_ - m - topW);
            btns_.push_back({{clrX, row3y, topW, topH}, "UNPIN", B_GRAB_CLR, ST_DANGER});
        }
    }
    else
    {
        bool ru = cfg_.langRu;
        float bh = 36 * sc_;
        float tabY = 48 * sc_;
        float footerH = 68 * sc_;
        float listBottom = H_ - footerH;

        float rescanW = 112*sc_, langW = 54*sc_, timeW = 76*sc_;
        btns_.push_back({{W_-m-rescanW, 8*sc_, rescanW, 34*sc_}, TrStr(ru, "RESCAN", "ОБНОВИТЬ"), B_RESCAN, ST_DEFAULT});
        btns_.push_back({{W_-m-rescanW-6*sc_-langW, 8*sc_, langW, 34*sc_}, ru ? "RU" : "EN", B_SET_LANG, ST_GEAR});
        float lrx = W_-m-rescanW-6*sc_-langW-6*sc_-timeW;
        { int hh=(int)std::floor(cfg_.timeOfDayHours)%24, mm=(int)std::floor((cfg_.timeOfDayHours-std::floor(cfg_.timeOfDayHours))*60.f)%60;
          char tb[16]; std::snprintf(tb,sizeof(tb),"%02d:%02d",hh,mm); btns_.push_back({{lrx,8*sc_,timeW,34*sc_}, tb, B_MENU_TIME_TOG, showMenuTimeBar_?ST_HAND:ST_ACCENT}); }
        if (cfg_.showBgSwitchBtn) { float bgW = 46*sc_; lrx -= (6*sc_ + bgW); btns_.push_back({{lrx,8*sc_,bgW,34*sc_}, "BG", B_MENU_BG_NEXT, ST_DEFAULT}); }
        { auto ust = updater_.state();
          if (ust == upd::AppUpdater::ST_AVAILABLE || ust == upd::AppUpdater::ST_DOWNLOADING || ust == upd::AppUpdater::ST_READY) {
            std::string ul = (ust==upd::AppUpdater::ST_READY)?TrStr(ru,"INSTALL","УСТАН."):((ust==upd::AppUpdater::ST_DOWNLOADING)?TrStr(ru,"DL...","КАЧ..."):(TrStr(ru,"UPD ","ОБН ")+updater_.remoteVer()));
            float uw=120*sc_, ux=lrx-6*sc_-uw; btns_.push_back({{ux,8*sc_,uw,34*sc_}, fit(ul,uw-8*sc_,1.2f*sc_), B_UPD_ACTION, ust==upd::AppUpdater::ST_READY?ST_GAS:ST_HAND});
          } }
        if (showMenuTimeBar_) {
            float by = listBottom-44*sc_, bh2=34*sc_, g2=5*sc_, bw2=std::min(88.f*sc_, (W_-2*m-g2*5.f)/6.f), bx=m;
            btns_.push_back({{bx,by,bw2*0.75f,bh2},"-1h",B_TIME_M1H,ST_DEFAULT}); bx+=bw2*0.75f+g2;
            btns_.push_back({{bx,by,bw2*0.75f,bh2},"+1h",B_TIME_P1H,ST_DEFAULT}); bx+=bw2*0.75f+g2;
            btns_.push_back({{bx,by,bw2,bh2},TrStr(ru,"DAY","ДЕНЬ"),B_TIME_DAY,ST_ACCENT}); bx+=bw2+g2;
            btns_.push_back({{bx,by,bw2,bh2},TrStr(ru,"DUSK","ЗАКАТ"),B_TIME_DUSK,ST_HAND}); bx+=bw2+g2;
            btns_.push_back({{bx,by,bw2,bh2},TrStr(ru,"NIGHT","НОЧЬ"),B_TIME_NIGHT,ST_GEAR}); bx+=bw2+g2;
            char spb[20]; if (cfg_.timeSpeed<=0.1f) std::snprintf(spb,sizeof(spb),"SPD:0x"); else std::snprintf(spb,sizeof(spb),"SPD:%.0fx",cfg_.timeSpeed);
            btns_.push_back({{bx,by,std::max(bw2,W_-m-bx),bh2},spb,B_TIME_SPD,cfg_.timeSpeed>0.1f?ST_GAS:ST_DEFAULT});
        }

        if (!storageOk)
            btns_.push_back({{W_ - m - 180 * sc_, listBottom + 15 * sc_, 180 * sc_, 38 * sc_}, TrStr(ru, "MODS FOLDER", "ПАПКА МОДОВ"), B_PERM, ST_HAND});

        float resumeW = !actors_.empty() ? 118 * sc_ : 0.0f;
        float tabsAvail = W_ - 2 * m - (resumeW > 0.0f ? (resumeW + 8 * sc_) : 0.0f);
        float gap = 6 * sc_;
        float tabW = std::min(128 * sc_, std::max(54 * sc_, (tabsAvail - gap * 4.0f) / 5.0f));
        btns_.push_back({{m, tabY, tabW, bh}, TrStr(ru, "VEHICLES", "МАШИНЫ"), B_TAB_VEH, ST_ACCENT});
        btns_.push_back({{m + (tabW + gap), tabY, tabW, bh}, TrStr(ru, "MAPS", "КАРТЫ"), B_TAB_MAPS, ST_ACCENT});
        btns_.push_back({{m + (tabW + gap) * 2, tabY, tabW, bh}, TrStr(ru, "MULTI", "СЕТЬ"), B_TAB_MULTI, net_.state() == rornet::NetClient::ST_CONNECTED ? ST_GAS : ST_ACCENT});
        btns_.push_back({{m + (tabW + gap) * 3, tabY, tabW, bh}, TrStr(ru, "REPO", "РЕПО"), B_TAB_REPO, ST_ACCENT});
        btns_.push_back({{m + (tabW + gap) * 4, tabY, tabW, bh}, TrStr(ru, "SETTINGS", "НАСТРОЙКИ"), B_TAB_SET, ST_ACCENT});
        if (resumeW > 0.0f)
            btns_.push_back({{W_ - m - resumeW, tabY, resumeW, bh}, TrStr(ru, "RESUME", "В ИГРУ"), B_RESUME_DRV, ST_GAS});

        float rowY = 98 * sc_;
        if (menuTab_ == TAB_VEHICLES)
        {
            const char* smLbl = spawnMode_ == SP_REPLACE
                ? (ru ? "РЕЖИМ: ЗАМЕНА" : "MODE: REPLACE")
                : (spawnMode_ == SP_ADD ? (ru ? "РЕЖИМ: + МАШИНА" : "MODE: + ADD CAR")
                : (spawnMode_ == SP_AI_LOOP ? (ru ? "РЕЖИМ: + ИИ КРУГ" : "MODE: + AI LOOP")
                                            : (ru ? "РЕЖИМ: + ИИ ПОГОНЯ" : "MODE: + AI CHASE")));
            btns_.push_back({{m, rowY, 182 * sc_, 34 * sc_}, smLbl, B_SPAWN_MODE, ST_ACCENT});
            const char* spPosLbl = spawnAtHere_ ? (ru ? "МЕСТО: ЗДЕСЬ" : "POS: HERE") : (ru ? "МЕСТО: СПАВН" : "POS: SPAWN");
            btns_.push_back({{m + 188 * sc_, rowY, 132 * sc_, 34 * sc_}, spPosLbl, B_SPAWN_HERE, spawnAtHere_ ? ST_GAS : ST_DEFAULT});
            if (!actors_.empty()) {
                btns_.push_back({{m + 326 * sc_, rowY, 108 * sc_, 34 * sc_}, TrStr(ru, "CLEAR CARS", "ОЧИСТИТЬ"), B_CLEAR_CARS, ST_DANGER});
                btns_.push_back({{m + 440 * sc_, rowY, 92 * sc_, 34 * sc_}, TrStr(ru, "DEL CAR", "УДАЛ. 1"), B_DEL_CAR, ST_HAND});
            }
            float listTop = 140 * sc_, rowH = 52 * sc_;
            float sw = std::min(210 * sc_, W_ * 0.34f);
            if (tuneVehIdx_ >= 0 && tuneVehIdx_ < (int)scan_.entries.size())
            {
                float pm = 24.0f * sc_;
                float pw = std::min(560.0f * sc_, W_ - 2 * pm), ph = std::min(380.0f * sc_, H_ - 2 * pm);
                float px = (W_ - pw) * 0.5f, py = (H_ - ph) * 0.5f;
                const auto& me = scan_.entries[tuneVehIdx_];
                const auto& tc = vehTuneCfg_[tuneVehIdx_];
                btns_.push_back({{px + pw - 92 * sc_, py + 8 * sc_, 80 * sc_, 30 * sc_}, "X", B_TUNE_CLOSE, ST_DANGER});
                float ry = py + 52 * sc_;
                if (!me.sectionConfigs.empty())
                {
                    std::string sv = (tc.secIdx >= 0 && tc.secIdx < (int)me.sectionConfigs.size()) ? me.sectionConfigs[tc.secIdx] : TrStr(ru, "Auto", "Авто");
                    btns_.push_back({{px + 185 * sc_, ry, pw - 200 * sc_, 30 * sc_}, fit(sv, pw - 210 * sc_, 1.25f * sc_), B_TUNE_SEC, ST_ACCENT});
                    ry += 38 * sc_;
                }
                if (!me.skinIndices.empty())
                {
                    int csk = (tuneVehIdx_ < (int)selSkinPerEntry_.size()) ? selSkinPerEntry_[tuneVehIdx_] : -1;
                    std::string sv = (csk >= 0 && csk < (int)scan_.skins.size()) ? scan_.skins[csk].name : TrStr(ru, "Default", "Стандарт");
                    btns_.push_back({{px + 185 * sc_, ry, pw - 200 * sc_, 30 * sc_}, fit(sv, pw - 210 * sc_, 1.25f * sc_), B_TUNE_SKIN, ST_ACCENT});
                    ry += 38 * sc_;
                }
                if (!me.tuneupIndices.empty())
                {
                    std::string sv = (tc.tuneIdx >= 0 && tc.tuneIdx < (int)scan_.tuneups.size()) ? scan_.tuneups[tc.tuneIdx].name : TrStr(ru, "None", "Нет");
                    btns_.push_back({{px + 185 * sc_, ry, pw - 200 * sc_, 30 * sc_}, fit(sv, pw - 210 * sc_, 1.25f * sc_), B_TUNE_TU, ST_ACCENT});
                    ry += 38 * sc_;
                }
                if (!me.addonIndices.empty())
                {
                    ry += 24 * sc_;
                    for (size_t k = 0; k < me.addonIndices.size() && k < 8; k++)
                    {
                        if (ry + 30 * sc_ > py + ph - 48 * sc_) break;
                        int ai = me.addonIndices[k];
                        bool on = std::find(tc.addonIdxs.begin(), tc.addonIdxs.end(), ai) != tc.addonIdxs.end();
                        std::string al = (on ? "[+] " : "[ ] ") + scan_.addons[ai].name;
                        btns_.push_back({{px + 16 * sc_, ry, pw - 32 * sc_, 28 * sc_}, fit(al, pw - 44 * sc_, 1.2f * sc_), B_TUNE_ADDON_BASE + (int)k, on ? ST_GAS : ST_DEFAULT});
                        ry += 32 * sc_;
                    }
                }
                btns_.push_back({{px + pw - 160 * sc_, py + ph - 44 * sc_, 146 * sc_, 34 * sc_}, TrStr(ru, "SPAWN", "ЗАПУСТИТЬ"), B_TUNE_SPAWN, ST_GAS});
            }
            else for (size_t i = 0; i < scan_.entries.size(); i++)
            {
                const auto& me = scan_.entries[i];
                bool hasTune = !me.sectionConfigs.empty() || !me.addonIndices.empty() || !me.tuneupIndices.empty();
                float y = listTop + rowH * (float)i - scroll_;
                if (y < listTop - 1.0f || y + rowH - 4 * sc_ > listBottom + 1.0f) continue;
                float rxCur = W_ - m - 8 * sc_;
                if (hasTune)
                {
                    float tw2 = 82 * sc_;
                    rxCur -= tw2;
                    btns_.push_back({{rxCur, y + 6 * sc_, tw2, rowH - 16 * sc_}, TrStr(ru, "TUNE", "ТЮНИНГ"), B_VEH_TUNE_BASE + (int)i, ST_GEAR});
                    rxCur -= 6 * sc_;
                }
                if (me.skinIndices.empty()) continue;
                int curSk = (i < selSkinPerEntry_.size()) ? selSkinPerEntry_[i] : -1;
                std::string skLbl = (curSk >= 0 && curSk < (int)scan_.skins.size())
                    ? ((ru ? "СКИН: " : "SKIN: ") + scan_.skins[curSk].name)
                    : ((ru ? "СКИН: Стандарт (" : "SKIN: Default (") + std::to_string(scan_.entries[i].skinIndices.size()) + ")");
                btns_.push_back({{rxCur - sw, y + 6 * sc_, sw, rowH - 16 * sc_},
                                 fit(skLbl, sw - 10 * sc_, 1.25f * sc_), B_VEH_SKIN_BASE + (int)i,
                                 curSk >= 0 ? ST_GAS : ST_ACCENT});
            }
        }
        else if (menuTab_ == TAB_REPO)
        {
            if (repo_.inDetail())
            {
                btns_.push_back({{m, rowY, 96 * sc_, 34 * sc_}, TrStr(ru, "< BACK", "< НАЗАД"), B_REPO_BACK, ST_DEFAULT});
                float listTop = 140 * sc_, fy = listTop + 110 * sc_;
                for (size_t fi = 0; fi < repo_.files_.size() && fi < 6; fi++)
                {
                    if (fy + 38 * sc_ > listBottom) break;
                    const auto& rf = repo_.files_[fi];
                    std::string actLbl = repo_.downloading() ? TrStr(ru, "BUSY", "ЗАНЯТ")
                        : (rf.installed ? TrStr(ru, "REINSTALL", "ПЕРЕУСТ.") : TrStr(ru, "INSTALL", "СКАЧАТЬ"));
                    btns_.push_back({{W_ - m - 128 * sc_, fy, 120 * sc_, 32 * sc_},
                                     actLbl, B_REPO_DL_BASE + (int)fi, rf.installed ? ST_ACCENT : ST_GAS});
                    fy += 42 * sc_;
                }
            }
            else
            {
                float x0 = m;
                float catW = 148 * sc_, srtW = 112 * sc_, refW = 100 * sc_;
                btns_.push_back({{x0, rowY, catW, 34 * sc_}, fit(repo_.categoryLabel(), catW - 10 * sc_, 1.3f * sc_), B_REPO_CAT, ST_ACCENT});
                x0 += catW + 6 * sc_;
                btns_.push_back({{x0, rowY, srtW, 34 * sc_}, repo_.sortLabel(), B_REPO_SORT, ST_DEFAULT});
                x0 += srtW + 6 * sc_;
                float srchW = std::max(100 * sc_, W_ - m - refW - 6 * sc_ - x0 - (repo_.search_.empty() ? 0.0f : 38 * sc_));
                repoSearchRect_ = {x0, rowY, srchW, 34 * sc_};
                std::string srLbl = repo_.search_.empty() ? TrStr(ru, "SEARCH...", "ПОИСК...") : ("Q: " + repo_.search_);
                btns_.push_back({repoSearchRect_, fit(srLbl, srchW - 10 * sc_, 1.3f * sc_), B_REPO_SRCH, repo_.search_.empty() ? ST_DEFAULT : ST_ACCENT});
                x0 += srchW + 6 * sc_;
                if (!repo_.search_.empty())
                {
                    btns_.push_back({{x0, rowY, 32 * sc_, 34 * sc_}, "X", B_REPO_CLR, ST_DANGER});
                    x0 += 38 * sc_;
                }
                btns_.push_back({{W_ - m - refW, rowY, refW, 34 * sc_}, TrStr(ru, "REFRESH", "ОБНОВ."), B_REPO_REF, ST_GEAR});
            }
        }
        else if (menuTab_ == TAB_MULTI)
        {
            float sbW = 102 * sc_;
            btns_.push_back({{m, rowY, sbW, 34 * sc_}, TrStr(ru, "SERVERS", "СЕРВЕРЫ"), B_MP_SUB_SRV, mpSubTab_ == 0 ? ST_GEAR : ST_DEFAULT});
            btns_.push_back({{m + sbW + 6 * sc_, rowY, sbW, 34 * sc_}, TrStr(ru, "DIRECT", "ПРЯМОЕ"), B_MP_SUB_DIR, mpSubTab_ == 1 ? ST_GEAR : ST_DEFAULT});
            btns_.push_back({{m + (sbW + 6 * sc_) * 2, rowY, sbW, 34 * sc_}, TrStr(ru, "PROFILE", "ПРОФИЛЬ"), B_MP_SUB_PROF, mpSubTab_ == 2 ? ST_GEAR : ST_DEFAULT});
            if (net_.state() != rornet::NetClient::ST_OFFLINE)
                btns_.push_back({{W_ - m - 130 * sc_, rowY, 130 * sc_, 34 * sc_}, TrStr(ru, "DISCONNECT", "ОТКЛЮЧ."), B_MP_DISC, ST_DANGER});
            else if (mpSubTab_ == 0)
                btns_.push_back({{W_ - m - 108 * sc_, rowY, 108 * sc_, 34 * sc_}, TrStr(ru, "REFRESH", "ОБНОВ."), B_MP_REF, ST_ACCENT});

            float listTop = 140 * sc_;
            if (mpSubTab_ == 1)
            {
                float rw = 160 * sc_, rh = 30 * sc_, rx = W_ - m - rw - 10 * sc_;
                btns_.push_back({{rx, listTop + 2 * sc_, rw, rh}, TrStr(ru, "EDIT HOST", "ХОСТ"), B_MP_ED_HOST, ST_ACCENT});
                btns_.push_back({{rx, listTop + 40 * sc_, rw, rh}, TrStr(ru, "EDIT PORT", "ПОРТ"), B_MP_ED_PORT, ST_ACCENT});
                btns_.push_back({{rx, listTop + 78 * sc_, rw, rh}, TrStr(ru, "EDIT PASS", "ПАРОЛЬ"), B_MP_ED_PASS, ST_ACCENT});
                if (net_.state() == rornet::NetClient::ST_OFFLINE)
                    btns_.push_back({{m, listTop + 120 * sc_, 165 * sc_, 36 * sc_}, TrStr(ru, "JOIN SERVER", "ПОДКЛЮЧИТЬСЯ"), B_MP_JOIN, ST_GAS});
            }
            else if (mpSubTab_ == 2)
            {
                float rw = 160 * sc_, rh = 30 * sc_, rx = W_ - m - rw - 10 * sc_;
                btns_.push_back({{rx, listTop + 2 * sc_, rw, rh}, TrStr(ru, "EDIT NICK", "НИК"), B_MP_ED_USER, ST_ACCENT});
                btns_.push_back({{rx, listTop + 40 * sc_, rw, rh}, TrStr(ru, "EDIT TOKEN", "ТОКЕН"), B_MP_ED_TOK, ST_ACCENT});
                btns_.push_back({{rx, listTop + 78 * sc_, rw, rh}, cfg_.mpCollisions ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF"), B_MP_COL, ST_ACCENT});
            }
        }
        else if (menuTab_ == TAB_SETTINGS)
        {
            float listTop = 98 * sc_, rowH = 34 * sc_;
            if (showBindsMenu_)
            {
                btns_.push_back({{m, listTop, 96 * sc_, 32 * sc_}, TrStr(ru, "< BACK", "< НАЗАД"), B_BIND_BACK, ST_DEFAULT});
                btns_.push_back({{W_ - m - 140 * sc_, listTop, 140 * sc_, 32 * sc_}, TrStr(ru, "DEFAULTS", "СБРОС"), B_BIND_DEF, ST_DANGER});
                float bTop = listTop + 38 * sc_;
                float maxScroll = std::max(0.0f, (float)KA_COUNT * rowH - std::max(1.0f, listBottom - bTop));
                scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
                float kw = 110 * sc_, kh = 26 * sc_;
                for (int i = 0; i < KA_COUNT; i++)
                {
                    float y = bTop + (float)i * rowH - scroll_;
                    if (y < bTop - 1.0f || y + (rowH - 4 * sc_) > listBottom + 1.0f) continue;
                    bool cap = (captureBindIdx_ == i);
                    btns_.push_back({{W_ - m - kw - 12 * sc_, y + 2.0f * sc_, kw, kh},
                                     cap ? "..." : KeyCodeName(cfg_.keyBinds[i]), B_BIND_ROW_BASE + i, cap ? ST_HAND : ST_ACCENT});
                }
            }
            else if (showGfxMenu_)
            {
                btns_.push_back({{m, listTop, 110*sc_, 32*sc_}, TrStr(ru,"< BACK","< НАЗАД"), B_GFX_BACK, ST_DEFAULT});
                float gTop = listTop + 38*sc_, maxScroll = std::max(0.f, 17.f*rowH - std::max(1.f, listBottom - gTop));
                scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.f), maxScroll);
                float bw = 44*sc_, bh2 = 25*sc_, rx = W_ - m - bw*2 - 12*sc_;
                auto addGP = [&](int i, int idM, int idP) { float y=gTop+i*rowH-scroll_; if (y<gTop-1 || y+(rowH-4*sc_)>listBottom+1) return; btns_.push_back({{rx,y+2.5f*sc_,bw,bh2},"-",idM,ST_DEFAULT}); btns_.push_back({{rx+bw+8*sc_,y+2.5f*sc_,bw,bh2},"+",idP,ST_DEFAULT}); };
                auto addGT = [&](int i, int id, const std::string& l) { float y=gTop+i*rowH-scroll_; if (y<gTop-1 || y+(rowH-4*sc_)>listBottom+1) return; btns_.push_back({{rx,y+2.5f*sc_,bw*2+8*sc_,bh2},l,id,ST_ACCENT}); };
                static const char *pE[5]={"LOW","MED","HIGH","ULTRA","CUSTOM"}, *pR[5]={"НИЗК.","СРЕД.","ВЫСОК.","УЛЬТРА","СВОЙ"}, *dE[5]={"LOW","MED","HIGH","MAX","ULTRA"}, *dR[5]={"НИЗК.","СРЕД.","ВЫС.","МАКС.","УЛЬТРА"};
                addGT(0, B_GFX_PRESET, ru ? pR[std::min(4,std::max(0,cfg_.gfxPreset))] : pE[std::min(4,std::max(0,cfg_.gfxPreset))]);
                addGT(1, B_GFX_SCALE, std::to_string(cfg_.renderScalePct)+"%"); addGP(2, B_SET_FPS_M, B_SET_FPS_P);
                addGT(3, B_GFX_DIST, ru ? dR[std::min(4,std::max(0,cfg_.gfxDistMode))] : dE[std::min(4,std::max(0,cfg_.gfxDistMode))]);
                addGT(4, B_GFX_SPLAT, cfg_.gfxSplat?(ru?"ВЫСОК.":"HIGH"):(ru?"БЫСТР.":"FAST"));
                addGT(5, B_GFX_LIGHTS, cfg_.gfxLights?(ru?"ВКЛ":"ON"):(ru?"ВЫКЛ":"OFF"));
                addGT(6, B_GFX_PART, cfg_.gfxParticles?(ru?"ВКЛ":"ON"):(ru?"ВЫКЛ":"OFF"));
                addGT(7, B_GFX_MIRROR, cfg_.gfxMirrors?(ru?"ВКЛ":"ON"):(ru?"ВЫКЛ":"OFF"));
                addGT(15, B_GFX_MIRROR3, cfg_.gfxMirrors3rd?(ru?"ВКЛ":"ON"):(ru?"ВЫКЛ":"OFF"));
                addGT(8, B_GFX_REFL, cfg_.gfxReflections?(ru?"ВКЛ":"ON"):(ru?"ВЫКЛ":"OFF"));
                addGT(9, B_GFX_SHADOW, cfg_.gfxShadows?(ru?"ВКЛ":"ON"):(ru?"ВЫКЛ":"OFF"));
                addGP(10, B_SET_FOV_M, B_SET_FOV_P);
                addGT(11, B_SET_TOD, cfg_.timeOfDay==0?(ru?"ДЕНЬ":"DAY"):(cfg_.timeOfDay==1?(ru?"ЗАКАТ":"DUSK"):(ru?"НОЧЬ":"NIGHT")));
                addGP(12, B_TIME_SPD_M, B_TIME_SPD_P);
                addGT(16, B_TIME_IN_MENU, cfg_.timeInMenu ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF"));
                int slIdx = std::max(0, std::min(5, cfg_.gfxSkidLimitIdx));
                addGT(13, B_GFX_SKID, slIdx == 0 ? (ru ? "ВЫКЛ" : "OFF") : kSkidLimLbl[slIdx]);
                addGT(14, B_GFX_SKID_CLR, ru ? "ОЧИСТИТЬ" : "CLEAR");
            }
            else if (showColorMenu_)
            {
                btns_.push_back({{m, listTop, 110*sc_, 32*sc_}, TrStr(ru,"< BACK","< НАЗАД"), B_COL_BACK, ST_DEFAULT});
                btns_.push_back({{W_ - m - 110*sc_, listTop, 110*sc_, 32*sc_}, TrStr(ru,"RESET","СБРОС"), B_COL_RESET, ST_DANGER});
                float cTop = listTop + 38*sc_, maxScroll = std::max(0.f, 13.f*rowH + 74*sc_ - std::max(1.f, listBottom - cTop));
                scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.f), maxScroll);
                float swW = 72*sc_, hxW = 54*sc_, bh2 = 25*sc_, rx = W_ - m - swW - hxW - 14*sc_;
                auto addCTog = [&](int i, int id, const std::string& l, int stl) {
                    float y = cTop + i*rowH - scroll_;
                    if (y < cTop - 1 || y + (rowH - 4*sc_) > listBottom + 1) return;
                    btns_.push_back({{rx, y + 2.5f*sc_, swW + hxW + 6*sc_, bh2}, l, id, stl});
                };
                auto addCPair = [&](int i, int idSw, const std::string& lSw, int idHx, const std::string& lHx, int stl) {
                    float y = cTop + i*rowH - scroll_;
                    if (y < cTop - 1 || y + (rowH - 4*sc_) > listBottom + 1) return;
                    btns_.push_back({{rx, y + 2.5f*sc_, swW, bh2}, lSw, idSw, stl});
                    btns_.push_back({{rx + swW + 6*sc_, y + 2.5f*sc_, hxW, bh2}, lHx, idHx, stl});
                };
                addCTog(0, B_COL_THEME, BtnThemeName(cfg_.btnTheme, ru), ST_ACCENT);
                for (int st = 0; st < 7; st++) {
                    int ci = (cfg_.btnTheme == 7) ? cfg_.styleColors[st] : kThemeStyleMap[std::max(0, std::min(6, cfg_.btnTheme))][st];
                    std::string sLbl = (cfg_.btnTheme == 7 && (cfg_.styleHex[st] & 0x01000000u)) ? "HEX" : (ru ? kBtnSwatches[ci].ru : kBtnSwatches[ci].en);
                    std::string hLbl = (cfg_.btnTheme == 7 && (cfg_.styleHex[st] & 0x01000000u)) ? FormatHexColor(cfg_.styleHex[st]) : "HEX";
                    addCPair(1 + st, B_COL_ST_BASE + st, sLbl, B_COL_HEX_BASE + st, hLbl, st);
                }
                std::string tSw = (cfg_.textHex & 0x01000000u) ? "HEX" : BtnTextColName(cfg_.btnTextColor, ru);
                std::string tHx = (cfg_.textHex & 0x01000000u) ? FormatHexColor(cfg_.textHex) : "HEX";
                addCPair(8, B_COL_TEXT, tSw, B_COL_TEXT_HEX, tHx, ST_DEFAULT);
                addCTog(9, B_SET_BTN_STYLE, BtnVisualStyleName(cfg_.btnVisualStyle, ru), ST_ACCENT);
                addCTog(10, B_SET_BTN_ICON, BtnIconPackName(cfg_.btnIconPack, ru), ST_ACCENT);
                addCTog(11, B_SET_BTN_BOX, BtnIconBoxName(cfg_.btnIconBoxMode, ru), ST_ACCENT);
                addCTog(12, B_SET_BTN_LABELS, cfg_.btnIconLabels ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF"), ST_ACCENT);
            }
            else if (showSlowMoMenu_)
            {
                btns_.push_back({{m, listTop, 110*sc_, 32*sc_}, TrStr(ru,"< BACK","< НАЗАД"), B_SM_BACK, ST_DEFAULT});
                float sTop = listTop + 38*sc_, maxScroll = std::max(0.f, 8.f*rowH - std::max(1.f, listBottom - sTop));
                scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.f), maxScroll);
                float bw2 = 128*sc_, bh2 = 25*sc_, rx = W_ - m - bw2 - 12*sc_;
                auto addST = [&](int i, int id, const std::string& l, int stl) {
                    float y = sTop + i*rowH - scroll_;
                    if (y < sTop - 1 || y + (rowH - 4*sc_) > listBottom + 1) return;
                    btns_.push_back({{rx, y + 2.5f*sc_, bw2, bh2}, l, id, stl});
                };
                addST(0, B_SM_MODE, cfg_.slowMoCycle ? (ru ? "ЧЕРЕДОВАНИЕ" : "CYCLE") : (ru ? "ОДИН РЕЖИМ" : "SINGLE"), ST_ACCENT);
                addST(1, B_SM_SINGLE, kSlowMoLabels[std::max(0, std::min(5, cfg_.slowMoSingleIdx))], ST_GEAR);
                for (int i = 0; i < 6; i++) {
                    bool on = (cfg_.slowMoMask & (1 << i)) != 0;
                    addST(2 + i, B_SM_BIT_BASE + i, on ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF"), on ? ST_GAS : ST_DEFAULT);
                }
            }
            else
            {
                bool split = cfg_.splitSettings;
                int cat = std::max(0, std::min(5, settingsCat_));
                float catW = split ? std::max(118.0f * sc_, std::min(194.0f * sc_, (W_ - 2 * m) * 0.27f)) : 0.0f;
                float panelX = split ? (m + catW + 10.0f * sc_) : m;
                float panelW = W_ - m - panelX;
                float topY = split ? (listTop + 28.0f * sc_) : listTop;

                if (split)
                {
                    float cBtnH = std::max(26.0f * sc_, std::min(36.0f * sc_, (listBottom - listTop - 52.0f * sc_) / 6.45f));
                    float cGap = 4.0f * sc_;
                    for (int c = 0; c < 6; c++)
                    {
                        float cy = listTop + (float)c * (cBtnH + cGap);
                        btns_.push_back({{m, cy, catW, cBtnH}, SettingsCatName(c, ru), B_SET_CAT_BASE + c, (cat == c) ? ST_ACCENT : ST_DEFAULT});
                    }
                    btns_.push_back({{m, listBottom - 32.0f * sc_, catW, 30.0f * sc_}, ru ? "= СПИСОК" : "= LIST", B_SET_SPLIT_SET, ST_GEAR});
                }

                std::vector<int> items = buildSettingsOrder(split, cat);
                bool hasPreview = (!split || cat == 1);
                bool hasLicense = (!split || cat == 5);
                float extraH = (hasPreview ? 62.0f * sc_ : 0.0f) + (hasLicense ? 28.0f * sc_ : 0.0f);
                float maxScroll = std::max(0.0f, ((float)items.size() * rowH + extraH) - std::max(1.0f, listBottom - topY));
                scrollMax_ = maxScroll;
                scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);

                float bw = std::min(44.0f * sc_, std::max(34.0f * sc_, panelW * 0.135f));
                float bh2 = 25.0f * sc_;
                float rx = panelX + panelW - bw * 2.0f - 10.0f * sc_;

                auto addPair = [&](int pos, int idM, int idP) {
                    float y = topY + (float)pos * rowH - scroll_;
                    if (y < topY - 1.0f || y + (rowH - 4 * sc_) > listBottom + 1.0f) return;
                    btns_.push_back({{rx, y + 2.5f * sc_, bw, bh2}, "-", idM, ST_DEFAULT});
                    btns_.push_back({{rx + bw + 6 * sc_, y + 2.5f * sc_, bw, bh2}, "+", idP, ST_DEFAULT});
                };
                auto addToggle = [&](int pos, int id, const char* lbl, int stl = ST_ACCENT) {
                    float y = topY + (float)pos * rowH - scroll_;
                    if (y < topY - 1.0f || y + (rowH - 4 * sc_) > listBottom + 1.0f) return;
                    btns_.push_back({{rx, y + 2.5f * sc_, bw * 2 + 6 * sc_, bh2}, lbl, id, stl});
                };

                for (size_t pos = 0; pos < items.size(); pos++)
                {
                    int it = items[pos];
                    int pi = (int)pos;
                    switch (it)
                    {
                    case 0:  addToggle(pi, B_SET_SOUND, cfg_.enableSound ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "MUTED")); break;
                    case 1:  { char b[16]; std::snprintf(b, sizeof(b), "%d%%", cfg_.engineVolPct); addToggle(pi, B_SET_ENGINE_VOL, cfg_.engineVolPct <= 0 ? (ru ? "ВЫКЛ" : "OFF") : b); } break;
                    case 2:  { char b[16]; std::snprintf(b, sizeof(b), "%d%%", cfg_.impactVolPct); addToggle(pi, B_SET_IMPACT_VOL, cfg_.impactVolPct <= 0 ? (ru ? "ВЫКЛ" : "OFF") : b); } break;
                    case 3:  addToggle(pi, B_SET_MENUMUSIC, cfg_.menuMusic ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 4:  addToggle(pi, B_SET_GFX, ru ? "ОТКРЫТЬ" : "OPEN"); break;
                    case 5:  addToggle(pi, B_SET_LANG, ru ? "РУССКИЙ" : "ENGLISH"); break;
                    case 6:  addToggle(pi, B_SET_DASH, cfg_.dashMode == 0 ? (ru ? "ТЕКСТ" : "COMPACT") : (cfg_.dashMode == 1 ? (ru ? "ПРИБОРКА" : "ANALOG") : (ru ? "КОМБО" : "COMBO"))); break;
                    case 7:  addToggle(pi, B_SET_RADIAL, cfg_.radialHud ? (ru ? "РАДИАЛ" : "RADIAL") : (ru ? "КЛАССИКА" : "CLASSIC")); break;
                    case 8:  addPair(pi, B_SET_SZ_M, B_SET_SZ_P); break;
                    case 9:  addPair(pi, B_SET_OP_M, B_SET_OP_P); break;
                    case 10: addToggle(pi, B_SET_THEME, ru ? "ЦВЕТА" : "COLORS"); break;
                    case 11: addToggle(pi, B_SET_HUD_EDIT, ru ? "ИЗМЕНИТЬ" : "CUSTOMIZE"); break;
                    case 12: addToggle(pi, B_SET_BGBTN, cfg_.showBgSwitchBtn ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 13: { const char* bmL = (cfg_.menuBgMode==1) ? (ru?"СВОИ":"CUSTOM") : ((cfg_.menuBgMode==2) ? (ru?"ВСЕ":"ALL") : (ru?"ОФИЦ.":"ORIG")); addToggle(pi, B_SET_BGMODE, bmL); } break;
                    case 14: { static const char *fR[4] = {"ВЫКЛ", "FPS", "FPS+SLOW", "ВСЕ"}, *fE[4] = {"OFF", "FPS", "FPS+SLOW", "ALL"}; addToggle(pi, B_SET_DBGHUD, ru ? fR[cfg_.hudFpsMode & 3] : fE[cfg_.hudFpsMode & 3]); } break;
                    case 15: addToggle(pi, B_SET_DBGBEAMS, cfg_.showHudBeams ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 16: addToggle(pi, B_SET_STEER, cfg_.steerMode == 0 ? (ru ? "ПЛАВН." : "DIRECT") : (cfg_.steerMode == 1 ? "ROR SPD" : "PHYS FFB")); break;
                    case 17: addToggle(pi, B_SET_AUTOGEAR, cfg_.classicAutoGear ? (ru ? "1 КНОПКА" : "1-BTN") : "+ / -"); break;
                    case 18: addToggle(pi, B_SET_KBD, cfg_.enableKeyboard ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 19: addToggle(pi, B_SET_BINDS, ru ? "НАСТРОИТЬ" : "VIEW / EDIT"); break;
                    case 20: addToggle(pi, B_SET_CHAR, cfg_.enableCharacter ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 21: addToggle(pi, B_SET_CAM_MODE, cfg_.originalCam ? "ROR ORIG" : "CHASE"); break;
                    case 22: addToggle(pi, B_SET_INV_X, cfg_.camInvertX ? (ru ? "ИНВ." : "INVERT") : (ru ? "ОБЫЧН." : "NORMAL")); break;
                    case 23: addToggle(pi, B_SET_INV_Y, cfg_.camInvertY ? (ru ? "ИНВ." : "INVERT") : (ru ? "ОБЫЧН." : "NORMAL")); break;
                    case 24: addToggle(pi, B_SET_ENG_SPAWN, cfg_.spawnEngineOn ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 25: addToggle(pi, B_SET_DRAG, cfg_.rorDrag ? "ROR" : "AREA"); break;
                    case 26: addToggle(pi, B_SET_SLOWMO, cfg_.autoSlowMo ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 27: { int cnt = 0; for (int i = 0; i < 6; i++) if (cfg_.slowMoMask & (1 << i)) cnt++; std::string smVal = cfg_.slowMoCycle ? ((ru ? "ЦИКЛ (" : "CYCLE (") + std::to_string(cnt) + ")") : kSlowMoLabels[std::max(0, std::min(5, cfg_.slowMoSingleIdx))]; addToggle(pi, B_SLOWMO_MENU, smVal.c_str()); } break;
                    case 28: addToggle(pi, B_SET_OBS, cfg_.enableCourse ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 29: addToggle(pi, B_SET_RACE_PENALTY, cfg_.raceResetPenalty ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 30: addToggle(pi, B_SET_REPODIR, cfg_.repoUseModsDir ? (ru ? "ПАПКА" : "MODS") : (ru ? "КЭШ" : "CACHE")); break;
                    case 31: addToggle(pi, B_PICK_SAF, ru ? "ВЫБРАТЬ" : "SELECT"); break;
                    case 32: addToggle(pi, B_SET_AUTOUPD, cfg_.autoUpdate ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 33: addToggle(pi, B_SET_UPD_NOW, updater_.state() == upd::AppUpdater::ST_READY ? (ru ? "УСТАН." : "INSTALL") : (updater_.state() == upd::AppUpdater::ST_AVAILABLE ? (ru ? "СКАЧАТЬ" : "DOWNLOAD") : ((updater_.state() == upd::AppUpdater::ST_CHECKING || updater_.state() == upd::AppUpdater::ST_DOWNLOADING) ? "..." : (ru ? "ПРОВЕРИТЬ" : "CHECK")))); break;
                    case 34: addToggle(pi, B_OPEN_GITHUB, "PORT"); break;
                    case 35: addToggle(pi, B_OPEN_ORIG_GITHUB, "ORIG"); break;
                    case 36: addToggle(pi, B_SET_DBGPROF, cfg_.showHudProf ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 37: addToggle(pi, B_SET_STEER_PRESET, SteerPresetName(cfg_.steerPreset, ru), cfg_.steerPreset == 0 ? ST_GEAR : ST_ACCENT); break;
                    case 38: addPair(pi, B_SET_STEER_SPD_M, B_SET_STEER_SPD_P); break;
                    case 39: addPair(pi, B_SET_STEER_RET_M, B_SET_STEER_RET_P); break;
                    case 40: addPair(pi, B_SET_STEER_SENS_M, B_SET_STEER_SENS_P); break;
                    case 41: addToggle(pi, B_SET_BTN_STYLE, BtnVisualStyleName(cfg_.btnVisualStyle, ru)); break;
                    case 42: addToggle(pi, B_SET_BTN_ICON, BtnIconPackName(cfg_.btnIconPack, ru)); break;
                    case 43: addToggle(pi, B_SET_SPLIT_SET, cfg_.splitSettings ? (ru ? "КАТЕГОР." : "SPLIT") : (ru ? "СПИСОК" : "LIST"), ST_GEAR); break;
                    case 44: addToggle(pi, B_SET_SMOOTH_SCROLL, cfg_.smoothScroll ? (ru ? "ПЛАВНАЯ" : "SMOOTH") : (ru ? "КЛАССИКА" : "CLASSIC")); break;
                    case 45: addToggle(pi, B_SET_BTN_BOX, BtnIconBoxName(cfg_.btnIconBoxMode, ru)); break;
                    case 49: addToggle(pi, B_SET_BTN_LABELS, cfg_.btnIconLabels ? (ru ? "ВКЛ" : "ON") : (ru ? "ВЫКЛ" : "OFF")); break;
                    case 46: addPair(pi, B_SET_SW_M, B_SET_SW_P); break;
                    case 47: addPair(pi, B_SET_SH_M, B_SET_SH_P); break;
                    case 48: addToggle(pi, B_SET_SWH_RST, ru ? "СБРОС 100%" : "RESET 100%", ST_GEAR); break;
                    default: break;
                    }
                }
            }
        }
    }
}

void Game::applySteerPreset(int preset)
{
    switch (preset)
    {
    case 0: // DEFAULT (as before)
        cfg_.steerPreset = 0; cfg_.steerSpeedPct = 0; cfg_.steerReturnPct = 0; cfg_.steerSensPct = 100; break;
    case 1: // SMOOTH
        cfg_.steerPreset = 1; cfg_.steerSpeedPct = 80; cfg_.steerReturnPct = 90; cfg_.steerSensPct = 75; break;
    case 2: // SPORT
        cfg_.steerPreset = 2; cfg_.steerSpeedPct = 130; cfg_.steerReturnPct = 140; cfg_.steerSensPct = 100; break;
    case 3: // DRIFT
        cfg_.steerPreset = 3; cfg_.steerSpeedPct = 175; cfg_.steerReturnPct = 180; cfg_.steerSensPct = 125; break;
    default:
        cfg_.steerPreset = 4; break;
    }
}

void Game::buttonPressed(int id)
{
    waitPhysics();
    if (physNeedsSync_) { syncActorsAfterPhysics(); physNeedsSync_ = false; }
    if (id >= B_SET_CAT_BASE && id < B_SET_CAT_BASE + 6)
    {
        int nc = id - B_SET_CAT_BASE;
        if (settingsCat_ != nc) { settingsCat_ = nc; scroll_ = 0.0f; scrollVel_ = 0.0f; }
        return;
    }
    switch (id)
    {
    case B_GEAR:
        if (!actors_.empty())
        {
            int& gm = actors_[activeActor_].gearMode;
            gm = (gm == 1) ? 0 : (gm == 0 ? -1 : 1);
        }
        break;
    case B_CAM:
        if (camMode_ == CAM_CINE && !actors_.empty() && cineIdx_ + 1 < actors_[activeActor_].sim.cinecamCount())
        {
            cineIdx_++;
        }
        else
        {
            camMode_ = (camMode_ + 1) % CAM_COUNT;
            cineIdx_ = 0;
        }
        if (camMode_ == CAM_FREE) {
            std::memcpy(freeCamPos_, camEye_, sizeof(freeCamPos_));
            camYaw_ = std::atan2(camFwd_[0], -camFwd_[2]);
            camPitch_ = std::asin(std::max(-0.98f, std::min(0.98f, camFwd_[1])));
        } else {
            camYaw_ = 0.0f; camSmoothInit_ = false;
            camPitch_ = (camMode_ == CAM_CHASE) ? 0.35f : (camMode_ == CAM_CINE ? -0.18f : 0.0f);
        }
        break;
    case B_WIRE:
        showWire_ = !showWire_;
        break;
    case B_MAP_TOG:
        showMap_ = !showMap_;
        if (showMap_ && !actors_.empty())
        {
            mini::Stats st = actors_[activeActor_].sim.stats();
            mapCenterX_ = st.com_x; mapCenterZ_ = st.com_z;
        }
        break;
    case B_MAP_ZOOM:
        if (mapZoom_ < 1.5f) mapZoom_ = 2.0f;
        else if (mapZoom_ < 3.5f) mapZoom_ = 4.0f;
        else mapZoom_ = 1.0f;
        if (!actors_.empty())
        {
            mini::Stats st = actors_[activeActor_].sim.stats();
            mapCenterX_ = st.com_x; mapCenterZ_ = st.com_z;
        }
        break;
    case B_NEXT_CAR:
        if (actors_.size() > 1)
        {
            grabNode_ = -1; holdGrab_ = false; grabTouchId_ = -1;
            actors_[activeActor_].sim.active_grab.node = -1;
            activeActor_ = (activeActor_ + 1) % (int)actors_.size();
            cineIdx_ = 0;
            float fx, fz; actors_[activeActor_].sim.forward(fx, fz);
            chaseYaw_ = std::atan2(fz, fx); camSmoothInit_ = false;
        }
        break;
    case B_ADD_CAR:
        grabNode_ = -1; holdGrab_ = false; grabTouchId_ = -1;
        if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        spawnMode_ = SP_ADD;
        menuTab_ = TAB_VEHICLES;
        { scroll_ = 0; scrollVel_ = 0.0f; }
        state_ = MENU;
        break;
    case B_GRAB:
        grabMode_ = !grabMode_;
        if (grabMode_)
        {
            cursorX_ = W_ * 0.5f; cursorY_ = H_ * 0.45f;
            grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
        }
        else
        {
            grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
            if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        }
        break;
    case B_GRAB_PIN:
        if (!actors_.empty())
        {
            Actor& act = actors_[activeActor_];
            if (grabNode_ >= 0)
            {
                mini::GrabPin pin{grabNode_, cursorToWorld(cursorX_, cursorY_, grabDist_), grabPowerVal()};
                act.sim.pinned_grabs.push_back(pin);
                grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
                act.sim.active_grab.node = -1;
            }
            else if (hoverNode_ >= 0 && hoverNode_ < (int)act.sim.nodeCount())
            {
                mini::GrabPin pin{hoverNode_, act.sim.nodes()[hoverNode_].pos, grabPowerVal()};
                act.sim.pinned_grabs.push_back(pin);
            }
        }
        break;
    case B_GRAB_CLR:
        if (!actors_.empty()) actors_[activeActor_].sim.pinned_grabs.clear();
        break;
    case B_GRAB_PWR:
        grabPwrIdx_ = (grabPwrIdx_ + 1) % 3;
        break;
    case B_MENU: activeInputReq_ = 0; quickRepairActive_ = false; liveRepairActive_ = false; repairInitDone_ = false; rposTouchId_ = -1;
        { scroll_ = 0; scrollVel_ = 0.0f; } grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
        if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        state_ = MENU;
        break;
    case B_RESUME_DRV:
        if (!actors_.empty() && !mapLoading_.load() && !mapUploading_) state_ = DRIVE;
        break;
    case B_RESET:
        if (!actors_.empty())
        {
            std::vector<mini::RigSim*> sims;
            for (auto& a : actors_) sims.push_back(&a.sim);
            mini::ClearLinksToActor(sims, activeActor_);
            Actor& act = actors_[activeActor_];
            float sx = terrain_.loaded ? terrain_.startX : (float)activeActor_ * 3.8f, sz = terrain_.loaded ? terrain_.startZ : 0.0f;
            float sy = terrain_.loaded ? terrain_.startY : -1e9f, syaw = terrain_.loaded ? terrain_.startYaw : 0.0f;
            findFreeSpawnPos(activeActor_, sx, sz, sy, syaw, act.spawnCamRad, sx, sz);
            act.sim.course = cfg_.enableCourse;
            act.sim.drag_mode = cfg_.rorDrag ? mini::RigSim::DRAG_ROR : mini::RigSim::DRAG_AREA;
            act.sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
            act.sim.init(act.model, terrain_.loaded ? &terrain_.field : nullptr, sx, sz, cfg_.spawnEngineOn, syaw, sy);
            act.restNodes = act.sim.nodes();
            for (auto& fl : act.flexes) fl.resetDamage();
            for (auto& ws : act.wheelSkids) ws.hasLast = false;
            act.unstable = false; accum_ = 0; handbrakeToggle_ = false;
            act.gearMode = 1; act.sim.controls = mini::Controls{};
            { auto s0 = act.sim.stats(); act.spawnCamRad = std::min(18.0f, std::max(3.2f, 0.5f * std::sqrt((s0.max_x-s0.min_x)*(s0.max_x-s0.min_x)+(s0.max_y-s0.min_y)*(s0.max_y-s0.min_y)+(s0.max_z-s0.min_z)*(s0.max_z-s0.min_z)))); }
            if (cfg_.raceResetPenalty && activeRaceIdx_ >= 0) {
                activeRaceIdx_ = -1; raceNextIdx_ = 0; prevRaceCpIdx_ = -1; raceTimer_ = 0.0; raceLapTimer_ = 0.0;
                status_ = cfg_.langRu ? "Гонка отменена (штраф за сброс)" : "Race aborted (reset penalty)";
            }
            act.prevGear = act.sim.gear();
            act.aeroThrottle = 0.0f; act.airbrakeState = 0.0f;
            act.starterTimer = cfg_.spawnEngineOn ? 0.55f : 0.0f;
            auto loadAfl = [&](const std::string& af) {
                if (af.empty()) return;
                std::string aflTxt;
                if (ReadModAsset(act.entry, af, aflTxt)) act.sim.loadAirfoilData(af, aflTxt);
            };
            for (const auto& w : act.model.wings) loadAfl(w.airfoil_name);
            for (const auto& ap : act.model.aeroprops) loadAfl(ap.airfoil_name);
            loadAfl(act.model.fusedrag_airfoil);
            btnSteerState_ = 0.0f; lastSteerSec_ = nowSec();
            grabNode_ = -1; hoverNode_ = -1; grabTouchId_ = -1; holdGrab_ = false; camSmoothInit_ = false;
        }
        break;
    case B_RESET_POS:
        if (liveRepairActive_) { liveRepairActive_ = false; repairInitDone_ = false; accum_ = 0; }
        else performRepairReset(repairSoftMode_);
        break;
    case B_REP_SNAP:
        if (!actors_.empty()) actors_[activeActor_].sim.angleSnap(45.0f, actors_[activeActor_].sim.rotationCenter());
        break;
    case B_REP_SPD:
        repairSpeedIdx_ = (repairSpeedIdx_ + 1) % 4;
        break;
    case B_REP_SOFT:
        repairSoftMode_ = !repairSoftMode_;
        break;
    case B_REP_LIVE:
        liveRepairActive_ = !liveRepairActive_;
        if (!liveRepairActive_) { repairInitDone_ = false; accum_ = 0; }
        break;
    case B_REP_DONE:
        quickRepairActive_ = false; liveRepairActive_ = false; repairInitDone_ = false;
        liveRepairTimer_ = 0.0f; rposTouchId_ = -1; accum_ = 0;
        break;
    case B_SLOWMO_TOG:
        if (!cfg_.slowMoCycle) {
            slowMoIdx_ = (slowMoIdx_ >= 0) ? -1 : std::max(0, std::min(5, cfg_.slowMoSingleIdx));
        } else {
            int next = -1;
            for (int i = slowMoIdx_ + 1; i < 6; i++) {
                if (cfg_.slowMoMask & (1 << i)) { next = i; break; }
            }
            slowMoIdx_ = next;
        }
        break;
    case B_SLOWMO_MENU: showSlowMoMenu_ = true; showBindsMenu_ = false; showGfxMenu_ = false; showColorMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_SM_BACK: showSlowMoMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_SM_MODE: cfg_.slowMoCycle = !cfg_.slowMoCycle; slowMoIdx_ = -1; saveSettings(); break;
    case B_SM_SINGLE:
        cfg_.slowMoSingleIdx = (cfg_.slowMoSingleIdx + 1) % 6;
        if (slowMoIdx_ >= 0 && !cfg_.slowMoCycle) slowMoIdx_ = cfg_.slowMoSingleIdx;
        saveSettings();
        break;
    case B_ZOOMIN:
        if (grabMode_ && grabNode_ >= 0) grabDist_ = std::max(1.5f, grabDist_ - 1.2f);
        else if (camMode_ == CAM_CINE) { cfg_.fov1stDeg = std::max(35.0f, cfg_.fov1stDeg - 5.0f); saveSettings(); }
        else if (camMode_ == CAM_FREE) freeCamSpd_ = std::min(120.0f, freeCamSpd_ * 1.4f);
        else { camDist_ = std::max(3.0f, camDist_ * 0.8f); rorCamDist_ = std::max(4.0f, rorCamDist_ * 0.85f); }
        break;
    case B_ZOOMOUT:
        if (grabMode_ && grabNode_ >= 0) grabDist_ = std::min(60.0f, grabDist_ + 1.2f);
        else if (camMode_ == CAM_CINE) { cfg_.fov1stDeg = std::min(95.0f, cfg_.fov1stDeg + 5.0f); saveSettings(); }
        else if (camMode_ == CAM_FREE) freeCamSpd_ = std::max(3.0f, freeCamSpd_ * 0.7f);
        else { camDist_ = std::min(40.0f, camDist_ * 1.25f); rorCamDist_ = std::min(80.0f, rorCamDist_ * 1.18f); }
        break;
    case B_RESCAN:
        rescan(true);
        customWallpapersScanned_ = false;
        if (gfxReady_ && menuBgTex_) { glDeleteTextures(1, &menuBgTex_); menuBgTex_ = 0; }
        menuBgTried_ = false;
        break;
    case B_PERM: if (requestStorage) requestStorage(); break;

    case B_TAB_VEH:   activeInputReq_ = 0; menuTab_ = TAB_VEHICLES; showBindsMenu_ = false; showGfxMenu_ = false; showColorMenu_ = false; showSlowMoMenu_ = false; captureBindIdx_ = -1; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_TAB_MAPS:  activeInputReq_ = 0; menuTab_ = TAB_MAPS; showBindsMenu_ = false; showGfxMenu_ = false; showColorMenu_ = false; showSlowMoMenu_ = false; captureBindIdx_ = -1; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_TAB_MULTI: activeInputReq_ = 0;
        menuTab_ = TAB_MULTI; showBindsMenu_ = false; showGfxMenu_ = false; showColorMenu_ = false; captureBindIdx_ = -1; { scroll_ = 0; scrollVel_ = 0.0f; }
        if (net_.servers_.empty() && !net_.listBusy()) net_.refreshServers();
        break;
    case B_TAB_REPO:
        menuTab_ = TAB_REPO; showBindsMenu_ = false; showGfxMenu_ = false; showColorMenu_ = false; captureBindIdx_ = -1;
        scroll_ = repo_.inDetail() ? 0.0f : repoListScroll_;
        if (!repo_.loaded() && !repo_.busy()) repo_.refreshList();
        break;
    case B_TAB_SET:   activeInputReq_ = 0; menuTab_ = TAB_SETTINGS; captureBindIdx_ = -1; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_MP_SUB_SRV: mpSubTab_ = 0; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_MP_SUB_DIR: mpSubTab_ = 1; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_MP_SUB_PROF: mpSubTab_ = 2; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_MP_REF: net_.refreshServers(); { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_MP_JOIN:
        activeInputReq_ = 0; saveSettings();
        net_.connectTo(cfg_.mpHost, cfg_.mpPort, cfg_.mpUser, cfg_.mpPass, cfg_.mpToken);
        break;
    case B_MP_DISC:
        net_.disconnect();
        for (int i = (int)actors_.size() - 1; i >= 0; i--)
        {
            if (actors_[i].isRemote) { clearActorAssets(actors_[i]); actors_.erase(actors_.begin() + i); }
            else actors_[i].netStreamId = 0;
        }
        activeActor_ = std::max(0, std::min(activeActor_, (int)actors_.size() - 1));
        rebuildPairCaches();
        break;
    case B_MP_ED_HOST: activeInputReq_ = 1; inputFocusNonce_++; break;
    case B_MP_ED_PORT: activeInputReq_ = 2; inputFocusNonce_++; break;
    case B_MP_ED_PASS: activeInputReq_ = 3; inputFocusNonce_++; break;
    case B_MP_ED_USER: activeInputReq_ = 4; inputFocusNonce_++; break;
    case B_MP_ED_TOK:  activeInputReq_ = 5; inputFocusNonce_++; break;
    case B_MP_COL: cfg_.mpCollisions = !cfg_.mpCollisions; saveSettings(); break;
    case B_CHAT_TOG: chatTimer_ = 8.0f; activeInputReq_ = 7; inputFocusNonce_++; break;
    case B_SPAWN_MODE: spawnMode_ = (spawnMode_ + 1) % 4; break;
    case B_SPAWN_HERE: spawnAtHere_ = !spawnAtHere_; break;
    case B_REPO_REF: repo_.closeDetail(); repo_.refreshList(); { scroll_ = 0; scrollVel_ = 0.0f; } repoListScroll_ = 0; break;
    case B_REPO_CAT: repo_.cycleCategory(); { scroll_ = 0; scrollVel_ = 0.0f; } repoListScroll_ = 0; break;
    case B_REPO_SORT: repo_.cycleSort(); { scroll_ = 0; scrollVel_ = 0.0f; } repoListScroll_ = 0; break;
    case B_REPO_SRCH: activeInputReq_ = 6; inputFocusNonce_++; break;
    case B_REPO_CLR: repo_.search_.clear(); repo_.applyFilterAndSort(); { scroll_ = 0; scrollVel_ = 0.0f; } repoListScroll_ = 0; repoSearchRev_++; break;
    case B_REPO_BACK: repo_.closeDetail(); if (!repo_.inDetail()) scroll_ = repoListScroll_; break;
    case B_AI_TOG:
        if (!actors_.empty())
        {
            Actor& act = actors_[activeActor_];
            if (act.ai.mode == rorai::AI_OFF)
            {
                if (waypoints_.empty())
                {
                    float fx = -1, fz = 0; act.sim.forward(fx, fz);
                    mini::Stats st = act.sim.stats();
                    waypoints_ = rorai::MakeDefaultLoop(st.com_x, st.com_z, fx, fz);
                }
                act.ai.reset(rorai::AI_LOOP, 45.0f);
            }
            else if (act.ai.mode == rorai::AI_LOOP) act.ai.reset(rorai::AI_CHASE, 55.0f);
            else act.ai.reset(rorai::AI_OFF, 45.0f);
        }
        break;
    case B_WP_REC:
        recWaypoints_ = !recWaypoints_;
        if (recWaypoints_) { hasLastWp_ = false; }
        else saveMapWaypoints();
        break;
    case B_WP_CLR:
        waypoints_.clear();
        hasLastWp_ = false;
        break;
    case B_CLEAR_CARS:
        if (!mapLoading_.load() && !mapUploading_) pendingClearCars_ = true;
        break;
    case B_SET_SZ_M: cfg_.btnScale = std::max(0.6f, cfg_.btnScale - 0.1f); saveSettings(); break;
    case B_SET_SZ_P: cfg_.btnScale = std::min(1.4f, cfg_.btnScale + 0.1f); saveSettings(); break;
    case B_SET_OP_M: cfg_.btnOpacity = std::max(0.2f, cfg_.btnOpacity - 0.1f); saveSettings(); break;
    case B_SET_OP_P: cfg_.btnOpacity = std::min(1.0f, cfg_.btnOpacity + 0.1f); saveSettings(); break;
    case B_SET_FOV_M: cfg_.fov1stDeg = std::max(35.0f, cfg_.fov1stDeg - 5.0f); saveSettings(); break;
    case B_SET_FOV_P: cfg_.fov1stDeg = std::min(95.0f, cfg_.fov1stDeg + 5.0f); saveSettings(); break;
    case B_SET_FPS_M:
        if (cfg_.fpsLimit == 0) cfg_.fpsLimit = 120;
        else if (cfg_.fpsLimit > 90) cfg_.fpsLimit = 90;
        else if (cfg_.fpsLimit > 60) cfg_.fpsLimit = 60;
        else cfg_.fpsLimit = 30;
        saveSettings();
        break;
    case B_SET_FPS_P:
        if (cfg_.fpsLimit == 0) cfg_.fpsLimit = 0;
        else if (cfg_.fpsLimit < 60) cfg_.fpsLimit = 60;
        else if (cfg_.fpsLimit < 90) cfg_.fpsLimit = 90;
        else if (cfg_.fpsLimit < 120) cfg_.fpsLimit = 120;
        else cfg_.fpsLimit = 0;
        saveSettings();
        break;
    case B_SET_OBS: cfg_.enableCourse = !cfg_.enableCourse; saveSettings(); break;
    case B_SET_DRAG: cfg_.rorDrag = !cfg_.rorDrag; saveSettings(); break;
    case B_SET_THEME: showColorMenu_ = true; showBindsMenu_ = false; showGfxMenu_ = false; showSlowMoMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_COL_BACK: activeInputReq_ = 0; showColorMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_COL_RESET:
        cfg_.btnTheme = 0; cfg_.vividTheme = true; cfg_.btnTextColor = 0; cfg_.textHex = 0;
        for (int i = 0; i < 7; i++) { cfg_.styleColors[i] = kThemeStyleMap[0][i]; cfg_.styleHex[i] = 0; }
        saveSettings();
        break;
    case B_COL_THEME:
        cfg_.btnTheme = (cfg_.btnTheme + 1) % 7;
        cfg_.vividTheme = (cfg_.btnTheme != 1);
        for (int i = 0; i < 7; i++) { cfg_.styleColors[i] = kThemeStyleMap[cfg_.btnTheme][i]; cfg_.styleHex[i] = 0; }
        saveSettings();
        break;
    case B_COL_TEXT: cfg_.textHex = 0; cfg_.btnTextColor = (cfg_.btnTextColor + 1) % 5; saveSettings(); break;
    case B_COL_TEXT_HEX: hexEditTarget_ = 7; activeInputReq_ = 8; inputFocusNonce_++; break;
    case B_SET_SOUND: cfg_.enableSound = !cfg_.enableSound; sound_.setEnabled(cfg_.enableSound); saveSettings(); break;
    case B_SET_MENUMUSIC: cfg_.menuMusic = !cfg_.menuMusic; sound_.setMenuMusicEnabled(cfg_.menuMusic); saveSettings(); break;
    case B_SET_LANG: cfg_.langRu = !cfg_.langRu; saveSettings(); break;
    case B_SET_DASH: cfg_.dashMode = (cfg_.dashMode + 1) % 3; saveSettings(); break;
    case B_SET_AUTOUPD: cfg_.autoUpdate = !cfg_.autoUpdate; saveSettings(); break;
    case B_SET_UPD_NOW:
    case B_UPD_ACTION:
        if (updater_.state() == upd::AppUpdater::ST_AVAILABLE) { updater_.startDownload(); status_ = "Downloading APK update..."; }
        else if (updater_.state() == upd::AppUpdater::ST_READY) updater_.installReady();
        else { updater_.checkNow(); status_ = "Checking GitHub Releases..."; }
        break;
    case B_SET_RADIAL: cfg_.radialHud = !cfg_.radialHud; radialOpen_ = 0; showCtrlPanel_ = false; saveSettings(); break;
    case B_SET_GFX: showGfxMenu_ = true; showBindsMenu_ = false; showColorMenu_ = false; showSlowMoMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_GFX_BACK: showGfxMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_GFX_PRESET: applyGfxPreset((cfg_.gfxPreset + 1) % 4); enforceSkidLimit(); break;
    case B_GFX_SCALE: { cfg_.gfxPreset=4; static const int kSc[8]={100,85,75,65,50,35,25,15}; int nx=100; for(int i=0;i<8;i++) if(cfg_.renderScalePct==kSc[i]){nx=kSc[(i+1)%8];break;} cfg_.renderScalePct=nx; saveSettings(); } break;
    case B_GFX_DIST: cfg_.gfxPreset=4; cfg_.gfxDistMode=(cfg_.gfxDistMode+1)%5; saveSettings(); break;
    case B_GFX_SPLAT: cfg_.gfxPreset=4; cfg_.gfxSplat=!cfg_.gfxSplat; saveSettings(); break;
    case B_GFX_LIGHTS: cfg_.gfxPreset=4; cfg_.gfxLights=!cfg_.gfxLights; saveSettings(); break;
    case B_GFX_PART: cfg_.gfxPreset=4; cfg_.gfxParticles=!cfg_.gfxParticles; if(!cfg_.gfxParticles) particles_.clear(); saveSettings(); break;
    case B_GFX_MIRROR: cfg_.gfxPreset=4; cfg_.gfxMirrors=!cfg_.gfxMirrors; saveSettings(); break;
    case B_GFX_MIRROR3: cfg_.gfxMirrors3rd=!cfg_.gfxMirrors3rd; saveSettings(); break;
    case B_GFX_REFL: cfg_.gfxPreset=4; cfg_.gfxReflections=!cfg_.gfxReflections; saveSettings(); break;
    case B_GFX_SHADOW: cfg_.gfxPreset=4; cfg_.gfxShadows=!cfg_.gfxShadows; saveSettings(); break;
    case B_GFX_SKID: cfg_.gfxPreset=4; cfg_.gfxSkidLimitIdx=(cfg_.gfxSkidLimitIdx+1)%6; enforceSkidLimit(); saveSettings(); break;
    case B_GFX_SKID_CLR: clearSkidmarks(); status_ = cfg_.langRu ? "Следы шин очищены" : "Skidmarks cleared"; break;
    case B_SET_TOD: cfg_.timeOfDay=(cfg_.timeOfDay+1)%3; cfg_.timeOfDayHours=(cfg_.timeOfDay==0)?13.f:(cfg_.timeOfDay==1?19.25f:23.f); saveSettings(); break;
    case B_MENU_TIME_TOG: showMenuTimeBar_ = !showMenuTimeBar_; break;
    case B_TIME_M1H: cfg_.timeOfDayHours = std::fmod(cfg_.timeOfDayHours+23.f, 24.f); saveSettings(); break;
    case B_TIME_P1H: cfg_.timeOfDayHours = std::fmod(cfg_.timeOfDayHours+1.f, 24.f); saveSettings(); break;
    case B_TIME_DAY: cfg_.timeOfDay=0; cfg_.timeOfDayHours=13.f; saveSettings(); break;
    case B_TIME_DUSK: cfg_.timeOfDay=1; cfg_.timeOfDayHours=19.25f; saveSettings(); break;
    case B_TIME_NIGHT: cfg_.timeOfDay=2; cfg_.timeOfDayHours=23.f; saveSettings(); break;
    case B_TIME_SPD: { int idx = timeSpeedIdxNearest(cfg_.timeSpeed); cfg_.timeSpeed = kTimeSpeeds[(idx + 1) % kNumTimeSpeeds]; saveSettings(); } break;
    case B_TIME_SPD_M: { int idx = timeSpeedIdxNearest(cfg_.timeSpeed); cfg_.timeSpeed = kTimeSpeeds[std::max(0, idx - 1)]; saveSettings(); } break;
    case B_TIME_SPD_P: { int idx = timeSpeedIdxNearest(cfg_.timeSpeed); cfg_.timeSpeed = kTimeSpeeds[std::min(kNumTimeSpeeds - 1, idx + 1)]; saveSettings(); } break;
    case B_TIME_IN_MENU: cfg_.timeInMenu = !cfg_.timeInMenu; saveSettings(); break;
    case B_CAM_CTR:
        camYaw_ = 0.0f; camSmoothInit_ = false;
        camPitch_ = (camMode_ == CAM_CHASE) ? 0.35f : (camMode_ == CAM_CINE ? -0.18f : 0.0f);
        if (!actors_.empty()) { float fx = 1, fz = 0; actors_[activeActor_].sim.forward(fx, fz); chaseYaw_ = std::atan2(fz, fx); }
        break;
    case B_SET_INV_X: cfg_.camInvertX = !cfg_.camInvertX; saveSettings(); break;
    case B_SET_INV_Y: cfg_.camInvertY = !cfg_.camInvertY; saveSettings(); break;
    case B_SET_STEER:
        cfg_.steerMode = (cfg_.steerMode + 1) % 3;
        for (Actor& a : actors_) a.sim.steer_mode = (mini::RigSim::SteerMode)cfg_.steerMode;
        saveSettings();
        break;
    case B_SET_STEER_PRESET:
        applySteerPreset(cfg_.steerPreset >= 3 ? 0 : (cfg_.steerPreset + 1));
        btnSteerState_ = 0.0f;
        saveSettings();
        break;
    case B_SET_STEER_SPD_M:
        cfg_.steerSpeedPct = (cfg_.steerSpeedPct <= 40) ? 0 : (cfg_.steerSpeedPct - 20);
        cfg_.steerPreset = 4; saveSettings(); break;
    case B_SET_STEER_SPD_P:
        cfg_.steerSpeedPct = (cfg_.steerSpeedPct == 0) ? 40 : std::min(200, cfg_.steerSpeedPct + 20);
        cfg_.steerPreset = 4; saveSettings(); break;
    case B_SET_STEER_RET_M:
        cfg_.steerReturnPct = (cfg_.steerReturnPct <= 50) ? 0 : (cfg_.steerReturnPct - 25);
        cfg_.steerPreset = 4; saveSettings(); break;
    case B_SET_STEER_RET_P:
        cfg_.steerReturnPct = (cfg_.steerReturnPct == 0) ? 50 : std::min(200, cfg_.steerReturnPct + 25);
        cfg_.steerPreset = 4; saveSettings(); break;
    case B_SET_STEER_SENS_M:
        cfg_.steerSensPct = std::max(50, cfg_.steerSensPct - 10);
        cfg_.steerPreset = 4; saveSettings(); break;
    case B_SET_STEER_SENS_P:
        cfg_.steerSensPct = std::min(150, cfg_.steerSensPct + 10);
        cfg_.steerPreset = 4; saveSettings(); break;
    case B_SET_BTN_STYLE:
        cfg_.btnVisualStyle = (cfg_.btnVisualStyle + 1) % 5;
        saveSettings(); break;
    case B_SET_BTN_ICON:
        cfg_.btnIconPack = (cfg_.btnIconPack + 1) % 5;
        saveSettings(); break;
    case B_SET_BTN_BOX:
        cfg_.btnIconBoxMode = (cfg_.btnIconBoxMode + 1) % 3;
        saveSettings(); break;
    case B_SET_BTN_LABELS:
        cfg_.btnIconLabels = !cfg_.btnIconLabels;
        saveSettings(); break;
    case B_SET_SW_M:
        cfg_.btnScaleW = std::max(0.50f, std::round((cfg_.btnScaleW - 0.05f) * 20.0f) / 20.0f);
        saveSettings(); break;
    case B_SET_SW_P:
        cfg_.btnScaleW = std::min(1.60f, std::round((cfg_.btnScaleW + 0.05f) * 20.0f) / 20.0f);
        saveSettings(); break;
    case B_SET_SH_M:
        cfg_.btnScaleH = std::max(0.50f, std::round((cfg_.btnScaleH - 0.05f) * 20.0f) / 20.0f);
        saveSettings(); break;
    case B_SET_SH_P:
        cfg_.btnScaleH = std::min(1.60f, std::round((cfg_.btnScaleH + 0.05f) * 20.0f) / 20.0f);
        saveSettings(); break;
    case B_SET_SWH_RST:
        cfg_.btnScale = 1.0f; cfg_.btnScaleW = 1.0f; cfg_.btnScaleH = 1.0f;
        saveSettings(); break;
    case B_SET_SMOOTH_SCROLL:
        cfg_.smoothScroll = !cfg_.smoothScroll;
        scrollVel_ = 0.0f;
        saveSettings(); break;
    case B_SET_SPLIT_SET:
        cfg_.splitSettings = !cfg_.splitSettings;
        scroll_ = 0.0f; scrollVel_ = 0.0f; settingsCatScroll_ = 0.0f;
        saveSettings(); break;
    case B_SET_SLOWMO: cfg_.autoSlowMo = !cfg_.autoSlowMo; saveSettings(); break;
    case B_HUD_COMPACT: topHudCollapsed_ = !topHudCollapsed_; break;
    case B_DEL_CAR: deleteActiveActor(); break;
    case B_PARK_TOG: handbrakeToggle_ = !handbrakeToggle_; break;
    case B_SET_BGMODE:
        cfg_.menuBgMode = (cfg_.menuBgMode + 1) % 3;
        customWallpapersScanned_ = false;
        scanCustomWallpapers();
        if (gfxReady_ && menuBgTex_) { glDeleteTextures(1, &menuBgTex_); menuBgTex_ = 0; }
        menuBgIdx_ = 0; menuBgTried_ = false;
        saveSettings();
        if (cfg_.menuBgMode == 1 && customWallpapers_.empty())
            status_ = cfg_.langRu ? "В папке wallpapers/ нет .jpg/.png файлов" : "No .jpg/.png files found in wallpapers/";
        break;
    case B_MENU_BG_NEXT:
        customWallpapersScanned_ = false;
        scanCustomWallpapers();
        {
            int tot = (cfg_.menuBgMode == 1) ? std::max(1, (int)customWallpapers_.size())
                    : ((cfg_.menuBgMode == 2) ? (23 + (int)customWallpapers_.size()) : 23);
            menuBgIdx_ = (menuBgIdx_ <= 0) ? 1 : ((menuBgIdx_ % tot) + 1);
        }
        if (gfxReady_ && menuBgTex_) { glDeleteTextures(1, &menuBgTex_); menuBgTex_ = 0; }
        menuBgTried_ = false;
        break;
    case B_OPEN_GITHUB: PlatformOpenUrl(kGithubPortUrl); break;
    case B_OPEN_ORIG_GITHUB: PlatformOpenUrl(kGithubOrigUrl); break;
    case B_SET_AUTOGEAR: cfg_.classicAutoGear = !cfg_.classicAutoGear; saveSettings(); break;
    case B_SET_DBGHUD: cfg_.hudFpsMode = (cfg_.hudFpsMode + 1) % 4; saveSettings(); break;
    case B_SET_DBGBEAMS: cfg_.showHudBeams = !cfg_.showHudBeams; saveSettings(); break;
    case B_SET_DBGPROF: cfg_.showHudProf = !cfg_.showHudProf; saveSettings(); break;
    case B_SET_CHAR: cfg_.enableCharacter = !cfg_.enableCharacter; if (!cfg_.enableCharacter) onFoot_ = false; saveSettings(); break;
    case B_SET_BGBTN: cfg_.showBgSwitchBtn = !cfg_.showBgSwitchBtn; saveSettings(); break;
    case B_SET_REPODIR: cfg_.repoUseModsDir = !cfg_.repoUseModsDir; saveSettings(); break;
    case B_PICK_SAF: if (requestStorage) requestStorage(); break;
    case B_SET_RACE_PENALTY: cfg_.raceResetPenalty = !cfg_.raceResetPenalty; saveSettings(); break;
    case B_SET_ENGINE_VOL: cfg_.engineVolPct = (cfg_.engineVolPct <= 0) ? 100 : std::max(0, cfg_.engineVolPct - 20); sound_.setEngineVolume(cfg_.engineVolPct / 100.0f); saveSettings(); break;
    case B_SET_IMPACT_VOL: cfg_.impactVolPct = (cfg_.impactVolPct <= 0) ? 100 : std::max(0, cfg_.impactVolPct - 20); sound_.setImpactVolume(cfg_.impactVolPct / 100.0f); saveSettings(); break;
    case B_SAVE_STATE: saveGameState(); break;
    case B_LOAD_STATE: loadGameState(); break;
    case B_TP_NEXT:
        if (terrain_.loaded && !terrain_.telepoints.empty() && !actors_.empty()) {
            const auto& tp = terrain_.telepoints[tpIdx_ % (int)terrain_.telepoints.size()];
            tpIdx_++;
            if (onFoot_) { bobX_ = tp.x; bobY_ = tp.y + 0.5f; bobZ_ = tp.z; bobVy_ = 0; }
            else actors_[activeActor_].sim.teleportTo(tp.x, tp.z);
            status_ = "Teleported: " + tp.name;
        }
        break;
    case B_CHAR_TOG:
        if (!cfg_.enableCharacter || actors_.empty()) break;
        if (!onFoot_) {
            float ox=0,oy=0,oz=0,fx=1,fy=0,fz=0,ux=0,uy=1,uz=0,rx=0,ry=0,rz=1;
            actors_[activeActor_].sim.chassisFrame(ox,oy,oz,fx,fy,fz,ux,uy,uz,rx,ry,rz);
            bobX_ = ox - rx * 1.9f; bobY_ = oy + 0.2f; bobZ_ = oz - rz * 1.9f; bobVy_ = 0;
            bobYaw_ = std::atan2(fx, -fz); onFoot_ = true; camYaw_ = 0; camPitch_ = 0.22f; camSmoothInit_ = false;
        } else {
            int best = -1; float bestD2 = 6.5f * 6.5f;
            for (int i = 0; i < (int)actors_.size(); i++) {
                if (actors_[i].isRemote) continue;
                auto st = actors_[i].sim.stats();
                float d2 = (st.com_x-bobX_)*(st.com_x-bobX_) + (st.com_y-bobY_)*(st.com_y-bobY_) + (st.com_z-bobZ_)*(st.com_z-bobZ_);
                if (d2 < bestD2) { bestD2 = d2; best = i; }
            }
            if (best >= 0) { activeActor_ = best; onFoot_ = false; camYaw_ = 0; camSmoothInit_ = false; }
            else status_ = "Too far from vehicle (>6.5m)";
        }
        break;
    case B_SET_CAM_MODE: cfg_.originalCam = !cfg_.originalCam; camSmoothInit_ = false; saveSettings(); break;
    case B_SET_HUD_EDIT:
        editHudFromMenu_ = (state_ == MENU);
        editHudMode_ = true;
        showCtrlPanel_ = false;
        showCmdPanel_ = false;
        editHudSel_ = HS_GAS;
        if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
        break;
    case B_HUD_PRESET:
        cfg_.hudPreset = (cfg_.hudPreset + 1) % 4;
        saveSettings();
        break;
    case B_HUD_COLOR:
        if (editHudSel_ >= 0 && editHudSel_ < HS_COUNT) {
            if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
            int p = cfg_.hudPreset; auto& hc = cfg_.hudPresets[p][editHudSel_];
            if (!hc.custom) {
                for (const Btn& bt : btns_) if (btnIdToHudSlot(bt.id) == editHudSel_) {
                    hc.cx = (bt.r.x + bt.r.w * 0.5f) / (float)W_; hc.cy = (bt.r.y + bt.r.h * 0.5f) / (float)H_;
                    hc.scale = 1.0f; hc.custom = true; break;
                }
            }
            if (hc.custom) { hc.hexColor = 0; hc.colorIdx = (hc.colorIdx + 1) % (kNumBtnSwatches + 1); }
        }
        break;
    case B_HUD_HEX:
        if (editHudSel_ >= 0 && editHudSel_ < HS_COUNT) {
            hexEditTarget_ = 100 + editHudSel_;
            activeInputReq_ = 8; inputFocusNonce_++;
        }
        break;
    case B_HUD_SZ_M:
    case B_HUD_SZ_P:
        if (editHudSel_ >= 0 && editHudSel_ < HS_COUNT)
        {
            if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
            int p = cfg_.hudPreset;
            auto& hc = cfg_.hudPresets[p][editHudSel_];
            if (!hc.custom)
            {
                for (const Btn& bt : btns_)
                {
                    if (btnIdToHudSlot(bt.id) == editHudSel_)
                    {
                        hc.cx = (bt.r.x + bt.r.w * 0.5f) / (float)W_;
                        hc.cy = (bt.r.y + bt.r.h * 0.5f) / (float)H_;
                        hc.scale = 1.0f; hc.custom = true; break;
                    }
                }
                if (!hc.custom && editHudSel_ >= HS_HUD_SPEEDO && editHudSel_ <= HS_HUD_CHAT) {
                    Rect hr = defaultHudInfoRect(editHudSel_);
                    hc.cx = (hr.x + hr.w * 0.5f) / (float)W_;
                    hc.cy = (hr.y + hr.h * 0.5f) / (float)H_;
                    hc.scale = 1.0f; hc.custom = true;
                }
            }
            if (hc.custom)
                hc.scale = std::min(2.2f, std::max(0.45f, hc.scale + (id == B_HUD_SZ_P ? 0.1f : -0.1f)));
        }
        break;
    case B_HUD_HIDE:
        if (editHudSel_ >= 0 && editHudSel_ < HS_COUNT) {
            if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
            auto& hc = cfg_.hudPresets[cfg_.hudPreset][editHudSel_];
            hc.hidden = !hc.hidden;
            hc.custom = true;
            saveSettings();
        }
        break;
    case B_HUD_RESET:
        resetHudPreset(cfg_.hudPreset);
        saveSettings();
        break;
    case B_HUD_DONE:
        editHudMode_ = false;
        saveSettings();
        if (editHudFromMenu_) state_ = MENU;
        break;
    case B_SET_ENG_SPAWN: cfg_.spawnEngineOn = !cfg_.spawnEngineOn; saveSettings(); break;
    case B_SET_KBD: cfg_.enableKeyboard = !cfg_.enableKeyboard; std::memset(keys_, 0, sizeof(keys_)); saveSettings(); break;
    case B_SET_BINDS: showBindsMenu_ = true; captureBindIdx_ = -1; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_BIND_BACK: showBindsMenu_ = false; showGfxMenu_ = false; captureBindIdx_ = -1; { scroll_ = 0; scrollVel_ = 0.0f; } break;
    case B_BIND_DEF: cfg_.resetBinds(); captureBindIdx_ = -1; saveSettings(); break;
    case B_LIGHTS: if (!actors_.empty()) actors_[activeActor_].sim.toggleHeadlights(); break;
    case B_BLINK:  if (!actors_.empty()) actors_[activeActor_].sim.cycleBlink(); break;
    case B_BEACON: if (!actors_.empty()) actors_[activeActor_].sim.toggleBeacons(); break;
    case B_CRUISE: if (!actors_.empty()) actors_[activeActor_].sim.toggleCruiseControl(); break;
    case B_FLAPS: if (!actors_.empty()) { int& fs = actors_[activeActor_].sim.controls.flap_step; fs = (fs + 1) % 6; } break;
    case B_AIRBRAKE: if (!actors_.empty()) { float& ab = actors_[activeActor_].airbrakeState; ab = (ab > 0.1f) ? 0.0f : 1.0f; } break;
    case B_REVERSER: if (!actors_.empty()) actors_[activeActor_].sim.controls.reverser = !actors_[activeActor_].sim.controls.reverser; break;
    case B_AERO_IGN: if (!actors_.empty()) actors_[activeActor_].sim.toggleAeroIgnition(); break;
    case B_CTRL_TOG: showCtrlPanel_ = !showCtrlPanel_; break;
    case B_CMD_TOG: showCmdPanel_ = !showCmdPanel_; cmdPage_ = 0; break;
    case B_CMD_PREV: if (cmdPage_ > 0) cmdPage_--; break;
    case B_CMD_NEXT: cmdPage_++; break;
    case B_ENG_IGN: if (!actors_.empty()) actors_[activeActor_].sim.toggleContact(); break;
    case B_GB_MODE:
        if (!actors_.empty())
        {
            actors_[activeActor_].sim.toggleGearboxMode();
            int g = actors_[activeActor_].sim.gear();
            actors_[activeActor_].gearMode = (g < 0 ? -1 : (g == 0 ? 0 : 1));
        }
        break;
    case B_SHIFT_UP:
        if (!actors_.empty()) {
            Actor& a = actors_[activeActor_];
            if (a.sim.gearboxMode() == 0) a.gearMode = std::min(1, a.gearMode + 1);
            else a.sim.shift(1);
        }
        break;
    case B_SHIFT_DN:
        if (!actors_.empty()) {
            Actor& a = actors_[activeActor_];
            if (a.sim.gearboxMode() == 0) a.gearMode = std::max(-1, a.gearMode - 1);
            else a.sim.shift(-1);
        }
        break;
    case B_DIFF_TOG:
        if (!actors_.empty()) { actors_[activeActor_].sim.toggleWheelDiffMode(); actors_[activeActor_].sim.toggleAxleDiffMode(); }
        break;
    case B_TCASE_4WD: if (!actors_.empty()) actors_[activeActor_].sim.toggleTransferCaseMode(); break;
    case B_TCASE_LO:  if (!actors_.empty()) actors_[activeActor_].sim.toggleTransferCaseRatio(); break;
    case B_LINK_HOOK:
        if (!actors_.empty()) { std::vector<mini::RigSim*> s; for (auto& a : actors_) s.push_back(&a.sim); mini::ToggleHooks(s, activeActor_); }
        break;
    case B_LINK_TIE:
        if (!actors_.empty()) { std::vector<mini::RigSim*> s; for (auto& a : actors_) s.push_back(&a.sim); mini::ToggleTies(s, activeActor_); }
        break;
    case B_LINK_ROPE:
        if (!actors_.empty()) { std::vector<mini::RigSim*> s; for (auto& a : actors_) s.push_back(&a.sim); mini::ToggleRopes(s, activeActor_); }
        break;
    default:
        if (id >= B_COL_ST_BASE && id < B_COL_ST_BASE + 7)
        {
            int st = id - B_COL_ST_BASE;
            if (cfg_.btnTheme != 7) {
                int pt = std::max(0, std::min(6, cfg_.btnTheme));
                for (int i = 0; i < 7; i++) cfg_.styleColors[i] = kThemeStyleMap[pt][i];
                cfg_.btnTheme = 7; cfg_.vividTheme = true;
            }
            cfg_.styleHex[st] = 0;
            cfg_.styleColors[st] = (cfg_.styleColors[st] + 1) % kNumBtnSwatches;
            saveSettings();
        }
        else if (id >= B_COL_HEX_BASE && id < B_COL_HEX_BASE + 7)
        {
            hexEditTarget_ = id - B_COL_HEX_BASE;
            activeInputReq_ = 8; inputFocusNonce_++;
        }
        else if (id >= B_SM_BIT_BASE && id < B_SM_BIT_BASE + 6)
        {
            int bi = id - B_SM_BIT_BASE;
            int nm = cfg_.slowMoMask ^ (1 << bi);
            if (nm & 0x3F) {
                cfg_.slowMoMask = nm & 0x3F;
                if (slowMoIdx_ == bi && !(cfg_.slowMoMask & (1 << bi))) slowMoIdx_ = -1;
                saveSettings();
            }
        }
        else if (id >= B_REPO_DL_BASE && id < B_REPO_DL_BASE + 20)
        {
            int fi = id - B_REPO_DL_BASE;
            bool isMap = repo_.isSelectedTerrain();
            std::string dstDir = isMap ? writableTerrainsDir_ : writableModsDir_;
            if (dstDir.empty()) dstDir = dirs_.empty() ? "." : dirs_.back();
            MakeDirs(dstDir);
            repo_.startDownload(fi, cfg_.repoUseModsDir ? (dstDir) : (writableModsDir_.empty() ? (dstDir) : (writableModsDir_ + "/_cache")));
        }
        else if (id >= B_BIND_ROW_BASE && id < B_BIND_ROW_BASE + KA_COUNT)
        {
            int bi = id - B_BIND_ROW_BASE;
            captureBindIdx_ = (captureBindIdx_ == bi) ? -1 : bi;
        }
        else if (id == B_TUNE_CLOSE) { tuneVehIdx_ = -1; }
        else if (id == B_TUNE_SPAWN)
        {
            if (tuneVehIdx_ >= 0 && tuneVehIdx_ < (int)scan_.entries.size())
            {
                pendingSpawnIdx_ = tuneVehIdx_;
                pendingSpawnAdd_ = (spawnMode_ != SP_REPLACE);
                pendingSpawnWait_ = 1;
                tuneVehIdx_ = -1;
            }
        }
        else if (id == B_TUNE_SEC && tuneVehIdx_ >= 0 && tuneVehIdx_ < (int)scan_.entries.size())
        {
            auto& tc = vehTuneCfg_[tuneVehIdx_];
            int n = (int)scan_.entries[tuneVehIdx_].sectionConfigs.size();
            if (n > 0) tc.secIdx = (tc.secIdx + 2) % (n + 1) - 1;
        }
        else if (id == B_TUNE_SKIN && tuneVehIdx_ >= 0)
        {
            buttonPressed(B_VEH_SKIN_BASE + tuneVehIdx_);
        }
        else if (id == B_TUNE_TU && tuneVehIdx_ >= 0 && tuneVehIdx_ < (int)scan_.entries.size())
        {
            auto& tc = vehTuneCfg_[tuneVehIdx_];
            const auto& lst = scan_.entries[tuneVehIdx_].tuneupIndices;
            if (!lst.empty())
            {
                int pos = -1;
                for (size_t k = 0; k < lst.size(); k++) if (lst[k] == tc.tuneIdx) { pos = (int)k; break; }
                tc.tuneIdx = (pos + 1 < (int)lst.size()) ? lst[pos + 1] : -1;
                tc.addonIdxs.clear();
                if (tc.tuneIdx >= 0 && tc.tuneIdx < (int)scan_.tuneups.size())
                {
                    for (const std::string& an : scan_.tuneups[tc.tuneIdx].addons)
                        for (int ai : scan_.entries[tuneVehIdx_].addonIndices)
                            if (tex::LowerStr(scan_.addons[ai].filename) == tex::LowerStr(an)) tc.addonIdxs.push_back(ai);
                }
            }
        }
        else if (id >= B_TUNE_ADDON_BASE && id < B_TUNE_ADDON_BASE + 50 && tuneVehIdx_ >= 0 && tuneVehIdx_ < (int)scan_.entries.size())
        {
            size_t k = (size_t)(id - B_TUNE_ADDON_BASE);
            const auto& ads = scan_.entries[tuneVehIdx_].addonIndices;
            if (k < ads.size())
            {
                int ai = ads[k];
                auto& vec = vehTuneCfg_[tuneVehIdx_].addonIdxs;
                auto it = std::find(vec.begin(), vec.end(), ai);
                if (it != vec.end()) vec.erase(it); else vec.push_back(ai);
            }
        }
        else if (id >= B_VEH_TUNE_BASE && id < B_TUNE_ADDON_BASE)
        {
            int vi = id - B_VEH_TUNE_BASE;
            if (vi >= 0 && vi < (int)scan_.entries.size()) tuneVehIdx_ = vi;
        }
        else if (id >= B_VEH_SKIN_BASE)
        {
            size_t vi = (size_t)(id - B_VEH_SKIN_BASE);
            if (vi < scan_.entries.size() && !scan_.entries[vi].skinIndices.empty())
            {
                if (selSkinPerEntry_.size() != scan_.entries.size())
                    selSkinPerEntry_.assign(scan_.entries.size(), -1);
                const auto& lst = scan_.entries[vi].skinIndices;
                int cur = selSkinPerEntry_[vi];
                if (cur < 0) selSkinPerEntry_[vi] = lst[0];
                else
                {
                    int next = -1;
                    for (size_t k = 0; k + 1 < lst.size(); k++)
                        if (lst[k] == cur) { next = lst[k + 1]; break; }
                    selSkinPerEntry_[vi] = next;
                }
            }
        }
        break;
    }
}



void Game::enqueueTextInput(int reqId, bool submit, const std::string& text)
{
    std::lock_guard<std::mutex> lk(textInputMtx_);
    pendingTextInputs_.push_back({reqId, submit, text});
}

TextBarSpec Game::textBarSpec() const
{
    TextBarSpec sp;
    if ((editHudMode_ && activeInputReq_ != 8) || mapLoading_.load() || mapUploading_) return sp;

    if (activeInputReq_ >= 1 && activeInputReq_ <= 8)
    {
        float m = 10 * sc_;
        sp.visible = true;
        sp.x = (int)m;
        sp.y = (int)(6 * sc_);
        sp.w = std::max(260, (int)(W_ - 2 * m));
        sp.h = std::max(44, (int)(40 * sc_));
        sp.reqId = activeInputReq_;
        sp.textRev = inputFocusNonce_;
        sp.focusNow = (inputFocusNonce_ != 0);
        sp.showButtons = true;
        if (activeInputReq_ == 1)      { sp.hint = "Server Host / IP"; sp.text = cfg_.mpHost; }
        else if (activeInputReq_ == 2) { sp.hint = "Server Port"; sp.text = mpPortStr_; sp.numeric = true; }
        else if (activeInputReq_ == 3) { sp.hint = "Server Password"; sp.text = cfg_.mpPass; sp.isPassword = true; }
        else if (activeInputReq_ == 4) { sp.hint = "Player Nickname"; sp.text = cfg_.mpUser; }
        else if (activeInputReq_ == 5) { sp.hint = "RoR User Token"; sp.text = cfg_.mpToken; sp.isPassword = true; }
        else if (activeInputReq_ == 6) { sp.hint = "Search mods (e.g. bmw)..."; sp.text = repo_.search_; }
        else if (activeInputReq_ == 7) { sp.hint = "Type chat message..."; sp.text = ""; }
        else if (activeInputReq_ == 8) {
            sp.hint = "HEX color (#RRGGBB, empty=Auto)";
            uint32_t curHx = 0;
            if (hexEditTarget_ >= 0 && hexEditTarget_ < 7) curHx = cfg_.styleHex[hexEditTarget_];
            else if (hexEditTarget_ == 7) curHx = cfg_.textHex;
            else if (hexEditTarget_ >= 100 && hexEditTarget_ - 100 < HS_COUNT && cfg_.hudPreset > 0)
                curHx = cfg_.hudPresets[cfg_.hudPreset][hexEditTarget_ - 100].hexColor;
            sp.text = (curHx & 0x01000000u) ? FormatHexColor(curHx) : "#";
        }
        return sp;
    }
    return sp;
}

void Game::keyEvent(int kc, bool down)
{
    if (captureBindIdx_ >= 0 && captureBindIdx_ < KA_COUNT)
    {
        if (down && kc > 0 && kc < 256) { cfg_.keyBinds[captureBindIdx_] = kc; captureBindIdx_ = -1; saveSettings(); }
        return;
    }
    if (!cfg_.enableKeyboard) return;
    if (kc >= 0 && kc < 256) keys_[kc] = down;
    if (!down || !inDrive() || actors_.empty()) return;
    auto isFree = [&](int code) { for (int i = 0; i < KA_COUNT; i++) if (cfg_.keyBinds[i] == code) return false; return true; };
    const int* kb = cfg_.keyBinds;
    if (kc == kb[KA_IGNITION]) buttonPressed(B_ENG_IGN);
    else if (kc == kb[KA_PARKBRAKE]) handbrakeToggle_ = !handbrakeToggle_;
    else if (kc == kb[KA_GEAR_MODE]) buttonPressed(B_GB_MODE);
    else if (kc == kb[KA_SHIFT_DN]) { if (actors_[activeActor_].sim.gearboxMode() == 0) actors_[activeActor_].gearMode = std::max(-1, actors_[activeActor_].gearMode - 1); else buttonPressed(B_SHIFT_DN); }
    else if (kc == kb[KA_SHIFT_UP] || (kc == 33 && isFree(33))) { if (actors_[activeActor_].sim.gearboxMode() == 0) actors_[activeActor_].gearMode = std::min(1, actors_[activeActor_].gearMode + 1); else buttonPressed(B_SHIFT_UP); }
    else if (kc == kb[KA_LIGHTS]) buttonPressed(B_LIGHTS);
    else if (kc == kb[KA_BLINK_L]) actors_[activeActor_].sim.toggleBlink(1);
    else if (kc == kb[KA_BLINK_R]) actors_[activeActor_].sim.toggleBlink(2);
    else if (kc == kb[KA_BLINK_HZ]) actors_[activeActor_].sim.toggleBlink(3);
    else if (kc == kb[KA_BEACON]) buttonPressed(B_BEACON);
    else if (kc == kb[KA_CAM]) buttonPressed(B_CAM);
    else if (kc == kb[KA_CAM_CTR]) buttonPressed(B_CAM_CTR);
    else if (kc == kb[KA_NEXT_CAR] || (kc == 61 && isFree(61))) buttonPressed(B_NEXT_CAR);
    else if (kc == kb[KA_WIRE]) buttonPressed(B_WIRE);
    else if (kc == kb[KA_RESET]) buttonPressed(B_RESET);
    else if (kc == kb[KA_REPAIR]) { if (keys_[57] || keys_[58]) { liveRepairActive_ = !liveRepairActive_; if (!liveRepairActive_) { repairInitDone_ = false; accum_ = 0; } } else if (liveRepairActive_) { liveRepairActive_ = false; repairInitDone_ = false; accum_ = 0; } }
    else if (kc == 62 && isRepairActive()) { buttonPressed(B_REP_SNAP); }
    else if (kc == kb[KA_GRAB]) buttonPressed(B_GRAB);
    else if (kc == kb[KA_MAP]) buttonPressed(B_MAP_TOG);
    else if (kc == kb[KA_DIFF]) buttonPressed(B_DIFF_TOG);
    else if (kc == kb[KA_TCASE]) buttonPressed(B_TCASE_4WD);
    else if (kc == kb[KA_LINK]) { buttonPressed(B_LINK_HOOK); buttonPressed(B_LINK_TIE); buttonPressed(B_LINK_ROPE); }
    else if (kc == 70 && isFree(70)) buttonPressed(B_ZOOMIN);
    else if (kc == 69 && isFree(69)) buttonPressed(B_ZOOMOUT);
}

void Game::touch(int id, int action, float x, float y)
{
    if (action == TOUCH_DOWN)
    {
        Touch t{x, y, x, y, 0, false, 0};
        if (editHudMode_)
        {
            for (const Btn& b : btns_)
            {
                if (!b.r.hit(x, y)) continue;
                if (b.id == B_HUD_PRESET || b.id == B_HUD_SZ_M || b.id == B_HUD_SZ_P ||
                    b.id == B_HUD_COLOR || b.id == B_HUD_COLOR || b.id == B_HUD_HIDE || b.id == B_HUD_HEX || b.id == B_HUD_RESET || b.id == B_HUD_DONE)
                { t.owner = 1; t.btn = b.id; break; }
                int sl = btnIdToHudSlot(b.id);
                if (sl >= 0)
                {
                    t.owner = 7; t.btn = b.id;
                    editHudSel_ = sl;
                    editHudOffX_ = (b.r.x + b.r.w * 0.5f) - x;
                    editHudOffY_ = (b.r.y + b.r.h * 0.5f) - y;
                    if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
                    auto& hc = cfg_.hudPresets[cfg_.hudPreset][sl];
                    if (!hc.custom)
                    {
                        hc.cx = (b.r.x + b.r.w * 0.5f) / (float)W_;
                        hc.cy = (b.r.y + b.r.h * 0.5f) / (float)H_;
                        hc.scale = 1.0f;
                        hc.custom = true;
                    }
                    break;
                }
            }
            if (t.owner == 0) {
                for (int sl = HS_HUD_SPEEDO; sl <= HS_HUD_CHAT; sl++) {
                    Rect dr = defaultHudInfoRect(sl);
                    Rect hr = applyHudSlot(sl, dr);
                    if (hr.hit(x, y)) {
                        t.owner = 7; editHudSel_ = sl;
                        editHudOffX_ = (hr.x + hr.w * 0.5f) - x;
                        editHudOffY_ = (hr.y + hr.h * 0.5f) - y;
                        if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
                        auto& hc = cfg_.hudPresets[cfg_.hudPreset][sl];
                        if (!hc.custom) {
                            hc.cx = (hr.x + hr.w * 0.5f) / (float)W_;
                            hc.cy = (hr.y + hr.h * 0.5f) / (float)H_;
                            hc.scale = 1.0f; hc.custom = true;
                        }
                        break;
                    }
                }
            }
            touches_[id] = t;
            if (t.owner == 1) buttonPressed(t.btn);
            return;
        }
        for (const Btn& b : btns_)
            if (b.r.hit(x, y)) { t.owner = 1; t.btn = b.id; break; }
        if (t.owner == 0)
        {
            if (state_ == MENU) {
                t.owner = 3;
                scrollSuppressTap_ = (cfg_.smoothScroll && std::fabs(scrollVel_) > 45.0f * sc_);
                scrollVel_ = 0.0f;
                scrollDragging_ = true;
                lastTouchMoveSec_ = nowSec();
            }
            else if (state_ == DRIVE && showMap_)
            {
                if (surveyMapRect().hit(x, y)) t.owner = 6;
            }
            else if (grabMode_ && !actors_.empty())
            {
                float sx, sy, dist;
                int hitN = pickNode(actors_[activeActor_], x, y, 36.0f * sc_, sx, sy, dist);
                if (hitN >= 0 && !holdGrab_)
                {
                    t.owner = 4;
                    cursorX_ = x; cursorY_ = y;
                    grabNode_ = hitN;
                    grabDist_ = dist;
                    grabTouchId_ = id;
                }
                else t.owner = 5;
            }
            else t.owner = 2;
        }
        if (t.owner == 1 && (t.btn == B_RAD_ACT || t.btn == B_RAD_CAR))
        {
            float R = 128.0f * sc_;
            radialOpen_ = (t.btn == B_RAD_ACT) ? 1 : 2;
            radialTouchId_ = id;
            radialSel_ = -1;
            radialCX_ = std::max(R + 12.0f * sc_, std::min((float)W_ - R - 12.0f * sc_, x));
            radialCY_ = std::max(R + 12.0f * sc_, std::min((float)H_ - R - 12.0f * sc_, y));
        }
        touches_[id] = t;
        if (t.owner == 1)
        {
            if (t.btn == B_GRAB_HOLD)
            {
                holdGrab_ = true;
                if (grabNode_ < 0 && hoverNode_ >= 0)
                {
                    grabNode_ = hoverNode_;
                    grabDist_ = hoverDist_;
                    cursorX_ = hoverSX_;
                    cursorY_ = hoverSY_;
                }
            }
            else if (t.btn == B_RESET_POS)
            {
                rposTouchId_ = id; rposHoldSec_ = 0.0f; rposWasHeld_ = false;
            }
            else if (t.btn != B_GAS && t.btn != B_BRAKE && t.btn != B_HAND && t.btn != B_CHAR_JUMP && t.btn != B_LEFT && t.btn != B_RIGHT &&
                     t.btn != B_HORN && t.btn != B_ENG_START && t.btn != B_CLUTCH && t.btn != B_ELEV_UP && t.btn != B_ELEV_DN && t.btn != B_RUD_L && t.btn != B_RUD_R &&
                     t.btn != B_REP_FWD && t.btn != B_REP_BACK && t.btn != B_REP_LEFT && t.btn != B_REP_RIGHT && t.btn != B_REP_UP && t.btn != B_REP_DN && t.btn != B_REP_ROT_L && t.btn != B_REP_ROT_R &&
                     t.btn != B_RAD_ACT && t.btn != B_RAD_CAR && !(t.btn >= B_CMD_HOLD_BASE && t.btn <= B_CMD_HOLD_BASE + 96))
                buttonPressed(t.btn);
        }
        return;
    }
    auto it = touches_.find(id);
    if (it == touches_.end()) return;
    Touch& t = it->second;
    if (action == TOUCH_MOVE)
    {
        float dx = x - t.x, dy = y - t.y;
        if (std::fabs(x - t.sx) + std::fabs(y - t.sy) > 12 * sc_) t.moved = true;
        if (id == rposTouchId_)
        {
            bool wasHeld = rposWasHeld_;
            rposTouchId_ = -1; rposHoldSec_ = 0.0f; rposWasHeld_ = false;
            if (!wasHeld) buttonPressed(B_RESET_POS);
        }
        if (id == radialTouchId_ && radialOpen_ > 0)
        {
            float rx = x - radialCX_, ry = y - radialCY_;
            float dist = std::hypot(rx, ry);
            if (dist < 26.0f * sc_) radialSel_ = -1;
            else
            {
                float ang = std::atan2(ry, rx);
                if (ang < 0.0f) ang += 6.2831853f;
                radialSel_ = ((int)std::floor((ang + 0.3926991f) / 0.7853982f)) & 7;
            }
        }
        else if (t.owner == 3) {
            scroll_ -= dy;
            if (cfg_.smoothScroll) {
                double tNow = nowSec();
                float dtM = (float)std::max(0.004, std::min(0.1, tNow - lastTouchMoveSec_));
                lastTouchMoveSec_ = tNow;
                float maxV = 3800.0f * sc_;
                float vy = std::max(-maxV, std::min(maxV, (-dy) / dtM));
                scrollVel_ = scrollVel_ * 0.45f + vy * 0.55f;
            } else {
                scrollVel_ = 0.0f;
            }
        }
        else if (t.owner == 7 && editHudMode_ && editHudSel_ >= 0 && editHudSel_ < HS_COUNT)
        {
            auto& hc = cfg_.hudPresets[std::min(3, std::max(1, cfg_.hudPreset))][editHudSel_];
            float ncx = std::min((float)W_ - 16.0f, std::max(16.0f, x + editHudOffX_));
            float ncy = std::min((float)H_ - 16.0f, std::max(16.0f, y + editHudOffY_));
            hc.cx = ncx / (float)W_;
            hc.cy = ncy / (float)H_;
            hc.custom = true;
        }
        else if (t.owner == 2)
        {
            float sx = cfg_.camInvertX ? -1.0f : 1.0f;
            float sy = cfg_.camInvertY ? -1.0f : 1.0f;
            camYaw_ -= dx * 0.006f * sx;
            if (camMode_ == CAM_CINE)
                camPitch_ = std::min(0.9f, std::max(-0.9f, camPitch_ - dy * 0.006f * sy));
            else
                camPitch_ = std::min(1.3f, std::max(-0.5f, camPitch_ + dy * 0.006f * sy));
        }
        else if (t.owner == 4)
        {
            cursorX_ = std::min(std::max(x, 0.0f), (float)W_);
            cursorY_ = std::min(std::max(y, 0.0f), (float)H_);
        }
        else if (t.owner == 5)
        {
            cursorX_ = std::min(std::max(cursorX_ + dx, 0.0f), (float)W_);
            cursorY_ = std::min(std::max(cursorY_ + dy, 0.0f), (float)H_);
        }
        else if (t.owner == 6 && mapZoom_ > 1.05f)
        {
            Rect mr = surveyMapRect();
            float x0, z0, x1, z1;
            getSurveyBounds(x0, z0, x1, z1);
            mapCenterX_ -= (dx / std::max(1.0f, mr.w)) * (x1 - x0);
            mapCenterZ_ -= (dy / std::max(1.0f, mr.h)) * (z1 - z0);
        }
        t.x = x; t.y = y;
    }
    else
    {
        if (t.owner == 3) {
            scrollDragging_ = false;
            if (scrollSuppressTap_) { t.moved = true; scrollSuppressTap_ = false; }
            if (!cfg_.smoothScroll || (nowSec() - lastTouchMoveSec_) > 0.09) scrollVel_ = 0.0f;
            if (std::fabs(scrollVel_) < 55.0f * sc_) scrollVel_ = 0.0f;
        }
        if (t.owner == 3 && !t.moved)
        {
            if (menuTab_ == TAB_VEHICLES && tuneVehIdx_ < 0)
            {
                float listTop = 140 * sc_;
                float rowH = 52 * sc_;
                int row = (int)((y - listTop + scroll_) / rowH);
                if (y >= listTop && row >= 0 && (size_t)row < scan_.entries.size() && pendingSpawnIdx_ < 0 && !mapLoading_.load() && !mapUploading_)
                {
                    pendingSpawnIdx_ = row;
                    pendingSpawnAdd_ = (spawnMode_ != SP_REPLACE);
                    pendingSpawnWait_ = 1;
                    status_ = "Spawning " + scan_.entries[row].label + " ...";
                }
            }
            else if (menuTab_ == TAB_MAPS)
            {
                float listTop = 98 * sc_;
                float rowH = 52 * sc_;
                int row = (int)((y - listTop + scroll_) / rowH);
                if (y >= listTop && row >= 0 && row <= (int)scan_.terrains.size() && !mapLoading_.load() && !mapUploading_ && pendingMapIdx_ == -999)
                {
                    pendingMapIdx_ = row - 1;
                    status_ = (row == 0) ? "Switching to Flat Test Arena..." : ("Preparing map: " + scan_.terrains[row - 1].label + " ...");
                }
            }
            else if (menuTab_ == TAB_REPO && !repo_.inDetail() && !repo_.busy())
            {
                float listTop = 140 * sc_, rowH = 58 * sc_;
                float listBottom = H_ - 72 * sc_;
                int row = (int)((y - listTop + scroll_) / rowH);
                if (y >= listTop && y <= listBottom && row >= 0 && row < (int)repo_.filtered_.size())
                { repoListScroll_ = scroll_; { scroll_ = 0; scrollVel_ = 0.0f; } repo_.openResource(repo_.filtered_[row], dirs_); }
            }
            else if (menuTab_ == TAB_MULTI && mpSubTab_ == 0 && !net_.listBusy() && net_.state() == rornet::NetClient::ST_OFFLINE)
            {
                float listTop = 140 * sc_, rowH = 54 * sc_, listBottom = H_ - 72 * sc_;
                int row = (int)((y - listTop + scroll_) / rowH);
                if (y >= listTop && y <= listBottom && row >= 0 && row < (int)net_.servers_.size())
                {
                    const auto& sv = net_.servers_[row];
                    cfg_.mpHost = sv.ip; cfg_.mpPort = sv.port; mpPortStr_ = std::to_string(sv.port);
                    saveSettings();
                    if (sv.compatible && !sv.hasPassword)
                        net_.connectTo(cfg_.mpHost, cfg_.mpPort, cfg_.mpUser, cfg_.mpPass, cfg_.mpToken);
                    else { mpSubTab_ = 1; { scroll_ = 0; scrollVel_ = 0.0f; } }
                }
            }
        }
        if (t.owner == 6 && !t.moved && state_ == DRIVE && showMap_ && !actors_.empty())
        {
            Rect mr = surveyMapRect();
            if (mr.hit(x, y))
            {
                float x0, z0, x1, z1;
                getSurveyBounds(x0, z0, x1, z1);
                float wx = x0 + ((x - mr.x) / std::max(1.0f, mr.w)) * (x1 - x0);
                float wz = z0 + ((y - mr.y) / std::max(1.0f, mr.h)) * (z1 - z0);
                Actor& act = actors_[activeActor_];
                act.sim.teleportTo(wx, wz);
                act.unstable = false;
                mini::Stats st = act.sim.stats();
                tgtX_ = st.com_x; tgtY_ = st.com_y; tgtZ_ = st.com_z;
                camSmoothInit_ = false;
                showMap_ = false;
                char tb[64];
                std::snprintf(tb, sizeof(tb), "Teleported to (%.0f, %.0f)", wx, wz);
                mapToastMsg_ = tb;
                mapToastTimer_ = 2.5f;
            }
        }
        if (id == radialTouchId_ && radialOpen_ > 0)
        {
            int mId = radialOpen_, sel = radialSel_;
            radialOpen_ = 0; radialTouchId_ = -1; radialSel_ = -1;
            if (sel >= 0) triggerRadialItem(mId, sel);
        }
        if (id == grabTouchId_) grabTouchId_ = -1;
        bool wasHold = (t.owner == 1 && t.btn == B_GRAB_HOLD);
        touches_.erase(it);
        if (wasHold)
        {
            bool stillHolding = false;
            for (const auto& kv : touches_) if (kv.second.owner == 1 && kv.second.btn == B_GRAB_HOLD) stillHolding = true;
            holdGrab_ = stillHolding;
        }
        if (grabTouchId_ < 0 && !holdGrab_)
        {
            grabNode_ = -1;
            if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        }
    }
}

bool Game::back()
{
    if (editHudMode_) { buttonPressed(B_HUD_DONE); return true; }
    if (state_ == DRIVE)
    {
        if (activeInputReq_ > 0) { activeInputReq_ = 0; return true; }
        if (showMap_) { showMap_ = false; return true; }
        grabNode_ = -1; grabTouchId_ = -1; holdGrab_ = false;
        if (!actors_.empty()) actors_[activeActor_].sim.active_grab.node = -1;
        state_ = MENU;
        return true;
    }
    if (state_ == MENU && menuTab_ == TAB_SETTINGS && showBindsMenu_)
    {
        if (captureBindIdx_ >= 0) { captureBindIdx_ = -1; return true; }
        showBindsMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } return true;
    }
    if (state_ == MENU && menuTab_ == TAB_SETTINGS && showGfxMenu_)
    {
        showGfxMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } return true;
    }
    if (state_ == MENU && menuTab_ == TAB_SETTINGS && showColorMenu_)
    {
        activeInputReq_ = 0; showColorMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } return true;
    }
    if (state_ == MENU && menuTab_ == TAB_SETTINGS && showSlowMoMenu_)
    {
        showSlowMoMenu_ = false; { scroll_ = 0; scrollVel_ = 0.0f; } return true;
    }
    if (state_ == MENU && activeInputReq_ > 0) { activeInputReq_ = 0; return true; }
    if (state_ == MENU && menuTab_ == TAB_REPO && repo_.inDetail())
    {
        repo_.closeDetail();
        if (!repo_.inDetail()) scroll_ = repoListScroll_;
        return true;
    }
    if (state_ == MENU && menuTab_ != TAB_VEHICLES) { menuTab_ = TAB_VEHICLES; return true; }
    return false;
}

void Game::updateControls()
{
    if (actors_.empty()) return;
    if (camMode_ == CAM_FREE) { btnSteerState_ = 0.0f; lastSteerSec_ = nowSec(); actors_[activeActor_].sim.controls = mini::Controls{}; return; }
    if (isRepairActive()) { btnSteerState_ = 0.0f; lastSteerSec_ = nowSec(); actors_[activeActor_].sim.controls = mini::Controls{}; return; }
    if (onFoot_) {
        btnSteerState_ = 0.0f; lastSteerSec_ = nowSec();
        static double lastBobSec = nowSec();
        double curS = nowSec();
        float bdt = (float)std::max(0.002, std::min(0.05, curS - lastBobSec));
        lastBobSec = curS;
        bool gas=false, brake=false, left=false, right=false, jump=false;
        for (auto& kv : touches_) for (const Btn& b : btns_) {
            if (!b.r.hit(kv.second.x, kv.second.y)) continue;
            if (b.id == B_GAS) gas = true; else if (b.id == B_BRAKE) brake = true;
            else if (b.id == B_LEFT) left = true; else if (b.id == B_RIGHT) right = true;
            else if (b.id == B_CHAR_JUMP || b.id == B_HAND) jump = true;
        }
        if (cfg_.enableKeyboard) {
            if (keys_[cfg_.keyBinds[KA_GAS]]) gas = true; if (keys_[cfg_.keyBinds[KA_BRAKE]]) brake = true;
            if (keys_[cfg_.keyBinds[KA_LEFT]]) left = true; if (keys_[cfg_.keyBinds[KA_RIGHT]]) right = true;
            if (keys_[cfg_.keyBinds[KA_HANDBRAKE]]) jump = true;
        }
        bobYaw_ += ((right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f)) * 2.4f * bdt;
        float mv = (gas ? 1.0f : 0.0f) - (brake ? 1.0f : 0.0f);
        float lookAng = bobYaw_ + camYaw_;
        float spd = 5.4f;
        bobX_ += std::sin(lookAng) * mv * spd * bdt;
        bobZ_ -= std::cos(lookAng) * mv * spd * bdt;
        bobMoving_ = (std::fabs(mv) > 0.1f);
        bobTurning_ = (!bobMoving_ && (left || right));
        if (bobMoving_) bobPhase_ += bdt * 11.0f;
        bobAnimTime_ += bdt;
        float gY = terrain_.loaded ? terrain_.field.sampleSurfaceBelow(bobX_, bobZ_, bobY_ + 1.5f, false) : 0.0f;
        bool inWat = terrain_.loaded && terrain_.field.hasWater && bobY_ < terrain_.field.waterY - 1.1f;
        bobSwimming_ = inWat;
        if (inWat) {
            bobVy_ += ((jump ? 10.0f : 2.5f) - bobVy_ * 4.0f) * bdt;
            bobY_ += bobVy_ * bdt;
            if (bobY_ < gY) { bobY_ = gY; bobVy_ = 0; }
        } else {
            if (jump && bobGrounded_) { bobVy_ = 5.4f; bobGrounded_ = false; }
            bobVy_ -= 9.81f * bdt; bobY_ += bobVy_ * bdt;
            if (bobY_ <= gY) { bobY_ = gY; bobVy_ = 0; bobGrounded_ = true; } else bobGrounded_ = false;
        }
        for (const auto& ac : actors_) {
            if (ac.unstable) continue;
            auto st = ac.sim.stats();
            if (bobX_ > st.min_x-0.35f && bobX_ < st.max_x+0.35f && bobZ_ > st.min_z-0.35f && bobZ_ < st.max_z+0.35f && bobY_ < st.max_y && bobY_ + 1.8f > st.min_y) {
                float dx = bobX_ - st.com_x, dz = bobZ_ - st.com_z, dl = std::hypot(dx, dz);
                if (dl > 1e-4f) { bobX_ += (dx/dl)*0.12f; bobZ_ += (dz/dl)*0.12f; }
            }
        }
        mini::Controls zeroC{}; zeroC.handbrake = handbrakeToggle_;
        actors_[activeActor_].sim.controls = zeroC;
        return;
    }
    mini::Controls ctl; bool gas = false, brake = false, left = false, right = false, hand = false;
    bool starterHeld = false, clutchHeld = false, elevUp = false, elevDn = false, rudL = false, rudR = false;
    actors_[activeActor_].sim.clearCommandInputs();
    for (auto& kv : touches_)
    {
        const Touch& t = kv.second;
        for (const Btn& b : btns_)
        {
            if (!b.r.hit(t.x, t.y)) continue;
            if (b.id == B_GAS) gas = true;
            else if (b.id == B_BRAKE) brake = true;
            else if (b.id == B_HAND) hand = true;
            else if (b.id == B_LEFT) left = true;
            else if (b.id == B_RIGHT) right = true;
            else if (b.id == B_ENG_START) starterHeld = true;
            else if (b.id == B_CLUTCH) clutchHeld = true;
            else if (b.id == B_ELEV_UP) elevUp = true;
            else if (b.id == B_ELEV_DN) elevDn = true;
            else if (b.id == B_RUD_L) rudL = true;
            else if (b.id == B_RUD_R) rudR = true;
            else if (b.id >= B_CMD_HOLD_BASE && b.id <= B_CMD_HOLD_BASE + 96)
                actors_[activeActor_].sim.setCommandInput(b.id - B_CMD_HOLD_BASE, 1.0f);
        }
    }
    if (cfg_.enableKeyboard)
    {
        auto isFree = [&](int code) { for (int i = 0; i < KA_COUNT; i++) if (cfg_.keyBinds[i] == code) return false; return true; };
        const int* kb = cfg_.keyBinds;
        if (keys_[kb[KA_GAS]]   || (keys_[19] && isFree(19))) gas = true;
        if (keys_[kb[KA_BRAKE]] || (keys_[20] && isFree(20))) brake = true;
        if (keys_[kb[KA_LEFT]]  || (keys_[21] && isFree(21))) left = true;
        if (keys_[kb[KA_RIGHT]] || (keys_[22] && isFree(22))) right = true;
        if (keys_[kb[KA_HANDBRAKE]] || handbrakeToggle_) hand = true;
        if (keys_[kb[KA_STARTER]] || (keys_[66] && isFree(66))) starterHeld = true;
        if (keys_[kb[KA_CLUTCH]]  || (keys_[60] && isFree(60))) clutchHeld = true;
        for (int fk = 0; fk < 12; fk++)
            if (keys_[131 + fk]) actors_[activeActor_].sim.setCommandInput(fk + 1, 1.0f);
    }
    ctl.throttle = gas ? 1.0f : 0.0f;
    ctl.brake = brake ? 1.0f : 0.0f;
    {
        float rawSteer = (right ? 1.0f : 0.0f) - (left ? 1.0f : 0.0f);
        double curSteerSec = nowSec();
        float sdt = (lastSteerSec_ > 0.0) ? (float)std::max(0.001, std::min(0.05, curSteerSec - lastSteerSec_)) : (1.0f / 60.0f);
        lastSteerSec_ = curSteerSec;
        if (cfg_.steerSpeedPct <= 0 && cfg_.steerReturnPct <= 0 && cfg_.steerSensPct == 100)
        {
            btnSteerState_ = rawSteer;
            ctl.steer = rawSteer;
        }
        else
        {
            float turnRate = (cfg_.steerSpeedPct <= 0) ? 1000.0f : (2.4f * (float)cfg_.steerSpeedPct * 0.01f);
            float retRate  = (cfg_.steerReturnPct <= 0) ? 1000.0f : (3.2f * (float)cfg_.steerReturnPct * 0.01f);
            if (std::fabs(rawSteer) > 0.01f)
            {
                float rate = (rawSteer * btnSteerState_ < 0.0f) ? std::max(turnRate, retRate) : turnRate;
                if (btnSteerState_ < rawSteer) btnSteerState_ = std::min(rawSteer, btnSteerState_ + rate * sdt);
                else if (btnSteerState_ > rawSteer) btnSteerState_ = std::max(rawSteer, btnSteerState_ - rate * sdt);
            }
            else
            {
                if (btnSteerState_ > 0.0f) btnSteerState_ = std::max(0.0f, btnSteerState_ - retRate * sdt);
                else if (btnSteerState_ < 0.0f) btnSteerState_ = std::min(0.0f, btnSteerState_ + retRate * sdt);
            }
            float sens = (float)cfg_.steerSensPct * 0.01f;
            float sAbs = std::min(1.0f, std::fabs(btnSteerState_));
            float shaped = sAbs;
            if (cfg_.steerSensPct != 100 && sAbs > 0.0f)
            {
                float gamma = (sens < 1.0f) ? (1.0f + (1.0f - sens) * 1.4f) : (1.0f / (1.0f + (sens - 1.0f) * 1.2f));
                shaped = std::pow(sAbs, gamma);
            }
            ctl.steer = std::max(-1.0f, std::min(1.0f, (btnSteerState_ < 0.0f ? -shaped : shaped)));
        }
    }
    ctl.reverse = (actors_[activeActor_].gearMode < 0);
    ctl.neutral = (actors_[activeActor_].gearMode == 0);
    ctl.handbrake = hand;
    Actor& curAct = actors_[activeActor_];
    if (curAct.sim.isAircraft())
    {
        if (gas)   curAct.aeroThrottle = std::min(1.0f, curAct.aeroThrottle + 0.022f);
        if (brake) curAct.aeroThrottle = std::max(0.0f, curAct.aeroThrottle - 0.028f);
        ctl.brake = (brake && curAct.aeroThrottle <= 0.02f) ? 1.0f : 0.0f;
        ctl.aero_throttle = curAct.aeroThrottle;
        ctl.airbrake = curAct.airbrakeState;
        ctl.reverser = curAct.sim.controls.reverser;
        ctl.flap_step = curAct.sim.controls.flap_step;
        ctl.aileron = ctl.steer;
        float manRud = (rudR ? 1.0f : 0.0f) - (rudL ? 1.0f : 0.0f);
        ctl.rudder = (std::fabs(manRud) > 0.01f) ? manRud : (ctl.steer * 0.35f);
        if (std::fabs(manRud) > 0.01f) ctl.steer = manRud;
        ctl.elevator = (elevUp ? 1.0f : 0.0f) - (elevDn ? 1.0f : 0.0f);
        if (cfg_.enableKeyboard)
        {
            if (keys_[19] || keys_[51]) ctl.elevator = -1.0f;
            if (keys_[20] || keys_[47]) ctl.elevator =  1.0f;
            if (keys_[54]) { ctl.rudder = -1.0f; ctl.steer = -1.0f; }
            if (keys_[52]) { ctl.rudder =  1.0f; ctl.steer =  1.0f; }
        }
    }
    else if (curAct.sim.isBoat())
    {
        ctl.rudder = ctl.steer;
    }

    aiAllSims_.clear();
    if (aiAllSims_.capacity() < actors_.size()) aiAllSims_.reserve(actors_.size());
    for (const Actor& a : actors_) aiAllSims_.push_back(&a.sim);
    const auto& allSims = aiAllSims_;
    const mini::RigSim* playerSim = &actors_[activeActor_].sim;

    for (size_t i = 0; i < actors_.size(); i++)
    {
        if (actors_[i].isRemote) continue;
        if ((int)i == activeActor_ && actors_[i].ai.mode == rorai::AI_OFF)
        {
            actors_[i].sim.controls = ctl;
            actors_[i].sim.setStarter(starterHeld);
            actors_[i].sim.setManualClutch(clutchHeld ? 1.0f : 0.0f);
        }
        else if (actors_[i].ai.mode != rorai::AI_OFF)
        {
            actors_[i].sim.clearCommandInputs();
            actors_[i].sim.setStarter(false);
            actors_[i].ai.update(actors_[i].sim, waypoints_, allSims, playerSim, 1.0f / 60.0f);
        }
        else
        {
            actors_[i].sim.clearCommandInputs();
            actors_[i].sim.setStarter(false);
            actors_[i].sim.controls.throttle = 0;
            actors_[i].sim.controls.brake = 0.25f;
            actors_[i].sim.controls.steer = 0;
            actors_[i].sim.controls.reverse = (actors_[i].gearMode < 0);
            actors_[i].sim.controls.neutral = (actors_[i].gearMode == 0);
        }
    }

    if (recWaypoints_)
    {
        mini::Stats st = actors_[activeActor_].sim.stats();
        if (st.finite && (!hasLastWp_ || std::hypot(st.com_x - lastWpX_, st.com_z - lastWpZ_) >= 10.0f))
        {
            waypoints_.push_back({st.com_x, st.com_y, st.com_z, -1.0f});
            lastWpX_ = st.com_x; lastWpZ_ = st.com_z; hasLastWp_ = true;
        }
    }

    if (grabMode_ && grabNode_ >= 0)
    {
        actors_[activeActor_].sim.active_grab.node = grabNode_;
        actors_[activeActor_].sim.active_grab.target = cursorToWorld(cursorX_, cursorY_, grabDist_);
        actors_[activeActor_].sim.active_grab.power = grabPowerVal();
    }
    else
    {
        actors_[activeActor_].sim.active_grab.node = -1;
    }
}

void Game::startPhysThread()
{
    if (physThreadStarted_) return;
    physThreadStarted_ = true;
    physQuit_ = false;
    physThread_ = std::thread([this]() {
        while (true) {
            double dtJob = 0.0;
            {
                std::unique_lock<std::mutex> lk(physMtx_);
                physCv_.wait(lk, [this]() { return physHasJob_ || physQuit_; });
                if (physQuit_) return;
                dtJob = physJobDt_;
                physHasJob_ = false;
                physBusy_ = true;
            }
            double t0 = nowSec();
            stepPhysics(dtJob);
            double ms = (nowSec() - t0) * 1000.0;
            {
                std::lock_guard<std::mutex> lk(physMtx_);
                physJobMs_ = ms;
                physBusy_ = false;
            }
            physCv_.notify_all();
        }
    });
}

void Game::waitPhysics()
{
    if (!physThreadStarted_) return;
    {
        std::unique_lock<std::mutex> lk(physMtx_);
        physCv_.wait(lk, [this]() { return !physHasJob_ && !physBusy_; });
        if (physJobMs_ > 0.0) {
            profPhysMs_ = profPhysMs_ * 0.90 + physJobMs_ * 0.10;
            physJobMs_ = 0.0;
        }
    }
}

void Game::stopPhysThread()
{
    if (!physThreadStarted_) return;
    {
        std::lock_guard<std::mutex> lk(physMtx_);
        physQuit_ = true;
        physHasJob_ = false;
    }
    physCv_.notify_all();
    if (physThread_.joinable()) physThread_.join();
    physThreadStarted_ = false;
    physBusy_ = false;
    physNeedsSync_ = false;
    stopPhysWorkers();
}

void Game::ensurePhysWorkers(size_t need)
{
    unsigned hw = std::thread::hardware_concurrency();
    size_t cap = (hw > 1) ? std::min<size_t>(5, hw - 1) : 1;
    size_t target = std::min(need, cap);
    while (physWorkers_.size() < target)
    {
        const size_t myWorkerIdx = physWorkers_.size();
        physWorkers_.emplace_back([this, myWorkerIdx]() {
            int myEpoch = 0;
            while (true)
            {
                int nSteps = 0;
                bool useSync = false;
                {
                    std::unique_lock<std::mutex> lk(wpMtx_);
                    wpCv_.wait(lk, [&]() { return wpQuit_ || wpEpoch_ != myEpoch; });
                    if (wpQuit_) return;
                    myEpoch = wpEpoch_;
                    nSteps = wpBatchSteps_;
                    useSync = wpUseSync_;
                }
                if (!useSync)
                {
                    while (true)
                    {
                        size_t k = wpNext_.fetch_add(1, std::memory_order_relaxed);
                        if (k >= wpList_.size()) break;
                        size_t ai = wpList_[k];
                        if (ai < actors_.size() && !actors_[ai].unstable && !actors_[ai].isRemote)
                        {
                            auto& sim = actors_[ai].sim;
                            for (int s = 0; s < nSteps; s++)
                                if (!sim.stepOrig()) break;
                        }
                    }
                }
                else
                {
                    const size_t nThr = physWorkers_.size() + 1;
                    const size_t nList = wpList_.size();
                    int curGen = 0;
                    for (int s = 0; s < nSteps; s++)
                    {
                        for (size_t k = myWorkerIdx + 1; k < nList; k += nThr)
                        {
                            size_t ai = wpList_[k];
                            if (ai < actors_.size() && !actors_[ai].unstable && !actors_[ai].isRemote)
                                actors_[ai].sim.stepOrig();
                        }
                        wpSyncDone_.fetch_add(1, std::memory_order_acq_rel);
                        int spins = 0;
                        while (wpSyncGen_.load(std::memory_order_acquire) == curGen)
                        {
                            if (spins < 256) {
#if defined(__aarch64__) || defined(__arm__)
                                asm volatile("yield" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
                                asm volatile("pause" ::: "memory");
#endif
                                spins++;
                            } else std::this_thread::yield();
                        }
                        curGen = wpSyncGen_.load(std::memory_order_acquire);
                        if (wpSyncStop_.load(std::memory_order_acquire)) break;
                    }
                }
                {
                    std::lock_guard<std::mutex> lk(wpMtx_);
                    if (--wpActive_ == 0) wpDoneCv_.notify_one();
                }
            }
        });
    }
}

void Game::stopPhysWorkers()
{
    if (physWorkers_.empty()) return;
    {
        std::lock_guard<std::mutex> lk(wpMtx_);
        wpQuit_ = true;
    }
    wpCv_.notify_all();
    for (auto& w : physWorkers_) if (w.joinable()) w.join();
    physWorkers_.clear();
    wpQuit_ = false;
    wpActive_ = 0;
}

void Game::runParallelOrigBatch(const std::vector<size_t>& idxs, int nSteps)
{
    if (idxs.empty() || nSteps <= 0) return;
    ensurePhysWorkers(idxs.size() - 1);
    {
        std::lock_guard<std::mutex> lk(wpMtx_);
        wpList_ = idxs;
        wpBatchSteps_ = nSteps;
        wpUseSync_ = false;
        wpNext_.store(0, std::memory_order_relaxed);
        wpActive_ = (int)physWorkers_.size();
        wpEpoch_++;
    }
    wpCv_.notify_all();
#ifdef ROR_USE_ORIG_PHYSICS
    ror_orig::StepWave(nSteps);
#endif
    while (true)
    {
        size_t k = wpNext_.fetch_add(1, std::memory_order_relaxed);
        if (k >= wpList_.size()) break;
        size_t ai = wpList_[k];
        if (ai < actors_.size() && !actors_[ai].unstable && !actors_[ai].isRemote)
        {
            auto& sim = actors_[ai].sim;
            for (int s = 0; s < nSteps; s++)
                if (!sim.stepOrig()) break;
        }
    }
    if (!physWorkers_.empty())
    {
        std::unique_lock<std::mutex> lk(wpMtx_);
        wpDoneCv_.wait(lk, [&]() { return wpActive_ == 0; });
    }
}

void Game::runParallelOrigSyncBatch(const std::vector<size_t>& idxs, int nSteps)
{
    if (idxs.empty() || nSteps <= 0) return;
    ensurePhysWorkers(idxs.size() - 1);
    const int nWorkers = (int)physWorkers_.size();
    {
        std::lock_guard<std::mutex> lk(wpMtx_);
        wpList_ = idxs;
        wpBatchSteps_ = nSteps;
        wpUseSync_ = true;
        wpSyncGen_.store(0, std::memory_order_release);
        wpSyncDone_.store(0, std::memory_order_relaxed);
        wpSyncStop_.store(0, std::memory_order_relaxed);
        wpNext_.store(0, std::memory_order_relaxed);
        wpActive_ = nWorkers;
        wpEpoch_++;
    }
    if (nWorkers > 0) wpCv_.notify_all();
    const size_t nThr = (size_t)nWorkers + 1;
    const size_t nList = wpList_.size();
    for (int s = 0; s < nSteps; s++)
    {
        for (size_t k = 0; k < nList; k += nThr)
        {
            size_t ai = wpList_[k];
            if (ai < actors_.size() && !actors_[ai].unstable && !actors_[ai].isRemote)
                actors_[ai].sim.stepOrig();
        }
        if (nWorkers > 0)
        {
            int spins = 0;
            while (wpSyncDone_.load(std::memory_order_acquire) < nWorkers)
            {
                if (spins < 256) {
#if defined(__aarch64__) || defined(__arm__)
                    asm volatile("yield" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
                    asm volatile("pause" ::: "memory");
#endif
                    spins++;
                } else std::this_thread::yield();
            }
        }
#ifdef ROR_USE_ORIG_PHYSICS
        ror_orig::StepWave(1);
        ror_orig::StepInterActorPhysics();
#endif
        if (nWorkers > 0)
        {
            wpNext_.store(0, std::memory_order_relaxed);
            wpSyncDone_.store(0, std::memory_order_relaxed);
            if (s + 1 >= nSteps) wpSyncStop_.store(1, std::memory_order_release);
            wpSyncGen_.fetch_add(1, std::memory_order_release);
        }
    }
    if (nWorkers > 0)
    {
        std::unique_lock<std::mutex> lk(wpMtx_);
        wpDoneCv_.wait(lk, [&]() { return wpActive_ == 0; });
    }
}

void Game::findFreeSpawnPos(int excludeIdx, float baseX, float baseZ, float baseY, float yawDeg, float actorRad, float& outX, float& outZ) const
{
    outX = baseX; outZ = baseZ;
    float myR = std::max(2.0f, std::min(actorRad > 1.0f ? actorRad : 3.4f, 10.0f));
    float refY = (baseY > -1e8f) ? baseY : (terrain_.loaded ? terrain_.field.sampleHeightOnly(baseX, baseZ) : -1e9f);
    auto occupied = [&](float cx, float cz) -> bool {
        for (int i = 0; i < (int)actors_.size(); i++) {
            if (i == excludeIdx || actors_[i].unstable) continue;
            mini::Stats st = actors_[i].sim.stats();
            if (!st.finite) continue;
            if (refY > -1e8f && (st.min_y > refY + 4.5f || st.max_y < refY - 2.0f)) continue;
            float hx = (st.max_x - st.min_x) * 0.5f, hz = (st.max_z - st.min_z) * 0.5f;
            float othR = std::max(1.8f, std::min(10.0f, std::sqrt(hx * hx + hz * hz) * 0.72f));
            float minR = std::max(3.8f, myR * 0.65f + othR * 0.75f + 0.8f);
            float dx = st.com_x - cx, dz = st.com_z - cz;
            if (dx * dx + dz * dz < minR * minR) return true;
        }
        return false;
    };
    if (!occupied(baseX, baseZ)) return;
    float rad = yawDeg * 3.14159265f / 180.0f, cs = std::cos(rad), sn = std::sin(rad);
    for (int row = 0; row < 5; row++) {
        float fwdOff = (row == 0) ? 0.0f : ((row & 1) ? -1.0f : 1.0f) * (float)((row + 1) / 2) * 7.5f;
        float bx = baseX + cs * fwdOff, bz = baseZ - sn * fwdOff;
        if (row > 0 && !occupied(bx, bz)) { outX = bx; outZ = bz; return; }
        for (int k = 1; k <= 12; k++) {
            float off = (float)k * 2.2f;
            if (!occupied(bx + sn * off, bz + cs * off)) { outX = bx + sn * off; outZ = bz + cs * off; return; }
            if (!occupied(bx - sn * off, bz - cs * off)) { outX = bx - sn * off; outZ = bz - cs * off; return; }
        }
    }
}

void Game::schedulePhysicsAsync(double dt)
{
    if (actors_.empty()) return;
    bool allOrig = true;
    for (const Actor& a : actors_) {
        if (!a.isRemote && !a.unstable && !a.sim.usingOrig()) { allOrig = false; break; }
    }
    if (!allOrig) {
        double tp0 = nowSec();
        stepPhysics(dt);
        syncActorsAfterPhysics();
        profPhysMs_ = profPhysMs_ * 0.90 + ((nowSec() - tp0) * 1000.0) * 0.10;
        physNeedsSync_ = false;
        return;
    }
    startPhysThread();
    {
        std::lock_guard<std::mutex> lk(physMtx_);
        physJobDt_ = dt;
        physHasJob_ = true;
        physNeedsSync_ = true;
    }
    physCv_.notify_one();
}

void Game::syncActorsAfterPhysics()
{
    for (size_t ai = 0; ai < actors_.size(); ai++)
    {
        Actor& a = actors_[ai];
        if (!a.unstable && !a.isRemote && !(isRepairActive() && (int)ai == activeActor_)) a.sim.syncFromOrig();
        mini::Stats s = a.sim.stats();
        if (!s.finite) a.unstable = true;
    }
}

void Game::stepPhysics(double dt)
{
    if (actors_.empty()) return;
    accum_ += std::min(dt, 0.1) * ((slowMoIdx_ >= 0 && slowMoIdx_ < 6) ? kSlowMoVals[slowMoIdx_] : 1.0);
    std::vector<mini::RigSim*> sims;
    sims.reserve(actors_.size());
    for (Actor& a : actors_) if (!a.isRemote) sims.push_back(&a.sim);
    double t0 = nowSec();
    long steps = 0;
#ifdef ROR_USE_ORIG_PHYSICS
    {
        std::vector<size_t> parIdx;
        bool hasNonOrig = false;
        for (size_t ai = 0; ai < actors_.size(); ai++)
        {
            const Actor& a = actors_[ai];
            if (a.unstable || a.isRemote) continue;
            if (isRepairActive() && (int)ai == activeActor_) continue;
            if (!a.sim.usingOrig()) { hasNonOrig = true; break; }
            parIdx.push_back(ai);
        }
        bool canPar = (!hasNonOrig && parIdx.size() >= 2 && !ror_orig::HasInterActorLinks());
        if (canPar)
        {
            std::vector<mini::Stats> sts(parIdx.size());
            for (size_t k = 0; k < parIdx.size(); k++) sts[k] = actors_[parIdx[k]].sim.stats();
            for (size_t i = 0; i < parIdx.size() && canPar; i++) {
                if (!sts[i].finite) { canPar = false; break; }
                auto speed3 = [&](size_t idx) -> float {
                    const auto& ns = actors_[parIdx[idx]].sim.nodes();
                    if (!ns.empty()) { const auto& v = ns[0].vel; return std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z); }
                    return std::hypot(sts[idx].vel_x, sts[idx].vel_z);
                };
                float vi = speed3(i);
                for (size_t j = i + 1; j < parIdx.size(); j++) {
                    if (!sts[j].finite) { canPar = false; break; }
                    float vj = speed3(j);
                    float margin = std::min(25.0f, 0.8f + (vi + vj) * 0.045f);
                    if (sts[i].max_x + margin >= sts[j].min_x && sts[j].max_x + margin >= sts[i].min_x &&
                        sts[i].max_z + margin >= sts[j].min_z && sts[j].max_z + margin >= sts[i].min_z &&
                        sts[i].max_y + margin >= sts[j].min_y && sts[j].max_y + margin >= sts[i].min_y) {
                        canPar = false; break;
                    }
                }
            }
        }
        if (canPar)
        {
            while (accum_ >= mini::kPhysicsDt)
            {
                int total = (int)(accum_ / mini::kPhysicsDt);
                int ch = std::min(total, cfg_.autoSlowMo ? (int)std::max<long>(0, 48 - steps) : 64);
                if (ch <= 0) break;
                runParallelOrigBatch(parIdx, ch);
                accum_ -= (double)ch * mini::kPhysicsDt;
                steps += ch;
                physicsTicks_ += (uint64_t)ch;
                if (cfg_.autoSlowMo ? (nowSec() - t0 > 0.014 || steps >= 48) : (nowSec() - t0 > 0.100))
                {
                    if (cfg_.autoSlowMo) accum_ = 0.0;
                    break;
                }
            }
            if (accum_ > (cfg_.autoSlowMo ? 0.05 : 0.15)) accum_ = 0;
            if (dt > 1e-4) rtFactor_ = rtFactor_ * 0.9 + 0.1 * (steps * mini::kPhysicsDt / dt);
            return;
        }
        if (!hasNonOrig && parIdx.size() >= 2)
        {
            while (accum_ >= mini::kPhysicsDt)
            {
                int total = (int)(accum_ / mini::kPhysicsDt);
                int ch = std::min(total, cfg_.autoSlowMo ? (int)std::max<long>(0, 48 - steps) : 32);
                if (ch <= 0) break;
                runParallelOrigSyncBatch(parIdx, ch);
                accum_ -= (double)ch * mini::kPhysicsDt;
                steps += ch;
                physicsTicks_ += (uint64_t)ch;
                if (cfg_.autoSlowMo ? (nowSec() - t0 > 0.014 || steps >= 48) : (nowSec() - t0 > 0.100))
                {
                    if (cfg_.autoSlowMo) accum_ = 0.0;
                    break;
                }
            }
            if (accum_ > (cfg_.autoSlowMo ? 0.05 : 0.15)) accum_ = 0;
            if (dt > 1e-4) rtFactor_ = rtFactor_ * 0.9 + 0.1 * (steps * mini::kPhysicsDt / dt);
            return;
        }
    }
#endif
    while (accum_ >= mini::kPhysicsDt)
    {
        physicsTicks_++;
        bool rebuildPairs = (physicsTicks_ % 4) == 0;
        size_t pi = 0;
        for (size_t i = 0; i < actors_.size(); i++)
            for (size_t j = i + 1; j < actors_.size(); j++, pi++)
            {
                if (!cfg_.mpCollisions && (actors_[i].isRemote || actors_[j].isRemote)) continue;
                if (actors_[i].sim.usingOrig() && actors_[j].sim.usingOrig()) continue;
                if (pi < pairCaches_.size() && !actors_[i].unstable && !actors_[j].unstable)
                    mini::CollideVehicles(actors_[i].sim, actors_[j].sim, pairCaches_[pi], rebuildPairs);
            }

        #ifdef ROR_USE_ORIG_PHYSICS
        ror_orig::StepWave(1);
#endif
        if (sims.size() > 1) mini::StepActorLinks(sims, mini::kPhysicsDt);

        for (size_t ai = 0; ai < actors_.size(); ai++)
        {
            Actor& a = actors_[ai];
            if (isRepairActive() && (int)ai == activeActor_) continue;
            if (!a.unstable && !a.isRemote) a.sim.step();
        }

        accum_ -= mini::kPhysicsDt;
        steps++;
        if (cfg_.autoSlowMo ? (nowSec() - t0 > 0.014 || steps >= 48) : (nowSec() - t0 > 0.100)) { if (cfg_.autoSlowMo) accum_ = 0.0; break; }
    }
    if (accum_ > (cfg_.autoSlowMo ? 0.05 : 0.15)) accum_ = 0;
    if (dt > 1e-4) rtFactor_ = rtFactor_ * 0.9 + 0.1 * (steps * mini::kPhysicsDt / dt);
}

namespace {
struct UiPt { float x, y; };

static void uiTri(std::vector<float>& out, float x0, float y0, float x1, float y1, float x2, float y2,
                  float r, float g, float b, float a)
{
    float v[18] = {x0,y0,r,g,b,a, x1,y1,r,g,b,a, x2,y2,r,g,b,a};
    out.insert(out.end(), v, v + 18);
}

static void uiQuad(std::vector<float>& out, float x0, float y0, float x1, float y1,
                   float x2, float y2, float x3, float y3, float r, float g, float b, float a)
{
    uiTri(out, x0,y0, x1,y1, x2,y2, r,g,b,a);
    uiTri(out, x0,y0, x2,y2, x3,y3, r,g,b,a);
}

static void uiLine(std::vector<float>& out, float x0, float y0, float x1, float y1, float th,
                   float r, float g, float b, float a)
{
    float dx = x1 - x0, dy = y1 - y0;
    float len = std::hypot(dx, dy);
    if (len < 1e-4f) return;
    float nx = (-dy / len) * th * 0.5f, ny = (dx / len) * th * 0.5f;
    uiQuad(out, x0+nx, y0+ny, x1+nx, y1+ny, x1-nx, y1-ny, x0-nx, y0-ny, r,g,b,a);
}

static void uiCircleFill(std::vector<float>& out, float cx, float cy, float rad, int segs,
                         float r, float g, float b, float a)
{
    static constexpr float kTwoPi = 6.283185307f;
    float px = cx + rad, py = cy;
    for (int i = 1; i <= segs; i++) {
        float ang = kTwoPi * (float)i / (float)segs;
        float nx = cx + std::cos(ang) * rad, ny = cy + std::sin(ang) * rad;
        uiTri(out, cx, cy, px, py, nx, ny, r, g, b, a);
        px = nx; py = ny;
    }
}

static void uiLineCap(std::vector<float>& out, float x0, float y0, float x1, float y1, float th,
                      float r, float g, float b, float a)
{
    uiLine(out, x0, y0, x1, y1, th, r, g, b, a);
    float rad = th * 0.48f;
    uiCircleFill(out, x0, y0, rad, 8, r, g, b, a);
    uiCircleFill(out, x1, y1, rad, 8, r, g, b, a);
}

static void uiPolyFill(std::vector<float>& out, float cx, float cy, const UiPt* pts, int cnt,
                       float r, float g, float b, float a)
{
    if (!pts || cnt < 3) return;
    for (int i = 0; i < cnt; i++) {
        const UiPt& p0 = pts[i];
        const UiPt& p1 = pts[(i + 1) % cnt];
        uiTri(out, cx, cy, p0.x, p0.y, p1.x, p1.y, r, g, b, a);
    }
}

static void uiPolyRingStroke(std::vector<float>& out, float cx, float cy,
                             const UiPt* pts, int cnt, float th,
                             float r, float g, float b, float a)
{
    if (!pts || cnt < 3 || cnt > 64) return;
    float half = th * 0.5f;
    float area = 0.0f;
    for (int i = 0; i < cnt; i++) {
        const UiPt& p0 = pts[i];
        const UiPt& p1 = pts[(i + 1) % cnt];
        area += (p0.x - cx) * (p1.y - cy) - (p1.x - cx) * (p0.y - cy);
    }
    float wSign = (area >= 0.0f) ? 1.0f : -1.0f;
    auto edgeOutNorm = [&](const UiPt& aPt, const UiPt& bPt, float& nx, float& ny) -> bool {
        float dx = bPt.x - aPt.x, dy = bPt.y - aPt.y;
        float len = std::hypot(dx, dy);
        if (len < 1e-4f) { nx = 0; ny = 0; return false; }
        nx = (dy / len) * wSign;
        ny = (-dx / len) * wSign;
        return true;
    };
    UiPt inV[64], outV[64];
    for (int i = 0; i < cnt; i++) {
        const UiPt& prev = pts[(i + cnt - 1) % cnt];
        const UiPt& cur  = pts[i];
        const UiPt& next = pts[(i + 1) % cnt];
        float n0x, n0y, n1x, n1y;
        bool ok0 = edgeOutNorm(prev, cur, n0x, n0y);
        bool ok1 = edgeOutNorm(cur, next, n1x, n1y);
        float mx = 0.0f, my = 0.0f;
        if (ok0 && ok1) {
            mx = n0x + n1x; my = n0y + n1y;
            float mlen = std::hypot(mx, my);
            if (mlen < 1e-4f) { mx = n0x; my = n0y; }
            else { mx /= mlen; my /= mlen; }
            float dot = mx * n0x + my * n0y;
            float scale = (dot > 0.35f) ? std::min(1.85f, 1.0f / dot) : 1.85f;
            mx *= half * scale; my *= half * scale;
        } else if (ok0) { mx = n0x * half; my = n0y * half; }
        else if (ok1) { mx = n1x * half; my = n1y * half; }
        inV[i]  = {cur.x - mx, cur.y - my};
        outV[i] = {cur.x + mx, cur.y + my};
    }
    for (int i = 0; i < cnt; i++) {
        int j = (i + 1) % cnt;
        uiQuad(out, inV[i].x, inV[i].y, outV[i].x, outV[i].y,
                    outV[j].x, outV[j].y, inV[j].x, inV[j].y, r, g, b, a);
    }
}

static void uiPolyStrokeOpen(std::vector<float>& out, const UiPt* pts, int cnt, float th,
                             float r, float g, float b, float a)
{
    if (!pts || cnt < 2) return;
    for (int i = 0; i + 1 < cnt; i++)
        uiLineCap(out, pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y, th, r, g, b, a);
}

static void uiArcStroke(std::vector<float>& out, float cx, float cy, float rad, float th,
                        float a0, float a1, int segs, float r, float g, float b, float a)
{
    if (segs < 2) segs = 2;
    float rIn = std::max(0.0f, rad - th * 0.5f), rOut = rad + th * 0.5f;
    float ca = std::cos(a0), sa = std::sin(a0);
    float px0 = cx + ca * rIn, py0 = cy + sa * rIn;
    float px1 = cx + ca * rOut, py1 = cy + sa * rOut;
    for (int i = 1; i <= segs; i++) {
        float ang = a0 + (a1 - a0) * ((float)i / (float)segs);
        float c = std::cos(ang), s = std::sin(ang);
        float nx0 = cx + c * rIn, ny0 = cy + s * rIn;
        float nx1 = cx + c * rOut, ny1 = cy + s * rOut;
        uiQuad(out, px0, py0, px1, py1, nx1, ny1, nx0, ny0, r, g, b, a);
        px0 = nx0; py0 = ny0; px1 = nx1; py1 = ny1;
    }
}

static int uiRoundRectPts(float x, float y, float w, float h, float rad, UiPt* pts, int maxPts)
{
    if (!pts || maxPts < 4) return 0;
    rad = std::max(0.0f, std::min(rad, std::min(w, h) * 0.48f));
    static constexpr float kHalfPi = 1.570796327f;
    const int cs = 5;
    int n = 0;
    float cx[4] = {x + w - rad, x + w - rad, x + rad, x + rad};
    float cy[4] = {y + rad,     y + h - rad, y + h - rad, y + rad};
    float sa[4] = {-kHalfPi, 0.0f, kHalfPi, 2.0f * kHalfPi};
    for (int c = 0; c < 4; c++) {
        for (int k = 0; k <= cs; k++) {
            if (n >= maxPts) return n;
            float ang = sa[c] + kHalfPi * ((float)k / (float)cs);
            pts[n++] = {cx[c] + std::cos(ang) * rad, cy[c] + std::sin(ang) * rad};
        }
    }
    return n;
}

static int uiTopHalfRoundRectPts(float x, float y, float w, float h, float rad, UiPt* pts, int maxPts)
{
    if (!pts || maxPts < 4) return 0;
    rad = std::max(0.0f, std::min(rad, std::min(w * 0.48f, h * 0.90f)));
    static constexpr float kHalfPi = 1.570796327f;
    const int cs = 5;
    int n = 0;
    // Left-top arc (PI -> 3*PI/2), then right-top arc (-PI/2 -> 0)
    for (int k = 0; k <= cs; k++) {
        if (n >= maxPts) return n;
        float ang = 2.0f * kHalfPi + kHalfPi * ((float)k / (float)cs);
        pts[n++] = {x + rad + std::cos(ang) * rad, y + rad + std::sin(ang) * rad};
    }
    for (int k = 0; k <= cs; k++) {
        if (n >= maxPts) return n;
        float ang = -kHalfPi + kHalfPi * ((float)k / (float)cs);
        pts[n++] = {x + w - rad + std::cos(ang) * rad, y + rad + std::sin(ang) * rad};
    }
    if (n + 2 <= maxPts) {
        pts[n++] = {x + w, y + h};
        pts[n++] = {x, y + h};
    }
    return n;
}

static int uiChamferRectPts(float x, float y, float w, float h, float ch, UiPt* pts, int maxPts)
{
    if (!pts || maxPts < 8) return 0;
    ch = std::max(0.0f, std::min(ch, std::min(w, h) * 0.36f));
    pts[0] = {x + ch, y};     pts[1] = {x + w - ch, y};
    pts[2] = {x + w, y + ch}; pts[3] = {x + w, y + h - ch};
    pts[4] = {x + w - ch, y + h}; pts[5] = {x + ch, y + h};
    pts[6] = {x, y + h - ch}; pts[7] = {x, y + ch};
    return 8;
}

static void drawHandbrakeLeverIcon(std::vector<float>& out, float cx, float cy, float u, float th,
                                   bool rally, float r, float g, float b, float a)
{
    // Base bracket & curved ratchet track
    uiArcStroke(out, cx - u * 0.10f, cy + u * 0.12f, u * 0.68f, th * (rally ? 0.56f : 0.50f), 0.15f, 2.75f, 16, r,g,b,a * 0.72f);
    // Main lever shaft
    float x0 = cx - u * 0.46f, y0 = cy + u * 0.44f;
    float x1 = cx + u * 0.48f, y1 = cy - u * 0.46f;
    uiLineCap(out, x0, y0, x1, y1, th * (rally ? 1.05f : 0.90f), r,g,b,a);
    // Grip sleeve on upper half
    float gx0 = x0 + (x1 - x0) * 0.50f, gy0 = y0 + (y1 - y0) * 0.50f;
    uiLineCap(out, gx0, gy0, x1, y1, th * (rally ? 1.65f : 1.45f), r,g,b,a);
    // Pivot bolt
    uiCircleFill(out, x0, y0, th * 0.95f, 12, r,g,b,a);
    // Release button tip
    uiCircleFill(out, x1 + u * 0.08f, y1 - u * 0.08f, th * 0.42f, 8, r,g,b,a);
}

static void drawParkBrakeIcon(std::vector<float>& out, float cx, float cy, float u, float th,
                              float r, float g, float b, float a)
{
    uiArcStroke(out, cx, cy, u * 0.64f, th * 0.72f, 0.0f, 6.2831853f, 28, r,g,b,a);
    uiArcStroke(out, cx, cy, u * 0.94f, th * 0.68f, -0.76f, 0.76f, 12, r,g,b,a);
    uiArcStroke(out, cx, cy, u * 0.94f, th * 0.68f, 2.38f, 3.90f, 12, r,g,b,a);
    float px = cx - u * 0.16f;
    uiLineCap(out, px, cy - u * 0.34f, px, cy + u * 0.34f, th * 0.70f, r,g,b,a);
    uiLineCap(out, px, cy - u * 0.34f, px + u * 0.22f, cy - u * 0.34f, th * 0.62f, r,g,b,a);
    uiLineCap(out, px, cy - u * 0.03f, px + u * 0.22f, cy - u * 0.03f, th * 0.62f, r,g,b,a);
    uiArcStroke(out, px + u * 0.21f, cy - u * 0.185f, u * 0.155f, th * 0.62f, -1.57f, 1.57f, 12, r,g,b,a);
}

static bool drawHudVectorIcon(std::vector<float>& out, int btnId, int pack,
                              float cx, float cy, float sz, float sc,
                              float r, float g, float b, float a)
{
    bool rally = (pack == 3);
    float u = sz * 0.42f;
    float th = std::max(1.5f * sc, u * 0.20f);
    switch (btnId)
    {
    case 3: // B_LEFT
    case 4: // B_RIGHT
    {
        float dir = (btnId == 4) ? 1.0f : -1.0f;
        if (rally) {
            for (int k = 0; k < 2; k++) {
                float ox = dir * ((k == 0 ? -0.34f : 0.22f) * u);
                uiLineCap(out, cx + ox - dir * u * 0.32f, cy - u * 0.56f, cx + ox + dir * u * 0.22f, cy, th * 1.15f, r,g,b,a);
                uiLineCap(out, cx + ox + dir * u * 0.22f, cy, cx + ox - dir * u * 0.32f, cy + u * 0.56f, th * 1.15f, r,g,b,a);
            }
        } else {
            // Crisp solid arrow (shaft cleanly meets triangle head base, NO overhang!)
            float sw = u * 0.21f;
            float tailX = cx - dir * u * 0.64f;
            float baseX = cx + dir * u * 0.04f;
            float tipX  = cx + dir * u * 0.68f;
            uiQuad(out, tailX, cy - sw, baseX, cy - sw, baseX, cy + sw, tailX, cy + sw, r,g,b,a);
            uiTri(out, baseX, cy - u * 0.56f, tipX, cy, baseX, cy + u * 0.56f, r,g,b,a);
        }
        return true;
    }
    case 1: // B_GAS
    {
        float pw = u * 0.66f, ph = u * 1.18f;
        UiPt pts[4] = {{cx - pw*0.72f, cy - ph*0.50f}, {cx + pw*0.72f, cy - ph*0.50f},
                       {cx + pw*0.92f, cy + ph*0.50f}, {cx - pw*0.92f, cy + ph*0.50f}};
        uiPolyFill(out, cx, cy, pts, 4, r, g, b, a * (rally ? 0.26f : 0.16f));
        uiPolyRingStroke(out, cx, cy, pts, 4, th * 0.85f, r, g, b, a);
        if (rally) {
            for (int row = 0; row < 3; row++) {
                float ry = cy + (row - 1) * ph * 0.26f;
                for (int col = -1; col <= 1; col += 2)
                    uiCircleFill(out, cx + col * pw * 0.30f, ry, std::max(1.8f*sc, u*0.12f), 10, r,g,b,a);
            }
        } else {
            for (int row = -1; row <= 1; row++) {
                float ry = cy + row * ph * 0.26f;
                uiLineCap(out, cx - pw * 0.46f, ry, cx + pw * 0.46f, ry, th * 0.62f, r,g,b,a);
            }
        }
        return true;
    }
    case 2: // B_BRAKE
    {
        float pw = u * 0.96f, ph = u * 0.80f;
        UiPt pts[32];
        int np = uiRoundRectPts(cx - pw, cy - ph*0.62f, pw * 2.0f, ph * 1.24f, u * 0.22f, pts, 32);
        uiPolyFill(out, cx, cy, pts, np, r, g, b, a * (rally ? 0.26f : 0.16f));
        uiPolyRingStroke(out, cx, cy, pts, np, th * 0.85f, r, g, b, a);
        if (rally) {
            for (int col = -1; col <= 1; col++)
                for (int row = -1; row <= 1; row += 2)
                    uiCircleFill(out, cx + col * pw * 0.44f, cy + row * ph * 0.24f, std::max(1.8f*sc, u*0.12f), 10, r,g,b,a);
        } else {
            for (int col = -1; col <= 1; col++) {
                float rx = cx + col * pw * 0.42f;
                uiLineCap(out, rx, cy - ph * 0.34f, rx, cy + ph * 0.34f, th * 0.66f, r,g,b,a);
            }
        }
        return true;
    }
    case 14: // B_HAND (handbrake lever — visually distinct from P.BRK!)
    {
        drawHandbrakeLeverIcon(out, cx, cy, u, th, rally, r, g, b, a);
        return true;
    }
    case 6: // B_MENU
    {
        for (int i = -1; i <= 1; i++)
            uiLineCap(out, cx - u * 0.78f, cy + i * u * 0.46f, cx + u * 0.78f, cy + i * u * 0.46f, th * 0.82f, r,g,b,a);
        return true;
    }
    case 7: // B_RESET
    case 8: // B_RESET_POS
    {
        uiArcStroke(out, cx, cy, u * 0.64f, th * 0.80f, -1.15f, 3.85f, 24, r,g,b,a);
        float ax = cx + std::cos(-1.15f) * u * 0.64f, ay = cy + std::sin(-1.15f) * u * 0.64f;
        uiTri(out, ax + u*0.28f, ay + u*0.02f, ax - u*0.18f, ay - u*0.28f, ax - u*0.16f, ay + u*0.26f, r,g,b,a);
        if (btnId == 8) {
            uiLineCap(out, cx - u*0.24f, cy, cx + u*0.24f, cy, th*0.58f, r,g,b,a);
            uiLineCap(out, cx, cy - u*0.24f, cx, cy + u*0.24f, th*0.58f, r,g,b,a);
        }
        return true;
    }
    case 9: // B_SLOWMO_TOG (hourglass)
    {
        uiLineCap(out, cx - u*0.52f, cy - u*0.64f, cx + u*0.52f, cy - u*0.64f, th*0.70f, r,g,b,a);
        uiLineCap(out, cx - u*0.52f, cy + u*0.64f, cx + u*0.52f, cy + u*0.64f, th*0.70f, r,g,b,a);
        uiLineCap(out, cx - u*0.44f, cy - u*0.62f, cx + u*0.44f, cy + u*0.62f, th*0.62f, r,g,b,a);
        uiLineCap(out, cx + u*0.44f, cy - u*0.62f, cx - u*0.44f, cy + u*0.62f, th*0.62f, r,g,b,a);
        return true;
    }
    case 15: // B_CAM
    {
        UiPt pts[32];
        int np = uiRoundRectPts(cx - u*0.78f, cy - u*0.44f, u*1.56f, u*0.92f, u*0.18f, pts, 32);
        uiPolyRingStroke(out, cx, cy + u*0.02f, pts, np, th*0.70f, r,g,b,a);
        uiCircleFill(out, cx, cy + u*0.02f, u*0.25f, 14, r,g,b,a);
        uiQuad(out, cx - u*0.24f, cy - u*0.60f, cx + u*0.24f, cy - u*0.60f, cx + u*0.34f, cy - u*0.44f, cx - u*0.34f, cy - u*0.44f, r,g,b,a);
        return true;
    }
    case 16: // B_WIRE
    {
        float s = u * 0.48f, off = u * 0.24f;
        float fx = cx - off*0.5f, fy = cy + off*0.5f;
        float bx = cx + off*0.5f, by = cy - off*0.5f;
        UiPt f[4]  = {{fx-s,fy-s},{fx+s,fy-s},{fx+s,fy+s},{fx-s,fy+s}};
        UiPt bk[4] = {{bx-s,by-s},{bx+s,by-s},{bx+s,by+s},{bx-s,by+s}};
        uiPolyRingStroke(out, fx, fy, f, 4, th*0.52f, r,g,b,a);
        uiPolyRingStroke(out, bx, by, bk, 4, th*0.50f, r,g,b,a*0.72f);
        for (int k = 0; k < 4; k++) uiLineCap(out, f[k].x, f[k].y, bk[k].x, bk[k].y, th*0.42f, r,g,b,a*0.85f);
        return true;
    }
    case 17: // B_GRAB
    {
        uiArcStroke(out, cx, cy, u*0.48f, th*0.66f, 0.0f, 6.2831853f, 24, r,g,b,a);
        uiLineCap(out, cx - u*0.84f, cy, cx - u*0.30f, cy, th*0.62f, r,g,b,a);
        uiLineCap(out, cx + u*0.30f, cy, cx + u*0.84f, cy, th*0.62f, r,g,b,a);
        uiLineCap(out, cx, cy - u*0.84f, cx, cy - u*0.30f, th*0.62f, r,g,b,a);
        uiLineCap(out, cx, cy + u*0.30f, cx, cy + u*0.84f, th*0.62f, r,g,b,a);
        return true;
    }
    default: return false;
    }
}

struct ExtraIconIds {
    int horn, map, shiftUp, shiftDn, park, chr, clutch, camCtr;
    int addCar, delCar, ctrl, cmd, zoomIn, zoomOut, compact, jump;
    int elevUp, elevDn, rudL, rudR;
};

static bool hasHornOrExtraIcon(std::vector<float>& out, int btnId, const ExtraIconIds& id,
                               const std::string& label,
                               float cx, float cy, float sz, float sc,
                               float r, float g, float b, float a)
{
    float u = sz * 0.42f;
    float th = std::max(1.5f * sc, u * 0.20f);
    if (btnId == id.horn) {
        uiQuad(out, cx - u*0.68f, cy - u*0.24f, cx - u*0.28f, cy - u*0.24f, cx - u*0.28f, cy + u*0.24f, cx - u*0.68f, cy + u*0.24f, r,g,b,a);
        uiQuad(out, cx - u*0.28f, cy - u*0.24f, cx + u*0.18f, cy - u*0.58f, cx + u*0.18f, cy + u*0.58f, cx - u*0.28f, cy + u*0.24f, r,g,b,a);
        uiArcStroke(out, cx + u*0.16f, cy, u*0.36f, th*0.60f, -0.82f, 0.82f, 12, r,g,b,a);
        uiArcStroke(out, cx + u*0.16f, cy, u*0.62f, th*0.60f, -0.82f, 0.82f, 12, r,g,b,a*0.85f);
        return true;
    }
    if (btnId == id.map) {
        UiPt top[4] = {{cx-u*0.72f,cy-u*0.42f},{cx-u*0.22f,cy-u*0.60f},{cx+u*0.22f,cy-u*0.42f},{cx+u*0.72f,cy-u*0.60f}};
        UiPt bot[4] = {{cx-u*0.72f,cy+u*0.60f},{cx-u*0.22f,cy+u*0.42f},{cx+u*0.22f,cy+u*0.60f},{cx+u*0.72f,cy+u*0.42f}};
        uiPolyStrokeOpen(out, top, 4, th*0.62f, r,g,b,a);
        uiPolyStrokeOpen(out, bot, 4, th*0.62f, r,g,b,a);
        uiLineCap(out, top[0].x, top[0].y, bot[0].x, bot[0].y, th*0.62f, r,g,b,a);
        uiLineCap(out, top[3].x, top[3].y, bot[3].x, bot[3].y, th*0.62f, r,g,b,a);
        uiLineCap(out, top[1].x, top[1].y, bot[1].x, bot[1].y, th*0.46f, r,g,b,a*0.75f);
        uiLineCap(out, top[2].x, top[2].y, bot[2].x, bot[2].y, th*0.46f, r,g,b,a*0.75f);
        return true;
    }
    if (btnId == id.shiftUp || btnId == id.shiftDn || btnId == id.elevUp || btnId == id.elevDn) {
        float dir = (btnId == id.shiftUp || btnId == id.elevUp) ? -1.0f : 1.0f;
        uiLineCap(out, cx - u*0.48f, cy - dir*u*0.22f, cx, cy + dir*u*0.36f, th*1.05f, r,g,b,a);
        uiLineCap(out, cx, cy + dir*u*0.36f, cx + u*0.48f, cy - dir*u*0.22f, th*1.05f, r,g,b,a);
        return true;
    }
    if (btnId == id.rudL || btnId == id.rudR || btnId == id.compact) {
        float dir = (btnId == id.rudR || (btnId == id.compact && label == ">")) ? 1.0f : -1.0f;
        uiLineCap(out, cx - dir*u*0.24f, cy - u*0.46f, cx + dir*u*0.28f, cy, th*1.05f, r,g,b,a);
        uiLineCap(out, cx + dir*u*0.28f, cy, cx - dir*u*0.24f, cy + u*0.46f, th*1.05f, r,g,b,a);
        if (btnId == id.rudL || btnId == id.rudR)
            uiLineCap(out, cx - dir*u*0.52f, cy - u*0.44f, cx - dir*u*0.52f, cy + u*0.44f, th*0.65f, r,g,b,a*0.80f);
        return true;
    }
    if (btnId == id.park) {
        drawParkBrakeIcon(out, cx, cy, u, th, r, g, b, a);
        return true;
    }
    if (btnId == id.clutch) {
        float pw = u * 0.62f, ph = u * 0.92f;
        UiPt pts[32];
        int np = uiRoundRectPts(cx - pw, cy - ph*0.62f, pw * 2.0f, ph * 1.24f, u * 0.18f, pts, 32);
        uiPolyFill(out, cx, cy, pts, np, r, g, b, a * 0.16f);
        uiPolyRingStroke(out, cx, cy, pts, np, th * 0.80f, r, g, b, a);
        uiArcStroke(out, cx + u * 0.06f, cy, u * 0.30f, th * 0.68f, 0.72f, 5.56f, 16, r, g, b, a);
        return true;
    }
    if (btnId == id.chr) {
        uiCircleFill(out, cx, cy - u*0.48f, u*0.24f, 12, r,g,b,a);
        uiLineCap(out, cx, cy - u*0.22f, cx, cy + u*0.26f, th*0.82f, r,g,b,a);
        uiLineCap(out, cx - u*0.40f, cy - u*0.04f, cx + u*0.40f, cy - u*0.04f, th*0.62f, r,g,b,a);
        uiLineCap(out, cx, cy + u*0.24f, cx - u*0.34f, cy + u*0.72f, th*0.68f, r,g,b,a);
        uiLineCap(out, cx, cy + u*0.24f, cx + u*0.34f, cy + u*0.72f, th*0.68f, r,g,b,a);
        return true;
    }
    if (btnId == id.camCtr) {
        uiArcStroke(out, cx, cy, u*0.62f, th*0.64f, 0.0f, 6.2831853f, 24, r,g,b,a);
        uiCircleFill(out, cx, cy, u*0.22f, 12, r,g,b,a);
        return true;
    }
    if (btnId == id.zoomOut || btnId == id.zoomIn) {
        uiLineCap(out, cx - u*0.50f, cy, cx + u*0.50f, cy, th*1.10f, r,g,b,a);
        if (btnId == id.zoomIn)
            uiLineCap(out, cx, cy - u*0.50f, cx, cy + u*0.50f, th*1.10f, r,g,b,a);
        return true;
    }
    if (btnId == id.addCar) {
        // Minimal car silhouette + plus badge on top-right
        float ox = cx - u * 0.14f, oy = cy + u * 0.10f;
        UiPt body[4] = {{ox-u*0.62f, oy-u*0.06f}, {ox+u*0.62f, oy-u*0.06f},
                        {ox+u*0.62f, oy+u*0.28f}, {ox-u*0.62f, oy+u*0.28f}};
        UiPt roof[4] = {{ox-u*0.38f, oy-u*0.38f}, {ox+u*0.28f, oy-u*0.38f},
                        {ox+u*0.44f, oy-u*0.06f}, {ox-u*0.50f, oy-u*0.06f}};
        uiPolyFill(out, ox, oy+u*0.11f, body, 4, r,g,b,a*0.22f);
        uiPolyRingStroke(out, ox, oy+u*0.11f, body, 4, th*0.58f, r,g,b,a);
        uiPolyRingStroke(out, ox, oy-u*0.22f, roof, 4, th*0.54f, r,g,b,a);
        uiCircleFill(out, ox - u*0.34f, oy + u*0.34f, u*0.17f, 10, r,g,b,a);
        uiCircleFill(out, ox + u*0.34f, oy + u*0.34f, u*0.17f, 10, r,g,b,a);
        // Plus sign in upper-right corner
        float px = cx + u * 0.62f, py = cy - u * 0.42f;
        uiLineCap(out, px - u*0.24f, py, px + u*0.24f, py, th*0.68f, r,g,b,a);
        uiLineCap(out, px, py - u*0.24f, px, py + u*0.24f, th*0.68f, r,g,b,a);
        return true;
    }
    if (btnId == id.delCar) {
        // Crisp trash can (lid + handle + body + 2 slats)
        uiLineCap(out, cx - u*0.58f, cy - u*0.38f, cx + u*0.58f, cy - u*0.38f, th*0.72f, r,g,b,a);
        uiLineCap(out, cx - u*0.20f, cy - u*0.58f, cx + u*0.20f, cy - u*0.58f, th*0.64f, r,g,b,a);
        uiLineCap(out, cx - u*0.22f, cy - u*0.58f, cx - u*0.26f, cy - u*0.38f, th*0.52f, r,g,b,a);
        uiLineCap(out, cx + u*0.22f, cy - u*0.58f, cx + u*0.26f, cy - u*0.38f, th*0.52f, r,g,b,a);
        UiPt bin[4] = {{cx-u*0.44f, cy-u*0.26f}, {cx+u*0.44f, cy-u*0.26f},
                       {cx+u*0.36f, cy+u*0.62f}, {cx-u*0.36f, cy+u*0.62f}};
        uiPolyFill(out, cx, cy+u*0.18f, bin, 4, r,g,b,a*0.18f);
        uiPolyRingStroke(out, cx, cy+u*0.18f, bin, 4, th*0.62f, r,g,b,a);
        uiLineCap(out, cx - u*0.15f, cy - u*0.04f, cx - u*0.12f, cy + u*0.42f, th*0.50f, r,g,b,a);
        uiLineCap(out, cx + u*0.15f, cy - u*0.04f, cx + u*0.12f, cy + u*0.42f, th*0.50f, r,g,b,a);
        return true;
    }
    if (btnId == id.ctrl) {
        // Two horizontal slider switches (vehicle controls)
        for (int row = 0; row < 2; row++) {
            float ry = cy + (row == 0 ? -0.32f : 0.32f) * u;
            uiLineCap(out, cx - u*0.68f, ry, cx + u*0.68f, ry, th*0.62f, r,g,b,a*0.85f);
            float kx = cx + (row == 0 ? -0.24f : 0.28f) * u;
            uiCircleFill(out, kx, ry, u*0.21f, 12, r,g,b,a);
        }
        return true;
    }
    if (btnId == id.cmd) {
        // Command prompt >_ icon
        uiLineCap(out, cx - u*0.58f, cy - u*0.38f, cx - u*0.12f, cy, th*0.85f, r,g,b,a);
        uiLineCap(out, cx - u*0.12f, cy, cx - u*0.58f, cy + u*0.38f, th*0.85f, r,g,b,a);
        uiLineCap(out, cx + u*0.06f, cy + u*0.38f, cx + u*0.62f, cy + u*0.38f, th*0.85f, r,g,b,a);
        return true;
    }
    if (btnId == id.jump) {
        uiLineCap(out, cx - u*0.52f, cy + u*0.56f, cx + u*0.52f, cy + u*0.56f, th*0.68f, r,g,b,a);
        uiLineCap(out, cx, cy + u*0.34f, cx, cy - u*0.44f, th*0.82f, r,g,b,a);
        uiLineCap(out, cx - u*0.36f, cy - u*0.10f, cx, cy - u*0.52f, th*0.82f, r,g,b,a);
        uiLineCap(out, cx + u*0.36f, cy - u*0.10f, cx, cy - u*0.52f, th*0.82f, r,g,b,a);
        return true;
    }
    return false;
}
} // namespace

void Game::drawButton(const Btn& b, bool pressed, bool active)
{
    bool isDriveBtn = (state_ == DRIVE || editHudMode_);
    float baseA = (state_ == DRIVE) ? cfg_.btnOpacity : 0.88f;
    float fillA = pressed ? std::min(0.96f, baseA + 0.22f) : (active ? std::min(0.93f, baseA + 0.12f) : baseA * 0.80f);

    int st = (b.style >= 0 && b.style < 7) ? b.style : 0;
    int ci = 0;
    bool useHex = false; uint32_t hexVal = 0;
    if (cfg_.btnTheme == 7) {
        if (cfg_.styleHex[st] & 0x01000000u) { useHex = true; hexVal = cfg_.styleHex[st]; }
        else ci = cfg_.styleColors[st];
    } else if (cfg_.btnTheme == 0) {
        bool inColPreview = (b.id >= B_COL_ST_BASE && b.id < B_COL_ST_BASE + 7) || (b.id >= B_COL_HEX_BASE && b.id < B_COL_HEX_BASE + 7);
        ci = (state_ == MENU && !inColPreview) ? kThemeStyleMap[1][st] : 0;
    } else {
        ci = kThemeStyleMap[std::max(1, std::min(6, cfg_.btnTheme))][st];
    }

    int slot = btnIdToHudSlot(b.id);
    if (slot < 0 && (b.id == B_SHIFT_DN || b.id == B_SHIFT_UP)) slot = HS_GEAR;
    if (slot >= 0 && slot < HS_COUNT && isDriveBtn) {
        int p = std::min(3, std::max(0, cfg_.hudPreset));
        if (cfg_.hudPresets[p][slot].hexColor & 0x01000000u) {
            useHex = true; hexVal = cfg_.hudPresets[p][slot].hexColor;
        } else if (cfg_.hudPresets[p][slot].colorIdx > 0 && cfg_.hudPresets[p][slot].colorIdx <= kNumBtnSwatches) {
            useHex = false; ci = cfg_.hudPresets[p][slot].colorIdx - 1;
        }
    }
    float br, bg, bb, ar, ag, ab;
    if (useHex) {
        float hr = ((hexVal >> 16) & 0xFF) / 255.0f, hg = ((hexVal >> 8) & 0xFF) / 255.0f, hb = (hexVal & 0xFF) / 255.0f;
        br = hr * 0.42f; bg = hg * 0.42f; bb = hb * 0.42f;
        ar = hr; ag = hg; ab = hb;
    } else {
        const BtnSwatch& sw = kBtnSwatches[std::max(0, std::min(kNumBtnSwatches - 1, ci))];
        br = sw.br; bg = sw.bg; bb = sw.bb; ar = sw.ar; ag = sw.ag; ab = sw.ab;
    }
    if (pressed || active) { br = br * 0.55f + ar * 0.45f; bg = bg * 0.55f + ag * 0.45f; bb = bb * 0.55f + ab * 0.45f; }

    int vStyle = std::max(0, std::min(4, cfg_.btnVisualStyle));
    int iPack  = isDriveBtn ? std::max(0, std::min(4, cfg_.btnIconPack)) : 0;
    auto hasVecIcon = [&](int id) {
        switch (id) {
        case B_GAS: case B_BRAKE: case B_LEFT: case B_RIGHT: case B_MENU:
        case B_RESET: case B_RESET_POS: case B_SLOWMO_TOG: case B_HAND:
        case B_CAM: case B_WIRE: case B_GRAB: case B_HORN: case B_MAP_TOG:
        case B_SHIFT_UP: case B_SHIFT_DN: case B_PARK_TOG: case B_CHAR_TOG:
        case B_CAM_CTR: case B_CLUTCH: case B_ADD_CAR: case B_DEL_CAR:
        case B_CTRL_TOG: case B_CMD_TOG: case B_ZOOMIN: case B_ZOOMOUT:
        case B_HUD_COMPACT: case B_CHAR_JUMP: case B_ELEV_UP: case B_ELEV_DN:
        case B_RUD_L: case B_RUD_R: return true;
        default: return false;
        }
    };
    bool isGearBadge = (b.id == B_GEAR);
    bool borderless = isDriveBtn && !editHudMode_ && (iPack > 0 && iPack != 2) && (hasVecIcon(b.id) || isGearBadge) &&
                      ((cfg_.btnIconBoxMode == 2) || (cfg_.btnIconBoxMode == 1 && (iPack == 1 || iPack == 3)));
    bool roundAllowed = true;
    bool useCircle = !borderless && (iPack == 4) && isDriveBtn && roundAllowed &&
                     (b.r.w / std::max(1.0f, b.r.h) < 1.55f) && (b.r.h / std::max(1.0f, b.r.w) < 1.55f);
    float cx = b.r.x + b.r.w * 0.5f, cy = b.r.y + b.r.h * 0.5f;
    float minDim = std::min(b.r.w, b.r.h);
    float textPadX = 10.0f * sc_;

    if (borderless) {
        if (pressed || active) {
            float hRad = minDim * 0.44f;
            uiCircleFill(uiVerts_, cx, cy, hRad, 28, ar, ag, ab, pressed ? 0.34f : 0.22f);
            uiArcStroke(uiVerts_, cx, cy, hRad, 1.6f * sc_, 0.0f, 6.2831853f, 28, ar, ag, ab, pressed ? 0.72f : 0.48f);
        } else if (isGearBadge) {
            float gRad = minDim * 0.42f;
            uiArcStroke(uiVerts_, cx + 1.8f*sc_, cy + 2.0f*sc_, gRad, 2.2f*sc_, 0.0f, 6.2831853f, 32, 0.0f, 0.0f, 0.0f, 0.55f);
            uiCircleFill(uiVerts_, cx, cy, gRad, 32, 0.02f, 0.04f, 0.07f, 0.24f);
            uiArcStroke(uiVerts_, cx, cy, gRad, 2.0f*sc_, 0.0f, 6.2831853f, 32, ar, ag, ab, std::min(1.0f, baseA + 0.16f));
        }
    } else if (useCircle) {
        float rad = minDim * 0.49f;
        float cFillA = (vStyle == 2 && !pressed && !active) ? (fillA * 0.14f) : ((vStyle == 3) ? fillA * 0.70f : fillA);
        uiCircleFill(uiVerts_, cx + 2*sc_, cy + 3*sc_, rad, 40, 0.02f, 0.03f, 0.05f, fillA * 0.52f);
        uiCircleFill(uiVerts_, cx, cy, rad, 40, br, bg, bb, cFillA);
        if (vStyle == 3) uiArcStroke(uiVerts_, cx, cy, rad * 0.78f, std::max(1.5f*sc_, rad*0.14f), 3.55f, 5.87f, 18, 1.0f, 1.0f, 1.0f, fillA * 0.28f);
        uiArcStroke(uiVerts_, cx, cy, rad, (vStyle == 2 ? 2.6f : 1.8f) * sc_, 0.0f, 6.2831853f, 40, ar, ag, ab, std::min(1.0f, fillA + 0.18f));
        textPadX = b.r.w * 0.22f;
    } else if (vStyle == 0) {
        rect(b.r.x + 2 * sc_, b.r.y + 3 * sc_, b.r.w, b.r.h, 0.02f, 0.03f, 0.05f, fillA * 0.65f);
        rect(b.r.x, b.r.y, b.r.w, b.r.h, br, bg, bb, fillA);
        rect(b.r.x, b.r.y, b.r.w, 3.0f * sc_, ar, ag, ab, std::min(1.0f, fillA + 0.18f));
        drawOutlineRect(b.r.x, b.r.y, b.r.w, b.r.h, 1.5f * sc_, ar, ag, ab, std::min(1.0f, fillA + 0.12f));
    } else if (vStyle == 1 || vStyle == 3) {
        float rad = std::min(14.0f * sc_, minDim * 0.28f);
        UiPt sh[32], pts[32];
        int ns = uiRoundRectPts(b.r.x + 2*sc_, b.r.y + 3*sc_, b.r.w, b.r.h, rad, sh, 32);
        int np = uiRoundRectPts(b.r.x, b.r.y, b.r.w, b.r.h, rad, pts, 32);
        uiPolyFill(uiVerts_, cx + 2*sc_, cy + 3*sc_, sh, ns, 0.02f, 0.03f, 0.05f, fillA * 0.50f);
        float cFillA = (vStyle == 3) ? fillA * 0.66f : fillA;
        uiPolyFill(uiVerts_, cx, cy, pts, np, br, bg, bb, cFillA);
        if (vStyle == 3) {
            UiPt hi[24];
            float inset = 1.5f * sc_;
            float hiH = b.r.h * 0.44f;
            int nh = uiTopHalfRoundRectPts(b.r.x + inset, b.r.y + inset,
                                           std::max(1.0f, b.r.w - inset * 2.0f), hiH,
                                           std::max(0.0f, rad - inset), hi, 24);
            uiPolyFill(uiVerts_, cx, b.r.y + inset + hiH * 0.5f, hi, nh, 1.0f, 1.0f, 1.0f, fillA * 0.15f);
        } else {
            rect(b.r.x + rad * 0.75f, b.r.y + 1.5f*sc_, std::max(0.0f, b.r.w - rad * 1.5f), 2.5f*sc_, ar, ag, ab, std::min(1.0f, fillA + 0.22f));
        }
        uiPolyRingStroke(uiVerts_, cx, cy, pts, np, (vStyle == 3 ? 1.4f : 1.7f) * sc_, ar, ag, ab, std::min(1.0f, fillA + 0.16f));
        textPadX = std::max(10.0f * sc_, rad * 0.85f);
    } else if (vStyle == 2) {
        float rad = std::min(10.0f * sc_, minDim * 0.22f);
        UiPt pts[32];
        int np = uiRoundRectPts(b.r.x, b.r.y, b.r.w, b.r.h, rad, pts, 32);
        float cFillA = (pressed || active) ? (fillA * 0.62f) : (fillA * 0.10f);
        uiPolyFill(uiVerts_, cx, cy, pts, np, br, bg, bb, cFillA);
        uiPolyRingStroke(uiVerts_, cx, cy, pts, np, 2.5f * sc_, ar, ag, ab, std::min(1.0f, fillA + 0.26f));
        textPadX = std::max(10.0f * sc_, rad * 0.80f);
    } else {
        float ch = std::min(12.0f * sc_, minDim * 0.24f);
        UiPt sh[8], pts[8];
        uiChamferRectPts(b.r.x + 2*sc_, b.r.y + 3*sc_, b.r.w, b.r.h, ch, sh, 8);
        uiChamferRectPts(b.r.x, b.r.y, b.r.w, b.r.h, ch, pts, 8);
        uiPolyFill(uiVerts_, cx + 2*sc_, cy + 3*sc_, sh, 8, 0.02f, 0.03f, 0.05f, fillA * 0.58f);
        uiPolyFill(uiVerts_, cx, cy, pts, 8, br, bg, bb, fillA * 0.94f);
        float barY = b.r.y + ch + 1.0f * sc_;
        float barH = std::max(0.0f, b.r.h - ch * 2.0f - 2.0f * sc_);
        if (barH > 1.0f) {
            rect(b.r.x + 3.0f * sc_, barY, 2.6f * sc_, barH, ar, ag, ab, std::min(1.0f, fillA + 0.22f));
            rect(b.r.x + b.r.w - 5.6f * sc_, barY, 2.6f * sc_, barH, ar, ag, ab, std::min(1.0f, fillA + 0.22f));
        }
        uiPolyRingStroke(uiVerts_, cx, cy, pts, 8, 1.7f * sc_, ar, ag, ab, std::min(1.0f, fillA + 0.18f));
        textPadX = std::max(14.0f * sc_, ch + 10.0f * sc_);
    }

    static const float kTxtCols[5][3] = {{0.97f,0.98f,1.0f},{0.62f,0.95f,1.0f},{1.0f,0.92f,0.52f},{0.64f,1.0f,0.72f},{1.0f,0.72f,0.88f}};
    float tr = 0.97f, tg = 0.98f, tb = 1.0f;
    if (cfg_.textHex & 0x01000000u) {
        tr = ((cfg_.textHex >> 16) & 0xFF) / 255.0f;
        tg = ((cfg_.textHex >> 8)  & 0xFF) / 255.0f;
        tb = (cfg_.textHex & 0xFF) / 255.0f;
    } else {
        const float* tc = kTxtCols[(cfg_.btnTextColor >= 0 && cfg_.btnTextColor < 5) ? cfg_.btnTextColor : 0];
        tr = tc[0]; tg = tc[1]; tb = tc[2];
    }
    float fgA = std::min(1.0f, fillA + 0.25f);

    const ExtraIconIds eIds{B_HORN, B_MAP_TOG, B_SHIFT_UP, B_SHIFT_DN, B_PARK_TOG, B_CHAR_TOG, B_CLUTCH, B_CAM_CTR,
                            B_ADD_CAR, B_DEL_CAR, B_CTRL_TOG, B_CMD_TOG, B_ZOOMIN, B_ZOOMOUT, B_HUD_COMPACT, B_CHAR_JUMP,
                            B_ELEV_UP, B_ELEV_DN, B_RUD_L, B_RUD_R};
    auto isFuncLabelBtn = [&](int id) {
        switch (id) {
        case B_MENU: case B_RESET: case B_RESET_POS: case B_CAM: case B_CAM_CTR:
        case B_WIRE: case B_CHAR_TOG: case B_ADD_CAR: case B_DEL_CAR: case B_CTRL_TOG:
        case B_MAP_TOG: case B_CMD_TOG: case B_SLOWMO_TOG: case B_GRAB: case B_PARK_TOG:
        case B_CLUTCH: case B_SHIFT_UP: case B_SHIFT_DN: case B_CHAR_JUMP:
        case B_ELEV_UP: case B_ELEV_DN: case B_RUD_L: case B_RUD_R: return true;
        default: return false;
        }
    };
    bool wantIconLbl = isDriveBtn && iPack > 0 && (iPack == 2 || cfg_.btnIconLabels) && isFuncLabelBtn(b.id);
    bool drewIcon = false;
    if (isDriveBtn && iPack > 0) {
        bool shiftUpForLbl = wantIconLbl && !isGearBadge;
        float iconSz = shiftUpForLbl ? (borderless ? (minDim * 0.58f) : (minDim * 0.50f))
                                     : (borderless ? (minDim * 0.86f) : (minDim * 0.74f));
        float iconCy = shiftUpForLbl ? (b.r.y + b.r.h * 0.36f) : cy;
        if (borderless && !isGearBadge) {
            float shOff = 2.0f * sc_;
            float shA = std::min(0.75f, fgA * 0.68f);
            if (!drawHudVectorIcon(uiVerts_, b.id, iPack, cx + shOff, iconCy + shOff, iconSz, sc_, 0.0f, 0.0f, 0.0f, shA))
                hasHornOrExtraIcon(uiVerts_, b.id, eIds, b.label, cx + shOff, iconCy + shOff, iconSz, sc_, 0.0f, 0.0f, 0.0f, shA);
        }
        float ir = tr, ig = tg, ib = tb;
        if (borderless && (pressed || active)) { ir = ir * 0.45f + ar * 0.55f; ig = ig * 0.45f + ag * 0.55f; ib = ib * 0.45f + ab * 0.55f; }
        float ia = borderless ? (pressed ? 1.0f : std::min(1.0f, baseA + 0.24f)) : fgA;
        drewIcon = drawHudVectorIcon(uiVerts_, b.id, iPack, cx, iconCy, iconSz, sc_, ir, ig, ib, ia);
        if (!drewIcon)
            drewIcon = hasHornOrExtraIcon(uiVerts_, b.id, eIds, b.label, cx, iconCy, iconSz, sc_, ir, ig, ib, ia);
        if (drewIcon && !wantIconLbl) return;
    }

    float ts = (b.label.size() == 1 ? 3.2f : (state_ == MENU ? 1.48f : 1.65f)) * sc_;
    if (state_ == DRIVE) ts *= std::min(1.25f, std::max(0.70f, cfg_.btnScale));
    if (drewIcon && wantIconLbl) ts = std::min(1.18f * sc_, std::max(0.64f * sc_, b.r.h * 0.021f));
    if (b.id >= B_TAB_VEH && b.id <= B_TAB_SET) ts = 1.40f * sc_;
    float maxHts = std::max(0.6f * sc_, (b.r.h - 8.0f * sc_) / 11.0f);
    if (ts > maxHts) ts = maxHts;
    float maxTextW = std::max(8.0f * sc_, b.r.w - textPadX * 1.15f);
    if (useCircle && drewIcon && wantIconLbl) maxTextW = std::max(8.0f * sc_, b.r.w * 0.68f);
    float tw = textWidth(b.label, ts);
    if (tw > maxTextW && tw > 1.0f) ts *= maxTextW / tw;
    tw = textWidth(b.label, ts);
    float th = font_.ready() ? (8.2f * ts) : (8.0f * ts);
    float ty = (drewIcon && wantIconLbl) ? (b.r.y + b.r.h - th - (useCircle ? 6.0f : 3.5f) * sc_) : (b.r.y + (b.r.h - th) * 0.5f);
    float tx = b.r.x + (b.r.w - tw) * 0.5f;
    if (borderless && (isGearBadge || (drewIcon && wantIconLbl)))
        text(tx + 1.6f * sc_, ty + 1.8f * sc_, b.label, ts, 0.0f, 0.0f, 0.0f, 0.72f);
    text(tx, ty, b.label, ts, tr, tg, tb, fgA);
}

void Game::drawSettingsTab(float listTop, float listBottom, float m)
{
    bool ru = cfg_.langRu;
    float rowH = 34 * sc_;
    float rx = W_ - m - 102 * sc_;
    auto drawRow = [&](float topY, int idx, const char* title, const char* val) {
        float y = topY + (float)idx * rowH - scroll_, boxH = rowH - 4 * sc_;
        if (y < topY - 1.0f || y + boxH > listBottom + 1.0f) return;
        rect(m, y, W_ - 2 * m, boxH, 0.12f, 0.16f, 0.23f, 0.92f);
        drawOutlineRect(m, y, W_ - 2 * m, boxH, 1.2f * sc_, 0.24f, 0.34f, 0.48f, 0.7f);
        float titleMaxW = std::max(100.0f * sc_, (rx - m - 24 * sc_) * 0.54f);
        float valMaxW = std::max(40.0f * sc_, (rx - 10 * sc_) - (m + 18 * sc_ + titleMaxW));
        std::string ft = fit(title, titleMaxW, 1.38f * sc_);
        std::string fv = fit(val, valMaxW, 1.24f * sc_);
        float vx = rx - 10 * sc_ - textWidth(fv, 1.24f * sc_);
        text(m + 12 * sc_, y + 8 * sc_, ft, 1.38f * sc_, 0.92f, 0.95f, 1.0f);
        text(vx, y + 9 * sc_, fv, 1.24f * sc_, 0.35f, 0.88f, 0.96f);
    };

    if (showBindsMenu_)
    {
        text(m + 104 * sc_, listTop + 8 * sc_,
             captureBindIdx_ >= 0 ? TrStr(ru, "Press any key to assign (Back=Cancel)", "Нажмите клавишу (Назад=Отмена)")
                                  : TrStr(ru, "Key Bindings (F1-F12 = Commands)", "Назначение клавиш (F1-F12 = Команды)"),
             1.4f * sc_, 0.95f, 0.96f, 0.72f);
        float bTop = listTop + 38 * sc_, viewH = std::max(1.0f, listBottom - bTop);
        float contentH = (float)KA_COUNT * rowH, maxScroll = std::max(0.0f, contentH - viewH);
        scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
        for (int i = 0; i < KA_COUNT; i++)
        {
            float y = bTop + (float)i * rowH - scroll_, boxH = rowH - 4 * sc_;
            if (y < bTop - 1.0f || y + boxH > listBottom + 1.0f) continue;
            bool cap = (captureBindIdx_ == i);
            rect(m, y, W_ - 2 * m, boxH, cap ? 0.25f : 0.12f, cap ? 0.20f : 0.16f, cap ? 0.10f : 0.23f, 0.94f);
            drawOutlineRect(m, y, W_ - 2 * m, boxH, 1.2f * sc_, cap ? 0.95f : 0.24f, cap ? 0.65f : 0.34f, cap ? 0.2f : 0.48f, 0.8f);
            text(m + 12 * sc_, y + 8 * sc_, KeyActionName(i), 1.40f * sc_, 0.92f, 0.95f, 1.0f);
        }
        if (maxScroll > 1.0f)
        {
            float trackH = viewH - 8 * sc_, thumbH = std::max(24 * sc_, trackH * (viewH / contentH));
            float thumbY = bTop + 4 * sc_ + (trackH - thumbH) * (scroll_ / maxScroll);
            rect(W_ - m + 3 * sc_, bTop + 4 * sc_, 3 * sc_, trackH, 0.15f, 0.20f, 0.28f, 0.6f);
            rect(W_ - m + 3 * sc_, thumbY, 3 * sc_, thumbH, 0.35f, 0.80f, 0.96f, 0.9f);
        }
        return;
    }

    if (showColorMenu_)
    {
        text(m + 120*sc_, listTop + 8*sc_,
             TrStr(ru, "Button Colors Customization", "Настройка цветов кнопок"),
             1.45f*sc_, 0.45f, 0.88f, 0.98f);
        float cTop = listTop + 38*sc_, viewH = std::max(1.f, listBottom - cTop), contentH = 13.f*rowH + 74*sc_, maxScroll = std::max(0.f, contentH - viewH);
        scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.f), maxScroll);
        drawRow(cTop, 0, ru ? "Общая цветовая тема" : "Color Theme", "");
        drawRow(cTop, 1, ru ? "Обычные (< >, MENU)" : "Default (< >, MENU)", "");
        drawRow(cTop, 2, ru ? "Педаль газа (GAS)" : "Gas Pedal (GAS)", "");
        drawRow(cTop, 3, ru ? "Педаль тормоза (BRAKE)" : "Brake Pedal (BRAKE)", "");
        drawRow(cTop, 4, ru ? "Ручник / Захват (HAND)" : "Handbrake / Grab (HAND)", "");
        drawRow(cTop, 5, ru ? "Коробка передач (D/G)" : "Gearbox (D/N/R, G+/-)", "");
        drawRow(cTop, 6, ru ? "Акцент (CAM, MAP, TAB)" : "Accent (CAM, MAP, TABS)", "");
        drawRow(cTop, 7, ru ? "Сброс / Удаление" : "Danger (RESET, DEL)", "");
        drawRow(cTop, 8, ru ? "Цвет текста кнопок" : "Button Text Color", "");
        drawRow(cTop, 9, ru ? "Стиль оформления кнопок" : "Button Visual Style", "");
        drawRow(cTop, 10, ru ? "Пак иконок кнопок HUD" : "HUD Icon Pack", "");
        drawRow(cTop, 11, ru ? "Фон иконок HUD" : "Icon Box Mode", "");
        drawRow(cTop, 12, ru ? "Подписи под иконками" : "Icon Labels", "");
        {
            float py = cTop + 13.f * rowH + 8 * sc_ - scroll_;
            if (py >= cTop && py + 58 * sc_ <= listBottom) {
                State oldSt = state_; state_ = DRIVE;
                float ph = std::min(54.0f * sc_, std::max(26.0f * sc_, 44.0f * sc_ * cfg_.btnScaleH));
                float pw = std::min(72.0f * sc_, std::max(30.0f * sc_, 54.0f * sc_ * cfg_.btnScaleW));
                float gap = 8 * sc_, px0 = m + 8 * sc_;
                Btn pL{{px0, py, pw, ph}, "<", B_LEFT, ST_DEFAULT};
                Btn pR{{px0 + (pw+gap), py, pw, ph}, ">", B_RIGHT, ST_DEFAULT};
                Btn pB{{px0 + (pw+gap)*2, py, pw*1.10f, ph}, "BRAKE", B_BRAKE, ST_BRAKE};
                Btn pG{{px0 + (pw+gap)*2 + pw*1.10f + gap, py, pw*1.10f, ph}, "GAS", B_GAS, ST_GAS};
                Btn pH{{px0 + (pw+gap)*2 + (pw*1.10f+gap)*2, py, pw*1.02f, ph}, "HAND", B_HAND, ST_HAND};
                drawButton(pL, false, false); drawButton(pR, false, false);
                drawButton(pB, false, false); drawButton(pG, false, false); drawButton(pH, false, false);
                state_ = oldSt;
            }
        }
        if (maxScroll > 1.0f)
        {
            float trackH = viewH - 8*sc_, thumbH = std::max(24*sc_, trackH * (viewH / contentH));
            float thumbY = cTop + 4*sc_ + (trackH - thumbH) * (scroll_ / maxScroll);
            rect(W_ - m + 3*sc_, cTop + 4*sc_, 3*sc_, trackH, 0.15f, 0.20f, 0.28f, 0.6f);
            rect(W_ - m + 3*sc_, thumbY, 3*sc_, thumbH, 0.35f, 0.80f, 0.96f, 0.9f);
        }
        return;
    }

    if (showSlowMoMenu_)
    {
        text(m + 120*sc_, listTop + 8*sc_,
             TrStr(ru, "Slow-Motion Modes", "Режимы замедления (SLOW)"),
             1.45f*sc_, 0.45f, 0.88f, 0.98f);
        float sTop = listTop + 38*sc_, viewH = std::max(1.f, listBottom - sTop), contentH = 8.f*rowH, maxScroll = std::max(0.f, contentH - viewH);
        scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.f), maxScroll);
        drawRow(sTop, 0, ru ? "Режим кнопки SLOW" : "SLOW Button Mode", "");
        drawRow(sTop, 1, ru ? "Скорость (один режим)" : "Single Mode Speed", "");
        for (int i = 0; i < 6; i++)
            { std::string cl = (ru ? "В цикле: " : "Cycle: ") + std::string(kSlowMoLabels[i]); drawRow(sTop, 2 + i, cl.c_str(), ""); }
        return;
    }

    if (showGfxMenu_)
    {
        text(m + 120*sc_, listTop + 8*sc_, TrStr(ru,"Graphics & Performance Settings","Настройки графики и производительности"), 1.45f*sc_, 0.45f, 0.88f, 0.98f);
        float gTop = listTop + 38*sc_, viewH = std::max(1.f, listBottom - gTop), contentH = 17.f*rowH, maxScroll = std::max(0.f, contentH - viewH);
        scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.f), maxScroll);
        char vSc[24], vFps[32], vFov[24], vTod[32], vSpd[24];
        std::snprintf(vSc,sizeof(vSc),"%d%%",cfg_.renderScalePct);
        if (cfg_.fpsLimit>0) std::snprintf(vFps,sizeof(vFps),"%d fps",cfg_.fpsLimit); else std::snprintf(vFps,sizeof(vFps),ru?"Без лимита":"Unlimited");
        std::snprintf(vFov,sizeof(vFov),"%.0f deg",cfg_.fov1stDeg);
        int hh=(int)std::floor(cfg_.timeOfDayHours)%24, mm=(int)std::floor((cfg_.timeOfDayHours-std::floor(cfg_.timeOfDayHours))*60.f)%60;
        std::snprintf(vTod,sizeof(vTod),"%02d:%02d",hh,mm); (void)vSpd; std::string sSpdDesc = formatTimeSpeedDesc(cfg_.timeSpeed, ru);
        static const char *pE[5]={"Low (FPS)","Medium","High","ULTRA","Custom"}, *pR[5]={"Низкие","Средние","Высокие","УЛЬТРА","Свои"};
        static const char *dE[5]={"Low (280m)","Med (650m)","High (1.4km)","Max (3km)","ULTRA (8km)"}, *dR[5]={"Низк. (280м)","Сред. (650м)","Выс. (1.4км)","Макс. (3км)","УЛЬТРА (8км)"};
        drawRow(gTop,0,ru?"Пресет графики":"Graphics Preset",ru?pR[std::min(4,std::max(0,cfg_.gfxPreset))]:pE[std::min(4,std::max(0,cfg_.gfxPreset))]);
        drawRow(gTop,1,ru?"Разрешение 3D (FPS буст)":"3D Render Scale (FPS)",vSc); drawRow(gTop,2,ru?"Лимит FPS":"FPS Limit",vFps);
        drawRow(gTop,3,ru?"Дальность прорисовки":"Draw Distance",ru?dR[std::min(4,std::max(0,cfg_.gfxDistMode))]:dE[std::min(4,std::max(0,cfg_.gfxDistMode))]);
        drawRow(gTop,4,ru?"Шейдер земли (слои)":"Terrain Shader",cfg_.gfxSplat?(ru?"5 слоёв (чёткий)":"High (Splat)"):(ru?"Быстрый (1 слой)":"Fast (Simple)"));
        drawRow(gTop,5,ru?"Фары и свечение":"Lights & Flares",cfg_.gfxLights?(ru?"Вкл":"On"):(ru?"Выкл":"Off"));
        drawRow(gTop,6,ru?"Дым и частицы":"Particles & Smoke",cfg_.gfxParticles?(ru?"Вкл":"On"):(ru?"Выкл":"Off"));
        drawRow(gTop,7,ru?"Зеркала и видеокамеры":"Mirrors & VideoCams",cfg_.gfxMirrors?(ru?"Вкл":"On"):(ru?"Выкл (быстрее)":"Off (Faster)"));
        drawRow(gTop,15,ru?"Зеркала (от 3-го лица)":"3rd-Person Mirrors",cfg_.gfxMirrors3rd?(ru?"Вкл":"On"):(ru?"Выкл (быстрее)":"Off (Faster)"));
        drawRow(gTop,8,ru?"Отражения и блики":"Reflections & Specular",cfg_.gfxReflections?(ru?"Вкл":"On"):(ru?"Выкл (быстрее)":"Off (Faster)"));
        drawRow(gTop,9,ru?"Тени от авто (солнце)":"Vehicle Shadows",cfg_.gfxShadows?(ru?"Вкл":"On"):(ru?"Выкл (быстрее)":"Off (Faster)"));
        { int slIdx = std::max(0, std::min(5, cfg_.gfxSkidLimitIdx));
          drawRow(gTop,13,ru?"Лимит следов шин":"Skidmarks Limit",slIdx==0?(ru?"Выкл":"Off"):kSkidLimLbl[slIdx]);
          std::string curCnt = std::to_string(skidQuads_.size());
          drawRow(gTop,14,ru?"Очистить следы на карте":"Clear Skidmarks",curCnt.c_str()); }
        drawRow(gTop,10,ru?"FOV от 1-го лица":"1st-Person FOV",vFov);
        drawRow(gTop,11,ru?"Время суток (24ч)":"Time of Day (24h)",vTod);
        drawRow(gTop,12,ru?"Скорость времени":"Time Cycle Speed",sSpdDesc.c_str());
        drawRow(gTop,16,ru?"Ход времени в меню":"Advance Time in Menu",cfg_.timeInMenu?(ru?"Вкл":"On"):(ru?"Выкл":"Off"));

        if (maxScroll > 1.0f)
        {
            float trackH = viewH - 8 * sc_, thumbH = std::max(24 * sc_, trackH * (viewH / contentH));
            float thumbY = gTop + 4 * sc_ + (trackH - thumbH) * (scroll_ / maxScroll);
            rect(W_ - m + 3 * sc_, gTop + 4 * sc_, 3 * sc_, trackH, 0.15f, 0.20f, 0.28f, 0.6f);
            rect(W_ - m + 3 * sc_, thumbY, 3 * sc_, thumbH, 0.35f, 0.80f, 0.96f, 0.9f);
        }
        return;
    }

    bool split = cfg_.splitSettings;
    int cat = std::max(0, std::min(5, settingsCat_));
    float catW = split ? std::max(118.0f * sc_, std::min(194.0f * sc_, (W_ - 2 * m) * 0.27f)) : 0.0f;
    float panelX = split ? (m + catW + 10.0f * sc_) : m;
    float panelW = W_ - m - panelX;
    float topY = split ? (listTop + 28.0f * sc_) : listTop;
    float bw = std::min(44.0f * sc_, std::max(34.0f * sc_, panelW * 0.135f));
    float pRx = panelX + panelW - bw * 2.0f - 10.0f * sc_;

    if (split)
    {
        float divX = m + catW + 4.5f * sc_;
        rect(divX, listTop, 1.5f * sc_, std::max(1.0f, listBottom - listTop), 0.24f, 0.36f, 0.52f, 0.72f);
        rect(panelX, listTop, panelW, 24.0f * sc_, 0.10f, 0.15f, 0.23f, 0.88f);
        text(panelX + 10.0f * sc_, listTop + 5.0f * sc_, SettingsCatName(cat, ru), 1.32f * sc_, 0.45f, 0.88f, 0.98f);
    }

    auto drawPanelRow = [&](int pos, const char* title, const char* val) {
        float y = topY + (float)pos * rowH - scroll_, boxH = rowH - 4 * sc_;
        if (y < topY - 1.0f || y + boxH > listBottom + 1.0f) return;
        rect(panelX, y, panelW, boxH, 0.12f, 0.16f, 0.23f, 0.92f);
        drawOutlineRect(panelX, y, panelW, boxH, 1.2f * sc_, 0.24f, 0.34f, 0.48f, 0.7f);
        float availW = std::max(60.0f * sc_, pRx - panelX - 18.0f * sc_);
        float titleMaxW = availW * 0.60f;
        float valMaxW = availW - titleMaxW - 8.0f * sc_;
        std::string ft = fit(title, titleMaxW, 1.30f * sc_);
        std::string fv = fit(val, std::max(28.0f * sc_, valMaxW), 1.18f * sc_);
        float vx = pRx - 8.0f * sc_ - textWidth(fv, 1.18f * sc_);
        text(panelX + 10.0f * sc_, y + 8.5f * sc_, ft, 1.30f * sc_, 0.92f, 0.95f, 1.0f);
        text(vx, y + 9.5f * sc_, fv, 1.18f * sc_, 0.35f, 0.88f, 0.96f);
    };

    std::vector<int> items = buildSettingsOrder(split, cat);
    bool hasPreview = (!split || cat == 1);
    bool hasLicense = (!split || cat == 5);
    float extraH = (hasPreview ? 62.0f * sc_ : 0.0f) + (hasLicense ? 28.0f * sc_ : 0.0f);
    float contentH = (float)items.size() * rowH + extraH;
    float viewH = std::max(1.0f, listBottom - topY);
    float maxScroll = std::max(0.0f, contentH - viewH);
    scrollMax_ = maxScroll;
    scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);

    char gfxSum[48], v1[32], v2[32], vSpd[24], vRet[24], vSens[24];
    std::snprintf(gfxSum, sizeof(gfxSum), "%d%% | %s", cfg_.renderScalePct, cfg_.gfxSplat ? (ru ? "Высокая" : "High") : (ru ? "Быстрая" : "Fast"));
    std::snprintf(v1, sizeof(v1), "%.0f%%", cfg_.btnScale * 100.0f);
    std::snprintf(v2, sizeof(v2), "%.0f%%", cfg_.btnOpacity * 100.0f);
    if (cfg_.steerSpeedPct <= 0) std::snprintf(vSpd, sizeof(vSpd), "%s", ru ? "Станд." : "Instant");
    else std::snprintf(vSpd, sizeof(vSpd), "%d%%", cfg_.steerSpeedPct);
    if (cfg_.steerReturnPct <= 0) std::snprintf(vRet, sizeof(vRet), "%s", ru ? "Станд." : "Instant");
    else std::snprintf(vRet, sizeof(vRet), "%d%%", cfg_.steerReturnPct);
    std::snprintf(vSens, sizeof(vSens), "%d%%", cfg_.steerSensPct);

    for (size_t pos = 0; pos < items.size(); pos++)
    {
        int it = items[pos];
        int pi = (int)pos;
        switch (it)
        {
        case 0:  drawPanelRow(pi, ru ? "Звук (общий)" : "Master Audio", cfg_.enableSound ? (ru ? "Вкл" : "Enabled") : (ru ? "Выкл" : "Muted")); break;
        case 1:  { char b[16]; std::snprintf(b, sizeof(b), "%d%%", cfg_.engineVolPct); drawPanelRow(pi, ru ? "Громкость двигателя" : "Engine Volume", cfg_.engineVolPct <= 0 ? (ru ? "Выкл" : "Off") : b); } break;
        case 2:  { char b[16]; std::snprintf(b, sizeof(b), "%d%%", cfg_.impactVolPct); drawPanelRow(pi, ru ? "Звуки ударов и треска" : "Impact / Crash Sounds", cfg_.impactVolPct <= 0 ? (ru ? "Выкл" : "Off") : b); } break;
        case 3:  drawPanelRow(pi, ru ? "Музыка в меню" : "Main Menu Music", cfg_.menuMusic ? (ru ? "Вкл" : "Enabled") : (ru ? "Выкл" : "Off")); break;
        case 4:  drawPanelRow(pi, ru ? "Настройки графики" : "Graphics Settings", gfxSum); break;
        case 5:  drawPanelRow(pi, ru ? "Язык / Language" : "Language / Язык", ru ? "Русский (RU)" : "English (EN)"); break;
        case 6:  drawPanelRow(pi, ru ? "Приборная панель" : "HUD Dashboard", cfg_.dashMode == 0 ? (ru ? "Текст" : "Compact") : (cfg_.dashMode == 1 ? (ru ? "Аналоговая RoR" : "RoR Analog") : (ru ? "Комбо RoR" : "RoR Combo"))); break;
        case 7:  drawPanelRow(pi, ru ? "Тип кнопок HUD" : "HUD Buttons Mode", cfg_.radialHud ? (ru ? "Радиальное" : "Radial Wheel") : (ru ? "Классика" : "Classic")); break;
        case 8:  drawPanelRow(pi, ru ? "Размер кнопок" : "Button Size", v1); break;
        case 9:  drawPanelRow(pi, ru ? "Прозрачность кнопок" : "Button Opacity", v2); break;
        case 10: drawPanelRow(pi, ru ? "Цвета кнопок" : "Button Colors", BtnThemeName(cfg_.btnTheme, ru)); break;
        case 11: { static const char* pLbls[4] = {"Default", "Preset 1", "Preset 2", "Preset 3"}; drawPanelRow(pi, ru ? "Раскладка кнопок HUD" : "Touch Control Layout", pLbls[cfg_.hudPreset % 4]); } break;
        case 12: drawPanelRow(pi, ru ? "Кнопка фона в меню" : "Menu BG Switch Button", cfg_.showBgSwitchBtn ? (ru ? "Показать" : "Visible") : (ru ? "Скрыть" : "Hidden")); break;
        case 13: {
            char bmVal[48];
            if (cfg_.menuBgMode == 1) std::snprintf(bmVal, sizeof(bmVal), "%s (%zu)", ru ? "Свои" : "Custom", customWallpapers_.size());
            else if (cfg_.menuBgMode == 2) std::snprintf(bmVal, sizeof(bmVal), "%s (%zu)", ru ? "Все" : "All", 23 + customWallpapers_.size());
            else std::snprintf(bmVal, sizeof(bmVal), "%s (23)", ru ? "Официальные" : "Official");
            drawPanelRow(pi, ru ? "Обои меню (wallpapers/)" : "Menu Wallpapers", bmVal);
        } break;
        case 14: { static const char *fR[4] = {"Выкл", "FPS", "FPS+Slow", "Всё"}, *fE[4] = {"Off", "FPS", "FPS+Slow", "All"}; drawPanelRow(pi, ru ? "Инфо FPS / нагрузка" : "FPS & Perf Info", ru ? fR[cfg_.hudFpsMode & 3] : fE[cfg_.hudFpsMode & 3]); } break;
        case 15: drawPanelRow(pi, ru ? "Сломанные бимы" : "Broken Beams HUD", cfg_.showHudBeams ? (ru ? "Показать" : "Visible") : (ru ? "Скрыть" : "Hidden")); break;
        case 16: drawPanelRow(pi, ru ? "Режим руля" : "Steering Mode", cfg_.steerMode == 0 ? (ru ? "Плавный" : "Direct") : (cfg_.steerMode == 1 ? (ru ? "От скорости RoR" : "RoR Speed") : (ru ? "Физика FFB" : "Physics FFB"))); break;
        case 17: drawPanelRow(pi, ru ? "Переключение автомата" : "Auto Gear Buttons", cfg_.classicAutoGear ? (ru ? "1 кнопка (D/N/R)" : "Classic (1-Btn)") : (ru ? "Кнопки +/-" : "+/- Buttons")); break;
        case 18: drawPanelRow(pi, ru ? "Клавиатура" : "Keyboard Controls", cfg_.enableKeyboard ? (ru ? "Вкл" : "Enabled") : (ru ? "Выкл" : "Disabled")); break;
        case 19: drawPanelRow(pi, ru ? "Клавиши управления" : "Key Bindings", ru ? "Настроить" : "Customize"); break;
        case 20: drawPanelRow(pi, ru ? "Персонаж (Боб)" : "Character (Bob)", cfg_.enableCharacter ? (ru ? "Вкл" : "Enabled") : (ru ? "Выкл" : "Disabled")); break;
        case 21: drawPanelRow(pi, ru ? "Режим камеры" : "Camera Style", cfg_.originalCam ? (ru ? "Оригинал RoR" : "Original RoR") : (ru ? "Порт Chase" : "Port Chase")); break;
        case 22: drawPanelRow(pi, ru ? "Инверсия камеры X" : "Camera Invert X", cfg_.camInvertX ? (ru ? "Да" : "Inverted") : (ru ? "Нет" : "Normal")); break;
        case 23: drawPanelRow(pi, ru ? "Инверсия камеры Y" : "Camera Invert Y", cfg_.camInvertY ? (ru ? "Да" : "Inverted") : (ru ? "Нет" : "Normal")); break;
        case 24: drawPanelRow(pi, ru ? "Мотор при спавне" : "Engine On Spawn", cfg_.spawnEngineOn ? (ru ? "Заведён" : "Running") : (ru ? "Заглушён" : "Off")); break;
        case 25: drawPanelRow(pi, ru ? "Аэродинамика" : "Air Drag Model", cfg_.rorDrag ? (ru ? "Классика RoR" : "RoR Classic") : (ru ? "Реалистичная" : "Realistic")); break;
        case 26: drawPanelRow(pi, ru ? "Авто Slow-Motion" : "Auto Slow-Motion", cfg_.autoSlowMo ? (ru ? "Вкл" : "On") : (ru ? "Выкл (1x)" : "Off (1x)")); break;
        case 27: drawPanelRow(pi, ru ? "Режимы Slow-Motion" : "Slow-Motion Modes", cfg_.slowMoCycle ? (ru ? "Чередование" : "Cycle") : kSlowMoLabels[std::max(0, std::min(5, cfg_.slowMoSingleIdx))]); break;
        case 28: drawPanelRow(pi, ru ? "Ящики и трамплин" : "Arena Crates & Ramp", cfg_.enableCourse ? (ru ? "Вкл" : "Enabled") : (ru ? "Выкл" : "Disabled")); break;
        case 29: drawPanelRow(pi, ru ? "Штраф за сброс (гонка)" : "Race Reset Penalty", cfg_.raceResetPenalty ? (ru ? "Отмена гонки" : "Cancel Race") : (ru ? "Выкл" : "Off")); break;
        case 30: drawPanelRow(pi, ru ? "Папка загрузок репо" : "Repo Download Folder", cfg_.repoUseModsDir ? (ru ? "Моды / SAF" : "Mods / SAF") : (ru ? "Кэш" : "App Cache")); break;
        case 31: drawPanelRow(pi, ru ? "Выбрать SAF папку модов" : "Pick SAF Mods Folder", storageOk ? (ru ? "Выбрана" : "Active") : (ru ? "Выбрать" : "Pick")); break;
        case 32: drawPanelRow(pi, ru ? "Автопроверка обновлений" : "Auto-Check Updates", cfg_.autoUpdate ? (ru ? "При запуске" : "On Startup") : (ru ? "Откл" : "Off")); break;
        case 33: { std::string uVal = updater_.msg().empty() ? (std::string("v") + APP_VER_NAME) : updater_.msg(); drawPanelRow(pi, ru ? "Обновление (GitHub)" : "App Update (GitHub)", uVal.c_str()); } break;
        case 34: drawPanelRow(pi, ru ? "GitHub порта (GPLv3)" : "Port GitHub (GPLv3)", "RoRAndroid/RoR-Android"); break;
        case 35: drawPanelRow(pi, ru ? "GitHub оригинала (GPLv3)" : "Orig RoR GitHub", "RigsOfRods/rigs-of-rods"); break;
        case 36: drawPanelRow(pi, ru ? "Детальный профайлер (G/SW)" : "Perf Profiler (G/SW)", cfg_.showHudProf ? (ru ? "Вкл" : "On") : (ru ? "Выкл" : "Off")); break;
        case 37: drawPanelRow(pi, ru ? "Пресет руля (сброс)" : "Steering Preset", SteerPresetName(cfg_.steerPreset, ru)); break;
        case 38: drawPanelRow(pi, ru ? "Скорость руля (кнопки)" : "Btn Steer Speed", vSpd); break;
        case 39: drawPanelRow(pi, ru ? "Скорость возврата руля" : "Btn Steer Return", vRet); break;
        case 40: drawPanelRow(pi, ru ? "Чувствительность руля" : "Steering Sensitivity", vSens); break;
        case 41: drawPanelRow(pi, ru ? "Стиль оформления кнопок" : "Button Visual Style", BtnVisualStyleName(cfg_.btnVisualStyle, ru)); break;
        case 42: drawPanelRow(pi, ru ? "Пак иконок кнопок HUD" : "HUD Icon Pack", BtnIconPackName(cfg_.btnIconPack, ru)); break;
        case 43: drawPanelRow(pi, ru ? "Вид настроек" : "Settings Layout", cfg_.splitSettings ? (ru ? "Категории (2 кол.)" : "Split Categories") : (ru ? "Единый список" : "Single List")); break;
        case 44: drawPanelRow(pi, ru ? "Плавная прокрутка меню" : "Smooth Menu Scroll", cfg_.smoothScroll ? (ru ? "Плавная" : "Smooth (Inertia)") : (ru ? "Классика" : "Classic")); break;
        case 45: drawPanelRow(pi, ru ? "Фон иконок HUD" : "Icon Box Mode", BtnIconBoxName(cfg_.btnIconBoxMode, ru)); break;
        case 49: drawPanelRow(pi, ru ? "Подписи под иконками" : "Icon Labels", cfg_.btnIconLabels ? (ru ? "Вкл" : "On") : (ru ? "Выкл" : "Off")); break;
        case 46: { char bwLbl[16]; std::snprintf(bwLbl, sizeof(bwLbl), "%.0f%%", cfg_.btnScaleW * 100.0f); drawPanelRow(pi, ru ? "Ширина кнопок" : "Button Width", bwLbl); } break;
        case 47: { char bhLbl[16]; std::snprintf(bhLbl, sizeof(bhLbl), "%.0f%%", cfg_.btnScaleH * 100.0f); drawPanelRow(pi, ru ? "Высота кнопок" : "Button Height", bhLbl); } break;
        case 48: drawPanelRow(pi, ru ? "Сброс размеров кнопок" : "Reset Button Sizes", ru ? "100% / 100%" : "100% / 100%"); break;
        default: break;
        }
    }

    float curY = topY + (float)items.size() * rowH + 6.0f * sc_ - scroll_;
    if (hasPreview)
    {
        if (curY >= topY && curY + 50.0f * sc_ <= listBottom)
        {
            State oldSt = state_;
            state_ = DRIVE;
            float ph = std::min(56.0f * sc_, std::max(24.0f * sc_, 42.0f * sc_ * cfg_.btnScaleH));
            float maxRowW = panelW - 16.0f * sc_;
            float gap = 6.0f * sc_;
            float maxPw = (maxRowW - gap * 4.0f) / 5.34f;
            float pw = std::min(maxPw, std::max(28.0f * sc_, 50.0f * sc_ * cfg_.btnScaleW));
            float px0 = panelX + 8.0f * sc_;
            Btn pL{{px0, curY, pw, ph}, "<", B_LEFT, ST_DEFAULT};
            Btn pR{{px0 + (pw + gap), curY, pw, ph}, ">", B_RIGHT, ST_DEFAULT};
            Btn pB{{px0 + (pw + gap) * 2.0f, curY, pw * 1.12f, ph}, "BRAKE", B_BRAKE, ST_BRAKE};
            Btn pG{{px0 + (pw + gap) * 2.0f + pw * 1.12f + gap, curY, pw * 1.12f, ph}, "GAS", B_GAS, ST_GAS};
            Btn pH{{px0 + (pw + gap) * 2.0f + (pw * 1.12f + gap) * 2.0f, curY, pw * 1.02f, ph}, "HAND", B_HAND, ST_HAND};
            drawButton(pL, false, false); drawButton(pR, false, false);
            drawButton(pB, false, false); drawButton(pG, false, false); drawButton(pH, false, false);
            state_ = oldSt;
        }
        curY += 60.0f * sc_;
    }
    if (hasLicense && curY >= topY && curY + 18.0f * sc_ <= listBottom)
    {
        text(panelX + 8.0f * sc_, curY + 4.0f * sc_,
             ru ? "Лицензия: GNU GPL v3+ | Исходники: wip-driving (см. COPYING)"
                : "License: GNU GPL v3+ (NO WARRANTY) | Branch: wip-driving",
             1.02f * sc_, 0.68f, 0.86f, 0.96f);
    }

    if (maxScroll > 1.0f)
    {
        float trackH = viewH - 8 * sc_;
        float thumbH = std::max(24 * sc_, trackH * (viewH / contentH));
        float thumbY = topY + 4 * sc_ + (trackH - thumbH) * (scroll_ / maxScroll);
        rect(W_ - m + 3 * sc_, topY + 4 * sc_, 3 * sc_, trackH, 0.15f, 0.20f, 0.28f, 0.6f);
        rect(W_ - m + 3 * sc_, thumbY, 3 * sc_, thumbH, 0.35f, 0.80f, 0.96f, 0.9f);
    }
}

void Game::scanCustomWallpapers()
{
    if (customWallpapersScanned_) return;
    customWallpapersScanned_ = true;
    customWallpapers_.clear();
    std::vector<std::string> wpDirs;
    auto addDir = [&](const std::string& p) {
        if (p.empty()) return;
        for (const auto& e : wpDirs) if (e == p) return;
        wpDirs.push_back(p);
    };
    auto endsWithStr = [](const std::string& s, const char* suf) {
        size_t sl = std::strlen(suf);
        return s.size() >= sl && s.compare(s.size() - sl, sl, suf) == 0;
    };
    if (!writableModsDir_.empty()) {
        std::string p = writableModsDir_;
        size_t sl = p.find_last_of('/');
        std::string base = (sl != std::string::npos) ? p.substr(0, sl) : p;
        mkdir((base + "/mods").c_str(), 0777);
        std::string wdMods = base + "/mods/wallpapers";
        mkdir(wdMods.c_str(), 0777);
        addDir(wdMods);
        std::string wd = base + "/wallpapers";
        mkdir(wd.c_str(), 0777);
        addDir(wd);
    }
    mkdir("/sdcard/RoR-Android/mods/wallpapers", 0777);
    addDir("/sdcard/RoR-Android/mods/wallpapers");
    addDir("/sdcard/RoR-Android/wallpapers");
    for (const std::string& d : dirs_) {
        if (endsWithStr(d, "/mods") || endsWithStr(d, "/saf_mods")) {
            mkdir((d + "/wallpapers").c_str(), 0777);
        }
        addDir(d + "/wallpapers");
        addDir(d + "/mods/wallpapers");
        addDir(d + "/saf_mods/wallpapers");
        addDir(d + "/saf_mods/mods/wallpapers");
    }
    for (const std::string& wd : wpDirs) {
        DIR* dp = opendir(wd.c_str());
        if (!dp) continue;
        while (dirent* de = readdir(dp)) {
            if (de->d_name[0] == '.') continue;
            std::string fn = de->d_name;
            std::string lo = tex::LowerStr(fn);
            if ((lo.size() >= 4 && (lo.compare(lo.size()-4, 4, ".jpg") == 0 || lo.compare(lo.size()-4, 4, ".png") == 0)) ||
                (lo.size() >= 5 && lo.compare(lo.size()-5, 5, ".jpeg") == 0)) {
                customWallpapers_.push_back(wd + "/" + fn);
            }
        }
        closedir(dp);
    }
    std::sort(customWallpapers_.begin(), customWallpapers_.end());
    customWallpapers_.erase(std::unique(customWallpapers_.begin(), customWallpapers_.end()), customWallpapers_.end());
    {
        char lb[160];
        std::snprintf(lb, sizeof(lb), "WP scan: found=%zu mode=%d", customWallpapers_.size(), cfg_.menuBgMode);
        PlatformLog(lb);
        for (size_t i = 0; i < customWallpapers_.size() && i < 5; i++)
            PlatformLog(("WP file: " + customWallpapers_[i]).c_str());
    }
}

void Game::drawMenu()
{
    scanCustomWallpapers();
    if (gfxReady_ && !menuBgTried_)
    {
        menuBgTried_ = true;
        auto tryLoadRaw = [&](const std::string& raw, const char* tag) {
            int w = 0, h = 0; bool a = false; std::vector<uint8_t> rgba;
            if (!tex::DecodeImage(raw.data(), raw.size(), w, h, a, rgba)) {
                char lb[192]; std::snprintf(lb, sizeof(lb), "WP decode FAIL: %s (%zu bytes)", tag, raw.size());
                PlatformLog(lb);
                return;
            }
            while (w > 2048 || h > 2048) tex::Downsample2x(w, h, rgba);
            menuBgW_ = w; menuBgH_ = h;
            menuBgTex_ = tex::UploadTextureGL(w, h, rgba);
            char lb[192]; std::snprintf(lb, sizeof(lb), "WP loaded: %s (%dx%d tex=%u)", tag, w, h, menuBgTex_);
            PlatformLog(lb);
        };
        int nCust = (int)customWallpapers_.size();
        bool useCustOnly = (cfg_.menuBgMode == 1 && nCust > 0);
        bool useAll = (cfg_.menuBgMode == 2 && nCust > 0);
        int pool = useCustOnly ? nCust : (useAll ? (23 + nCust) : 23);
        int startIdx = (menuBgIdx_ >= 1 && menuBgIdx_ <= pool) ? menuBgIdx_ : ((int)(std::time(nullptr) % pool) + 1);
        for (int tries = 0; tries < pool && !menuBgTex_; tries++)
        {
            int idx = ((startIdx - 1 + tries) % pool) + 1;
            if (useCustOnly || (useAll && idx > 23)) {
                int ci = useCustOnly ? (idx - 1) : (idx - 24);
                std::ifstream f(customWallpapers_[(size_t)ci], std::ios::binary);
                if (f) {
                    std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
                    if (!raw.empty()) tryLoadRaw(raw, customWallpapers_[(size_t)ci].c_str());
                }
            } else {
                char wp[64];
                std::snprintf(wp, sizeof(wp), "ror_res/wallpapers/loading_%02d.jpg", idx);
                std::string raw;
                if (ReadBuiltinAsset(wp, raw)) tryLoadRaw(raw, wp);
            }
        }
    }
    if (menuBgTex_)
    {
        float scrAsp = (float)W_ / (float)std::max(1, H_);
        float imgAsp = (float)menuBgW_ / (float)std::max(1, menuBgH_);
        float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
        if (imgAsp > scrAsp) { float d = (1.0f - scrAsp / imgAsp) * 0.5f; u0 = d; u1 = 1.0f - d; }
        else                 { float d = (1.0f - imgAsp / scrAsp) * 0.5f; v0 = d; v1 = 1.0f - d; }
        drawUiTex(menuBgTex_, 0, 0, (float)W_, (float)H_, 1.0f, 1.0f, 1.0f, 1.0f, u0, v0, u1, v1);
        rect(0, 0, (float)W_, (float)H_, 0.03f, 0.05f, 0.09f, 0.62f);
    }

    bool ru = cfg_.langRu;
    float m = 12 * sc_;
    rect(0, 0, (float)W_, 92 * sc_, 0.04f, 0.07f, 0.12f, 0.90f);
    rect(0, 90 * sc_, (float)W_, 2.0f * sc_, 0.22f, 0.72f, 0.92f, 0.90f);

    float titleTs = 2.25f * sc_;
    text(m, 11 * sc_, "RoR Android", titleTs, 1, 1, 1);
    float verX = m + textWidth("RoR Android", titleTs) + 8 * sc_;
    std::string verS = std::string("v") + APP_VER_NAME;
    text(verX, 17 * sc_, verS, 1.1f * sc_, 0.65f, 0.78f, 0.90f);
    float titleEnd = verX + textWidth(verS, 1.1f * sc_) + 12 * sc_;
    auto ust = updater_.state();
    bool hasUpdBtn = (ust == upd::AppUpdater::ST_AVAILABLE || ust == upd::AppUpdater::ST_DOWNLOADING || ust == upd::AppUpdater::ST_READY);
    float rightLimit = W_ - m - 112 * sc_ - 6 * sc_ - 54 * sc_ - 6 * sc_ - 76 * sc_ - (cfg_.showBgSwitchBtn ? 52 * sc_ : 0.0f) - 12 * sc_ - (hasUpdBtn ? 126 * sc_ : 0.0f);
    if (rightLimit > titleEnd + 40 * sc_)
    {
        std::string sub = terrain_.loaded
            ? ((ru ? "Карта: " : "Map: ") + terrain_.name)
            : (ru ? "Карта: Плоская арена" : "Map: Flat Test Arena");
        text(titleEnd, 17 * sc_, fit(sub, rightLimit - titleEnd, 1.35f * sc_), 1.35f * sc_, 0.42f, 0.88f, 0.96f);
    }

    float footerH = 68 * sc_;
    float listBottom = H_ - footerH;

    if (menuTab_ == TAB_VEHICLES)
    {
        float listTop = 140 * sc_, rowH = 52 * sc_;
        float total = rowH * (float)scan_.entries.size();
        float maxScroll = std::max(0.0f, total - (listBottom - listTop));
        scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
        if (scan_.entries.empty())
        {
            std::string s = ru
                ? "Моды машин не найдены.\nПоместите .zip моды в /sdcard/RoR-Android/mods и нажмите ОБНОВИТЬ."
                : "No vehicle mods found.\nPut .zip mods into /sdcard/RoR-Android/mods and press RESCAN.";
            text(m, listTop + 12 * sc_, s, 1.45f * sc_, 0.88f, 0.92f, 0.97f);
        }
        for (size_t i = 0; i < scan_.entries.size(); i++)
        {
            float y = listTop + rowH * (float)i - scroll_;
            if (y + rowH < listTop || y > listBottom) continue;
            float y0 = std::max(y, listTop), y1 = std::min(y + rowH, listBottom);
            float h = y1 - y0 - 4 * sc_;
            if (h > 2)
            {
                rect(m, y0, W_ - 2 * m, h, 0.08f, 0.12f, 0.18f, 0.84f);
                rect(m, y0, 4 * sc_, h, 0.24f, 0.74f, 0.96f, 0.92f);
            }
            if (y + rowH * 0.5f >= listTop && y + rowH * 0.5f <= listBottom)
            {
                unsigned thTex = getModThumb(scan_.entries[i]);
                float txOff = 14 * sc_;
                if (thTex && y >= listTop - 2 * sc_ && y + rowH - 4 * sc_ <= listBottom + 2 * sc_)
                {
                    float isz = rowH - 10 * sc_;
                    flushUI();
                    drawUiTex(thTex, m + 8 * sc_, y + 3 * sc_, isz, isz);
                    txOff = isz + 16 * sc_;
                }
                bool hasTune = !scan_.entries[i].sectionConfigs.empty() || !scan_.entries[i].addonIndices.empty() || !scan_.entries[i].tuneupIndices.empty();
                float maxLblW = W_ - 2 * m - txOff - (scan_.entries[i].skinIndices.empty() ? 14 * sc_ : std::min(210 * sc_, W_ * 0.34f) + 24 * sc_) - (hasTune ? 90 * sc_ : 0.0f);
                text(m + txOff, y + (rowH - 14 * sc_) * 0.5f, fit(scan_.entries[i].label, maxLblW, 1.65f * sc_), 1.65f * sc_, 1, 1, 1);
            }
        }
    }
    else if (menuTab_ == TAB_MAPS)
    {
        float listTop = 98 * sc_, rowH = 52 * sc_;
        int count = 1 + (int)scan_.terrains.size();
        float total = rowH * (float)count;
        float maxScroll = std::max(0.0f, total - (listBottom - listTop));
        scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
        for (int i = 0; i < count; i++)
        {
            float y = listTop + rowH * (float)i - scroll_;
            if (y + rowH < listTop || y > listBottom) continue;
            bool active = (i - 1 == selectedMapIdx_);
            float y0 = std::max(y, listTop), y1 = std::min(y + rowH, listBottom);
            float h = y1 - y0 - 4 * sc_;
            if (h > 2)
            {
                rect(m, y0, W_ - 2 * m, h, active ? 0.12f : 0.08f, active ? 0.24f : 0.12f, active ? 0.20f : 0.18f, 0.86f);
                if (active) rect(m, y0, 5 * sc_, h, 0.25f, 0.92f, 0.55f, 1.0f);
            }
            if (y + rowH * 0.5f >= listTop && y + rowH * 0.5f <= listBottom)
            {
                std::string lbl = (i == 0)
                    ? TrStr(ru, "Default: Flat Test Arena (Dynamic Crates + Ramp)", "Стандарт: Плоская тестовая арена")
                    : scan_.terrains[i - 1].label;
                text(m + 14 * sc_, y + (rowH - 14 * sc_) * 0.5f, fit(lbl, W_ - 2 * m - 96 * sc_, 1.65f * sc_), 1.65f * sc_, 1, 1, 1);
                if (active) text(W_ - m - 84 * sc_, y + (rowH - 13 * sc_) * 0.5f, TrStr(ru, "ACTIVE", "АКТИВНА"), 1.35f * sc_, 0.3f, 0.95f, 0.55f);
            }
        }
        if (scan_.terrains.empty())
            text(m, listTop + rowH + 12 * sc_,
                 TrStr(ru, "Tip: put RoR map .zip files (.terrn2) into /sdcard/RoR-Android/terrains and press RESCAN.",
                           "Совет: поместите .zip карты (.terrn2) в /sdcard/RoR-Android/terrains и нажмите ОБНОВИТЬ."),
                 1.35f * sc_, 0.78f, 0.85f, 0.94f);
    }
    else if (menuTab_ == TAB_MULTI)
    {
        drawMultiTab(140 * sc_, listBottom, m);
    }
    else if (menuTab_ == TAB_REPO)
    {
        drawRepoTab(140 * sc_, listBottom, m);
    }
    else
    {
        drawSettingsTab(98 * sc_, listBottom, m);
    }

    rect(0, listBottom, (float)W_, footerH, 0.04f, 0.06f, 0.10f, 0.92f);
    rect(0, listBottom, (float)W_, 1.5f * sc_, 0.25f, 0.35f, 0.48f, 0.85f);
    float footTextW = W_ - 2 * m - (storageOk ? 0.0f : 190 * sc_);
    std::string st = gfxError_.empty()
        ? (menuTab_ == TAB_REPO ? repo_.status_
            : (menuTab_ == TAB_MULTI ? (mpSubTab_ == 0 && net_.state() == rornet::NetClient::ST_OFFLINE ? net_.listStatus_ : net_.status()) : status_))
        : ("GRAPHICS ERROR:\n" + gfxError_);
    if ((mapLoading_.load() || mapUploading_) && gfxError_.empty())
    {
        char lb[160];
        std::snprintf(lb, sizeof(lb), "%s %d%%", mapUploading_ ? (ru ? "Загрузка в GPU..." : "Uploading map...") : (ru ? "Загрузка карты..." : "Loading map..."), mapLoadPct_.load());
        st = lb;
    }
    else if (menuTab_ == TAB_REPO && repo_.downloading() && gfxError_.empty())
    {
        long long curB = 0, totB = 0;
        PlatformHttpProgress(curB, totB);
        char db[160];
        if (totB > 0)
            std::snprintf(db, sizeof(db), "%s (%.1f / %.1f MB, %lld%%)", repo_.status_.c_str(), curB / 1048576.0, totB / 1048576.0, (curB * 100) / totB);
        else
            std::snprintf(db, sizeof(db), "%s (%.1f MB)", repo_.status_.c_str(), curB / 1048576.0);
        st = db;
    }
    text(m, listBottom + 10 * sc_, fit(st, footTextW, 1.25f * sc_), 1.25f * sc_, 0.84f, 0.95f, 0.88f);
    if (!storageOk)
        text(m, listBottom + footerH - 22 * sc_,
             fit(TrStr(ru, "Pick your mods folder (DocumentsUI) ->", "Выберите папку с модами (проводник) ->"), footTextW, 1.18f * sc_),
             1.18f * sc_, 1.0f, 0.78f, 0.28f);

    if (showMenuTimeBar_) { rect(m-4*sc_,listBottom-48*sc_,W_-2*m+8*sc_,42*sc_,0.05f,0.08f,0.14f,0.94f); drawOutlineRect(m-4*sc_,listBottom-48*sc_,W_-2*m+8*sc_,42*sc_,1.5f*sc_,0.25f,0.75f,0.96f,0.88f); }
    if (tuneVehIdx_ >= 0) drawTuneOverlay();
    for (const Btn& b : btns_)
    {
        bool act = (b.id == B_TAB_VEH && menuTab_ == TAB_VEHICLES) ||
                   (b.id == B_TAB_MAPS && menuTab_ == TAB_MAPS) ||
                   (b.id == B_TAB_MULTI && menuTab_ == TAB_MULTI) ||
                   (b.id == B_TAB_REPO && menuTab_ == TAB_REPO) ||
                   (b.id == B_TAB_SET && menuTab_ == TAB_SETTINGS) ||
                   (b.id == B_SPAWN_MODE && spawnMode_ != SP_REPLACE);
        drawButton(b, false, act);
    }
}

void Game::drawRepoTab(float listTop, float listBottom, float m)
{
    if (repo_.inDetail())
    {
        const auto& it = repo_.items_[repo_.selectedItemIdx_];
        rect(m, listTop, W_ - 2 * m, 98 * sc_, 0.11f, 0.15f, 0.22f, 0.94f);
        drawOutlineRect(m, listTop, W_ - 2 * m, 98 * sc_, 1.2f * sc_, 0.24f, 0.72f, 0.94f, 0.7f);
        unsigned dTex = getRepoThumb(it.id, it.iconUrl);
        float dxOff = 12 * sc_;
        if (dTex)
        {
            flushUI();
            drawUiTex(dTex, m + 8 * sc_, listTop + 8 * sc_, 82 * sc_, 82 * sc_);
            dxOff = 98 * sc_;
        }
        text(m + dxOff, listTop + 8 * sc_, fit(it.title + " " + it.version, W_ - 2 * m - dxOff - 14 * sc_, 1.8f * sc_), 1.8f * sc_, 1.0f, 0.95f, 0.55f);
        char mInfo[160];
        std::snprintf(mInfo, sizeof(mInfo), "By %s | DL: %d | Rate: %.1f* (%d) | Views: %d", it.authors.empty()?"?":it.authors.c_str(), it.downloads, it.ratingAvg, it.ratingCount, it.viewCount);
        text(m + dxOff, listTop + 34 * sc_, fit(mInfo, W_ - 2 * m - dxOff - 14 * sc_, 1.20f * sc_), 1.20f * sc_, 0.45f, 0.88f, 0.96f);
        text(m + dxOff, listTop + 54 * sc_, fit(it.tagLine, W_ - 2 * m - dxOff - 14 * sc_, 1.20f * sc_), 1.20f * sc_, 0.88f, 0.92f, 0.96f);
        std::string dlHint = std::string("Target: ") + (cfg_.repoUseModsDir ? "Mods/SAF Folder" : "App Cache");
        text(m + dxOff, listTop + 74 * sc_, fit(dlHint, W_ - 2 * m - dxOff - 14 * sc_, 1.15f * sc_), 1.15f * sc_, 0.45f, 0.95f, 0.65f);

        float fy = listTop + 110 * sc_;
        if (repo_.files_.empty())
            text(m + 12 * sc_, fy, repo_.busy() ? "Loading files..." : "No files found.", 1.5f * sc_, 0.8f, 0.85f, 0.92f);
        for (size_t fi = 0; fi < repo_.files_.size() && fi < 6; fi++)
        {
            if (fy + 38 * sc_ > listBottom) break;
            const auto& rf = repo_.files_[fi];
            rect(m, fy, W_ - 2 * m, 34 * sc_, 0.13f, 0.18f, 0.26f, 0.92f);
            char fb[96];
            std::snprintf(fb, sizeof(fb), "%s (%.2f MB)%s", rf.filename.c_str(), rf.size / 1048576.0, rf.installed ? " [INSTALLED]" : "");
            text(m + 12 * sc_, fy + 8 * sc_, fit(fb, W_ - 2 * m - 155 * sc_, 1.4f * sc_), 1.4f * sc_, 1, 1, 1);
            fy += 42 * sc_;
        }
        if (!it.description.empty() && fy + 24 * sc_ < listBottom - 6 * sc_) {
            std::string flatDesc;
            flatDesc.reserve(it.description.size());
            for (char ch : it.description) {
                if (ch == '\n' || ch == '\r' || ch == '\t') {
                    if (flatDesc.empty() || flatDesc.back() != ' ') flatDesc.push_back(' ');
                } else flatDesc.push_back(ch);
            }
            fy += 4 * sc_;
            float maxW = W_ - 2 * m - 16 * sc_;
            for (int ln = 0; ln < 4 && !flatDesc.empty() && fy + 18 * sc_ <= listBottom - 8 * sc_; ln++) {
                while (!flatDesc.empty() && flatDesc.front() == ' ') flatDesc.erase(flatDesc.begin());
                if (flatDesc.empty()) break;
                std::string lineTxt = fit(flatDesc, maxW, 1.15f * sc_);
                if (lineTxt.empty()) break;
                if (lineTxt.size() < flatDesc.size() && lineTxt.size() > 3 && lineTxt.compare(lineTxt.size() - 3, 3, "...") == 0) {
                    size_t take = lineTxt.size() - 3;
                    size_t sp = flatDesc.rfind(' ', take);
                    if (sp != std::string::npos && sp > 8) take = sp;
                    lineTxt = flatDesc.substr(0, take);
                    flatDesc = flatDesc.substr(take);
                } else {
                    flatDesc.clear();
                }
                text(m + 8 * sc_, fy, lineTxt, 1.15f * sc_, 0.82f, 0.87f, 0.94f);
                fy += 16 * sc_;
            }
        }
        return;
    }

    float viewBottom = listBottom;
    float rowH = 58 * sc_;
    float total = rowH * (float)repo_.filtered_.size();
    float maxScroll = std::max(0.0f, total - std::max(1.0f, viewBottom - listTop));
    scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);

    if (repo_.filtered_.empty())
    {
        text(m + 8 * sc_, listTop + 14 * sc_, repo_.busy() ? "Fetching repository catalog..." : repo_.status_, 1.5f * sc_, 0.85f, 0.9f, 0.95f);
    }
    for (size_t vi = 0; vi < repo_.filtered_.size(); vi++)
    {
        float y = listTop + rowH * (float)vi - scroll_;
        if (y + rowH < listTop || y > viewBottom) continue;
        float y0 = std::max(y, listTop), y1 = std::min(y + rowH, viewBottom);
        float h = y1 - y0 - 4 * sc_;
        if (h > 2)
        {
            rect(m, y0, W_ - 2 * m, h, 0.08f, 0.12f, 0.18f, 0.82f);
            rect(m, y0, 4 * sc_, h, 0.28f, 0.85f, 0.56f, 0.9f);
        }
        if (y >= listTop - 2 * sc_ && y + rowH <= viewBottom + 6 * sc_)
        {
            const auto& it = repo_.items_[repo_.filtered_[vi]];
            unsigned rTex = getRepoThumb(it.id, it.iconUrl);
            float rxOff = 12 * sc_;
            if (rTex)
            {
                float isz = rowH - 10 * sc_;
                flushUI();
                drawUiTex(rTex, m + 8 * sc_, y + 3 * sc_, isz, isz);
                rxOff = isz + 16 * sc_;
            }
            text(m + rxOff, y + 8 * sc_, fit(it.title + " " + it.version, W_ - 2 * m - rxOff - 24 * sc_, 1.6f * sc_), 1.6f * sc_, 1, 1, 1);
            char mb[96];
            std::snprintf(mb, sizeof(mb), "By %s | %d dl | %.1f*", it.authors.empty() ? "?" : it.authors.c_str(), it.downloads, it.ratingAvg);
            text(m + rxOff, y + 32 * sc_, fit(mb, W_ - 2 * m - rxOff - 24 * sc_, 1.25f * sc_), 1.25f * sc_, 0.62f, 0.86f, 0.95f);
        }
    }
}


void Game::drawMultiTab(float listTop, float listBottom, float m)
{
    if (mpSubTab_ == 0)
    {
        float rowH = 54 * sc_;
        float maxScroll = std::max(0.0f, rowH * (float)net_.servers_.size() - std::max(1.0f, listBottom - listTop));
        scrollMax_ = maxScroll; scroll_ = std::min(std::max(scroll_, 0.0f), maxScroll);
        if (net_.servers_.empty())
            text(m + 8 * sc_, listTop + 14 * sc_, net_.listBusy() ? "Fetching PC servers..." : net_.listStatus_, 1.5f * sc_, 0.85f, 0.9f, 0.95f);
        for (size_t i = 0; i < net_.servers_.size(); i++)
        {
            float y = listTop + rowH * (float)i - scroll_;
            if (y + rowH < listTop || y > listBottom) continue;
            float y0 = std::max(y, listTop), y1 = std::min(y + rowH, listBottom), h = y1 - y0 - 4 * sc_;
            const auto& sv = net_.servers_[i];
            if (h > 2)
            {
                rect(m, y0, W_ - 2 * m, h, 0.08f, 0.12f, 0.18f, 0.82f);
                rect(m, y0, 4 * sc_, h, sv.compatible ? 0.24f : 0.92f, sv.compatible ? 0.88f : 0.28f, 0.36f, 0.9f);
            }
            if (y >= listTop - 2 * sc_ && y + rowH <= listBottom + 6 * sc_)
            {
                std::string t1 = sv.name + (sv.hasPassword ? " [PW]" : "");
                text(m + 12 * sc_, y + 7 * sc_, fit(t1, W_ - 2 * m - 140 * sc_, 1.6f * sc_), 1.6f * sc_, 1, 1, 1);
                char ub[48]; std::snprintf(ub, sizeof(ub), "%d/%d", sv.users, sv.maxUsers);
                text(W_ - m - textWidth(ub, 1.45f * sc_) - 10 * sc_, y + 8 * sc_, ub, 1.45f * sc_, 0.45f, 0.92f, 0.60f);
                std::string t2 = "Map: " + sv.terrain + " | " + sv.ip + ":" + std::to_string(sv.port) + " | " + sv.version;
                text(m + 12 * sc_, y + 30 * sc_, fit(t2, W_ - 2 * m - 24 * sc_, 1.25f * sc_), 1.25f * sc_, 0.65f, 0.85f, 0.95f);
            }
        }
    }
    else if (mpSubTab_ == 1)
    {
        auto fbox = [&](float y, const char* lbl, const std::string& val) {
            rect(m, y, W_ - 2 * m - 175 * sc_, 32 * sc_, 0.12f, 0.16f, 0.23f, 0.92f);
            text(m + 10 * sc_, y + 8 * sc_, fit(std::string(lbl) + val, W_ - 2 * m - 195 * sc_, 1.45f * sc_), 1.45f * sc_, 0.94f, 0.97f, 1.0f);
        };
        fbox(listTop, "Host: ", cfg_.mpHost);
        fbox(listTop + 38 * sc_, "Port: ", mpPortStr_);
        fbox(listTop + 76 * sc_, "Password: ", cfg_.mpPass.empty() ? "(none)" : std::string(cfg_.mpPass.size(), '*'));
        if (net_.state() == rornet::NetClient::ST_CONNECTED)
        {
            auto us = net_.usersSnapshot();
            float py = listTop + 120 * sc_;
            text(m, py, "Online Players (" + std::to_string(us.size() + 1) + "):", 1.45f * sc_, 0.45f, 0.92f, 0.62f);
            py += 22 * sc_;
            for (size_t i = 0; i < us.size() && py + 18 * sc_ < listBottom; i++)
            { text(m + 8 * sc_, py, us[i].username, 1.35f * sc_, 0.9f, 0.94f, 1.0f); py += 18 * sc_; }
        }
    }
    else
    {
        auto fbox = [&](float y, const char* lbl, const std::string& val) {
            rect(m, y, W_ - 2 * m - 175 * sc_, 32 * sc_, 0.12f, 0.16f, 0.23f, 0.92f);
            text(m + 10 * sc_, y + 8 * sc_, fit(std::string(lbl) + val, W_ - 2 * m - 195 * sc_, 1.45f * sc_), 1.45f * sc_, 0.94f, 0.97f, 1.0f);
        };
        fbox(listTop, "Nickname: ", cfg_.mpUser);
        fbox(listTop + 38 * sc_, "User Token: ", cfg_.mpToken.empty() ? "(optional)" : "********");
        rect(m, listTop + 76 * sc_, W_ - 2 * m - 175 * sc_, 32 * sc_, 0.12f, 0.16f, 0.23f, 0.92f);
        text(m + 10 * sc_, listTop + 84 * sc_, "MP Vehicle Collisions", 1.45f * sc_, 0.94f, 0.97f, 1.0f);
    }
}

bool Game::spawnRemoteActor(const rornet::NetEvent& ev)
{
    std::string fn = ev.filename;
    size_t col = fn.find(':');
    if (col != std::string::npos) fn = fn.substr(col + 1);
    std::string lfn = repo::Lower(fn);
    size_t sl = lfn.find_last_of("/\\");
    if (sl != std::string::npos) lfn = lfn.substr(sl + 1);

    int foundIdx = -1;
    for (int i = 0; i < (int)scan_.entries.size(); i++)
    {
        const auto& e = scan_.entries[i];
        std::string cand = repo::Lower(e.inner.empty() ? e.source : e.inner);
        size_t s2 = cand.find_last_of("/\\");
        if (s2 != std::string::npos) cand = cand.substr(s2 + 1);
        if (cand == lfn) { foundIdx = i; break; }
    }
    if (foundIdx < 0)
    {
        net_.sendRegisterResult(ev.source, ev.streamid, -1, ev.filename);
        chatLog_.push_back("Missing mod from " + ev.username + ": " + fn);
        if (chatLog_.size() > 8) chatLog_.erase(chatLog_.begin());
        chatTimer_ = 8.0f;
        return false;
    }

    const ModEntry& e = scan_.entries[foundIdx];
    std::string data, err;
    if (!ReadModEntry(e, data, err)) return false;
    LoadedRig r = LoadRigFromMemory(e.inner.empty() ? e.source : e.inner, data, ev.sectionconfig);
    if (!r.ok) return false;

    Actor a;
    a.entry = e; a.model = std::move(r.model);
    a.name = a.model.name.empty() ? e.label : a.model.name;
    a.sim.course = false;
    a.sim.setNetRemote(true);
    a.sim.init(a.model, terrain_.loaded ? &terrain_.field : nullptr, 0, 0, true);
    loadActorAssets(a);
    a.audioId = sound_.registerActor(a.entry, a.model);
    a.isRemote = true; a.netSourceId = ev.source; a.netStreamId = ev.streamid;
    a.netUsername = ev.username; a.netColor = ev.colour;

    uint64_t key = rornet::NetClient::StreamKey(ev.source, ev.streamid);
    net_.setExpectedLayout(key, a.sim.netFirstWheelNode(), (int)a.sim.wheelCount());
    net_.sendRegisterResult(ev.source, ev.streamid, 1, ev.filename);

    actors_.push_back(std::move(a));
    rebuildPairCaches();
    return true;
}

void Game::syncLocalNetStreams()
{
    if (net_.state() != rornet::NetClient::ST_CONNECTED) {
        charStreamId_ = 0; charAttachedSid_ = 0; lastSentBobAnim_.clear(); lastSentBobAnimTime_ = 0.0f;
        return;
    }
    if (cfg_.enableCharacter) {
        if (charStreamId_ == 0) {
            charStreamId_ = net_.registerCharStream(cfg_.mpUser);
            charAttachedSid_ = 0; lastSentBobAnim_.clear(); lastSentBobAnimTime_ = bobAnimTime_;
        }
        uint32_t wantAttachSid = (!onFoot_ && !actors_.empty() && activeActor_ >= 0 && activeActor_ < (int)actors_.size() && !actors_[activeActor_].isRemote)
                                 ? actors_[activeActor_].netStreamId : 0;
        if (charStreamId_ != 0 && wantAttachSid != charAttachedSid_) {
            if (wantAttachSid != 0) {
                net_.sendCharAttach(charStreamId_, net_.uid(), (int32_t)wantAttachSid, 0);
            } else if (charAttachedSid_ != 0) {
                net_.sendCharDetach(charStreamId_);
                lastSentBobAnim_.clear(); lastSentBobAnimTime_ = bobAnimTime_;
            }
            charAttachedSid_ = wantAttachSid;
        }
        if (charStreamId_ != 0 && onFoot_ && charAttachedSid_ == 0 && (netClockSec_ - lastCharSendSec_) >= 0.10) {
            lastCharSendSec_ = netClockSec_;
            const char* an = bobSwimming_ ? (bobMoving_ ? "Swim_loop" : "Spot_swim")
                                          : (bobMoving_ ? "Run" : (bobTurning_ ? "Turn" : "Idle_sway"));
            float animDelta = (lastSentBobAnim_ == an) ? std::max(0.0f, bobAnimTime_ - lastSentBobAnimTime_) : 0.0f;
            lastSentBobAnim_ = an;
            lastSentBobAnimTime_ = bobAnimTime_;
            float rotAngle = (bobYaw_ + camYaw_) - 1.57079632679f;
            net_.sendCharState(charStreamId_, bobX_, bobY_, bobZ_, rotAngle, an, animDelta);
        }
    }
    for (Actor& a : actors_)
    {
        if (a.isRemote) continue;
        if (a.netStreamId == 0)
        {
            size_t sl = a.entry.source.find_last_of("/\\");
            std::string bname = (sl == std::string::npos) ? a.entry.source : a.entry.source.substr(sl + 1);
            std::string inn = a.entry.inner;
            size_t isl = inn.find_last_of("/\\");
            if (isl != std::string::npos) inn = inn.substr(isl + 1);
            std::string bq = inn.empty() ? bname : (bname + ":" + inn);
            a.netStreamId = net_.registerActorStream(bq, a.model.section_config, a.skin.name, rornet::CalcNetBufferSize(a.sim, a.model.net_anim_key_count));
        }
        if (a.netStreamId != 0 && (netClockSec_ - a.lastNetSendSec) >= 0.08)
        {
            a.lastNetSendSec = netClockSec_;
            net_.sendActorState(a.netStreamId, a.sim, a.model.net_anim_key_count);
        }
    }
}

void Game::pollNetwork()
{
    waitPhysics();
    net_.pollServerList();
    std::vector<rornet::NetEvent> evs;
    net_.popEvents(evs);
    for (const auto& ev : evs)
    {
        if (ev.kind == rornet::NetEvent::EV_CHAT)
        {
            chatLog_.push_back(ev.text);
            if (chatLog_.size() > 8) chatLog_.erase(chatLog_.begin());
            chatTimer_ = 8.0f;
        }
        else if (ev.kind == rornet::NetEvent::EV_STREAM_REG) spawnRemoteActor(ev);
        else if (ev.kind == rornet::NetEvent::EV_STREAM_UNREG || ev.kind == rornet::NetEvent::EV_USER_LEAVE)
        {
            for (int i = (int)actors_.size() - 1; i >= 0; i--)
            {
                bool match = (ev.kind == rornet::NetEvent::EV_USER_LEAVE)
                    ? (actors_[i].isRemote && actors_[i].netSourceId == ev.source)
                    : (actors_[i].isRemote && actors_[i].netSourceId == ev.source && actors_[i].netStreamId == ev.streamid);
                if (match) { clearActorAssets(actors_[i]); actors_.erase(actors_.begin() + i); }
            }
            activeActor_ = std::max(0, std::min(activeActor_, (int)actors_.size() - 1));
            rebuildPairCaches();
            if (!ev.text.empty()) { chatLog_.push_back(ev.text); if (chatLog_.size() > 8) chatLog_.erase(chatLog_.begin()); chatTimer_ = 6.0f; }
        }
        else if (ev.kind == rornet::NetEvent::EV_DISCONNECTED)
        {
            charStreamId_ = 0; charAttachedSid_ = 0; lastSentBobAnim_.clear(); lastSentBobAnimTime_ = 0.0f;
            for (int i = (int)actors_.size() - 1; i >= 0; i--)
            {
                if (actors_[i].isRemote) { clearActorAssets(actors_[i]); actors_.erase(actors_.begin() + i); }
                else actors_[i].netStreamId = 0;
            }
            activeActor_ = std::max(0, std::min(activeActor_, (int)actors_.size() - 1));
            rebuildPairCaches();
            chatLog_.push_back("MP: " + ev.text);
            if (chatLog_.size() > 8) chatLog_.erase(chatLog_.begin());
            chatTimer_ = 8.0f;
        }
    }

    if (net_.state() == rornet::NetClient::ST_CONNECTED)
    {
        syncLocalNetStreams();
        auto mpUsers = net_.usersSnapshot();
        for (Actor& a : actors_)
        {
            if (!a.isRemote) continue;
            if (a.netUsername.empty() || a.netUsername == "Player")
            {
                for (const auto& u : mpUsers)
                    if ((int)u.uniqueid == a.netSourceId) { a.netUsername = u.username; a.netColor = u.colournum; break; }
            }
            uint64_t key = rornet::NetClient::StreamKey(a.netSourceId, a.netStreamId);
            rornet::RemoteStreamData rd;
            if (!net_.copyStreamData(key, rd)) continue;
            auto& nds = a.sim.nodesMut();
            int fw = std::min((int)nds.size(), a.sim.netFirstWheelNode());
            if (fw > 0)
            {
                nds[0].pos = {rd.refX, rd.refY, rd.refZ};
                for (int i = 1; i < fw && (size_t)(i - 1) * 3 + 2 < rd.curRel.size(); i++)
                    nds[i].pos = {rd.refX + rd.curRel[(i - 1) * 3 + 0], rd.refY + rd.curRel[(i - 1) * 3 + 1], rd.refZ + rd.curRel[(i - 1) * 3 + 2]};
            }
            a.sim.reconstructNetWheels(rd.curWheels);
            a.sim.applyNetworkState(rd.st.engine_speed, rd.st.engine_force, rd.st.engine_clutch,
                                    rd.st.engine_gear, rd.st.hydrodirstate, rd.st.brake,
                                    rd.st.wheelspeed, rd.st.flagmask, rd.st.lightmask);
            a.sim.updateBounds();
        }
    }
}

void Game::drawScene(double dt)
{
    if (actors_.empty()) return;
    if (terrainDirty_ && selectedMapIdx_ >= 0 && !mapLoading_.load()) startMapLoadAsync(selectedMapIdx_);
    for (Actor& a : actors_) if (a.assetsDirty) loadActorAssets(a);
    const bool doProf = cfg_.showHudProf;
    double pT = doProf ? nowSec() : 0.0;
    if (actors_[activeActor_].usesRenderdash) updateRenderdashFBO(actors_[activeActor_]);
    if (doProf) { double nT = nowSec(); profRdMs_ = profRdMs_*0.9 + (nT-pT)*100.0; pT = nT; }
    if (!actors_[activeActor_].model.videocameras.empty()) updateVideoCamerasFBO(actors_[activeActor_]);
    if (doProf) { double nT = nowSec(); profVcMs_ = profVcMs_*0.9 + (nT-pT)*100.0; }

    Actor& cur = actors_[activeActor_];
    mini::Stats s = cur.sim.stats();
    bool curOk = s.finite && std::isfinite(s.com_x) && std::isfinite(s.com_y) && std::isfinite(s.com_z);
    if (curOk)
    {
        tgtX_ = s.com_x; tgtY_ = s.com_y; tgtZ_ = s.com_z;
        speedKmh_ = std::sqrt(s.vel_x * s.vel_x + s.vel_z * s.vel_z) * 3.6f;
    }
    float ox = tgtX_, oy = tgtY_, oz = tgtZ_, fx = 1, fy = 0, fz = 0, ux = 0, uy = 1, uz = 0, rx = 0, ry = 0, rz = 1;
    if (curOk) cur.sim.chassisFrame(ox, oy, oz, fx, fy, fz, ux, uy, uz, rx, ry, rz);

    float heading = std::atan2(fz, fx);
    chaseYaw_ += wrapPi(heading - chaseYaw_) * (float)std::min(1.0, dt * 3.0);

    float eye[3] = {0, 2, 0}, ctr[3] = {tgtX_, tgtY_ + 0.3f, tgtZ_}, upVec[3] = {0, 1, 0};
    float nearClip = (camMode_ == CAM_CINE) ? 0.18f : 0.65f;
    float fovRad = cfg_.fov3rdDeg * 3.14159265f / 180.0f;

    if (onFoot_ && camMode_ != CAM_FREE)
    {
        float ang = bobYaw_ + camYaw_;
        if (camMode_ == CAM_CINE) {
            nearClip = 0.16f; fovRad = cfg_.fov1stDeg * 3.14159265f / 180.0f;
            eye[0] = bobX_; eye[1] = bobY_ + 1.65f; eye[2] = bobZ_;
            float cp = std::cos(camPitch_), sp = std::sin(camPitch_);
            ctr[0] = eye[0] + std::sin(ang)*cp*10.f; ctr[1] = eye[1] + sp*10.f; ctr[2] = eye[2] - std::cos(ang)*cp*10.f;
        } else {
            float pit = std::max(-0.4f, std::min(1.2f, camPitch_));
            float cp = std::cos(pit), sp = std::sin(pit), d = std::min(12.0f, std::max(2.5f, camDist_ * 0.55f));
            ctr[0] = bobX_; ctr[1] = bobY_ + 1.35f; ctr[2] = bobZ_;
            eye[0] = ctr[0] - std::sin(ang)*cp*d; eye[1] = ctr[1] + sp*d; eye[2] = ctr[2] + std::cos(ang)*cp*d;
            if (terrain_.loaded) { float gy=0; mini::V3 gn; terrain_.field.sample(eye[0], eye[2], gy, gn); eye[1] = std::max(gy + 0.5f, eye[1]); }
        }
    }
    else if (camMode_ == CAM_CHASE)
    {
        if (cfg_.originalCam)
        {
            // Точный порт RoR CameraManager::UpdateCameraBehaviorVehicle + CameraBehaviorOrbitUpdate
            float targetDir = -std::atan2(fx, -fz);
            float targetPitch = (cur.sim.extcamMode() == 1) ? -std::asin(std::max(-1.0f, std::min(1.0f, fy))) : 0.0f;
            float ratio = 1.0f / (std::max(0.001f, (float)dt) * 4.0f);
            float bRad = cur.spawnCamRad;
            float distMin = std::min(std::max(3.5f, bRad * 1.2f), 20.0f);
            if (!camSmoothInit_) rorCamDist_ = std::max(12.5f, bRad * 3.2f + 2.5f);
            float effDist = std::max(distMin, rorCamDist_);

            float ang = targetDir + camYaw_;
            float pit = std::max(-1.39f, std::min(1.53f, targetPitch + camPitch_));
            float cp = std::cos(pit), sp = std::sin(pit);
            float lookAt[3] = {tgtX_, tgtY_, tgtZ_};
            if (cur.sim.extcamMode() == 2 && cur.sim.extcamNode() >= 0 && cur.sim.extcamNode() < (int)cur.sim.nodeCount())
            {
                const auto& en = cur.sim.nodes()[cur.sim.extcamNode()].pos;
                lookAt[0] = en.x; lookAt[1] = en.y; lookAt[2] = en.z;
            }
            float desPos[3] = {
                lookAt[0] + effDist * 0.5f * std::sin(ang) * cp,
                lookAt[1] + effDist * 0.5f * sp,
                lookAt[2] + effDist * 0.5f * std::cos(ang) * cp
            };
            if (terrain_.loaded)
            {
                float gy = 0; mini::V3 gn;
                terrain_.field.sample(desPos[0], desPos[2], gy, gn);
                desPos[1] = std::max(gy + 1.0f, desPos[1]);
            }
            else desPos[1] = std::max(0.8f, desPos[1]);

            if (!camSmoothInit_)
            {
                std::memcpy(rorCamPos_, desPos, sizeof(desPos));
                std::memcpy(rorLookLast_, lookAt, sizeof(lookAt));
                std::memcpy(rorLookSmooth_, lookAt, sizeof(lookAt));
                std::memcpy(rorLookSmoothLast_, lookAt, sizeof(lookAt));
                camSmoothInit_ = true;
            }
            else
            {
                float wCur = 1.0f / (ratio + 1.0f);
                float wOld = ratio / (ratio + 1.0f);
                for (int k = 0; k < 3; k++)
                {
                    float disp = lookAt[k] - rorLookLast_[k];
                    float precLook = rorLookSmoothLast_[k] + disp;
                    float precPos  = rorCamPos_[k] + disp;
                    rorCamPos_[k] = wCur * desPos[k] + wOld * precPos;
                    rorLookSmooth_[k] = wCur * lookAt[k] + wOld * precLook;
                    rorLookLast_[k] = lookAt[k];
                    rorLookSmoothLast_[k] = rorLookSmooth_[k];
                }
            }
            std::memcpy(eye, rorCamPos_, sizeof(eye));
            std::memcpy(ctr, rorLookSmooth_, sizeof(ctr));
        }
        else
        {
            float a = chaseYaw_ + camYaw_;
            float pitch = std::max(0.03f, camPitch_);
            float cp = std::cos(pitch), sp = std::sin(pitch);
            eye[0] = tgtX_ - std::cos(a) * camDist_ * cp;
            eye[1] = tgtY_ + 0.6f + sp * camDist_;
            eye[2] = tgtZ_ - std::sin(a) * camDist_ * cp;
            if (terrain_.loaded)
            {
                float gy = 0; mini::V3 gn;
                terrain_.field.sample(eye[0], eye[2], gy, gn);
                if (eye[1] < gy + 0.5f) eye[1] = gy + 0.5f;
            }
            else if (eye[1] < 0.3f) eye[1] = 0.3f;
        }
    }
    else if (camMode_ == CAM_CINE)
    {
        nearClip = 0.16f;
        fovRad = cfg_.fov1stDeg * 3.14159265f / 180.0f;
        float cfx = fx, cfy = fy, cfz = fz, cux = ux, cuy = uy, cuz = uz, crx = rx, cry = ry, crz = rz;
        if (cur.sim.hasCinecam())
            cur.sim.cinecamFrameAt(cineIdx_, eye[0], eye[1], eye[2], cfx, cfy, cfz, cux, cuy, cuz, crx, cry, crz);
        else
        {
            eye[0] = ox + fx * 0.65f + ux * 0.85f;
            eye[1] = oy + fy * 0.65f + uy * 0.85f;
            eye[2] = oz + fz * 0.65f + uz * 0.85f;
        }
        float cy = std::cos(camYaw_), sy = std::sin(camYaw_);
        float cp = std::cos(camPitch_), sp = std::sin(camPitch_);
        float hx = (cfx * cy + crx * sy) * cp + cux * sp;
        float hy = (cfy * cy + cry * sy) * cp + cuy * sp;
        float hz = (cfz * cy + crz * sy) * cp + cuz * sp;
        ctr[0] = eye[0] + hx * 10.0f;
        ctr[1] = eye[1] + hy * 10.0f;
        ctr[2] = eye[2] + hz * 10.0f;
        upVec[0] = cux; upVec[1] = cuy; upVec[2] = cuz;
    }
    else if (camMode_ == CAM_WHEEL && !cur.sim.wheels().empty())
    {
        const auto& w = cur.sim.wheels()[0];
        const auto& nodes = cur.sim.nodes();
        float wx = (nodes[w.a1].pos.x + nodes[w.a2].pos.x) * 0.5f;
        float wy = (nodes[w.a1].pos.y + nodes[w.a2].pos.y) * 0.5f;
        float wz = (nodes[w.a1].pos.z + nodes[w.a2].pos.z) * 0.5f;
        float side = ((wx - ox) * rx + (wz - oz) * rz) >= 0.0f ? 1.0f : -1.0f;
        eye[0] = wx + rx * side * 1.45f - fx * 2.1f;
        eye[1] = wy + 0.45f;
        eye[2] = wz + rz * side * 1.45f - fz * 2.1f;
        ctr[0] = wx + fx * 0.9f; ctr[1] = wy; ctr[2] = wz + fz * 0.9f;
    }
    else
    {
        float a = chaseYaw_ + camYaw_;
        eye[0] = tgtX_ - std::cos(a) * camDist_ * 0.55f;
        eye[1] = tgtY_ + camDist_ * 1.65f;
        eye[2] = tgtZ_ - std::sin(a) * camDist_ * 0.55f;
    }

    static const float kFarMin[5] = {800.f, 1600.f, 3500.f, 7000.f, 16000.f};
    float farClip = std::min(20000.f, std::max(kFarMin[std::min(4, std::max(0, cfg_.gfxDistMode))], terrain_.loaded ? std::max(terrain_.field.worldX, terrain_.field.worldZ)*1.4f : 6000.f));
    float P[16], V[16]; perspective(fovRad, (float)W_/(float)H_, nearClip, farClip, P); lookAt(eye, ctr, upVec, V); mul4(P, V, mvp_);
    camEye_[0]=eye[0]; camEye_[1]=eye[1]; camEye_[2]=eye[2];
    camRight_[0]=V[0]; camRight_[1]=V[4]; camRight_[2]=V[8]; camUp_[0]=V[1]; camUp_[1]=V[5]; camUp_[2]=V[9]; camFwd_[0]=-V[2]; camFwd_[1]=-V[6]; camFwd_[2]=-V[10];
    if (grabMode_ && grabNode_<0) hoverNode_=pickNode(cur,cursorX_,cursorY_,55*sc_,hoverSX_,hoverSY_,hoverDist_); else if (!grabMode_) hoverNode_=-1;
    bool useScaleFbo = (!editHudMode_ && cfg_.renderScalePct < 100);
    if (useScaleFbo) {
        ensureSceneFbo(std::max(160,(W_*cfg_.renderScalePct)/100), std::max(100,(H_*cfg_.renderScalePct)/100));
        if (sceneFbo_) { glBindFramebuffer(GL_FRAMEBUFFER,sceneFbo_); glViewport(0,0,sceneFboW_,sceneFboH_); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT); }
        else useScaleFbo = false;
    }
    SkyState sky = computeSkyState(); float hPos[3]={0,0,0}, hDir[3]={0,0,-1}, hRange=80.f, hPow=0.f;
    if (cfg_.gfxLights) { cur.sim.computeHeadlightBeam(hPos,hDir,hRange,hPow); hPow*=sky.headBoost; }
    if (doProf) pT = nowSec();
    static const float kActorDistCaps[5] = {280.f, 650.f, 1400.f, 3000.f, 8000.f};
    const float actAspect = (float)W_ / (float)std::max(H_, 1);
    const float actFov = (camMode_ == CAM_CINE ? cfg_.fov1stDeg : cfg_.fov3rdDeg) * 3.14159265f / 180.f;
    const float actTanV = std::tan(actFov * 0.5f), actTanH = actTanV * actAspect;
    const float actSecV = std::sqrt(1.f + actTanV * actTanV), actSecH = std::sqrt(1.f + actTanH * actTanH);
    const float actDistCap = kActorDistCaps[std::min(4, std::max(0, cfg_.gfxDistMode))];
    static uint32_t sActorLodFrame = 0; sActorLodFrame++;
    visActors_.assign(actors_.size(), 0); actorDist2_.assign(actors_.size(), 0.0f);
    auto& visActors = visActors_; auto& actorDist2 = actorDist2_;
    for (size_t ai = 0; ai < actors_.size(); ai++) {
        const Actor& a = actors_[ai];
        if (a.unstable) continue;
        if ((int)ai == activeActor_) { visActors[ai] = 1; continue; }
        mini::Stats ast = a.sim.stats();
        if (!ast.finite) continue;
        float rSafe = std::max(4.0f, a.spawnCamRad * 1.45f);
        float dx = ast.com_x - camEye_[0], dy = ast.com_y - camEye_[1], dz = ast.com_z - camEye_[2];
        float ad2 = dx * dx + dy * dy + dz * dz;
        actorDist2[ai] = ad2;
        if (ad2 > (actDistCap + rSafe) * (actDistCap + rSafe)) continue;
        float dotF = dx * camFwd_[0] + dy * camFwd_[1] + dz * camFwd_[2];
        if (dotF < -(rSafe + 10.f) || dotF > actDistCap + rSafe) continue;
        float dotR = dx * camRight_[0] + dy * camRight_[1] + dz * camRight_[2];
        if (std::fabs(dotR) > std::max(0.f, dotF) * actTanH + rSafe * actSecH + 8.f) continue;
        float dotU = dx * camUp_[0] + dy * camUp_[1] + dz * camUp_[2];
        if (std::fabs(dotU) > std::max(0.f, dotF) * actTanV + rSafe * actSecV + 8.f) continue;
        visActors[ai] = 1;
    }
    auto isVisUpdAll = [&](int cm) { return cm==-3 ? false : (cm==-1 ? (camMode_!=CAM_CINE) : (cm>=0 ? (camMode_==CAM_CINE && (int)cineIdx_==cm) : true)); };
    for (size_t ai = 0; ai < actors_.size(); ai++) {
        if (!visActors[ai]) continue;
        Actor& a = actors_[ai];
        if (a.unstable) continue;
        bool isActiveAct = ((int)ai == activeActor_);
        float ad2 = actorDist2[ai];
        bool doFlexUpd = isActiveAct || ad2 < 35.f * 35.f || (ad2 < 75.f * 75.f ? ((sActorLodFrame + (uint32_t)ai) & 1) == 0 : ((sActorLodFrame + (uint32_t)ai) & 3) == 0);
        const auto& nodes = a.sim.nodes();
        bool needFlexInit = false;
        for (const auto& fl : a.flexes)
            if (isVisUpdAll(fl.camMode)) for (const auto& fs : fl.subs) if (!fs.gpuInited) { needFlexInit = true; break; }
        if (!isActiveAct && ad2 >= 35.f * 35.f && !needFlexInit && !nodes.empty()) {
            const auto& v0 = nodes[0].vel;
            float v2 = v0.x * v0.x + v0.y * v0.y + v0.z * v0.z;
            if (v2 < 0.04f) doFlexUpd = (((sActorLodFrame + (uint32_t)ai) & 7) == 0);
        }
        if (doFlexUpd || needFlexInit) {
            for (auto& fl : a.flexes) {
                bool flNeedInit = false;
                for (const auto& fs : fl.subs) if (!fs.gpuInited) { flNeedInit = true; break; }
                if (!isVisUpdAll(fl.camMode) && !flNeedInit) continue;
                bool dirty = fl.update(nodes, &a.sim.nodeContacts(), flNeedInit);
                if (dirty || flNeedInit)
                    for (auto& fs : fl.subs)
                        if (dirty || !fs.gpuInited)
                            syncDynMeshGPU(fs.dynVerts, fs.indices, fs.vbo, fs.ibo, fs.gpuInited);
            }
        }
        {
            const auto& ws = a.sim.wingStates();
            for (size_t wi = 0; wi < a.wingMeshes.size() && wi < ws.size(); wi++)
                if (doFlexUpd || !a.wingMeshes[wi].gpuInited) { a.wingMeshes[wi].update(ws[wi], nodes); syncDynMeshGPU(a.wingMeshes[wi].dynVerts, a.wingMeshes[wi].indices, a.wingMeshes[wi].vbo, a.wingMeshes[wi].ibo, a.wingMeshes[wi].gpuInited); }
            const auto& abs = a.sim.airbrakeStates();
            for (size_t bi = 0; bi < a.airbrakeMeshes.size() && bi < abs.size(); bi++)
                if (doFlexUpd || !a.airbrakeMeshes[bi].gpuInited) { a.airbrakeMeshes[bi].update(abs[bi], nodes); syncDynMeshGPU(a.airbrakeMeshes[bi].dynVerts, a.airbrakeMeshes[bi].indices, a.airbrakeMeshes[bi].vbo, a.airbrakeMeshes[bi].ibo, a.airbrakeMeshes[bi].gpuInited); }
        }
        for (auto& pr : a.props) if (isVisUpdAll(pr.def.cam_mode)) pr.update(a.sim, (float)dt);
        for (size_t wi = 0; wi < a.wheelMeshes.size() && wi < a.sim.wheels().size(); wi++) {
            if (!a.wheelHasMesh[wi]) continue;
            auto& wm = a.wheelMeshes[wi];
            if (doFlexUpd || !wm.hasProcTire || !wm.tireGpuInited) {
                wm.update(a.sim.wheels()[wi], nodes);
                if (wm.hasProcTire && !wm.tireIndices.empty())
                    syncDynMeshGPU(wm.tireVerts, wm.tireIndices, wm.tireVbo, wm.tireIbo, wm.tireGpuInited);
            }
        }
    }
    if (doProf) { double nT = nowSec(); profUpMs_ = profUpMs_*0.9 + (nT-pT)*100.0; pT = nT; }
    renderVehicleShadowFBO(sky, cur, useScaleFbo ? (int)sceneFbo_ : 0, useScaleFbo ? sceneFboW_ : W_, useScaleFbo ? sceneFboH_ : H_);
    if (doProf) { double nT = nowSec(); profShMs_ = profShMs_*0.9 + (nT-pT)*100.0; }
    glUseProgram(progTex_); glUniform3fv(locTexLightDir_,1,sky.lightDir); glUniform3fv(locTexLightCol_,1,sky.lightCol); glUniform3fv(locTexAmbCol_,1,sky.ambCol);
    glUniform3fv(locTexCamPos_,1,camEye_); glUniform3fv(locTexFogCol_,1,sky.fogCol); glUniform1f(locTexFogDist_,sky.fogDist); glUniform1f(locTexEmissive_,0); if (locTexAlphaBlend_>=0) glUniform1f(locTexAlphaBlend_,0.f);
    glUniform3fv(locTexHeadPos_,1,hPos); glUniform3fv(locTexHeadDir_,1,hDir); glUniform1f(locTexHeadRange_,hRange); glUniform1f(locTexHeadPow_,hPow);
    if (progTexObj_) { glUseProgram(progTexObj_); glUniform3fv(texObjLoc_.lDir,1,sky.lightDir); glUniform3fv(texObjLoc_.lCol,1,sky.lightCol); glUniform3fv(texObjLoc_.amb,1,sky.ambCol); glUniform3fv(texObjLoc_.cam,1,camEye_); glUniform3fv(texObjLoc_.fogC,1,sky.fogCol); glUniform1f(texObjLoc_.fogD,sky.fogDist); glUniform3fv(texObjLoc_.hPos,1,hPos); glUniform3fv(texObjLoc_.hDir,1,hDir); glUniform1f(texObjLoc_.hRng,hRange); glUniform1f(texObjLoc_.hPow,hPow); }
    if (progTexAlpha_) { glUseProgram(progTexAlpha_); glUniform3fv(texALoc_.lDir,1,sky.lightDir); glUniform3fv(texALoc_.lCol,1,sky.lightCol); glUniform3fv(texALoc_.amb,1,sky.ambCol); glUniform3fv(texALoc_.cam,1,camEye_); glUniform3fv(texALoc_.fogC,1,sky.fogCol); glUniform1f(texALoc_.fogD,sky.fogDist); glUniform1f(texALoc_.em,0); glUniform3fv(texALoc_.hPos,1,hPos); glUniform3fv(texALoc_.hDir,1,hDir); glUniform1f(texALoc_.hRng,hRange); glUniform1f(texALoc_.hPow,hPow); if (texALoc_.hasDmg>=0) glUniform1f(texALoc_.hasDmg,0.f); if (texALoc_.aCut>=0) glUniform1f(texALoc_.aCut,0.35f); glUseProgram(progTex_); }
    if (cfg_.gfxReflections && progTexRefl_) {
        glUseProgram(progTexRefl_);
        glUniform3fv(locRLightDir_,1,sky.lightDir); glUniform3fv(locRLightCol_,1,sky.lightCol); glUniform3fv(locRAmbCol_,1,sky.ambCol);
        glUniform3fv(locRCamPos_,1,camEye_); glUniform3fv(locRFogCol_,1,sky.fogCol); glUniform1f(locRFogDist_,sky.fogDist);
        glUniform3fv(locRSkyTop_,1,sky.skyTop); glUniform3fv(locRSkyHor_,1,sky.skyHor); glUniform3fv(locRSunDir_,1,sky.sunDir); if (locRAlphaBlend_>=0) glUniform1f(locRAlphaBlend_,0.f);
        glUseProgram(progTex_);
    }
    glUseProgram(prog3d_); glUniform3fv(loc3AmbCol_,1,sky.ambCol); glUniform3fv(loc3CamPos_,1,camEye_); glUniform3fv(loc3FogCol_,1,sky.fogCol); glUniform1f(loc3FogDist_,sky.fogDist);
    glUniform3fv(loc3HeadPos_,1,hPos); glUniform3fv(loc3HeadDir_,1,hDir); glUniform1f(loc3HeadRange_,hRange); glUniform1f(loc3HeadPow_,hPow);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
    if (doProf) pT = nowSec();
    if (terrain_.loaded) drawTerrain(sky, P);
    else {
        glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
        float R=1200.f, g[6][6]={{-R,0,-R,0.3f,0.46f,0.28f},{-R,0,R,0.3f,0.46f,0.28f},{R,0,R,0.3f,0.46f,0.28f},{-R,0,-R,0.3f,0.46f,0.28f},{R,0,R,0.3f,0.46f,0.28f},{R,0,-R,0.3f,0.46f,0.28f}};
        glUseProgram(prog3d_); glUniformMatrix4fv(loc3Mvp_,1,GL_FALSE,mvp_);
        if (dynVbo_) { uploadDynVBO(&g[0][0],sizeof(g)); glEnableVertexAttribArray(loc3Pos_); glEnableVertexAttribArray(loc3Col_);
            glVertexAttribPointer(loc3Pos_,3,GL_FLOAT,GL_FALSE,24,(void*)0); glVertexAttribPointer(loc3Col_,3,GL_FLOAT,GL_FALSE,24,(void*)12);
            glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.f,2.f); glDrawArrays(GL_TRIANGLES,0,6); glDisable(GL_POLYGON_OFFSET_FILL);
            glDisableVertexAttribArray(loc3Pos_); glDisableVertexAttribArray(loc3Col_); glBindBuffer(GL_ARRAY_BUFFER,0); }
        const float cell=5.f; const int N=24; float cx=std::floor(tgtX_/cell)*cell, cz=std::floor(tgtZ_/cell)*cell;
        for (int i=-N;i<=N;i++) {
            float k=(std::fabs((cx/cell+i)/5.f-std::round((cx/cell+i)/5.f))<0.01f)?0.30f:0.22f, kz=(std::fabs((cz/cell+i)/5.f-std::round((cz/cell+i)/5.f))<0.01f)?0.30f:0.22f;
            line3(cx+i*cell,0.02f,cz-N*cell,cx+i*cell,0.02f,cz+N*cell,k,k+0.12f,k); line3(cx-N*cell,0.02f,cz+i*cell,cx+N*cell,0.02f,cz+i*cell,kz,kz+0.12f,kz);
        }
        if (!actors_.empty()) drawObstacles(actors_[0]);        drawSkyDome(sky, P);
    }
    if (doProf) { double nT = nowSec(); profObMs_ = std::max(0.0, profObMs_*0.9 + (nT-pT)*100.0); pT = nT; }
    if (hasActiveShadow_ && cfg_.gfxShadows && progShadowRecv_ && shadowTex_) {
        glEnable(GL_BLEND); glBlendFunc(GL_DST_COLOR, GL_ZERO);
        glDepthMask(GL_FALSE); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL);
        glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1.5f, -3.0f);
        glUseProgram(progShadowRecv_);
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, shadowTex_);
        glUniform1i(locSRShTex_, 0);
        glUniformMatrix4fv(locSRShMat_, 1, GL_FALSE, shadowMat_);
        if (locSRTexel_ >= 0) glUniform1f(locSRTexel_, (shadowRes_ > 0) ? (1.0f / (float)shadowRes_) : (1.0f / 1024.0f));
        glEnableVertexAttribArray(locSRPos_);
        if (terrain_.loaded && terrain_.vbo && terrain_.ibo && terrain_.idxCount > 0) {
            glEnable(GL_CULL_FACE); glCullFace(GL_BACK);
            glUniformMatrix4fv(locSRMvp_, 1, GL_FALSE, mvp_);
            glUniformMatrix4fv(locSRModel_, 1, GL_FALSE, kIdentMat4);
            glBindBuffer(GL_ARRAY_BUFFER, terrain_.vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, terrain_.ibo);
            glVertexAttribPointer(locSRPos_, 3, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void*)0);
            int gw = std::min(terrain_.field.gridW, 241), gh = std::min(terrain_.field.gridH, 241);
            if (gw >= 2 && gh >= 2 && terrain_.field.worldX > 1.0f && terrain_.field.worldZ > 1.0f && terrain_.idxCount == (gw - 1) * (gh - 1) * 6) {
                float sx = terrain_.field.worldX / (float)(gw - 1), sz = terrain_.field.worldZ / (float)(gh - 1);
                int i0 = std::max(0, (int)std::floor((tgtX_ - 16.0f) / sx)), i1 = std::min(gw - 2, (int)std::ceil((tgtX_ + 16.0f) / sx));
                int j0 = std::max(0, (int)std::floor((tgtZ_ - 16.0f) / sz)), j1 = std::min(gh - 2, (int)std::ceil((tgtZ_ + 16.0f) / sz));
                if (i0 <= i1 && j0 <= j1) {
                    int rowCells = gw - 1, cnt = (i1 - i0 + 1) * 6;
                    for (int jj = j0; jj <= j1; jj++)
                        glDrawElements(GL_TRIANGLES, cnt, GL_UNSIGNED_SHORT, (void*)((size_t)(jj * rowCells + i0) * 6 * sizeof(uint16_t)));
                }
            } else glDrawElements(GL_TRIANGLES, terrain_.idxCount, GL_UNSIGNED_SHORT, (void*)0);
        } else if (!terrain_.loaded && dynVbo_) {
            glDisable(GL_CULL_FACE);
            float cx = tgtX_, cz = tgtZ_, R = 16.0f;
            float sq[6][3] = {{cx-R,0,cz-R},{cx-R,0,cz+R},{cx+R,0,cz+R},{cx-R,0,cz-R},{cx+R,0,cz+R},{cx+R,0,cz-R}};
            glUniformMatrix4fv(locSRMvp_, 1, GL_FALSE, mvp_);
            glUniformMatrix4fv(locSRModel_, 1, GL_FALSE, kIdentMat4);
            uploadDynVBO(&sq[0][0], sizeof(sq));
            glVertexAttribPointer(locSRPos_, 3, GL_FLOAT, GL_FALSE, 12, (void*)0);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        }
        if (terrain_.loaded && !visOpaque_.empty()) {
            int lastOi = -1, lastCull = -1; unsigned lastVbo = 0xFFFFFFFFu, lastIbo = 0xFFFFFFFFu;
            for (const auto& vs : visOpaque_) {
                const auto& ins = terrain_.objects[vs.instIdx];
                float dx = ins.cx - tgtX_, dy = ins.cy - tgtY_, dz = ins.cz - tgtZ_;
                if (dx*dx + dy*dy + dz*dz > (ins.boundR + 18.0f) * (ins.boundR + 18.0f)) continue;
                const auto& sub = terrain_.protos[ins.protoIdx].subs[vs.subIdx];
                if (!sub.vbo || !sub.ibo || sub.idxCount <= 0) continue;
                int wc = sub.doubleSided ? 0 : 1;
                if (wc != lastCull) { if (wc) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); } else glDisable(GL_CULL_FACE); lastCull = wc; }
                if (vs.instIdx != lastOi) { lastOi = vs.instIdx; float om[16]; mul4(mvp_, ins.modelMat, om); glUniformMatrix4fv(locSRMvp_, 1, GL_FALSE, om); glUniformMatrix4fv(locSRModel_, 1, GL_FALSE, ins.modelMat); }
                if (sub.vbo != lastVbo || sub.ibo != lastIbo) { lastVbo = sub.vbo; lastIbo = sub.ibo; glBindBuffer(GL_ARRAY_BUFFER, sub.vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sub.ibo); glVertexAttribPointer(locSRPos_, 3, GL_FLOAT, GL_FALSE, 12 * sizeof(float), (void*)0); }
                glDrawElements(GL_TRIANGLES, sub.idxCount, GL_UNSIGNED_SHORT, (void*)0);
            }
        }
        glDisableVertexAttribArray(locSRPos_);
        glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDepthMask(GL_TRUE); glDisable(GL_BLEND); glEnable(GL_CULL_FACE);
    }
    if (!mapLoading_.load() && !mapUploading_) updateSkidmarks();
    drawSkidmarks();
    if (doProf) { double nT = nowSec(); profSrMs_ = profSrMs_*0.9 + (nT-pT)*100.0; pT = nT; }
    glDisable(GL_CULL_FACE);
    for (size_t ai = 0; ai < actors_.size(); ai++) if (visActors[ai] && !actors_[ai].unstable) drawWheels3D(actors_[ai]);
    flushTris();

    // Обновляем и рисуем все непрозрачные текстурированные детали у всех машин (с frustum culling и LOD)
    for (size_t ai = 0; ai < actors_.size(); ai++)
    {
        if (!visActors[ai]) continue;
        Actor& a = actors_[ai];
        if (a.unstable) continue;
        bool isActiveAct = ((int)ai == activeActor_);
        float ad2 = actorDist2[ai];
        unsigned curProg = 0, curAttrProg = 0, curTex0 = 0xFFFFFFFFu, curTex1 = whiteTex_, curTex2 = whiteTex_, curVbo = 0xFFFFFFFFu, curIbo = 0xFFFFFFFFu;
        int curStride = -1, curHasVC = -1, curEm = -1, curHasDmg = -1, curRHasDmg = -1, curRHasSpec = -1, curCull = -1;
        int curAlpha = -1, curUseVC = -1, curRAlpha = -1, curRUseVC = -1;
        bool texSampSet = false, texDmgSampSet = false, rSampSet = false, curTexMvpBase = false, curRMvpBase = false;
        float curCR = -99.f, curCG = -99.f, curCB = -99.f, curCA = -99.f, curSU = -99.f, curSV = -99.f;
        float curRCR = -99.f, curRCG = -99.f, curRCB = -99.f, curRCA = -99.f, curRSp = -99.f, curREn = -99.f, curRSh = -99.f, curRSU = -99.f, curRSV = -99.f;
        auto disableCurAttr = [&]() {
            if (curAttrProg == progTex_) {
                glDisableVertexAttribArray(locTexPos_); glDisableVertexAttribArray(locTexNorm_); glDisableVertexAttribArray(locTexUV_);
                if (locTexVertCol_ >= 0 && curHasVC == 1) { glDisableVertexAttribArray(locTexVertCol_); glVertexAttrib4f(locTexVertCol_, 1, 1, 1, 1); }
            } else if (curAttrProg == progTexRefl_) {
                glDisableVertexAttribArray(locRPos_); glDisableVertexAttribArray(locRNorm_); glDisableVertexAttribArray(locRUV_);
                if (locRVertCol_ >= 0 && curHasVC == 1) { glDisableVertexAttribArray(locRVertCol_); glVertexAttrib4f(locRVertCol_, 1, 1, 1, 1); }
            }
            curAttrProg = 0; curVbo = 0xFFFFFFFFu; curIbo = 0xFFFFFFFFu; curStride = -1; curHasVC = -1;
        };
        auto ensureTex = [&]() {
            if (curProg != progTex_) {
                disableCurAttr();
                glUseProgram(progTex_); curProg = progTex_;
                glEnableVertexAttribArray(locTexPos_); glEnableVertexAttribArray(locTexNorm_); glEnableVertexAttribArray(locTexUV_);
                curAttrProg = progTex_; curTex0 = 0xFFFFFFFFu; curTexMvpBase = false;
                if (!texSampSet) { glUniform1i(locTexSamp_, 0); texSampSet = true; }
                if (locTexAlphaBlend_ >= 0) glUniform1f(locTexAlphaBlend_, 0.f);
            }
        };
        auto finishActorGL = [&]() {
            disableCurAttr();
            glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
            if (curTex1 != whiteTex_) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, whiteTex_); curTex1 = whiteTex_; }
            if (curTex2 != whiteTex_) { glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, whiteTex_); curTex2 = whiteTex_; }
            glActiveTexture(GL_TEXTURE0);
            if (curProg != progTex_) { glUseProgram(progTex_); curProg = progTex_; }
            if (curEm == 1) { glUniform1f(locTexEmissive_, 0.0f); curEm = 0; }
            if (curHasDmg == 1 && locTexHasDmg_ >= 0) { glUniform1f(locTexHasDmg_, 0.0f); curHasDmg = 0; }
            if (locTexAlphaBlend_ >= 0) glUniform1f(locTexAlphaBlend_, 0.f);
        };
        auto drawTexFast = [&](unsigned vbo, unsigned ibo, int ic, unsigned tid, const float* matMvp,
                               float r, float g, float b, float a_, bool alphaTest, const float* modM,
                               bool hasVC, bool useVC, float scU, float scV, float alphaCut = 0.35f, unsigned dmgTex = 0) {
            if (!vbo || !ibo || ic <= 0) return;
            if (alphaTest && progTexAlpha_) { disableCurAttr(); curProg = 0; drawStaticSub(vbo, ibo, ic, tid, matMvp, r, g, b, a_, true, modM, hasVC, useVC, scU, scV, false, curEm == 1, alphaCut, dmgTex, false); return; }
            ensureTex();
            bool isBase = (matMvp == mvp_ && !modM);
            if (!(isBase && curTexMvpBase)) {
                glUniformMatrix4fv(locTexMvp_, 1, GL_FALSE, matMvp);
                glUniformMatrix4fv(locTexModel_, 1, GL_FALSE, modM ? modM : kIdentMat4);
                curTexMvpBase = isBase;
            }
            unsigned wt0 = tid ? tid : whiteTex_;
            if (wt0 != curTex0) { glBindTexture(GL_TEXTURE_2D, wt0); curTex0 = wt0; }
            if (r != curCR || g != curCG || b != curCB || a_ != curCA) { curCR = r; curCG = g; curCB = b; curCA = a_; glUniform4f(locTexCol_, r, g, b, a_); }
            int al = alphaTest ? 1 : 0; if (al != curAlpha) { curAlpha = al; glUniform1f(locTexAlpha_, al ? 1.f : 0.f); }
            int uvc = (hasVC && useVC) ? 1 : 0; if (locTexUseVertCol_ >= 0 && uvc != curUseVC) { curUseVC = uvc; glUniform1f(locTexUseVertCol_, uvc ? 1.f : 0.f); }
            if (locTexUVScroll_ >= 0) {
                float su = (scU != 0.f) ? std::fmod((float)lightAnimSec_ * scU, 1.f) : 0.f;
                float sv = (scV != 0.f) ? std::fmod((float)lightAnimSec_ * scV, 1.f) : 0.f;
                if (su != curSU || sv != curSV) { curSU = su; curSV = sv; glUniform2f(locTexUVScroll_, su, sv); }
            }
            const int st = (hasVC ? 12 : 8) * 4, hvc = hasVC ? 1 : 0;
            if (vbo != curVbo || ibo != curIbo || st != curStride || hvc != curHasVC) {
                curVbo = vbo; curIbo = ibo; curStride = st;
                glBindBuffer(GL_ARRAY_BUFFER, vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
                glVertexAttribPointer(locTexPos_, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
                glVertexAttribPointer(locTexNorm_, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
                glVertexAttribPointer(locTexUV_, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
                if (locTexVertCol_ >= 0) {
                    if (hvc != curHasVC) {
                        if (hvc) glEnableVertexAttribArray(locTexVertCol_);
                        else { glDisableVertexAttribArray(locTexVertCol_); glVertexAttrib4f(locTexVertCol_, 1, 1, 1, 1); }
                    }
                    if (hvc) glVertexAttribPointer(locTexVertCol_, 4, GL_FLOAT, GL_FALSE, st, (void*)32);
                }
                curHasVC = hvc;
            }
            glDrawElements(GL_TRIANGLES, ic, GL_UNSIGNED_SHORT, (void*)0);
        };
        auto drawSubWithRefl = [&](unsigned vbo, unsigned ibo, int ic, const ogremesh::SubMatInfo& m, unsigned tid, const float* matMvp, const float* modM, float aUse, bool hasVC, bool hasDmg) {
            if (!vbo || !ibo || ic <= 0) return;
            bool useR = !m.alphaTest && cfg_.gfxReflections && progTexRefl_ && (m.specStr > 0.02f || m.envStr > 0.02f) && (((int)ai == activeActor_) || actors_.size() < 3 || actorDist2[ai] < 18.0f * 18.0f);
            if (!useR) {
                ensureTex();
                if (curEm != 0) { glUniform1f(locTexEmissive_, 0.0f); curEm = 0; }
                if (!texDmgSampSet && locTexDmgSamp_ >= 0) { glUniform1i(locTexDmgSamp_, 1); texDmgSampSet = true; }
                int hd = hasDmg ? 1 : 0; if (locTexHasDmg_ >= 0 && curHasDmg != hd) { glUniform1f(locTexHasDmg_, hd ? 1.f : 0.f); curHasDmg = hd; }
                unsigned wt1 = hasDmg ? m.dmgTexId : whiteTex_;
                if (curTex1 != wt1) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, wt1); curTex1 = wt1; glActiveTexture(GL_TEXTURE0); }
                drawTexFast(vbo, ibo, ic, tid, matMvp, m.cr, m.cg, m.cb, aUse, m.alphaTest, modM, hasVC, m.vertexColor, m.scrollU, m.scrollV, m.alphaCut, hasDmg ? m.dmgTexId : 0);
                return;
            }
            if (curProg != progTexRefl_) {
                disableCurAttr();
                glUseProgram(progTexRefl_); curProg = progTexRefl_;
                glEnableVertexAttribArray(locRPos_); glEnableVertexAttribArray(locRNorm_); glEnableVertexAttribArray(locRUV_);
                curAttrProg = progTexRefl_; curTex0 = 0xFFFFFFFFu; curRMvpBase = false;
                if (!rSampSet) {
                    glUniform1i(locRSamp_, 0);
                    if (locRDmgSamp_ >= 0) glUniform1i(locRDmgSamp_, 1);
                    if (locRSpecSamp_ >= 0) glUniform1i(locRSpecSamp_, 2);
                    rSampSet = true;
                }
                if (locRAlphaBlend_ >= 0) glUniform1f(locRAlphaBlend_, 0.f);
            }
            bool isBase = (matMvp == mvp_ && !modM);
            if (!(isBase && curRMvpBase)) {
                glUniformMatrix4fv(locRMvp_, 1, GL_FALSE, matMvp);
                glUniformMatrix4fv(locRModel_, 1, GL_FALSE, modM ? modM : kIdentMat4);
                curRMvpBase = isBase;
            }
            int hd = hasDmg ? 1 : 0; if (locRHasDmg_ >= 0 && curRHasDmg != hd) { glUniform1f(locRHasDmg_, hd ? 1.f : 0.f); curRHasDmg = hd; }
            unsigned wt1 = hasDmg ? m.dmgTexId : whiteTex_;
            if (curTex1 != wt1) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, wt1); curTex1 = wt1; }
            bool hs = (m.specTexId != 0) && (locRSpecSamp_ >= 0) && (locRHasSpec_ >= 0);
            int hsi = hs ? 1 : 0; if (locRHasSpec_ >= 0 && curRHasSpec != hsi) { glUniform1f(locRHasSpec_, hsi ? 1.f : 0.f); curRHasSpec = hsi; }
            unsigned wt2 = hs ? m.specTexId : whiteTex_;
            if (curTex2 != wt2) { glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, wt2); curTex2 = wt2; }
            unsigned wt0 = tid ? tid : whiteTex_;
            glActiveTexture(GL_TEXTURE0);
            if (wt0 != curTex0) { glBindTexture(GL_TEXTURE_2D, wt0); curTex0 = wt0; }
            if (m.specStr != curRSp || m.envStr != curREn || m.shininess != curRSh) { curRSp = m.specStr; curREn = m.envStr; curRSh = m.shininess; glUniform3f(locRSpecParams_, m.specStr, m.envStr, m.shininess); }
            if (m.cr != curRCR || m.cg != curRCG || m.cb != curRCB || aUse != curRCA) { curRCR = m.cr; curRCG = m.cg; curRCB = m.cb; curRCA = aUse; glUniform4f(locRCol_, m.cr, m.cg, m.cb, aUse); }
            int rAl = m.alphaTest ? 1 : 0; if (rAl != curRAlpha) { curRAlpha = rAl; glUniform1f(locRAlpha_, rAl ? 1.f : 0.f); }
            int rVC = (hasVC && m.vertexColor) ? 1 : 0; if (locRUseVC_ >= 0 && rVC != curRUseVC) { curRUseVC = rVC; glUniform1f(locRUseVC_, rVC ? 1.f : 0.f); }
            if (locRUVScroll_ >= 0) {
                float su = (m.scrollU != 0.f) ? std::fmod((float)lightAnimSec_ * m.scrollU, 1.f) : 0.f;
                float sv = (m.scrollV != 0.f) ? std::fmod((float)lightAnimSec_ * m.scrollV, 1.f) : 0.f;
                if (su != curRSU || sv != curRSV) { curRSU = su; curRSV = sv; glUniform2f(locRUVScroll_, su, sv); }
            }
            const int st = (hasVC ? 12 : 8) * 4, hvc = hasVC ? 1 : 0;
            if (vbo != curVbo || ibo != curIbo || st != curStride || hvc != curHasVC) {
                curVbo = vbo; curIbo = ibo; curStride = st;
                glBindBuffer(GL_ARRAY_BUFFER, vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
                glVertexAttribPointer(locRPos_, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
                glVertexAttribPointer(locRNorm_, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
                glVertexAttribPointer(locRUV_, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
                if (locRVertCol_ >= 0) {
                    if (hvc != curHasVC) {
                        if (hvc) glEnableVertexAttribArray(locRVertCol_);
                        else { glDisableVertexAttribArray(locRVertCol_); glVertexAttrib4f(locRVertCol_, 1, 1, 1, 1); }
                    }
                    if (hvc) glVertexAttribPointer(locRVertCol_, 4, GL_FLOAT, GL_FALSE, st, (void*)32);
                }
                curHasVC = hvc;
            }
            glDrawElements(GL_TRIANGLES, ic, GL_UNSIGNED_SHORT, (void*)0);
        };
        auto drawMatSub = [&](unsigned vbo, unsigned ibo, int ic, const ogremesh::SubMatInfo& m, const float* matMvp, const float* modM, float aOv, bool hasVC) {
            if (m.ca <= 0.01f) return;
            int wc = m.doubleSided ? 0 : 1;
            if (wc != curCull) { if (wc) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); } else glDisable(GL_CULL_FACE); curCull = wc; }
            bool flOn = (m.flareIdx >= 0) && isFlareActive(a.sim, m.flareIdx);
            unsigned tid = m.isRenderdash ? (a.renderdashFboTex ? a.renderdashFboTex : renderdashTex_) : ((m.vcamIdx >= 0 && (size_t)m.vcamIdx < a.vcamTex.size() && a.vcamTex[m.vcamIdx]) ? a.vcamTex[m.vcamIdx] : ((flOn && m.texIdOn) ? m.texIdOn : m.texId));
            bool em = flOn || (m.flareIdx < 0 && m.hasEmissive);
            bool hasDmg = (m.dmgTexId != 0) && hasVC && (locTexDmgSamp_ >= 0) && (locTexHasDmg_ >= 0);
            if (em) {
                ensureTex();
                if (curEm != 1) { glUniform1f(locTexEmissive_, 1.0f); curEm = 1; }
                if (!texDmgSampSet && locTexDmgSamp_ >= 0) { glUniform1i(locTexDmgSamp_, 1); texDmgSampSet = true; }
                int hd = hasDmg ? 1 : 0; if (locTexHasDmg_ >= 0 && curHasDmg != hd) { glUniform1f(locTexHasDmg_, hd ? 1.f : 0.f); curHasDmg = hd; }
                unsigned wt1 = hasDmg ? m.dmgTexId : whiteTex_;
                if (curTex1 != wt1) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, wt1); curTex1 = wt1; glActiveTexture(GL_TEXTURE0); }
                drawTexFast(vbo, ibo, ic, tid, matMvp, m.cr, m.cg, m.cb, aOv<1.f?std::min(m.ca,aOv):m.ca, m.alphaTest, modM, hasVC, m.vertexColor, m.scrollU, m.scrollV, m.alphaCut, hasDmg ? m.dmgTexId : 0);
            } else {
                drawSubWithRefl(vbo, ibo, ic, m, tid, matMvp, modM, aOv<1.f?std::min(m.ca,aOv):m.ca, hasVC, hasDmg);
            }
        };
        if (!a.submeshTransp) { glDisable(GL_CULL_FACE); drawSubmesh3D(a); curProg = 0; curAttrProg = 0; curTex0 = 0xFFFFFFFFu; curVbo = 0xFFFFFFFFu; curIbo = 0xFFFFFFFFu; curStride = -1; curHasVC = -1; curTexMvpBase = false; curRMvpBase = false; curAlpha = -1; curUseVC = -1; curCR = -99.f; curSU = -99.f; curEm = -1; curHasDmg = -1; curCull = -1; }
        for (const auto& wg : a.wingMeshes) if (!wg.mat.transparent && wg.vbo && wg.ibo && !wg.indices.empty()) drawMatSub(wg.vbo,wg.ibo,(int)wg.indices.size(),wg.mat,mvp_,nullptr,1.f,false);
        for (const auto& ab : a.airbrakeMeshes) if (ab.vbo && ab.ibo && !ab.indices.empty()) drawMatSub(ab.vbo,ab.ibo,(int)ab.indices.size(),ab.mat,mvp_,nullptr,1.f,false);
        for (size_t wi=0; wi<a.wheelMeshes.size(); wi++) if (a.wheelHasMesh[wi]) {
            const auto& wm = a.wheelMeshes[wi]; float rMvp[16]; mul4(mvp_, wm.rimModelMat, rMvp);
            for (const auto& rs : wm.rimSubs) if (!rs.mat.transparent) drawMatSub(rs.vbo,rs.ibo,rs.idxCount,rs.mat,rMvp,wm.rimModelMat,1.f,true);
            if (wm.hasProcTire && !wm.tireIndices.empty() && !wm.tireMat.transparent && wm.tireMat.ca>0.01f) {
                ensureTex();
                if (curEm == 1) { glUniform1f(locTexEmissive_, 0.0f); curEm = 0; }
                if (curHasDmg == 1 && locTexHasDmg_ >= 0) { glUniform1f(locTexHasDmg_, 0.0f); curHasDmg = 0; }
                drawTexFast(wm.tireVbo,wm.tireIbo,(int)wm.tireIndices.size(),wm.tireMat.texId,mvp_,wm.tireMat.cr,wm.tireMat.cg,wm.tireMat.cb,wm.tireMat.ca,wm.tireMat.alphaTest,nullptr,false,false,0,0);
            }
        }
        auto isVis = [&](int cm) { return cm==-3 ? false : (cm==-1 ? (camMode_!=CAM_CINE) : (cm>=0 ? (camMode_==CAM_CINE && (int)cineIdx_==cm) : true)); };
        auto wantRefl = [&](const ogremesh::SubMatInfo& m) {
            bool em = ((m.flareIdx >= 0) && isFlareActive(a.sim, m.flareIdx)) || (m.flareIdx < 0 && m.hasEmissive);
            return !em && cfg_.gfxReflections && progTexRefl_ && (m.specStr > 0.02f || m.envStr > 0.02f) && (isActiveAct || actors_.size() < 3 || ad2 < 18.0f * 18.0f);
        };
        for (int pass = 0; pass < 2; pass++)
            for (const auto& fl : a.flexes) if (isVis(fl.camMode))
                for (const auto& fs : fl.subs) if (!fs.mat.transparent && (wantRefl(fs.mat) ? 1 : 0) == pass)
                    drawMatSub(fs.vbo,fs.ibo,(int)fs.indices.size(),fs.mat,mvp_,nullptr,1.f,true);
        for (const auto& pr : a.props) if (pr.visible && isVis(pr.def.cam_mode)) {
            float pMvp[16]; mul4(mvp_, pr.modelMat, pMvp);
            for (const auto& ps : pr.subs) if (!ps.mat.transparent) drawMatSub(ps.vbo,ps.ibo,ps.idxCount,ps.mat,pMvp,pr.modelMat,1.f,true);
            if (pr.isWheel) { float wMvp[16]; mul4(mvp_, pr.wheelModelMat, wMvp); for (const auto& ws : pr.wheelSubs) if (!ws.mat.transparent) drawMatSub(ws.vbo,ws.ibo,ws.idxCount,ws.mat,wMvp,pr.wheelModelMat,1.f,true); }
        }
        finishActorGL();
    }
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE);
    for (size_t ai = 0; ai < actors_.size(); ai++) {
        Actor& a = actors_[ai];
        if (!visActors[ai] || a.unstable) continue;
        unsigned curProg = 0, curAttrProg = 0, curTex0 = 0xFFFFFFFFu, curTex1 = whiteTex_, curTex2 = whiteTex_, curVbo = 0xFFFFFFFFu, curIbo = 0xFFFFFFFFu;
        int curStride = -1, curHasVC = -1, curEm = -1, curHasDmg = -1, curRHasDmg = -1, curRHasSpec = -1, curCull = -1;
        int curAlpha = -1, curUseVC = -1, curRAlpha = -1, curRUseVC = -1;
        bool texSampSet = false, texDmgSampSet = false, rSampSet = false, curTexMvpBase = false, curRMvpBase = false;
        float curCR = -99.f, curCG = -99.f, curCB = -99.f, curCA = -99.f, curSU = -99.f, curSV = -99.f;
        float curRCR = -99.f, curRCG = -99.f, curRCB = -99.f, curRCA = -99.f, curRSp = -99.f, curREn = -99.f, curRSh = -99.f, curRSU = -99.f, curRSV = -99.f;
        auto disableCurAttr = [&]() {
            if (curAttrProg == progTex_) {
                glDisableVertexAttribArray(locTexPos_); glDisableVertexAttribArray(locTexNorm_); glDisableVertexAttribArray(locTexUV_);
                if (locTexVertCol_ >= 0 && curHasVC == 1) { glDisableVertexAttribArray(locTexVertCol_); glVertexAttrib4f(locTexVertCol_, 1, 1, 1, 1); }
            } else if (curAttrProg == progTexRefl_) {
                glDisableVertexAttribArray(locRPos_); glDisableVertexAttribArray(locRNorm_); glDisableVertexAttribArray(locRUV_);
                if (locRVertCol_ >= 0 && curHasVC == 1) { glDisableVertexAttribArray(locRVertCol_); glVertexAttrib4f(locRVertCol_, 1, 1, 1, 1); }
            }
            curAttrProg = 0; curVbo = 0xFFFFFFFFu; curIbo = 0xFFFFFFFFu; curStride = -1; curHasVC = -1;
        };
        auto ensureTex = [&]() {
            if (curProg != progTex_) {
                disableCurAttr();
                glUseProgram(progTex_); curProg = progTex_;
                glEnableVertexAttribArray(locTexPos_); glEnableVertexAttribArray(locTexNorm_); glEnableVertexAttribArray(locTexUV_);
                curAttrProg = progTex_; curTex0 = 0xFFFFFFFFu; curTexMvpBase = false;
                if (!texSampSet) { glUniform1i(locTexSamp_, 0); texSampSet = true; }
                if (locTexAlphaBlend_ >= 0) glUniform1f(locTexAlphaBlend_, 1.f);
            }
        };
        auto finishActorGL = [&]() {
            disableCurAttr();
            glBindBuffer(GL_ARRAY_BUFFER, 0); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
            if (curTex1 != whiteTex_) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, whiteTex_); curTex1 = whiteTex_; }
            if (curTex2 != whiteTex_) { glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, whiteTex_); curTex2 = whiteTex_; }
            glActiveTexture(GL_TEXTURE0);
            if (curProg != progTex_) { glUseProgram(progTex_); curProg = progTex_; }
            if (curEm == 1) { glUniform1f(locTexEmissive_, 0.0f); curEm = 0; }
            if (curHasDmg == 1 && locTexHasDmg_ >= 0) { glUniform1f(locTexHasDmg_, 0.0f); curHasDmg = 0; }
            if (locTexAlphaBlend_ >= 0) glUniform1f(locTexAlphaBlend_, 0.f);
        };
        auto drawTexFast = [&](unsigned vbo, unsigned ibo, int ic, unsigned tid, const float* matMvp,
                               float r, float g, float b, float a_, bool alphaTest, const float* modM,
                               bool hasVC, bool useVC, float scU, float scV, float alphaCut = 0.35f, unsigned dmgTex = 0) {
            if (!vbo || !ibo || ic <= 0) return;
            if (alphaTest && progTexAlpha_) { disableCurAttr(); curProg = 0; drawStaticSub(vbo, ibo, ic, tid, matMvp, r, g, b, a_, true, modM, hasVC, useVC, scU, scV, false, curEm == 1, alphaCut, dmgTex, true); return; }
            ensureTex();
            bool isBase = (matMvp == mvp_ && !modM);
            if (!(isBase && curTexMvpBase)) {
                glUniformMatrix4fv(locTexMvp_, 1, GL_FALSE, matMvp);
                glUniformMatrix4fv(locTexModel_, 1, GL_FALSE, modM ? modM : kIdentMat4);
                curTexMvpBase = isBase;
            }
            unsigned wt0 = tid ? tid : whiteTex_;
            if (wt0 != curTex0) { glBindTexture(GL_TEXTURE_2D, wt0); curTex0 = wt0; }
            if (r != curCR || g != curCG || b != curCB || a_ != curCA) { curCR = r; curCG = g; curCB = b; curCA = a_; glUniform4f(locTexCol_, r, g, b, a_); }
            int al = alphaTest ? 1 : 0; if (al != curAlpha) { curAlpha = al; glUniform1f(locTexAlpha_, al ? 1.f : 0.f); }
            int uvc = (hasVC && useVC) ? 1 : 0; if (locTexUseVertCol_ >= 0 && uvc != curUseVC) { curUseVC = uvc; glUniform1f(locTexUseVertCol_, uvc ? 1.f : 0.f); }
            if (locTexUVScroll_ >= 0) {
                float su = (scU != 0.f) ? std::fmod((float)lightAnimSec_ * scU, 1.f) : 0.f;
                float sv = (scV != 0.f) ? std::fmod((float)lightAnimSec_ * scV, 1.f) : 0.f;
                if (su != curSU || sv != curSV) { curSU = su; curSV = sv; glUniform2f(locTexUVScroll_, su, sv); }
            }
            const int st = (hasVC ? 12 : 8) * 4, hvc = hasVC ? 1 : 0;
            if (vbo != curVbo || ibo != curIbo || st != curStride || hvc != curHasVC) {
                curVbo = vbo; curIbo = ibo; curStride = st;
                glBindBuffer(GL_ARRAY_BUFFER, vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
                glVertexAttribPointer(locTexPos_, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
                glVertexAttribPointer(locTexNorm_, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
                glVertexAttribPointer(locTexUV_, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
                if (locTexVertCol_ >= 0) {
                    if (hvc != curHasVC) {
                        if (hvc) glEnableVertexAttribArray(locTexVertCol_);
                        else { glDisableVertexAttribArray(locTexVertCol_); glVertexAttrib4f(locTexVertCol_, 1, 1, 1, 1); }
                    }
                    if (hvc) glVertexAttribPointer(locTexVertCol_, 4, GL_FLOAT, GL_FALSE, st, (void*)32);
                }
                curHasVC = hvc;
            }
            glDrawElements(GL_TRIANGLES, ic, GL_UNSIGNED_SHORT, (void*)0);
        };
        auto drawSubWithRefl = [&](unsigned vbo, unsigned ibo, int ic, const ogremesh::SubMatInfo& m, unsigned tid, const float* matMvp, const float* modM, float aUse, bool hasVC, bool hasDmg) {
            if (!vbo || !ibo || ic <= 0) return;
            bool useR = !m.alphaTest && cfg_.gfxReflections && progTexRefl_ && (m.specStr > 0.02f || m.envStr > 0.02f) && (((int)ai == activeActor_) || actors_.size() < 3 || actorDist2[ai] < 18.0f * 18.0f);
            if (!useR) {
                ensureTex();
                if (curEm != 0) { glUniform1f(locTexEmissive_, 0.0f); curEm = 0; }
                if (!texDmgSampSet && locTexDmgSamp_ >= 0) { glUniform1i(locTexDmgSamp_, 1); texDmgSampSet = true; }
                int hd = hasDmg ? 1 : 0; if (locTexHasDmg_ >= 0 && curHasDmg != hd) { glUniform1f(locTexHasDmg_, hd ? 1.f : 0.f); curHasDmg = hd; }
                unsigned wt1 = hasDmg ? m.dmgTexId : whiteTex_;
                if (curTex1 != wt1) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, wt1); curTex1 = wt1; glActiveTexture(GL_TEXTURE0); }
                drawTexFast(vbo, ibo, ic, tid, matMvp, m.cr, m.cg, m.cb, aUse, m.alphaTest, modM, hasVC, m.vertexColor, m.scrollU, m.scrollV, m.alphaCut, hasDmg ? m.dmgTexId : 0);
                return;
            }
            if (curProg != progTexRefl_) {
                disableCurAttr();
                glUseProgram(progTexRefl_); curProg = progTexRefl_;
                glEnableVertexAttribArray(locRPos_); glEnableVertexAttribArray(locRNorm_); glEnableVertexAttribArray(locRUV_);
                curAttrProg = progTexRefl_; curTex0 = 0xFFFFFFFFu; curRMvpBase = false;
                if (!rSampSet) {
                    glUniform1i(locRSamp_, 0);
                    if (locRDmgSamp_ >= 0) glUniform1i(locRDmgSamp_, 1);
                    if (locRSpecSamp_ >= 0) glUniform1i(locRSpecSamp_, 2);
                    rSampSet = true;
                }
                if (locRAlphaBlend_ >= 0) glUniform1f(locRAlphaBlend_, 1.f);
            }
            bool isBase = (matMvp == mvp_ && !modM);
            if (!(isBase && curRMvpBase)) {
                glUniformMatrix4fv(locRMvp_, 1, GL_FALSE, matMvp);
                glUniformMatrix4fv(locRModel_, 1, GL_FALSE, modM ? modM : kIdentMat4);
                curRMvpBase = isBase;
            }
            int hd = hasDmg ? 1 : 0; if (locRHasDmg_ >= 0 && curRHasDmg != hd) { glUniform1f(locRHasDmg_, hd ? 1.f : 0.f); curRHasDmg = hd; }
            unsigned wt1 = hasDmg ? m.dmgTexId : whiteTex_;
            if (curTex1 != wt1) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, wt1); curTex1 = wt1; }
            bool hs = (m.specTexId != 0) && (locRSpecSamp_ >= 0) && (locRHasSpec_ >= 0);
            int hsi = hs ? 1 : 0; if (locRHasSpec_ >= 0 && curRHasSpec != hsi) { glUniform1f(locRHasSpec_, hsi ? 1.f : 0.f); curRHasSpec = hsi; }
            unsigned wt2 = hs ? m.specTexId : whiteTex_;
            if (curTex2 != wt2) { glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, wt2); curTex2 = wt2; }
            unsigned wt0 = tid ? tid : whiteTex_;
            glActiveTexture(GL_TEXTURE0);
            if (wt0 != curTex0) { glBindTexture(GL_TEXTURE_2D, wt0); curTex0 = wt0; }
            if (m.specStr != curRSp || m.envStr != curREn || m.shininess != curRSh) { curRSp = m.specStr; curREn = m.envStr; curRSh = m.shininess; glUniform3f(locRSpecParams_, m.specStr, m.envStr, m.shininess); }
            if (m.cr != curRCR || m.cg != curRCG || m.cb != curRCB || aUse != curRCA) { curRCR = m.cr; curRCG = m.cg; curRCB = m.cb; curRCA = aUse; glUniform4f(locRCol_, m.cr, m.cg, m.cb, aUse); }
            int rAl = m.alphaTest ? 1 : 0; if (rAl != curRAlpha) { curRAlpha = rAl; glUniform1f(locRAlpha_, rAl ? 1.f : 0.f); }
            int rVC = (hasVC && m.vertexColor) ? 1 : 0; if (locRUseVC_ >= 0 && rVC != curRUseVC) { curRUseVC = rVC; glUniform1f(locRUseVC_, rVC ? 1.f : 0.f); }
            if (locRUVScroll_ >= 0) {
                float su = (m.scrollU != 0.f) ? std::fmod((float)lightAnimSec_ * m.scrollU, 1.f) : 0.f;
                float sv = (m.scrollV != 0.f) ? std::fmod((float)lightAnimSec_ * m.scrollV, 1.f) : 0.f;
                if (su != curRSU || sv != curRSV) { curRSU = su; curRSV = sv; glUniform2f(locRUVScroll_, su, sv); }
            }
            const int st = (hasVC ? 12 : 8) * 4, hvc = hasVC ? 1 : 0;
            if (vbo != curVbo || ibo != curIbo || st != curStride || hvc != curHasVC) {
                curVbo = vbo; curIbo = ibo; curStride = st;
                glBindBuffer(GL_ARRAY_BUFFER, vbo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
                glVertexAttribPointer(locRPos_, 3, GL_FLOAT, GL_FALSE, st, (void*)0);
                glVertexAttribPointer(locRNorm_, 3, GL_FLOAT, GL_FALSE, st, (void*)12);
                glVertexAttribPointer(locRUV_, 2, GL_FLOAT, GL_FALSE, st, (void*)24);
                if (locRVertCol_ >= 0) {
                    if (hvc != curHasVC) {
                        if (hvc) glEnableVertexAttribArray(locRVertCol_);
                        else { glDisableVertexAttribArray(locRVertCol_); glVertexAttrib4f(locRVertCol_, 1, 1, 1, 1); }
                    }
                    if (hvc) glVertexAttribPointer(locRVertCol_, 4, GL_FLOAT, GL_FALSE, st, (void*)32);
                }
                curHasVC = hvc;
            }
            glDrawElements(GL_TRIANGLES, ic, GL_UNSIGNED_SHORT, (void*)0);
        };
        auto drawMatSubT = [&](unsigned vbo, unsigned ibo, int ic, const ogremesh::SubMatInfo& m, const float* matMvp, const float* modM, bool hasVC) {
            if (m.ca <= 0.01f) return;
            int wc = m.doubleSided ? 0 : 1;
            if (wc != curCull) { if (wc) { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); } else glDisable(GL_CULL_FACE); curCull = wc; }
            bool flOn = (m.flareIdx >= 0) && isFlareActive(a.sim, m.flareIdx);
            unsigned tid = m.isRenderdash ? (a.renderdashFboTex ? a.renderdashFboTex : renderdashTex_) : ((m.vcamIdx >= 0 && (size_t)m.vcamIdx < a.vcamTex.size() && a.vcamTex[m.vcamIdx]) ? a.vcamTex[m.vcamIdx] : ((flOn && m.texIdOn) ? m.texIdOn : m.texId));
            bool em = flOn || (m.flareIdx < 0 && m.hasEmissive);
            bool hasDmg = (m.dmgTexId != 0) && hasVC && (locTexDmgSamp_ >= 0) && (locTexHasDmg_ >= 0);
            if (em) {
                ensureTex();
                if (curEm != 1) { glUniform1f(locTexEmissive_, 1.0f); curEm = 1; }
                if (!texDmgSampSet && locTexDmgSamp_ >= 0) { glUniform1i(locTexDmgSamp_, 1); texDmgSampSet = true; }
                int hd = hasDmg ? 1 : 0; if (locTexHasDmg_ >= 0 && curHasDmg != hd) { glUniform1f(locTexHasDmg_, hd ? 1.f : 0.f); curHasDmg = hd; }
                unsigned wt1 = hasDmg ? m.dmgTexId : whiteTex_;
                if (curTex1 != wt1) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, wt1); curTex1 = wt1; glActiveTexture(GL_TEXTURE0); }
                drawTexFast(vbo, ibo, ic, tid, matMvp, m.cr, m.cg, m.cb, m.ca, m.alphaTest, modM, hasVC, m.vertexColor, m.scrollU, m.scrollV, m.alphaCut, hasDmg ? m.dmgTexId : 0);
            } else {
                drawSubWithRefl(vbo, ibo, ic, m, tid, matMvp, modM, m.ca, hasVC, hasDmg);
            }
        };
        for (const auto& wm : a.wheelMeshes) {
            float rMvp[16]; mul4(mvp_, wm.rimModelMat, rMvp);
            for (const auto& rs : wm.rimSubs) if (rs.mat.transparent) drawMatSubT(rs.vbo,rs.ibo,rs.idxCount,rs.mat,rMvp,wm.rimModelMat,true);
            if (wm.hasProcTire && !wm.tireIndices.empty() && wm.tireMat.transparent && wm.tireMat.ca>0.01f) {
                ensureTex();
                if (curEm == 1) { glUniform1f(locTexEmissive_, 0.0f); curEm = 0; }
                if (curHasDmg == 1 && locTexHasDmg_ >= 0) { glUniform1f(locTexHasDmg_, 0.0f); curHasDmg = 0; }
                drawTexFast(wm.tireVbo,wm.tireIbo,(int)wm.tireIndices.size(),wm.tireMat.texId,mvp_,wm.tireMat.cr,wm.tireMat.cg,wm.tireMat.cb,wm.tireMat.ca,wm.tireMat.alphaTest,nullptr,false,false,0,0,wm.tireMat.alphaCut,0);
            }
        }
        auto isVis = [&](int cm) { return cm==-3 ? false : (cm==-1 ? (camMode_!=CAM_CINE) : (cm>=0 ? (camMode_==CAM_CINE && (int)cineIdx_==cm) : true)); };
        for (const auto& fl : a.flexes) if (isVis(fl.camMode)) for (const auto& fs : fl.subs) if (fs.mat.transparent) drawMatSubT(fs.vbo,fs.ibo,(int)fs.indices.size(),fs.mat,mvp_,nullptr,true);
        if (a.submeshTransp) { disableCurAttr(); glDisable(GL_CULL_FACE); drawSubmesh3D(a); curProg = 0; curAttrProg = 0; curTex0 = 0xFFFFFFFFu; curVbo = 0xFFFFFFFFu; curIbo = 0xFFFFFFFFu; curStride = -1; curHasVC = -1; curTexMvpBase = false; curRMvpBase = false; curAlpha = -1; curUseVC = -1; curCR = -99.f; curSU = -99.f; curEm = -1; curHasDmg = -1; curCull = -1; }
        for (const auto& wg : a.wingMeshes) if (wg.mat.transparent && wg.vbo && wg.ibo && !wg.indices.empty()) drawMatSubT(wg.vbo,wg.ibo,(int)wg.indices.size(),wg.mat,mvp_,nullptr,false);
        for (const auto& pr : a.props) if (pr.visible && isVis(pr.def.cam_mode)) {
            float pMvp[16]; mul4(mvp_, pr.modelMat, pMvp);
            for (const auto& ps : pr.subs) if (ps.mat.transparent) drawMatSubT(ps.vbo,ps.ibo,ps.idxCount,ps.mat,pMvp,pr.modelMat,true);
            if (pr.isWheel) { float wMvp[16]; mul4(mvp_, pr.wheelModelMat, wMvp); for (const auto& ws : pr.wheelSubs) if (ws.mat.transparent) drawMatSubT(ws.vbo,ws.ibo,ws.idxCount,ws.mat,wMvp,pr.wheelModelMat,true); }
        }
        finishActorGL();
    }
    glDisable(GL_CULL_FACE);
    if (cfg_.gfxLights) {
        drawTerrainLights(sky);
        for (size_t ai = 0; ai < actors_.size(); ai++) if (visActors[ai] && !actors_[ai].unstable) drawFlares3D(actors_[ai]);
    }
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); stepAndDrawParticles(dt);
    if (terrain_.loaded && !terrain_.skelAnims.empty())
    {
        float fdt = (float)std::min(dt, 0.05);
        for (auto& sa : terrain_.skelAnims)
        {
            float dx = sa.cx - camEye_[0], dy = sa.cy - camEye_[1], dz = sa.cz - camEye_[2];
            if (dx*dx + dy*dy + dz*dz > 260.0f * 260.0f) continue;
            sa.time += fdt * sa.speed;
            if (sa.model.skinRaw(sa.animIdx, sa.time, sa.modelMat, sa.cr, sa.cg, sa.cb, sa.ca, sa.dynVerts12))
            {
                if (sa.doubleSided) glDisable(GL_CULL_FACE); else { glEnable(GL_CULL_FACE); glCullFace(GL_BACK); }
                drawColoredTexBatch(sa.dynVerts12.data(), (int)(sa.dynVerts12.size() / 12),
                                    sa.model.indices.data(), (int)sa.model.indices.size(),
                                    sa.texId ? sa.texId : whiteTex_, false);
            }
        }
        glEnable(GL_CULL_FACE);
    }
    if (terrain_.loaded && !terrain_.objSounds.empty())
        sound_.updateTerrainSounds(camEye_[0], camEye_[1], camEye_[2], camRight_[0], camRight_[2]);
    updateTerrainEventBoxes();
    if (doProf) { double nT = nowSec(); profCrMs_ = profCrMs_*0.9 + (nT-pT)*100.0; }
    if (showWire_ || grabMode_)
    {
        for (const Actor& a : actors_)
        {
            const auto& nodes = a.sim.nodes();
            for (const auto& b : a.sim.beams())
            {
                if (b.broken || b.disabled || b.is_virtual) continue;
                bool tyre = nodes[b.n1].tyre || nodes[b.n2].tyre;
                if (!showWire_ && tyre) continue;
                const auto& p = nodes[b.n1].pos; const auto& q = nodes[b.n2].pos;
                float cr = 0.92f, cg = 0.92f, cb = 0.95f;
                if (tyre) { cr = 1.0f; cg = 0.62f; cb = 0.12f; }
                else if (b.hydro) { cr = 0.2f; cg = 0.9f; cb = 1.0f; }
                if (b.L > 1e-4f)
                {
                    float dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
                    float len = std::sqrt(dx * dx + dy * dy + dz * dz);
                    float st = (len - b.L) / b.L;
                    float k = std::min(1.0f, std::fabs(st) * 25.0f);
                    if (st > 0) { cr += (1.0f - cr) * k; cg *= (1 - k); cb *= (1 - k); }
                    else { cr *= (1 - k); cg *= (1 - k * 0.3f); cb += (1.0f - cb) * k; }
                }
                line3(p.x, p.y, p.z, q.x, q.y, q.z, cr, cg, cb);
            }
        }
    }
    for (size_t ai = 0; ai < actors_.size(); ai++)
    {
        const auto& nA = actors_[ai].sim.nodes();
        for (const auto& h : actors_[ai].sim.hooks())
        {
            if (h.state != 0 && h.target_actor >= 0 && h.target_actor < (int)actors_.size())
            {
                const auto& nB = actors_[h.target_actor].sim.nodes();
                if (h.def.node >= 0 && h.def.node < (int)nA.size() && h.target_node >= 0 && h.target_node < (int)nB.size())
                    line3(nA[h.def.node].pos.x, nA[h.def.node].pos.y, nA[h.def.node].pos.z,
                          nB[h.target_node].pos.x, nB[h.target_node].pos.y, nB[h.target_node].pos.z, 1.0f, 0.85f, 0.1f);
            }
        }
        for (const auto& t : actors_[ai].sim.ties())
        {
            if (t.tied && t.target_actor >= 0 && t.target_actor < (int)actors_.size())
            {
                const auto& rps = actors_[t.target_actor].sim.ropables();
                const auto& nB = actors_[t.target_actor].sim.nodes();
                if (t.def.root_node >= 0 && t.def.root_node < (int)nA.size() && t.target_ropable >= 0 && t.target_ropable < (int)rps.size())
                {
                    int tn = rps[t.target_ropable].node;
                    if (tn >= 0 && tn < (int)nB.size())
                        line3(nA[t.def.root_node].pos.x, nA[t.def.root_node].pos.y, nA[t.def.root_node].pos.z,
                              nB[tn].pos.x, nB[tn].pos.y, nB[tn].pos.z, 0.25f, 0.95f, 0.45f);
                }
            }
        }
    }
    if (!waypoints_.empty() && (recWaypoints_ || showWire_))
    {
        for (size_t wi = 0; wi < waypoints_.size(); wi++)
        {
            const auto& wp = waypoints_[wi];
            float wy = wp.y;
            if (terrain_.loaded) { mini::V3 gn; terrain_.field.sample(wp.x, wp.z, wy, gn); wy += 0.6f; }
            else wy = 0.6f;
            diamond3(wp.x, wy, wp.z, 0.45f, 0.2f, 0.95f, 0.45f);
            if (wi + 1 < waypoints_.size())
            {
                const auto& wn = waypoints_[wi + 1];
                float wny = wn.y;
                if (terrain_.loaded) { mini::V3 gn; terrain_.field.sample(wn.x, wn.z, wny, gn); wny += 0.6f; }
                else wny = 0.6f;
                line3(wp.x, wy, wp.z, wn.x, wny, wn.z, 0.2f, 0.85f, 0.95f);
            }
        }
    }
    drawGrab3D(cur);
    drawBobAndWorldMarkers(dt);
    flushTris();
    glUseProgram(prog3d_); glUniform3f(loc3AmbCol_,1,1,1); glUniform1f(loc3FogDist_,999999.f); glUniform1f(loc3HeadPow_,0);
    flushLines(); glDisable(GL_DEPTH_TEST);
    if (useScaleFbo && sceneFbo_) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, W_, H_);
        drawUiTex(sceneTex_, 0, 0, (float)W_, (float)H_, 1, 1, 1, 1, 0, 1, 1, 0);
    }
}
void Game::drawFlares3D(const Actor& a)
{
    if (!glowTex_) return;
    const auto& nodes = a.sim.nodes();
    if (nodes.empty()) return;
    int hl = a.sim.headlightMode(), bl = a.sim.blinkMode();
    bool brk = (a.sim.brakeInput() > 0.05f || a.sim.controls.brake > 0.05f);
    bool rev = (a.sim.hasEngine() && a.sim.gear() < 0 && a.sim.engineRunning());
    bool fog = a.sim.foglights(), bcn = a.sim.beacons();

    struct Glow { float x, y, z, sz, r, g, b, alpha; };
    static std::vector<Glow> glows; glows.clear();
    for (const auto& fl : a.sim.flares())
    {
        if (fl.ref < 0 || fl.nx < 0 || fl.ny < 0 ||
            fl.ref >= (int)nodes.size() || fl.nx >= (int)nodes.size() || fl.ny >= (int)nodes.size()) continue;
        bool on = false;
        switch (fl.type)
        {
        case mini::SimFlare::HEADLIGHT:     on = (hl >= 1); break;
        case mini::SimFlare::HIGH_BEAM:     on = (hl >= 2); break;
        case mini::SimFlare::FOG_LIGHT:     on = fog; break;
        case mini::SimFlare::SIDELIGHT:     on = (hl >= 1); break;
        case mini::SimFlare::TAIL_LIGHT:    on = (hl >= 1); break;
        case mini::SimFlare::BRAKE_LIGHT:   on = brk; break;
        case mini::SimFlare::REVERSE_LIGHT: on = rev; break;
        case mini::SimFlare::BLINKER_LEFT:  on = (bl == 1 || bl == 3); break;
        case mini::SimFlare::BLINKER_RIGHT: on = (bl == 2 || bl == 3); break;
        case mini::SimFlare::USER:          on = (hl >= 1); break;
        case mini::SimFlare::DASHBOARD:     on = (hl >= 1); break;
        }
        if (!on) continue;
        if (fl.blink_delay > 0.01f && std::fmod(lightAnimSec_, (double)fl.blink_delay * 2.0) >= (double)fl.blink_delay) continue;
        mini::V3 dx = nodes[fl.nx].pos - nodes[fl.ref].pos, dy = nodes[fl.ny].pos - nodes[fl.ref].pos;
        mini::V3 nm = mini::norm(mini::cross(dy, dx));
        float ozEff = (std::fabs(fl.oz - 1.0f) < 1e-4f) ? 0.03f : std::fmax(-0.25f, std::fmin(0.25f, fl.oz));
        mini::V3 wp = nodes[fl.ref].pos + dx * fl.ox + dy * fl.oy + nm * ozEff;
        glows.push_back({wp.x, wp.y, wp.z, std::max(0.18f, fl.size * 0.68f), fl.cr, fl.cg, fl.cb, 0.92f});
    }
    if (bcn)
    {
        for (const auto& pr : a.props)
        {
            if (pr.def.beacon_type == 0) continue;
            float px = pr.modelMat[12], py = pr.modelMat[13] + 0.14f, pz = pr.modelMat[14];
            if (pr.def.beacon_type == 'p')
            {
                bool leftOn = std::fmod(lightAnimSec_, 0.36) < 0.18;
                float rx = pr.modelMat[0], rz = pr.modelMat[2];
                glows.push_back({px - rx * 0.35f, py, pz - rz * 0.35f, 0.80f, 0.15f, 0.45f, 1.0f, leftOn ? 0.95f : 0.15f});
                glows.push_back({px + rx * 0.35f, py, pz + rz * 0.35f, 0.80f, 1.0f, 0.10f, 0.10f, leftOn ? 0.15f : 0.95f});
            }
            else
            {
                float pulse = 0.55f + 0.45f * (float)std::sin(lightAnimSec_ * 12.0);
                glows.push_back({px, py, pz, 0.72f, pr.def.br, pr.def.bg, pr.def.bb, pulse});
            }
        }
    }
    if (glows.empty()) return;
    batchVerts_.clear(); batchIdx_.clear(); batchVerts_.reserve(glows.size()*48); batchIdx_.reserve(glows.size()*6);
    for (const Glow& g : glows) {
        float hs = g.sz*0.5f, rx=camRight_[0]*hs, ry=camRight_[1]*hs, rz=camRight_[2]*hs, ux=camUp_[0]*hs, uy=camUp_[1]*hs, uz=camUp_[2]*hs;
        uint16_t bv = (uint16_t)(batchVerts_.size()/12);
        auto pG = [&](float x, float y, float z, float u, float v){ float d[12]={x,y,z,0,1,0,u,v,g.r,g.g,g.b,g.alpha}; batchVerts_.insert(batchVerts_.end(),d,d+12); };
        pG(g.x-rx-ux,g.y-ry-uy,g.z-rz-uz,0,0); pG(g.x+rx-ux,g.y+ry-uy,g.z+rz-uz,1,0);
        pG(g.x+rx+ux,g.y+ry+uy,g.z+rz+uz,1,1); pG(g.x-rx+ux,g.y-ry+uy,g.z-rz+uz,0,1);
        uint16_t qi[6]={bv,(uint16_t)(bv+1),(uint16_t)(bv+2),bv,(uint16_t)(bv+2),(uint16_t)(bv+3)}; batchIdx_.insert(batchIdx_.end(),qi,qi+6);
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    drawColoredTexBatch(batchVerts_.data(), (int)(batchVerts_.size()/12), batchIdx_.data(), (int)batchIdx_.size(), glowTex_, true);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}
void Game::updateAudio(double dt)
{
    bool active = (state_ == DRIVE && cfg_.enableSound && !actors_.empty());
    sound_.setDriveActive(active);
    if (!active) return;

    bool hornHeld = (cfg_.enableKeyboard && keys_[cfg_.keyBinds[KA_HORN]]);
    for (const auto& kv : touches_)
        for (const Btn& b : btns_)
            if (b.id == B_HORN && b.r.hit(kv.second.x, kv.second.y)) hornHeld = true;

    for (size_t i = 0; i < actors_.size(); i++)
    {
        Actor& a = actors_[i];
        if (a.audioId < 0) continue;

        mini::Stats st = a.sim.stats();
        float dx = st.com_x - camEye_[0], dy = st.com_y - camEye_[1], dz = st.com_z - camEye_[2];
        float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        float pan = (dist > 0.5f) ? ((dx * camRight_[0] + dy * camRight_[1] + dz * camRight_[2]) / dist) : 0.0f;

        sound::SoundEngine::FrameAudioCmd c;
        c.dist = (i == (size_t)activeActor_) ? 0.0f : dist;
        c.pan = pan;
        if (a.starterTimer > 0.0f) a.starterTimer -= (float)dt;
        c.starter = (a.starterTimer > 0.0f) || a.sim.engineStarter();
        c.engine = a.sim.engineRunning();
        c.ignition = a.sim.engineContact();
        c.hasEng = a.sim.hasEngine();
        if (c.hasEng)
        {
            c.rpm = a.sim.engineRpm();
            c.inj = a.sim.injectorRatio();
            c.torque = std::fabs(a.sim.engineTorque());
            float tRpm = a.sim.engineTurboRpm();
            c.turbo = (tRpm > 1.0f) ? tRpm : (c.rpm * (0.4f + 0.6f * c.inj) * 15.0f);
            c.bovOnce = a.sim.consumeBovSound();
            c.wgOnce = a.sim.consumeWgSound();
            c.backfireOnce = a.sim.consumeBackfireSound();
            int g = a.sim.gear();
            if (g != a.prevGear) { c.shiftOnce = true; a.prevGear = g; }
            if (a.sim.consumeShiftSound()) c.shiftOnce = true;
            c.gearSlideOnce = a.sim.consumeGearSlideSound();
            c.airPurgeOnce = a.sim.consumeAirPurgeSound();
            c.rev = (g < 0 && c.engine);
        }
        float pw = a.sim.commandPumpWork();
        if (pw > 0.0f) c.pumpVal = std::max(1.0f, 660.0f * (1.0f - pw * 0.01f));
        c.airKts = std::hypot(st.vel_x, st.vel_z) * 1.94384f;
        c.wheelKmh = std::fabs(a.sim.wheelSpeed()) * 3.6f;

        bool hb = a.sim.controls.handbrake;
        if (hb != a.prevHandbrake) { c.hasParkEvt = true; c.park = hb; a.prevHandbrake = hb; }
        bool brkIn = (a.sim.controls.brake > 0.1f);
        if (brkIn != a.prevBrake) { c.hasBrakeEvt = true; c.brake = brkIn; a.prevBrake = brkIn; }

        c.alb = a.sim.albActive();
        c.tc = a.sim.tcActive();
        c.horn = a.isRemote ? a.sim.netRemoteHorn() : (i == (size_t)activeActor_ && hornHeld);
        c.turnSignal = (a.sim.blinkMode() != 0);
        float sc = a.sim.tyreSlipAvg() - 4.2f;
        if (sc > 0.0f) c.screechVal = sc / 4.2f;
        a.sim.consumeDamageAudio(c.creakVal, c.breakVal);

        if (a.sim.isBoat() && !c.hasEng)
        {
            c.isBoat = true;
            c.boatThrottle = (a.sim.controls.brake > 0.1f) ? a.sim.controls.brake : a.sim.controls.throttle;
        }
        {
            const auto& aps = a.sim.aeroPropStates();
            const auto& tjs = a.sim.turbojetStates();
            int ai = 0;
            for (const auto& ap : aps)
            {
                if (ai >= 8) break;
                c.aeroIgn[ai] = ap.ignition && !ap.failed;
                c.aeroAb[ai] = false;
                c.aeroRpm[ai] = ap.rpm;
                c.aeroThr[ai] = a.sim.controls.aero_throttle;
                ai++;
            }
            for (const auto& tj : tjs)
            {
                if (ai >= 8) break;
                c.aeroIgn[ai] = tj.ignition && !tj.failed;
                c.aeroAb[ai] = tj.afterburner;
                c.aeroRpm[ai] = tj.rpm_pc;
                c.aeroThr[ai] = a.sim.controls.aero_throttle;
                ai++;
            }
            c.numAero = ai;
        }

        sound_.applyActorFrame(a.audioId, c);
    }
}


void Game::triggerRadialItem(int menuId, int sec)
{
    if (menuId == 1)
    {
        static const int ids[8] = {B_CAM, B_CAM_CTR, B_WIRE, B_MAP_TOG, B_GRAB, B_SLOWMO_TOG, B_RESET_POS, B_RESET};
        if (sec >= 0 && sec < 8) buttonPressed(ids[sec]);
    }
    else if (menuId == 2)
    {
        if (actors_.empty()) return;
        Actor& act = actors_[activeActor_];
        switch (sec)
        {
        case 0:
            if (act.sim.hasEngine() && act.sim.engineContact() && !act.sim.engineRunning()) act.sim.quickStartEngine();
            else buttonPressed(B_ENG_IGN);
            break;
        case 1: buttonPressed(B_LIGHTS); break;
        case 2: buttonPressed(B_BLINK); break;
        case 3: buttonPressed(B_BEACON); break;
        case 4: buttonPressed(B_GB_MODE); break;
        case 5: buttonPressed(B_DIFF_TOG); break;
        case 6: buttonPressed(B_CMD_TOG); break;
        case 7: buttonPressed(actors_.size() > 1 ? B_NEXT_CAR : B_ADD_CAR); break;
        default: break;
        }
    }
}

void Game::drawRadialMenu()
{
    if (radialOpen_ <= 0) return;
    bool ru = cfg_.langRu;
    float R_out = 126.0f * sc_, R_in = 32.0f * sc_;
    float cx = radialCX_, cy = radialCY_;

    const char* actEn[8] = {"CAM", "CTR", "WIRE", "MAP", "GRAB", "SLOW", "R.POS", "RESET"};
    const char* actRu[8] = {"КАМЕРА", "ЦЕНТР", "КАРКАС", "КАРТА", "ЗАХВАТ", "СЛОУМО", "СБР.ТУТ", "СБРОС"};
    const char* carEn[8] = {"IGN/ST", "LIGHTS", "BLINK", "BEACON", "GBOX", "DIFF", "CMD", actors_.size() > 1 ? "NEXT" : "+CAR"};
    const char* carRu[8] = {"МОТОР", "СВЕТ", "ПОВОРОТ", "МАЯК", "КПП", "БЛОК.", "КОМАНД.", actors_.size() > 1 ? "СЛЕД." : "+АВТО"};
    const char** lbls = (radialOpen_ == 1) ? (ru ? actRu : actEn) : (ru ? carRu : carEn);

    rect(0, 0, (float)W_, (float)H_, 0.02f, 0.03f, 0.05f, 0.42f);

    for (int s = 0; s < 8; s++)
    {
        bool sel = (radialSel_ == s);
        float a0 = (float)s * 0.7853982f - 0.3926991f + 0.025f;
        float a1 = (float)(s + 1) * 0.7853982f - 0.3926991f - 0.025f;
        float r = sel ? 0.16f : 0.07f, g = sel ? 0.56f : 0.11f, b = sel ? 0.85f : 0.17f, a = sel ? 0.96f : 0.88f;
        const int STEPS = 4;
        for (int k = 0; k < STEPS; k++)
        {
            float t0 = a0 + (a1 - a0) * ((float)k / STEPS);
            float t1 = a0 + (a1 - a0) * ((float)(k + 1) / STEPS);
            float c0 = std::cos(t0), s0 = std::sin(t0), c1 = std::cos(t1), s1 = std::sin(t1);
            float q[6][6] = {
                {cx + c0 * R_in,  cy + s0 * R_in,  r, g, b, a},
                {cx + c0 * R_out, cy + s0 * R_out, r, g, b, a},
                {cx + c1 * R_out, cy + s1 * R_out, r, g, b, a},
                {cx + c0 * R_in,  cy + s0 * R_in,  r, g, b, a},
                {cx + c1 * R_out, cy + s1 * R_out, r, g, b, a},
                {cx + c1 * R_in,  cy + s1 * R_in,  r, g, b, a}
            };
            uiVerts_.insert(uiVerts_.end(), &q[0][0], &q[0][0] + 36);
        }
        float mid = (a0 + a1) * 0.5f;
        float lr = (R_in + R_out) * 0.52f;
        float lx = cx + std::cos(mid) * lr;
        float ly = cy + std::sin(mid) * lr;
        float ts = 1.25f * sc_;
        float tw = textWidth(lbls[s], ts);
        text(lx - tw * 0.5f, ly - 5.0f * ts, lbls[s], ts, sel ? 1.0f : 0.90f, sel ? 1.0f : 0.94f, 1.0f);
    }

    const char* ctrTxt = (radialSel_ >= 0 && radialSel_ < 8) ? lbls[radialSel_] : (ru ? "ОТМЕНА" : "CANCEL");
    float cts = 1.15f * sc_;
    float ctw = textWidth(ctrTxt, cts);
    text(cx - ctw * 0.5f, cy - 5.0f * cts, ctrTxt, cts, radialSel_ >= 0 ? 0.35f : 0.95f, radialSel_ >= 0 ? 0.96f : 0.45f, radialSel_ >= 0 ? 0.55f : 0.45f);
}

void Game::drawDrive(double dt)
{
    if (actors_.empty()) { waitPhysics(); physNeedsSync_ = false; state_ = MENU; sound_.setDriveActive(false); return; }
    if (mapLoading_.load() || mapUploading_)
    {
        sound_.setDriveActive(false);
        bool ru = cfg_.langRu;
        char lb[160];
        std::snprintf(lb, sizeof(lb), "%s %d%%", mapUploading_ ? (ru ? "Загрузка карты в GPU..." : "Uploading map to GPU...") : (ru ? "Загрузка карты..." : "Loading map..."), mapLoadPct_.load());
        text((W_ - textWidth(lb, 2.0f * sc_)) * 0.5f, H_ * 0.45f, lb, 2.0f * sc_, 0.85f, 0.96f, 1.0f);
        return;
    }
    double _sy0 = cfg_.showHudProf ? nowSec() : 0.0;
    if (cfg_.showHudProf && profLastSceneEnd_ > 0.0 && g_rorProfPreSwapSec > profLastSceneEnd_)
        profUiMs_ = profUiMs_ * 0.90 + ((g_rorProfPreSwapSec - profLastSceneEnd_) * 1000.0) * 0.10;
    waitPhysics();
    if (physNeedsSync_) { syncActorsAfterPhysics(); physNeedsSync_ = false; }
    updateControls();
    updateRepairMode((float)dt);
    if (cfg_.showHudProf) profSyMs_ = profSyMs_ * 0.90 + ((nowSec() - _sy0) * 1000.0) * 0.10;
    schedulePhysicsAsync(dt);
    double tp1 = nowSec();
    drawScene(dt);
    double tp2 = nowSec();
    profLastSceneEnd_ = tp2;
    profSceneMs_ = profSceneMs_ * 0.90 + ((tp2 - tp1) * 1000.0) * 0.10;
    updateAudio(dt);

    const Actor& cur = actors_[activeActor_];
    float m = 12 * sc_;
    char b[128];
    if (cfg_.dashMode == 0 && !isHudSlotHidden(HS_HUD_SPEEDO))
    {
        Rect sr = applyHudSlot(HS_HUD_SPEEDO, {(W_ - 250.0f * sc_) * 0.5f, m, 250.0f * sc_, 78.0f * sc_});
        float sk = sr.w / std::max(1.0f, 250.0f * sc_);
        float sCx = sr.x + sr.w * 0.5f;
        std::snprintf(b, sizeof(b), "%.0f km/h", speedKmh_);
        float ts = 3.8f * sc_ * sk;
        text(sCx - textWidth(b, ts) * 0.5f, sr.y, b, ts, 1, 1, 1);

        if (cur.sim.hasEngine())
        {
            int g = cur.sim.gear();
            std::string gs = g < 0 ? "R" : (g == 0 ? "N" : std::to_string(g));
            float bw = 210 * sc_ * sk, bh = 11 * sc_ * sk, bx = sCx - bw * 0.5f - 10 * sc_ * sk, by = sr.y + 56 * sc_ * sk;
            float frac = std::min(1.0f, cur.sim.engineRpm() / std::max(1.0f, cur.sim.engineMaxRpm()));
            rect(bx, by, bw, bh, 0.05f, 0.07f, 0.1f, 0.72f);
            rect(bx, by, bw * frac, bh, frac > 0.9f ? 0.96f : 0.24f, frac > 0.9f ? 0.28f : 0.86f, frac > 0.9f ? 0.28f : 0.48f, 0.95f);
            drawOutlineRect(bx, by, bw, bh, 1.2f * sc_ * sk, 0.35f, 0.45f, 0.58f, 0.7f);
            std::snprintf(b, sizeof(b), "%.0f rpm", cur.sim.engineRpm());
            text(bx, by + bh + 3 * sc_ * sk, b, 1.25f * sc_ * sk, 0.9f, 0.94f, 0.98f);
            if (!cur.sim.engineContact())
                text(bx + 90 * sc_ * sk, by + bh + 3 * sc_ * sk, "IGN OFF", 1.25f * sc_ * sk, 1.0f, 0.35f, 0.35f);
            else if (!cur.sim.engineRunning())
                text(bx + 90 * sc_ * sk, by + bh + 3 * sc_ * sk, cur.sim.engineStarter() ? "CRANK..." : "STALL", 1.25f * sc_ * sk, 1.0f, 0.72f, 0.25f);
            else if (cur.sim.gearboxMode() != 0)
                text(bx + 90 * sc_ * sk, by + bh + 3 * sc_ * sk, cur.sim.gearboxMode() == 1 ? "SEMI" : "MAN", 1.25f * sc_ * sk, 0.38f, 0.88f, 0.96f);
            text(bx + bw + 8 * sc_ * sk, by - 8 * sc_ * sk, gs, 3.8f * sc_ * sk, 1, 0.85f, 0.3f);
        }
    }
    else if (cfg_.dashMode == 1 && !isHudSlotHidden(HS_HUD_SPEEDO)) { drawRorDashboard(); }
    else if (cfg_.dashMode == 2 && !isHudSlotHidden(HS_HUD_SPEEDO)) { drawComboDashboard(); }
    float rightEdge = W_ - m - 92 * sc_;
    {
        float rxOff = rightEdge;
        if (cfg_.hudFpsMode > 0 && camMode_ == CAM_CINE)
        {
            std::snprintf(b, sizeof(b), "FOV %.0f", cfg_.fov1stDeg);
            float fw = textWidth(b, 1.25f * sc_);
            rxOff -= fw + 8 * sc_;
            text(rxOff + 8 * sc_, m + 9 * sc_, b, 1.25f * sc_, 0.65f, 0.88f, 0.96f);
        }
        if (cfg_.hudFpsMode >= 1 && curFps_ > 0.5f)
        {
            if (cfg_.hudFpsMode >= 3) {
                if (cfg_.fpsLimit > 0) std::snprintf(b, sizeof(b), "%.0f/%d FPS P:%.1f G:%.1f", curFps_, cfg_.fpsLimit, profPhysMs_, profSceneMs_);
                else std::snprintf(b, sizeof(b), "%.0f FPS P:%.1f G:%.1f", curFps_, profPhysMs_, profSceneMs_);
            } else {
                if (cfg_.fpsLimit > 0) std::snprintf(b, sizeof(b), "%.0f/%d FPS", curFps_, cfg_.fpsLimit);
                else std::snprintf(b, sizeof(b), "%.0f FPS", curFps_);
            }
            float fpsW = textWidth(b, 1.20f * sc_);
            rxOff -= fpsW + 8 * sc_;
            text(rxOff + 8 * sc_, m + 9 * sc_, b, 1.20f * sc_, 0.72f, 0.86f, 0.95f);
        }
        if (cfg_.showHudProf) {
            float py0 = (cfg_.hudFpsMode >= 1 && curFps_ > 0.5f) ? (m + 25 * sc_) : (m + 9 * sc_);
            char pb[96], pb2[64];
            std::snprintf(pb, sizeof(pb), "RD:%.1f VC:%.1f UP:%.1f SH:%.1f TS:%.1f OB:%.1f SR:%.1f CR:%.1f", profRdMs_, profVcMs_, profUpMs_, profShMs_, profTsMs_, std::max(0.0, profObMs_ - profTsMs_), profSrMs_, profCrMs_);
            std::snprintf(pb2, sizeof(pb2), "SY:%.1f SW:%.1f UI:%.1f", profSyMs_, g_rorProfSwapMs, profUiMs_);
            text(rightEdge - textWidth(pb, 0.95f * sc_), py0, pb, 0.95f * sc_, 0.92f, 0.88f, 0.55f);
            text(rightEdge - textWidth(pb2, 0.95f * sc_), py0 + 14 * sc_, pb2, 0.95f * sc_, 0.65f, 0.95f, 0.75f);
        }
        rightEdge = rxOff;
    }
    if (cur.sim.isAircraft() && (!isHudSlotHidden(HS_HUD_AERO_BAR) || !isHudSlotHidden(HS_HUD_AERO_PFD)))
    {
        float altM = cur.sim.nodes().empty() ? 0.0f : cur.sim.nodes()[0].pos.y;
        float vsiMs = cur.sim.nodes().empty() ? 0.0f : cur.sim.nodes()[0].vel.y;
        float iasKt = cur.sim.airspeedKnots();
        float pitchRad = cur.sim.chassisPitchRad();
        float rollRad = cur.sim.chassisRollRad();
        float hdgDeg = std::fmod(cur.sim.chassisHeadingNorm() * 360.0f + 360.0f, 360.0f);
        float groundY = 0.0f;
        if (terrain_.loaded && !cur.sim.nodes().empty()) {
            mini::V3 gn{0,1,0};
            terrain_.field.sample(cur.sim.nodes()[0].pos.x, cur.sim.nodes()[0].pos.z, groundY, gn);
            if (terrain_.field.hasWater && terrain_.field.waterY > groundY) groundY = terrain_.field.waterY;
        }
        float aglM = std::max(0.0f, altM - groundY);

        // Top compact telemetry strip
        std::snprintf(b, sizeof(b), "THR %.0f%% | RPM %.0f%% | HDG %03.0f | IAS %.0f kt | ALT %.0fm (AGL %.0f) | VSI %+.1f | FLP %d%s%s%s",
                      cur.aeroThrottle * 100.0f, cur.sim.aeroRpmPc(0), hdgDeg, iasKt, altM, aglM, vsiMs,
                      cur.sim.controls.flap_step,
                      cur.sim.aeroIgnition() ? "" : " | IGN OFF",
                      cur.sim.aeroAfterburner() ? " | AB" : "",
                      cur.sim.controls.reverser ? " | REV" : "");
        if (!isHudSlotHidden(HS_HUD_AERO_BAR)) {
        Rect abr = applyHudSlot(HS_HUD_AERO_BAR, {(W_ - 340.0f * sc_) * 0.5f, m + 26.0f * sc_, 340.0f * sc_, 20.0f * sc_});
        float abk = abr.w / std::max(1.0f, 340.0f * sc_);
        float aw = textWidth(b, 1.15f * sc_ * abk);
        float abCx = abr.x + abr.w * 0.5f;
        rect(abCx - aw * 0.5f - 8 * sc_ * abk, abr.y, aw + 16 * sc_ * abk, 18 * sc_ * abk, 0.04f, 0.07f, 0.12f, 0.78f);
        text(abCx - aw * 0.5f, abr.y + 2 * sc_ * abk, b, 1.15f * sc_ * abk,
             cur.sim.aeroIgnition() ? 0.42f : 1.0f,
             cur.sim.aeroIgnition() ? 0.95f : 0.42f,
             cur.sim.aeroIgnition() ? 0.68f : 0.35f);

        }
        if (!isHudSlotHidden(HS_HUD_AERO_PFD)) {
        // Primary Flight Display: Artificial Horizon (attitude indicator)
        Rect pfdR = applyHudSlot(HS_HUD_AERO_PFD, {W_ * 0.5f - 37.0f * sc_, m + 50.0f * sc_, 74.0f * sc_, 74.0f * sc_});
        float hs = std::min(pfdR.w, pfdR.h);
        float pk = hs / std::max(1.0f, 74.0f * sc_);
        float hx = pfdR.x + (pfdR.w - hs) * 0.5f, hy = pfdR.y + (pfdR.h - hs) * 0.5f;
        float hcx = hx + hs * 0.5f, hcy = hy + hs * 0.5f;
        auto pushTri2 = [&](float x0, float y0, float x1, float y1, float x2, float y2, float r, float g, float bl, float a) {
            float v[3][6] = {{x0,y0,r,g,bl,a},{x1,y1,r,g,bl,a},{x2,y2,r,g,bl,a}};
            uiVerts_.insert(uiVerts_.end(), &v[0][0], &v[0][0] + 18);
        };
        auto drawLine2 = [&](float x0, float y0, float x1, float y1, float th, float r, float g, float bl, float a) {
            float dx = x1 - x0, dy = y1 - y0, len = std::hypot(dx, dy);
            if (len < 0.5f) return;
            float nx = (-dy / len) * (th * 0.5f), ny = (dx / len) * (th * 0.5f);
            pushTri2(x0+nx, y0+ny, x1+nx, y1+ny, x1-nx, y1-ny, r, g, bl, a);
            pushTri2(x0+nx, y0+ny, x1-nx, y1-ny, x0-nx, y0-ny, r, g, bl, a);
        };
        // Horizon sky background + rotated ground quad clipped to [hx,hx+hs] x [hy,hy+hs]
        rect(hx, hy, hs, hs, 0.14f, 0.42f, 0.72f, 0.78f);
        float pOff = std::max(-0.45f, std::min(0.45f, pitchRad / 1.1f)) * hs;
        float ux = std::sin(rollRad), uy = std::cos(rollRad); // screen-down normal to horizon
        float vx = uy, vy = -ux;
        float ox = hcx + ux * pOff, oy = hcy + uy * pOff;
        // Sutherland-Hodgman clip of ground half-plane (dot(p - o, u) >= 0) against bezel box
        float poly[8][2] = {{hx, hy}, {hx+hs, hy}, {hx+hs, hy+hs}, {hx, hy+hs}};
        int pn = 4;
        float clipped[8][2]; int cn = 0;
        for (int i = 0; i < pn; i++) {
            float ax = poly[i][0], ay = poly[i][1];
            float bx = poly[(i+1)%pn][0], by = poly[(i+1)%pn][1];
            float da = (ax - ox)*ux + (ay - oy)*uy;
            float db = (bx - ox)*ux + (by - oy)*uy;
            if (da >= 0.0f) { clipped[cn][0] = ax; clipped[cn][1] = ay; cn++; }
            if ((da >= 0.0f) != (db >= 0.0f)) {
                float t = da / (da - db);
                clipped[cn][0] = ax + (bx - ax)*t; clipped[cn][1] = ay + (by - ay)*t; cn++;
            }
        }
        for (int i = 1; i + 1 < cn; i++)
            pushTri2(clipped[0][0], clipped[0][1], clipped[i][0], clipped[i][1], clipped[i+1][0], clipped[i+1][1], 0.46f, 0.30f, 0.14f, 0.88f);
        // Pitch ladder (-15 / +15 deg)
        for (int pd : {-20, -10, 10, 20}) {
            float off = ((float)pd * 0.0174533f / 1.1f) * hs;
            float lx0 = hcx + ux * (pOff - off) - vx * (hs * 0.16f);
            float ly0 = hcy + uy * (pOff - off) - vy * (hs * 0.16f);
            float lx1 = hcx + ux * (pOff - off) + vx * (hs * 0.16f);
            float ly1 = hcy + uy * (pOff - off) + vy * (hs * 0.16f);
            if (lx0 > hx+2 && lx0 < hx+hs-2 && ly0 > hy+2 && ly0 < hy+hs-2 &&
                lx1 > hx+2 && lx1 < hx+hs-2 && ly1 > hy+2 && ly1 < hy+hs-2)
                drawLine2(lx0, ly0, lx1, ly1, 1.2f * sc_, 0.92f, 0.95f, 1.0f, 0.72f);
        }
        // Fixed yellow aircraft reference wings
        drawLine2(hcx - 16*sc_*pk, hcy, hcx - 5*sc_*pk, hcy, 2.2f*sc_*pk, 1.0f, 0.84f, 0.12f, 0.96f);
        drawLine2(hcx + 5*sc_*pk,  hcy, hcx + 16*sc_*pk, hcy, 2.2f*sc_*pk, 1.0f, 0.84f, 0.12f, 0.96f);
        rect(hcx - 1.5f*sc_*pk, hcy - 1.5f*sc_*pk, 3.0f*sc_*pk, 3.0f*sc_*pk, 1.0f, 0.84f, 0.12f, 0.96f);
        drawOutlineRect(hx, hy, hs, hs, 1.4f * sc_ * pk, 0.45f, 0.82f, 0.96f, 0.92f);
        // Side micro-readouts (IAS left, ALT/VSI right)
        char lb[24];
        std::snprintf(lb, sizeof(lb), "%.0f kt", iasKt);
        text(hx - textWidth(lb, 1.05f*sc_*pk) - 6*sc_*pk, hcy - 5*sc_*pk, lb, 1.05f*sc_*pk, 0.88f, 0.96f, 1.0f);
        std::snprintf(lb, sizeof(lb), "%.0fm", altM);
        text(hx + hs + 6*sc_*pk, hcy - 11*sc_*pk, lb, 1.05f*sc_*pk, 0.88f, 0.96f, 1.0f);
        std::snprintf(lb, sizeof(lb), "%+.1fm/s", vsiMs);
        text(hx + hs + 6*sc_*pk, hcy + 3*sc_*pk, lb, 1.0f*sc_*pk, vsiMs < -5.0f ? 1.0f : 0.72f, vsiMs < -5.0f ? 0.42f : 0.92f, 0.75f);
        // VOR / NDB / ILS localizer overlay (matches AutoPilot.cpp:395-445)
        if (terrain_.loaded && !terrain_.localizers.empty() && !cur.sim.nodes().empty())
        {
            const auto& ap = cur.sim.nodes()[0].pos;
            float hDist = -1.0f, hDev = 0.0f, vDist = -1.0f, vDev = 0.0f;
            const rorterr::TerrainLocalizer* bestNav = nullptr;
            float bestNavD = 15000.0f;
            for (const auto& loc : terrain_.localizers)
            {
                float dx = ap.x - loc.x, dy = ap.y - loc.y, dz = ap.z - loc.z;
                float dist = std::sqrt(dx*dx + dy*dy + dz*dz);
                if (dist > 15000.0f) continue;
                if (loc.type == 2 || loc.type == 3)
                {
                    float dirAng = std::atan2(dz, dx);
                    float locAng = std::atan2(loc.fz, loc.fx);
                    float diff = (dirAng - locAng) * 57.2957795f;
                    while (diff > 180.0f) diff -= 360.0f;
                    while (diff < -180.0f) diff += 360.0f;
                    if (std::fabs(diff) < 80.0f)
                    {
                        if (loc.type == 3 && (hDist < 0.0f || dist < hDist)) { hDist = dist; hDev = diff; }
                        if (loc.type == 2 && (vDist < 0.0f || dist < vDist))
                        {
                            // Vertical projection onto runway glideslope plane (4 deg standard)
                            float dHor = std::max(0.01f, std::sqrt(dx*dx + dz*dz));
                            float s = std::max(-1.0f, std::min(1.0f, dy / std::max(0.01f, dist)));
                            float elDeg = std::asin(s) * 57.2957795f;
                            (void)dHor;
                            vDist = dist; vDev = elDeg - 4.0f;
                        }
                    }
                }
                else if (dist < bestNavD) { bestNavD = dist; bestNav = &loc; }
            }
            if (hDist >= 0.0f || vDist >= 0.0f)
            {
                if (hDist >= 0.0f)
                {
                    float lx = hcx + std::max(-0.42f, std::min(0.42f, hDev / 15.0f * 0.42f)) * hs;
                    drawLine2(lx, hy + hs * 0.14f, lx, hy + hs * 0.86f, 2.0f * sc_ * pk, 0.96f, 0.35f, 0.92f, 0.92f);
                }
                if (vDist >= 0.0f)
                {
                    float ly = hcy - std::max(-0.42f, std::min(0.42f, vDev / 8.0f * 0.42f)) * hs;
                    drawLine2(hx + hs * 0.14f, ly, hx + hs * 0.86f, ly, 2.0f * sc_ * pk, 0.96f, 0.35f, 0.92f, 0.92f);
                }
                float nd = (hDist >= 0.0f) ? hDist : vDist;
                char nb[48];
                std::snprintf(nb, sizeof(nb), "ILS %.1fkm H%+.1f V%+.1f", nd * 0.001f, hDev, vDev);
                float nw = textWidth(nb, 0.95f * sc_ * pk);
                text(hcx - nw * 0.5f, hy + hs + 3 * sc_ * pk, nb, 0.95f * sc_ * pk, 0.98f, 0.48f, 0.94f);
            }
            else if (bestNav)
            {
                float brg = std::fmod(std::atan2(bestNav->x - ap.x, -(bestNav->z - ap.z)) * 57.2957795f + 360.0f, 360.0f);
                char nb[48];
                std::snprintf(nb, sizeof(nb), "%s %03.0f %.1fkm", bestNav->type == 0 ? "VOR" : "NDB", brg, bestNavD * 0.001f);
                float nw = textWidth(nb, 0.95f * sc_ * pk);
                text(hcx - nw * 0.5f, hy + hs + 3 * sc_ * pk, nb, 0.95f * sc_ * pk, 0.45f, 0.92f, 0.98f);
            }
        }
        }
    }
    if (cfg_.showHudBeams && cur.sim.brokenBeams() > 0)
    {
        std::snprintf(b, sizeof(b), "damage: %d beams broken", cur.sim.brokenBeams());
        float dw = textWidth(b, 1.15f * sc_);
        text((W_ - dw) * 0.5f, m + (cur.sim.isAircraft() ? 48.0f : 28.0f) * sc_, b, 1.15f * sc_, 1.0f, 0.48f, 0.30f);
    }
    if (onFoot_)
    {
        const char* flbl = "ON FOOT (BOB)";
        text((W_ - textWidth(flbl, 1.45f * sc_)) * 0.5f, m + 50 * sc_, flbl, 1.45f * sc_, 0.35f, 0.92f, 1.0f);
    }
    if (activeRaceIdx_ >= 0 && activeRaceIdx_ < (int)races_.size())
    {
        const auto& rr = races_[activeRaceIdx_];
        std::snprintf(b, sizeof(b), "%s | CP %d/%zu | %.1fs (BEST %.1fs)", rr.name.c_str(), raceNextIdx_ + 1, rr.cps.size(), raceTimer_, rr.bestRace);
        text((W_ - textWidth(b, 1.35f * sc_)) * 0.5f, m + 68 * sc_, b, 1.35f * sc_, 0.30f, 1.0f, 0.45f);
    }
    {
        const int hp = std::min(3, std::max(0, cfg_.hudPreset));
        if (isHudSlotHidden(HS_HUD_INFO)) {} else if (cfg_.hudPresets[hp][HS_HUD_INFO].custom) {
            Rect defI = defaultHudInfoRect(HS_HUD_INFO);
            Rect ir = applyHudSlot(HS_HUD_INFO, defI);
            float ik = ir.h / std::max(1.0f, defI.h);
            std::string nm = fit(cur.name, ir.w, 1.20f * sc_ * ik);
            float nw = textWidth(nm, 1.20f * sc_ * ik);
            text(ir.x + (ir.w - nw) * 0.5f, ir.y + 4 * sc_ * ik, nm, 1.20f * sc_ * ik, 0.85f, 0.92f, 0.98f);
        } else {
            float topW = std::max(58.0f * sc_, 76.0f * sc_ * std::min(1.1f, cfg_.btnScale));
            float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, cfg_.btnScale));
            float leftEdge = m + topW * 2.85f + topH + 24.0f * sc_;
            bool ud = (cfg_.dashMode != 0);
            float availW = ud ? std::max(60.0f * sc_, rightEdge - leftEdge - 8.0f * sc_) : (W_ * 0.46f);
            std::string nm = fit(cur.name, availW, 1.20f * sc_);
            float nw = textWidth(nm, 1.20f * sc_);
            float nx = ud ? (leftEdge + std::max(0.0f, (availW - nw) * 0.5f)) : ((W_ - nw) * 0.5f);
            text(nx, ud ? (m + 9 * sc_) : (m + 35 * sc_), nm, 1.20f * sc_, 0.85f, 0.92f, 0.98f);
        }
    }

    if (cfg_.hudFpsMode >= 2 && rtFactor_ < 0.95)
    {
        std::snprintf(b, sizeof(b), "slow motion x%.2f", rtFactor_);
        text(std::max(W_ * 0.52f, (W_ - textWidth(b, 1.20f * sc_)) * 0.5f), m + 34 * sc_, b, 1.20f * sc_, 1, 0.8f, 0.3f);
    }
    if (cur.unstable) text((W_ - textWidth("SIMULATION BLEW UP - press RESET", 2.0f * sc_)) * 0.5f, H_ * 0.4f, "SIMULATION BLEW UP - press RESET", 2.0f * sc_, 1, 0.3f, 0.3f);
    if (isRepairActive())
    {
        bool ru = cfg_.langRu;
        const char* rmsg = liveRepairActive_
            ? (ru ? "РЕЖИМ ПЕРЕМЕЩЕНИЯ (LIVE) — нажмите ГОТОВО" : "LIVE REPAIR / MOVE — tap DONE to drive")
            : (ru ? "РЕЖИМ ПЕРЕМЕЩЕНИЯ — держите дольше 1с для LIVE" : "REPAIR / MOVE MODE — hold >1s for LIVE");
        float rw = textWidth(rmsg, 1.35f * sc_);
        rect((W_ - rw) * 0.5f - 10 * sc_, m + 74 * sc_, rw + 20 * sc_, 22 * sc_, 0.06f, 0.14f, 0.24f, 0.86f);
        text((W_ - rw) * 0.5f, m + 78 * sc_, rmsg, 1.35f * sc_, 0.45f, 0.96f, 1.0f);
    }

    if (!showMap_)
    {
        if (net_.state() == rornet::NetClient::ST_CONNECTED) {
            for (const auto& rc : net_.charsSnapshot()) {
                float sx=0,sy=0,dist=0;
                if (projectWorld(rc.x, rc.y + 2.15f, rc.z, sx, sy, dist) && dist < 800.0f) {
                    std::string lbl = rc.username.empty() ? "Player" : rc.username;
                    float nts = 1.35f * sc_, nw = textWidth(lbl, nts);
                    rect(sx - nw*0.5f - 4*sc_, sy - 2*sc_, nw + 8*sc_, 16*sc_, 0.04f, 0.06f, 0.10f, 0.78f);
                    text(sx - nw*0.5f, sy, lbl, nts, 0.95f, 0.72f, 0.25f);
                }
            }
        }
        for (size_t i = 0; i < actors_.size(); i++)
        {
            const Actor& a = actors_[i];
            if (!a.isRemote) continue;
            mini::Stats st = a.sim.stats();
            float dx = st.com_x - camEye_[0], dy = st.com_y - camEye_[1], dz = st.com_z - camEye_[2];
            float dist0 = std::sqrt(dx * dx + dy * dy + dz * dz);
            float yOff = st.max_y + 0.65f + dist0 * 0.014f;
            float sx = 0, sy = 0, dist = 0;
            if (projectWorld(st.com_x, yOff, st.com_z, sx, sy, dist) && dist < 3500.0f)
            {
                float cr, cg, cb;
                MpColorRGB(a.netColor, cr, cg, cb);
                std::string lbl = a.netUsername.empty() ? "Player" : a.netUsername;
                float nts = 1.45f * sc_, nw = textWidth(lbl, nts);
                rect(sx - nw * 0.5f - 5 * sc_, sy - 3 * sc_, nw + 10 * sc_, 18 * sc_, 0.04f, 0.06f, 0.10f, 0.78f);
                drawOutlineRect(sx - nw * 0.5f - 5 * sc_, sy - 3 * sc_, nw + 10 * sc_, 18 * sc_, 1.0f * sc_, cr, cg, cb, 0.85f);
                text(sx - nw * 0.5f, sy, lbl, nts, cr, cg, cb);
            }
        }
    }
    if (net_.state() == rornet::NetClient::ST_CONNECTED && !chatLog_.empty() && chatTimer_ > 0.0f && !isHudSlotHidden(HS_HUD_CHAT))
    {
        chatTimer_ -= (float)dt;
        Rect defC = defaultHudInfoRect(HS_HUD_CHAT);
        Rect cr = applyHudSlot(HS_HUD_CHAT, defC);
        float ck = cr.w / std::max(1.0f, defC.w);
        float lh = 16 * sc_ * ck;
        rect(cr.x, cr.y, cr.w, (float)chatLog_.size() * lh + 6 * sc_ * ck, 0.04f, 0.06f, 0.10f, 0.70f);
        for (size_t ci = 0; ci < chatLog_.size(); ci++)
            text(cr.x + 6 * sc_ * ck, cr.y + 4 * sc_ * ck + (float)ci * lh, fit(chatLog_[ci], cr.w - 12 * sc_ * ck, 1.25f * sc_ * ck), 1.25f * sc_ * ck, 0.92f, 0.96f, 1.0f);
    }
    drawGrabCursorUI(cur);

    if (showCmdPanel_ && !cur.sim.commandPairs().empty())
    {
        const auto& pairs = cur.sim.commandPairs();
        const int perPage = 4;
        int totalPages = ((int)pairs.size() + perPage - 1) / perPage;
        int pIdx = std::min(cmdPage_, std::max(0, totalPages - 1));
        int start = pIdx * perPage, end = std::min((int)pairs.size(), start + perPage);

        float bs = cfg_.btnScale, pad = 10 * sc_;
        float topH = std::max(26.0f * sc_, 34.0f * sc_ * std::min(1.1f, bs));
        float row3y = m + (topH + pad * 0.55f) * 2.0f;
        float cw = std::min(W_ * 0.40f, 225.0f * sc_), ch = topH * 0.88f, bsq = ch * 1.15f;
        float cx = W_ - m - cw, cy = row3y + (grabMode_ ? (topH * 1.85f) : 0.0f);
        float panelH = (float)(end - start) * (ch + pad * 0.45f) + (totalPages > 1 ? ch * 0.95f : 0.0f) + 6 * sc_;
        rect(cx - 6 * sc_, cy - 4 * sc_, cw + 12 * sc_, panelH, 0.05f, 0.08f, 0.13f, 0.80f);
        drawOutlineRect(cx - 6 * sc_, cy - 4 * sc_, cw + 12 * sc_, panelH, 1.2f * sc_, 0.3f, 0.7f, 0.95f, 0.7f);
        for (int pi = start; pi < end; pi++)
        {
            const auto& cp = pairs[pi];
            char lbl[48];
            if (!cp.description.empty()) std::snprintf(lbl, sizeof(lbl), "%s", cp.description.c_str());
            else std::snprintf(lbl, sizeof(lbl), "CMD %d/%d", cp.key1, cp.key2);
            text(cx, cy + (ch - 12 * sc_) * 0.5f, fit(lbl, cw - bsq * 2 - pad * 0.8f, 1.35f * sc_), 1.35f * sc_, 0.92f, 0.95f, 1.0f);
            cy += ch + pad * 0.45f;
        }
    }

    if (mapToastTimer_ > 0.0f)
    {
        mapToastTimer_ -= (float)dt;
        float tw = textWidth(mapToastMsg_, 1.5f * sc_);
        rect((W_ - tw) * 0.5f - 10 * sc_, H_ * 0.16f - 4 * sc_, tw + 20 * sc_, 22 * sc_, 0.05f, 0.15f, 0.10f, 0.85f);
        text((W_ - tw) * 0.5f, H_ * 0.16f, mapToastMsg_, 1.5f * sc_, 0.35f, 0.96f, 0.55f);
    }
    if (showMap_) drawSurveyMap();
    for (const Btn& bt : btns_)
    {
        bool pressed = false;
        for (auto& kv : touches_) if (bt.r.hit(kv.second.x, kv.second.y)) pressed = true;
        bool active = (bt.id == B_GEAR && cur.gearMode != 1) ||
                      (bt.id == B_CAM && camMode_ != CAM_CHASE) ||
                      (bt.id == B_WIRE && showWire_) ||
                      (bt.id == B_CTRL_TOG && showCtrlPanel_) ||
                      (bt.id == B_CMD_TOG && showCmdPanel_) ||
                      (bt.id == B_GRAB && grabMode_) ||
                      (bt.id == B_GRAB_HOLD && holdGrab_) ||
                      (bt.id == B_GRAB_PWR && grabPwrIdx_ > 0) ||
                      (bt.id == B_SLOWMO_TOG && slowMoIdx_ >= 0);
        drawButton(bt, pressed, active);
    }
    if (radialOpen_ > 0) drawRadialMenu();
}


Game::Rect Game::surveyMapRect() const
{
    float s = std::max(180.0f * sc_, std::min((float)W_ - 250.0f * sc_, (float)H_ - 64.0f * sc_));
    return {(W_ - s) * 0.5f, (H_ - s) * 0.5f + 12.0f * sc_, s, s};
}

void Game::getSurveyBounds(float& x0, float& z0, float& x1, float& z1) const
{
    if (terrain_.loaded)
    {
        float wx = std::max(10.0f, terrain_.field.worldX);
        float wz = std::max(10.0f, terrain_.field.worldZ);
        if (mapZoom_ <= 1.05f)
        {
            x0 = 0.0f; z0 = 0.0f; x1 = wx; z1 = wz;
            return;
        }
        float sx = wx / mapZoom_, sz = wz / mapZoom_;
        float cx = std::max(sx * 0.5f, std::min(wx - sx * 0.5f, mapCenterX_));
        float cz = std::max(sz * 0.5f, std::min(wz - sz * 0.5f, mapCenterZ_));
        x0 = cx - sx * 0.5f; x1 = cx + sx * 0.5f;
        z0 = cz - sz * 0.5f; z1 = cz + sz * 0.5f;
    }
    else
    {
        float half = 200.0f / std::max(1.0f, mapZoom_);
        x0 = mapCenterX_ - half; x1 = mapCenterX_ + half;
        z0 = mapCenterZ_ - half; z1 = mapCenterZ_ + half;
    }
}

void Game::drawSurveyMap()
{
    Rect mr = surveyMapRect();
    float pad = 8.0f * sc_;
    rect(0, 0, (float)W_, (float)H_, 0.02f, 0.03f, 0.05f, 0.55f);
    rect(mr.x - pad, mr.y - 26 * sc_, mr.w + 2 * pad, mr.h + 26 * sc_ + pad, 0.06f, 0.09f, 0.14f, 0.96f);
    drawOutlineRect(mr.x - pad, mr.y - 26 * sc_, mr.w + 2 * pad, mr.h + 26 * sc_ + pad, 1.5f * sc_, 0.25f, 0.72f, 0.95f, 0.9f);
    std::string hdr = (terrain_.loaded ? ("MAP: " + terrain_.name) : "MAP: Flat Test Arena") + "  |  Tap anywhere to TELEPORT";
    text(mr.x, mr.y - 20 * sc_, fit(hdr, mr.w, 1.35f * sc_), 1.35f * sc_, 0.85f, 0.95f, 1.0f);

    float x0, z0, x1, z1;
    getSurveyBounds(x0, z0, x1, z1);

    // Рисуем фон карты (текстуру террейна или сетку плоской арены)
    if (terrain_.loaded && terrain_.surveyTex)
    {
        flushUI();
        float wx = std::max(10.0f, terrain_.field.worldX), wz = std::max(10.0f, terrain_.field.worldZ);
        float u0 = x0 / wx, u1 = x1 / wx, v0 = z0 / wz, v1 = z1 / wz;
        float quad[4 * 8] = {
            mr.x,        mr.y,        0, 0,0,1, u0, v0,
            mr.x + mr.w, mr.y,        0, 0,0,1, u1, v0,
            mr.x + mr.w, mr.y + mr.h, 0, 0,0,1, u1, v1,
            mr.x,        mr.y + mr.h, 0, 0,0,1, u0, v1
        };
        uint16_t idx[6] = {0, 1, 2, 0, 2, 3};
        float savedMvp[16];
        std::memcpy(savedMvp, mvp_, sizeof(mvp_));
        std::memset(mvp_, 0, sizeof(mvp_));
        mvp_[0] = 2.0f / (float)W_; mvp_[5] = -2.0f / (float)H_; mvp_[10] = -1.0f;
        mvp_[12] = -1.0f; mvp_[13] = 1.0f; mvp_[15] = 1.0f;
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);
        glUseProgram(progTex_);
        glUniform1f(locTexEmissive_, 1.0f);
        if (locTexHasDmg_ >= 0) glUniform1f(locTexHasDmg_, 0.0f);
        if (locTexFogDist_ >= 0) glUniform1f(locTexFogDist_, 999999.0f);
        drawTexturedBatch(quad, idx, 6, terrain_.surveyTex, 1.0f, 1.0f, 1.0f, 1.0f, false, 4);
        glUniform1f(locTexEmissive_, 0.0f);
        std::memcpy(mvp_, savedMvp, sizeof(mvp_));
    }
    else
    {
        rect(mr.x, mr.y, mr.w, mr.h, 0.14f, 0.22f, 0.15f, 1.0f);
        for (int g = 1; g < 8; g++)
        {
            float gx = mr.x + mr.w * ((float)g / 8.0f), gy = mr.y + mr.h * ((float)g / 8.0f);
            rect(gx, mr.y, 1.0f, mr.h, 0.24f, 0.34f, 0.25f, 0.6f);
            rect(mr.x, gy, mr.w, 1.0f, 0.24f, 0.34f, 0.25f, 0.6f);
        }
    }
    drawOutlineRect(mr.x, mr.y, mr.w, mr.h, 1.2f * sc_, 0.35f, 0.55f, 0.72f, 0.85f);

    auto toMap = [&](float wx, float wz, float& sx, float& sy) {
        sx = mr.x + ((wx - x0) / std::max(1.0f, x1 - x0)) * mr.w;
        sy = mr.y + ((wz - z0) / std::max(1.0f, z1 - z0)) * mr.h;
    };

    // Маркеры телепортов из .terrn2 [Teleport]
    if (terrain_.loaded)
    {
        for (const auto& tp : terrain_.telepoints)
        {
            float sx = 0, sy = 0;
            toMap(tp.x, tp.z, sx, sy);
            if (!mr.hit(sx, sy)) continue;
            float d = 4.5f * sc_;
            rect(sx - d, sy - d, d * 2, d * 2, 0.20f, 0.88f, 0.98f, 0.95f);
            drawOutlineRect(sx - d, sy - d, d * 2, d * 2, 1.0f * sc_, 0.05f, 0.10f, 0.16f, 0.9f);
            if (!tp.name.empty())
            {
                float lw = textWidth(tp.name, 1.1f * sc_);
                float lx = std::min(mr.x + mr.w - lw - 4 * sc_, std::max(mr.x + 2 * sc_, sx + 7 * sc_));
                float ly = std::min(mr.y + mr.h - 14 * sc_, std::max(mr.y + 2 * sc_, sy - 5 * sc_));
                rect(lx - 2 * sc_, ly - 1 * sc_, lw + 4 * sc_, 12 * sc_, 0.04f, 0.06f, 0.10f, 0.72f);
                text(lx, ly, tp.name, 1.1f * sc_, 0.45f, 0.95f, 1.0f);
            }
        }
    }

    // Локальные и заспавненные удалённые машины
    std::vector<int> drawnRemoteSources;
    for (size_t i = 0; i < actors_.size(); i++)
    {
        const Actor& a = actors_[i];
        mini::Stats st = a.sim.stats();
        float sx = 0, sy = 0;
        toMap(st.com_x, st.com_z, sx, sy);
        if (!mr.hit(sx, sy)) continue;

        float cr = 1.0f, cg = 0.72f, cb = 0.18f;
        std::string lbl;
        if ((int)i == activeActor_ && !a.isRemote)
        {
            cr = 0.22f; cg = 0.98f; cb = 0.48f;
            lbl = "YOU";
        }
        else if (a.isRemote)
        {
            MpColorRGB(a.netColor, cr, cg, cb);
            lbl = a.netUsername.empty() ? "Player" : a.netUsername;
            drawnRemoteSources.push_back(a.netSourceId);
        }
        else
        {
            lbl = (a.ai.mode != rorai::AI_OFF) ? "AI" : fit(a.name, 70 * sc_, 1.15f * sc_);
        }

        float fx = 1, fz = 0; a.sim.forward(fx, fz);
        float rx = -fz, rz = fx;
        float sz = ((int)i == activeActor_) ? 7.0f * sc_ : 5.5f * sc_;
        float tipX = sx + fx * sz * 1.4f, tipY = sy + fz * sz * 1.4f;
        float p1x = sx - fx * sz + rx * sz * 0.8f, p1y = sy - fz * sz + rz * sz * 0.8f;
        float p2x = sx - fx * sz - rx * sz * 0.8f, p2y = sy - fz * sz - rz * sz * 0.8f;
        float tv[18] = {
            tipX, tipY, cr, cg, cb, 1.0f,
            p1x,  p1y,  cr, cg, cb, 1.0f,
            p2x,  p2y,  cr, cg, cb, 1.0f
        };
        uiVerts_.insert(uiVerts_.end(), tv, tv + 18);

        if (!lbl.empty())
        {
            float lw = textWidth(lbl, 1.2f * sc_);
            float lx = std::min(mr.x + mr.w - lw - 4 * sc_, std::max(mr.x + 2 * sc_, sx + 9 * sc_));
            float ly = std::min(mr.y + mr.h - 15 * sc_, std::max(mr.y + 2 * sc_, sy - 6 * sc_));
            rect(lx - 2 * sc_, ly - 2 * sc_, lw + 4 * sc_, 14 * sc_, 0.04f, 0.06f, 0.10f, 0.78f);
            text(lx, ly, lbl, 1.2f * sc_, cr, cg, cb);
        }
    }

    // Удалённые MP-игроки, чьи моды не установлены у нас (по сырым позициям VehicleState)
    if (net_.state() == rornet::NetClient::ST_CONNECTED)
    {
        auto mpUsers = net_.usersSnapshot();
        auto streams = net_.streamsSnapshot();
        for (const auto& kv : streams)
        {
            const auto& rd = kv.second;
            bool already = false;
            for (int sid : drawnRemoteSources) if (sid == rd.source) { already = true; break; }
            if (already) continue;
            float sx = 0, sy = 0;
            toMap(rd.refX, rd.refZ, sx, sy);
            if (!mr.hit(sx, sy)) continue;
            std::string uname = "Player"; int ucol = 0;
            for (const auto& u : mpUsers)
                if ((int)u.uniqueid == rd.source) { uname = u.username; ucol = u.colournum; break; }
            float cr, cg, cb; MpColorRGB(ucol, cr, cg, cb);
            float d = 5.0f * sc_;
            rect(sx - d, sy - d, d * 2, d * 2, cr, cg, cb, 1.0f);
            float lw = textWidth(uname, 1.2f * sc_);
            float lx = std::min(mr.x + mr.w - lw - 4 * sc_, std::max(mr.x + 2 * sc_, sx + 8 * sc_));
            float ly = std::min(mr.y + mr.h - 15 * sc_, std::max(mr.y + 2 * sc_, sy - 6 * sc_));
            rect(lx - 2 * sc_, ly - 2 * sc_, lw + 4 * sc_, 14 * sc_, 0.04f, 0.06f, 0.10f, 0.78f);
            text(lx, ly, uname, 1.2f * sc_, cr, cg, cb);
        }
    }
}

void Game::frame(double dt)
{
    lastFrameDt_ = (float)std::max(0.001, std::min(0.05, dt));
    if (state_ == MENU && cfg_.smoothScroll && !scrollDragging_ && std::fabs(scrollVel_) > 1.0f) {
        scroll_ += scrollVel_ * lastFrameDt_;
        scrollVel_ *= std::exp(-6.2f * lastFrameDt_);
        if (scroll_ <= 0.0f) { scroll_ = 0.0f; scrollVel_ = 0.0f; }
        else if (scrollMax_ >= 0.0f && scroll_ >= scrollMax_) { scroll_ = scrollMax_; scrollVel_ = 0.0f; }
    } else if (!cfg_.smoothScroll) { scrollVel_ = 0.0f; }
    if (!gfxReady_)
    {
        glClearColor(0.3f, 0.0f, 0.0f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    if (dt > 0.0 && dt < 1.0)
    {
        fpsAccum_ += dt;
        fpsFrames_++;
        if (fpsAccum_ >= 0.35)
        {
            curFps_ = (float)((double)fpsFrames_ / fpsAccum_);
            fpsAccum_ = 0.0;
            fpsFrames_ = 0;
        }
    }
    dt = std::min(dt, 0.05);
    {
        std::vector<TextEvt> ins;
        {
            std::lock_guard<std::mutex> lk(textInputMtx_);
            ins.swap(pendingTextInputs_);
        }
        for (const auto& ev : ins)
        {
            int rid = ev.reqId;
            std::string val = ev.text;
            while (!val.empty() && (val.back() == '\r' || val.back() == '\n')) val.pop_back();
            if (rid == 0)      { activeInputReq_ = 0; }
            else if (rid == 1) { cfg_.mpHost = val.substr(0, 64); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 2) { int p = std::atoi(val.c_str()); cfg_.mpPort = (p > 0 && p <= 65535) ? p : 12000; mpPortStr_ = std::to_string(cfg_.mpPort); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 3) { cfg_.mpPass = val.substr(0, 40); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 4) { cfg_.mpUser = val.substr(0, 32); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 5) { cfg_.mpToken = val.substr(0, 64); saveSettings(); if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 6) { repo_.search_ = val.substr(0, 48); repo_.applyFilterAndSort(); { scroll_ = 0; scrollVel_ = 0.0f; } repoListScroll_ = 0; if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 7) { if (!val.empty()) { net_.sendChat(val.substr(0, 200)); chatTimer_ = 8.0f; } if (ev.submit) activeInputReq_ = 0; }
            else if (rid == 8 && ev.submit) {
                uint32_t hx = 0; bool okHx = ParseHexColor(val, hx);
                if (hexEditTarget_ >= 0 && hexEditTarget_ < 7) {
                    if (cfg_.btnTheme != 7) {
                        int pt = std::max(0, std::min(6, cfg_.btnTheme));
                        for (int i = 0; i < 7; i++) { cfg_.styleColors[i] = kThemeStyleMap[pt][i]; cfg_.styleHex[i] = 0; }
                        cfg_.btnTheme = 7; cfg_.vividTheme = true;
                    }
                    cfg_.styleHex[hexEditTarget_] = okHx ? hx : 0; saveSettings();
                } else if (hexEditTarget_ == 7) {
                    cfg_.textHex = okHx ? hx : 0; saveSettings();
                } else if (hexEditTarget_ >= 100 && hexEditTarget_ - 100 < HS_COUNT) {
                    int sl = hexEditTarget_ - 100;
                    if (cfg_.hudPreset == 0) cfg_.hudPreset = 1;
                    auto& hc = cfg_.hudPresets[cfg_.hudPreset][sl];
                    if (!hc.custom) {
                        for (const Btn& bt : btns_) if (btnIdToHudSlot(bt.id) == sl) {
                            hc.cx = (bt.r.x + bt.r.w * 0.5f) / (float)W_; hc.cy = (bt.r.y + bt.r.h * 0.5f) / (float)H_;
                            hc.scale = 1.0f; hc.custom = true; break;
                        }
                    }
                    if (hc.custom) { hc.hexColor = okHx ? hx : 0; if (okHx) hc.colorIdx = 0; }
                    saveSettings();
                }
                activeInputReq_ = 0;
            }
        }
    }
    if (state_ != DRIVE || editHudMode_ || mapLoading_.load() || mapUploading_) { waitPhysics(); if (physNeedsSync_) { syncActorsAfterPhysics(); physNeedsSync_ = false; } }
    netClockSec_ += dt;
    pollNetwork();
    if (pendingClearCars_ && !mapLoading_.load() && !mapUploading_)
    {
        waitPhysics(); physNeedsSync_ = false;
        pendingClearCars_ = false;
        for (int i = (int)actors_.size() - 1; i >= 0; i--)
        {
            if (actors_[i].isRemote) continue;
            if (actors_[i].netStreamId) net_.unregisterStream(actors_[i].netStreamId);
            clearActorAssets(actors_[i]);
            actors_.erase(actors_.begin() + i);
        }
        rebuildPairCaches(); activeActor_ = 0;
        status_ = "Local vehicles cleared";
    }
    if (pendingMapIdx_ != -999 && !mapLoading_.load() && !mapUploading_)
    {
        int mIdx = pendingMapIdx_;
        pendingMapIdx_ = -999;
        selectMap(mIdx);
    }
    pollMapLoad();
    {
        bool installedNew = false;
        if (repo_.poll(installedNew) && installedNew) rescan();
    }
    if (!updStartupChecked_ && gfxReady_) { updStartupChecked_ = true; if (cfg_.autoUpdate) updater_.checkNow(); }
    auto prevUst = updater_.state();
    updater_.poll();
    auto curUst = updater_.state();
    if (curUst == upd::AppUpdater::ST_DOWNLOADING)
    {
        long long cb = 0, tb = 0; PlatformHttpProgress(cb, tb);
        if (tb > 0) status_ = "Update downloading: " + std::to_string((cb * 100) / tb) + "%";
        else if (cb > 0) status_ = "Update downloading: " + std::to_string(cb / 1024) + " KB";
    }
    else if (curUst != prevUst && !updater_.msg().empty())
    {
        if (curUst == upd::AppUpdater::ST_AVAILABLE || curUst == upd::AppUpdater::ST_READY || menuTab_ == TAB_SETTINGS)
            status_ = updater_.msg();
    }
    if (cfg_.timeSpeed > 0.01f && (state_ == DRIVE || cfg_.timeInMenu)) cfg_.timeOfDayHours = std::fmod(cfg_.timeOfDayHours + (float)dt*(cfg_.timeSpeed/3600.f), 24.f);
    if (pendingSpawnIdx_ >= 0 && !mapLoading_.load() && !mapUploading_) {
        if (pendingSpawnWait_ > 0) pendingSpawnWait_--;
        else {
            int idx=pendingSpawnIdx_; bool add=pendingSpawnAdd_; pendingSpawnIdx_=-1;
            rorai::AIMode am=(spawnMode_==SP_AI_LOOP)?rorai::AI_LOOP:((spawnMode_==SP_AI_CHASE)?rorai::AI_CHASE:rorai::AI_OFF);
            int sIdx=(idx>=0&&(size_t)idx<selSkinPerEntry_.size())?selSkinPerEntry_[idx]:-1; std::string scStr; std::vector<int> adVec; int tuIdx=-1;
            if (idx>=0&&(size_t)idx<vehTuneCfg_.size()) {
                const auto& tc=vehTuneCfg_[idx];
                if (tc.secIdx>=0&&tc.secIdx<(int)scan_.entries[idx].sectionConfigs.size()) scStr=scan_.entries[idx].sectionConfigs[tc.secIdx];
                adVec=tc.addonIdxs; tuIdx=tc.tuneIdx;
            }
            if (scStr.empty()&&idx>=0&&(size_t)idx<scan_.entries.size()&&!scan_.entries[idx].sectionConfigs.empty()) scStr=scan_.entries[idx].sectionConfigs[0];
            spawnVehicle((size_t)idx, add, am, sIdx, scStr, adVec, tuIdx);
        }
    }
    glViewport(0, 0, W_, H_); layout(); lightAnimSec_ += dt;
    if (state_ == DRIVE) { SkyState bgSky = computeSkyState(); glClearColor(bgSky.fogCol[0], bgSky.fogCol[1], bgSky.fogCol[2], 1.f); }
    else glClearColor(0.06f, 0.09f, 0.14f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (editHudMode_)
    {
        if (state_ == DRIVE && !actors_.empty()) drawScene(dt);
        rect(0, 0, (float)W_, (float)H_, 0.03f, 0.05f, 0.08f, actors_.empty() ? 0.96f : 0.45f);
        static const char* slNames[HS_COUNT] = {
            "LEFT", "RIGHT", "GAS", "BRAKE", "GEAR", "HANDBRAKE", "HORN", "CLUTCH",
            "MENU", "RESET", "RESET POS", "SLOW-MO", "CAMERA", "CENTER CAM", "WIRE", "GRAB", "MAP", "CTRL", "CMD",
            "SPEEDO / DASH", "AERO BAR", "AERO PFD", "VEHICLE INFO", "MP CHAT",
            "P.BRAKE"
        };
        float scVal = 1.0f; int cIdx = 0;
        if (cfg_.hudPreset > 0 && editHudSel_ >= 0 && editHudSel_ < HS_COUNT && cfg_.hudPresets[cfg_.hudPreset][editHudSel_].custom) {
            scVal = cfg_.hudPresets[cfg_.hudPreset][editHudSel_].scale;
            cIdx = cfg_.hudPresets[cfg_.hudPreset][editHudSel_].colorIdx;
        }
        const char* cLbl = (cIdx > 0 && cIdx <= kNumBtnSwatches) ? kBtnSwatches[cIdx - 1].en : "Auto";
        char tip[160];
        std::snprintf(tip, sizeof(tip), "Drag buttons to move | Selected: %s (%.1fx | %s)",
                      (editHudSel_ >= 0 && editHudSel_ < HS_COUNT) ? slNames[editHudSel_] : "?", scVal, cLbl);
        float tw = textWidth(tip, 1.35f * sc_);
        float tipY = editHudBarY_ + 28 * sc_;
        rect((W_ - tw) * 0.5f - 8 * sc_, tipY, tw + 16 * sc_, 18 * sc_, 0.04f, 0.06f, 0.10f, 0.85f);
        text((W_ - tw) * 0.5f, tipY + 2 * sc_, tip, 1.35f * sc_, 0.95f, 0.92f, 0.45f);
        for (const Btn& bt : btns_)
        {
            int bsl = btnIdToHudSlot(bt.id);
            bool bhid = (bsl >= 0 && isHudSlotHidden(bsl));
            drawButton(bt, false, false);
            if (bhid) {
                rect(bt.r.x, bt.r.y, bt.r.w, bt.r.h, 0.18f, 0.04f, 0.04f, 0.65f);
                drawOutlineRect(bt.r.x, bt.r.y, bt.r.w, bt.r.h, 1.5f * sc_, 1.0f, 0.25f, 0.25f, 0.95f);
                text(bt.r.x + 3 * sc_, bt.r.y + 2 * sc_, "OFF", 0.9f * sc_, 1.0f, 0.35f, 0.35f);
            }
            if (bsl == editHudSel_)
                drawOutlineRect(bt.r.x - 2 * sc_, bt.r.y - 2 * sc_, bt.r.w + 4 * sc_, bt.r.h + 4 * sc_, 2.5f * sc_, 1.0f, 0.92f, 0.2f, 1.0f);
        }
        for (int sl = HS_HUD_SPEEDO; sl <= HS_HUD_CHAT; sl++) {
            Rect hr = applyHudSlot(sl, defaultHudInfoRect(sl));
            bool sel = (sl == editHudSel_);
            bool hid = isHudSlotHidden(sl);
            rect(hr.x, hr.y, hr.w, hr.h, hid ? 0.22f : 0.08f, hid ? 0.06f : 0.16f, hid ? 0.06f : 0.26f, sel ? 0.82f : 0.55f);
            drawOutlineRect(hr.x, hr.y, hr.w, hr.h, sel ? 2.5f * sc_ : 1.2f * sc_,
                            sel ? 1.0f : (hid ? 1.0f : 0.35f), sel ? 0.92f : (hid ? 0.28f : 0.78f), sel ? 0.2f : (hid ? 0.28f : 0.98f), 0.95f);
            std::string rawLb = std::string(slNames[sl]) + (hid ? " [OFF]" : "");
            std::string lb = fit(rawLb, std::max(30.0f * sc_, hr.w - 8 * sc_), 1.1f * sc_);
            text(hr.x + (hr.w - textWidth(lb, 1.1f * sc_)) * 0.5f, hr.y + (hr.h - 11 * sc_) * 0.5f, lb, 1.1f * sc_, 0.95f, 0.98f, 1.0f);
        }
    }
    else if (state_ == DRIVE) drawDrive(dt); else { sound_.setDriveActive(false); drawMenu(); }
    flushUI();
}
