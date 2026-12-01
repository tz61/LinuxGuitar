#include "scene/GuitarMaterials.h"

#include <glm/gtc/type_ptr.hpp>

#include "scene/GlFunctions.h"

namespace gs::scene {

namespace {

// Shared by both passes. Per-instance: model matrix (locations 3-6) and params (7). Parts flagged params.w = 1 sit on
// the fretboard and follow its radius (the face falls away toward the edges).
const char* kVertex = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aUv;
layout(location = 3) in mat4 aModel;
layout(location = 7) in vec4 aParams;
layout(location = 8) in vec4 aColor;
uniform mat4 uViewProj;
uniform mat4 uLightViewProj;
uniform float uBoardRadius;
out vec4 vColor;
out vec3 vWorld;
out vec3 vNormal;
out vec3 vLocal;
out vec3 vAxis;
out vec2 vUv;
out vec4 vParams;
out vec4 vLightPos;
void main() {
    vec4 w = aModel * vec4(aPos, 1.0);
    vec3 n = normalize(transpose(inverse(mat3(aModel))) * aNormal);
    if (aParams.w > 0.5) {
        w.y -= w.x * w.x / (2.0 * uBoardRadius);
        n = normalize(n + vec3(w.x / uBoardRadius * n.y, 0.0, 0.0));
    }
    vWorld = w.xyz;
    vNormal = n;
    vLocal = aPos;
    vAxis = normalize(mat3(aModel) * vec3(0.0, 0.0, 1.0));
    vUv = aUv;
    vParams = aParams;
    vColor = aColor;
    vLightPos = uLightViewProj * w;
    gl_Position = uViewProj * w;
}
)";

const char* kDepthFragment = R"(#version 330 core
void main() {}
)";

const char* kLitFragment = R"(#version 330 core
in vec3 vWorld;
in vec3 vNormal;
in vec3 vLocal;
in vec3 vAxis;
in vec2 vUv;
in vec4 vParams;
in vec4 vColor;
in vec4 vLightPos;
uniform int uMaterial;      // 0 rosewood, 1 maple, 2 fret metal, 3 string, 4 pearl, 5 bone, 6 note, 7 highway, 8 line
uniform float uStringGlow[6];
uniform float uStringDim[6];
uniform vec3 uStringColor[6];
uniform vec3 uCamPos;
uniform vec3 uLightDir;     // toward the key light
uniform sampler2D uShadow;
uniform float uShadowTexel;
out vec4 fragColor;

float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1.0, 0.0)), u.x), mix(hash(i + vec2(0.0, 1.0)), hash(i + vec2(1.0, 1.0)), u.x), u.y);
}
float fbm(vec2 p) {
    float s = 0.0, a = 0.5;
    for (int i = 0; i < 5; ++i) {
        s += a * noise(p);
        p = p * 2.03 + vec2(1.7, 9.2);
        a *= 0.5;
    }
    return s;
}

// Soft shadow: 3x3 samples of the shadow map
float shadowAt() {
    vec3 p = vLightPos.xyz / vLightPos.w * 0.5 + 0.5;
    if (p.z > 1.0 || p.x <= 0.0 || p.x >= 1.0 || p.y <= 0.0 || p.y >= 1.0) return 1.0;
    float lit = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            lit += (p.z - 0.0005 <= texture(uShadow, p.xy + vec2(x, y) * uShadowTexel).r) ? 1.0 : 0.0;
    return lit / 9.0;
}

// What polished metal reflects: a dark room, a soft bright ceiling and the key light
vec3 studio(vec3 r) {
    float up = clamp(r.y * 0.5 + 0.5, 0.0, 1.0);
    vec3 c = mix(vec3(0.03, 0.03, 0.035), vec3(0.72, 0.74, 0.80), smoothstep(0.30, 0.90, up));
    float k = max(dot(r, uLightDir), 0.0);
    c += vec3(1.6, 1.5, 1.35) * pow(k, 60.0) + vec3(0.32, 0.30, 0.27) * pow(k, 6.0);  // the light, and a broad sheen
    return c;
}

void main() {
    // The highway and its lines fade into the background with distance
    const vec3 background = vec3(0.055, 0.058, 0.07);
    float fog = (uMaterial >= 7) ? smoothstep(25.0, 110.0, length(uCamPos - vWorld)) : 0.0;
    if (uMaterial == 8) {  // lane and beat lines: plain light, no shading
        fragColor = vec4(pow(clamp(vColor.rgb, 0.0, 1.0), vec3(1.0 / 2.2)), vColor.a * (1.0 - fog));
        return;
    }
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uCamPos - vWorld);
    vec3 base;
    float specAmt, shininess, metal = 0.0;
    if (uMaterial == 0) {
        // Rosewood: dark, the grain running along the neck, open pores
        vec2 q = vec2(vLocal.x * 6.0, vLocal.z * 0.3);
        float warp = fbm(q * 1.3);
        float grain = fbm(vec2(vLocal.x * 20.0 + warp * 4.0, vLocal.z * 0.8 + vLocal.y * 3.0));
        base = mix(vec3(0.019, 0.010, 0.0065), vec3(0.070, 0.036, 0.022), smoothstep(0.25, 0.85, grain));
        float streak = fbm(vec2(vLocal.x * 3.0 + 7.0, vLocal.z * 0.12));
        base *= 0.8 + 0.4 * streak;
        float pores = smoothstep(0.80, 0.97, noise(vec2(vLocal.x * 95.0, vLocal.z * 4.0)));
        base *= 1.0 - 0.55 * pores;
        specAmt = 0.12;
        shininess = 22.0;
    } else if (uMaterial == 1) {
        // Maple neck, satin finish
        float g = fbm(vec2(vLocal.y * 7.0 + vLocal.x * 2.0 + fbm(vLocal.xz * 0.5), vLocal.z * 0.35));
        base = mix(vec3(0.42, 0.24, 0.085), vec3(0.62, 0.40, 0.16), g);
        specAmt = 0.35;
        shininess = 35.0;
        if (vParams.x > 0.5) {  // the headstock's face: glossy, amber-tinted lacquer
            base = mix(vec3(0.21, 0.085, 0.018), vec3(0.37, 0.16, 0.04), g);
            specAmt = 0.75;
            shininess = 110.0;
        }
    } else if (uMaterial == 2) {
        // Nickel-silver frets, polished
        base = vec3(0.72, 0.71, 0.68);
        specAmt = 1.0;
        shininess = 160.0;
        metal = 1.0;
    } else if (uMaterial == 3) {
        bool wound = vParams.x > 0.5;
        base = wound ? vec3(0.74, 0.68, 0.56) : vec3(0.86, 0.87, 0.89);  // nickel winding, plain steel
        specAmt = 1.0;
        shininess = wound ? 70.0 : 180.0;
        metal = 1.0;
        if (wound) {
            // The winding: fine ridges around the string, smoothed away where they get too small to see
            float t = vLocal.z * vParams.y;
            float fw = fwidth(t);
            float ridge = sin(t * 6.2831853) * clamp(1.0 - fw * 1.5, 0.0, 1.0);
            N = normalize(N + normalize(vAxis) * ridge * 0.45);
            base *= 0.85 + 0.15 * (ridge * 0.5 + 0.5);
        }
    } else if (uMaterial == 4) {
        // Pearloid: milky white with a faint shimmer that shifts with the angle
        float f = fbm(vLocal.xz * 6.0 + vUv * 3.0);
        float k = f * 6.0 + dot(N, V) * 5.0;
        base = vec3(0.70, 0.68, 0.62) + 0.06 * vec3(sin(k), sin(k + 2.1), sin(k + 4.2));
        if (vParams.x > 0.5) base *= 0.9;
        specAmt = 0.5;
        shininess = 60.0;
    } else if (uMaterial == 5) {
        // Bone nut
        base = vec3(0.70, 0.66, 0.56) * (0.92 + 0.08 * fbm(vWorld.xy * 20.0));
        specAmt = 0.25;
        shininess = 30.0;
    } else if (uMaterial == 6) {
        // Notes, rings, tails: glossy coloured plastic
        base = vColor.rgb;
        specAmt = 0.55;
        shininess = 80.0;
    } else {
        // The highway beyond the neck: a dark matte surface
        base = vec3(0.016, 0.017, 0.024);
        specAmt = 0.04;
        shininess = 8.0;
    }

    vec3 L = normalize(uLightDir);
    vec3 H = normalize(L + V);
    float ndl = max(dot(N, L), 0.0);
    float sh = shadowAt();
    vec3 key = vec3(1.0, 0.95, 0.88) * 2.3;
    vec3 fillDir = normalize(vec3(0.7, 0.45, 0.6));
    vec3 fill = vec3(0.30, 0.34, 0.45) * 0.45;
    vec3 ambient = mix(vec3(0.030, 0.026, 0.024), vec3(0.13, 0.14, 0.17), N.y * 0.5 + 0.5);
    float specTerm = pow(max(dot(N, H), 0.0), shininess) * (shininess + 8.0) / 25.0;
    vec3 F0 = mix(vec3(0.04), base, metal);
    vec3 F = F0 + (1.0 - F0) * pow(1.0 - max(dot(N, V), 0.0), 5.0);
    vec3 col = base * (1.0 - metal) * (ambient + key * ndl * sh + fill * max(dot(N, fillDir), 0.0));
    col += F * specAmt * specTerm * key * ndl * mix(0.15, 1.0, sh);
    col += F * studio(reflect(-V, N)) * mix(0.12 * specAmt, 0.9, metal);
    if (uMaterial == 6) col += base * vParams.z;  // a little light of its own
    if (uMaterial == 3) {                          // a string lit up in its colour
        int s = clamp(int(vParams.z + 0.5), 0, 5);
        col *= 1.0 - 0.7 * uStringDim[s];  // not part of the next note or chord: dimmed
        col += uStringColor[s] * uStringGlow[s] * 0.9;
    }
    col = (col * (2.51 * col + 0.03)) / (col * (2.43 * col + 0.59) + 0.14);  // ACES-style tone curve
    fragColor = vec4(mix(pow(clamp(col, 0.0, 1.0), vec3(1.0 / 2.2)), background, fog), uMaterial == 6 ? vColor.a : 1.0);
}
)";

// Glow sprites: a camera-facing square per instance (centre = model translation, size = model[0][0]) with a soft round
// falloff, added on top of the image
const char* kGlowVertex = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 3) in mat4 aModel;
layout(location = 8) in vec4 aColor;
uniform mat4 uViewProj;
uniform vec3 uCamRight;
uniform vec3 uCamUp;
out vec2 vQ;
out vec4 vColor;
void main() {
    vQ = aPos.xz;
    vColor = aColor;
    vec3 c = aModel[3].xyz + (uCamRight * aPos.x + uCamUp * aPos.z) * aModel[0][0];
    gl_Position = uViewProj * vec4(c, 1.0);
}
)";

const char* kGlowFragment = R"(#version 330 core
in vec2 vQ;
in vec4 vColor;
out vec4 fragColor;
void main() {
    float r2 = dot(vQ, vQ);
    float a = exp(-r2 * 4.0) * (1.0 - smoothstep(0.6, 1.0, r2));
    fragColor = vec4(vColor.rgb * vColor.a * a, 1.0);
}
)";

unsigned compile(GLenum type, const char* src, std::string& err) {
    const GLuint sh = gl::CreateShader(type);
    gl::ShaderSource(sh, 1, &src, nullptr);
    gl::CompileShader(sh);
    GLint ok = 0;
    gl::GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = {0};
        gl::GetShaderInfoLog(sh, sizeof log, nullptr, log);
        err = std::string("shader: ") + log;
        gl::DeleteShader(sh);
        return 0;
    }
    return sh;
}

unsigned link(const char* vs, const char* fs, std::string& err) {
    const GLuint v = compile(GL_VERTEX_SHADER, vs, err);
    if (!v) return 0;
    const GLuint f = compile(GL_FRAGMENT_SHADER, fs, err);
    if (!f) {
        gl::DeleteShader(v);
        return 0;
    }
    const GLuint p = gl::CreateProgram();
    gl::AttachShader(p, v);
    gl::AttachShader(p, f);
    gl::LinkProgram(p);
    gl::DeleteShader(v);
    gl::DeleteShader(f);
    GLint ok = 0;
    gl::GetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048] = {0};
        gl::GetProgramInfoLog(p, sizeof log, nullptr, log);
        err = std::string("program: ") + log;
        gl::DeleteProgram(p);
        return 0;
    }
    return p;
}

}  // namespace

bool GuitarMaterials::init(std::string& err) {
    release();
    lit_ = link(kVertex, kLitFragment, err);
    if (!lit_) return false;
    depth_ = link(kVertex, kDepthFragment, err);
    glow_ = depth_ ? link(kGlowVertex, kGlowFragment, err) : 0;
    if (!depth_ || !glow_) {
        release();
        return false;
    }
    litViewProj_ = gl::GetUniformLocation(lit_, "uViewProj");
    litLightViewProj_ = gl::GetUniformLocation(lit_, "uLightViewProj");
    litRadius_ = gl::GetUniformLocation(lit_, "uBoardRadius");
    litMaterial_ = gl::GetUniformLocation(lit_, "uMaterial");
    litCamPos_ = gl::GetUniformLocation(lit_, "uCamPos");
    litLightDir_ = gl::GetUniformLocation(lit_, "uLightDir");
    litShadow_ = gl::GetUniformLocation(lit_, "uShadow");
    litTexel_ = gl::GetUniformLocation(lit_, "uShadowTexel");
    litStringGlow_ = gl::GetUniformLocation(lit_, "uStringGlow");
    litStringColor_ = gl::GetUniformLocation(lit_, "uStringColor");
    litStringDim_ = gl::GetUniformLocation(lit_, "uStringDim");
    glowViewProj_ = gl::GetUniformLocation(glow_, "uViewProj");
    glowRight_ = gl::GetUniformLocation(glow_, "uCamRight");
    glowUp_ = gl::GetUniformLocation(glow_, "uCamUp");
    depthViewProj_ = gl::GetUniformLocation(depth_, "uViewProj");
    depthRadius_ = gl::GetUniformLocation(depth_, "uBoardRadius");
    return true;
}

void GuitarMaterials::release() {
    if (lit_) gl::DeleteProgram(lit_);
    if (depth_) gl::DeleteProgram(depth_);
    if (glow_) gl::DeleteProgram(glow_);
    lit_ = depth_ = glow_ = 0;
}

void GuitarMaterials::beginDepth(const glm::mat4& lightViewProj, float boardRadius) {
    gl::UseProgram(depth_);
    gl::UniformMatrix4fv(depthViewProj_, 1, GL_FALSE, glm::value_ptr(lightViewProj));
    gl::Uniform1f(depthRadius_, boardRadius);
}

void GuitarMaterials::beginLit(const glm::mat4& viewProj, const glm::mat4& lightViewProj, const glm::vec3& camPos, const glm::vec3& lightDir,
                               int shadowUnit, float shadowTexel, float boardRadius) {
    gl::UseProgram(lit_);
    gl::UniformMatrix4fv(litViewProj_, 1, GL_FALSE, glm::value_ptr(viewProj));
    gl::UniformMatrix4fv(litLightViewProj_, 1, GL_FALSE, glm::value_ptr(lightViewProj));
    gl::Uniform1f(litRadius_, boardRadius);
    gl::Uniform3f(litCamPos_, camPos.x, camPos.y, camPos.z);
    gl::Uniform3f(litLightDir_, lightDir.x, lightDir.y, lightDir.z);
    gl::Uniform1i(litShadow_, shadowUnit);
    gl::Uniform1f(litTexel_, shadowTexel);
}

void GuitarMaterials::setMaterial(Material m) { gl::Uniform1i(litMaterial_, (int)m); }

void GuitarMaterials::setStringGlow(const float glow[6], const glm::vec3 colors[6], const float dim[6]) {
    gl::Uniform1fv(litStringGlow_, 6, glow);
    gl::Uniform1fv(litStringDim_, 6, dim);
    gl::Uniform3fv(litStringColor_, 6, &colors[0].x);
}

void GuitarMaterials::beginGlow(const glm::mat4& viewProj, const glm::vec3& camRight, const glm::vec3& camUp) {
    gl::UseProgram(glow_);
    gl::UniformMatrix4fv(glowViewProj_, 1, GL_FALSE, glm::value_ptr(viewProj));
    gl::Uniform3f(glowRight_, camRight.x, camRight.y, camRight.z);
    gl::Uniform3f(glowUp_, camUp.x, camUp.y, camUp.z);
}

}  // namespace gs::scene
