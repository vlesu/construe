// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/gl_renderer.h"

#include "api/core.h"
#include "app_widgets/theme.h"
#include "appearance/look.h"
#include "base_error/log.h"

#include <QOpenGLContext>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace construe::app {

namespace {

const char* INSTANCE_IN = R"(#ifdef INSTANCED
in vec4 im0;
in vec4 im1;
in vec4 im2;
in vec4 im3;
in vec4 icolor;
in float ibase;
#define PLACE(p) (mat4(im0, im1, im2, im3) * (p))
#else
#define PLACE(p) (p)
#endif
)";
const char* MESH_VS = R"(in vec3 pos;
in vec3 nrm;
uniform mat4 mvp;
uniform vec3 viewDir;
uniform float ambient;
out float shade;
out vec3 wpos;
out vec3 wnrm;
#ifdef INSTANCED
out vec4 vcolor;
#else
uniform mat4 model;
#endif
void main() {
#ifdef INSTANCED
    mat4 M = mat4(im0, im1, im2, im3);
    gl_Position = mvp * (M * vec4(pos, 1.0));
    vcolor = icolor;
#else
    mat4 M = model;
    gl_Position = mvp * vec4(pos, 1.0);
#endif
    vec3 n = mat3(M) * nrm;
    shade = ambient + (1.0 - ambient) * abs(dot(normalize(n), -viewDir));
    wpos = (M * vec4(pos, 1.0)).xyz;
    wnrm = n;
}
)";
const char* MESH_FS = R"(in float shade;
in vec3 wpos;
in vec3 wnrm;
uniform vec4 color;
uniform int mode;
uniform vec3 viewDir;
uniform vec3 pull;
uniform float draftSin;
uniform float curvRef;
uniform float stripes;
uniform float highlight;
uniform vec3 cPos, cNeg, cMid, cFlat, cConvex, cConcave, cLight, cDark;
out vec4 frag;
#ifdef INSTANCED
in vec4 vcolor;
uniform float instColor;
#define COLOR (instColor > 0.5 ? vcolor : color)
#else
#define COLOR color
#endif
void main() {
    if (mode == 0) { frag = vec4(COLOR.rgb * shade, COLOR.a); return; }
    vec3 n = normalize(wnrm);
    vec3 c;
    float lit = shade;
    if (mode == 1) {
        float s = dot(n, pull);
        c = s >= draftSin ? cPos : (s <= -draftSin ? cNeg : cMid);
    } else if (mode == 2) {
        vec3 px = dFdx(wpos), py = dFdy(wpos), nx = dFdx(wnrm), ny = dFdy(wnrm);
        vec3 t = px - dot(px, n) * n;
        if (length(t) < 1e-12) t = py - dot(py, n) * n;
        vec3 t1 = normalize(t), t2 = cross(n, t1);
        float a = dot(px, t1), b = dot(py, t1), cc = dot(px, t2), d = dot(py, t2);
        float det = a * d - b * cc;
        float k = 0.0;
        if (abs(det) > 1e-20) {
            // S = N · P⁻¹ with P = [px py], N = [nx ny] in (t1, t2).
            float na = dot(nx, t1), nb = dot(ny, t1), nc = dot(nx, t2), nd = dot(ny, t2);
            float s00 = (na * d - nb * cc) / det, s01 = (-na * b + nb * a) / det;
            float s10 = (nc * d - nd * cc) / det, s11 = (-nc * b + nd * a) / det;
            float m = 0.5 * (s00 + s11), off = 0.5 * (s01 + s10), h = 0.5 * (s00 - s11);
            float r = sqrt(h * h + off * off);
            float k1 = m + r, k2 = m - r;
            k = abs(k1) >= abs(k2) ? k1 : k2;
        }
        float u = clamp(k * curvRef, -1.0, 1.0);
        c = u >= 0.0 ? mix(cFlat, cConvex, u) : mix(cFlat, cConcave, -u);
    } else {
        vec3 r = reflect(viewDir, n);
        float s = fract(stripes * (asin(clamp(r.y, -1.0, 1.0)) / 3.14159265 + 0.5));
        c = s < 0.5 ? cLight : cDark;
        lit = 1.0;
    }
    frag = vec4(mix(c * lit, COLOR.rgb * shade, highlight), COLOR.a);
}
)";
const char* TEX_VS = R"(in vec3 pos;
in vec3 nrm;
in float pid;
uniform mat4 mvp;
uniform vec3 viewDir;
uniform sampler2D faceLooks;
out vec3 ppos;
out vec3 pnrm;
out vec3 pview;
flat out float look;
#ifdef INSTANCED
out float alphaMul;
#else
uniform mat4 model;
uniform mat4 toPart;
uniform float faceBase;
#endif
void main() {
#ifdef INSTANCED
    mat4 M = mat4(im0, im1, im2, im3);
    gl_Position = mvp * (M * vec4(pos, 1.0));
    mat4 T = mat4(1.0);
    float base = icolor.x;
    alphaMul = icolor.w;
#else
    mat4 M = model;
    gl_Position = mvp * vec4(pos, 1.0);
    mat4 T = toPart;
    float base = faceBase;
#endif
    ppos = (T * vec4(pos, 1.0)).xyz;
    pnrm = mat3(T) * nrm;
    pview = mat3(T) * (transpose(mat3(M)) * (-viewDir));
    int k = int(base + pid + 0.5);
    look = texelFetch(faceLooks, ivec2(k - (k / 1024) * 1024, k / 1024), 0).r;
}
)";
const char* TEX_FS = R"(in vec3 ppos;
in vec3 pnrm;
in vec3 pview;
flat in float look;
uniform sampler2D looks;
uniform sampler2DArray srgbTex;
uniform sampler2DArray linTex;
uniform vec4 tint;
#ifdef INSTANCED
in float alphaMul;
#else
uniform float alphaMul;
#endif
out vec4 frag;
const float HALF_TURN = 3.14159265358979;
const float AMB = 0.35;
vec4 L(int k) { return texelFetch(looks, ivec2(k, int(look + 0.5)), 0); }
vec3 toLin(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c)); }
vec3 toSrgb(vec3 c) { return mix(12.92 * c, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c)); }
void main() {
    vec4 a0 = L(0), a1 = L(1), a2 = L(2), a3 = L(3), a4 = L(4), a5 = L(5), a6 = L(6);
    vec3 n = normalize(pnrm);
    vec3 v = normalize(pview);
    if (dot(n, v) < 0.0) n = -n;
    vec3 B = toLin(a0.rgb);
    float alpha = a0.a;
    float rough = a1.y;
    bool hasTex = a6.y > 0.5 && (a5.z >= 0.0 || a5.w >= 0.0 || a6.x >= 0.0);
    if (hasTex) {
        vec3 o = a2.xyz;
        float sc = a2.w;
        vec3 u = a3.xyz, w0 = a4.xyz;
        vec3 w = normalize(cross(u, w0));
        float th = radians(a3.w), cs = cos(th), sn = sin(th);
        vec3 d = ppos - o;
        vec2 st[3];
        vec3 T[3], Bt[3];
        float wt[3];
        int np = 1;
        int kind = int(a1.w + 0.5);
        if (kind == 1) {
            st[0] = vec2(dot(d, u), dot(d, w0)); T[0] = u; Bt[0] = w0; wt[0] = 1.0;
        } else if (kind == 2) {
            vec3 r = d - dot(d, w) * w;
            vec3 rh = length(r) > 0.0 ? normalize(r) : u;
            float phi = atan(dot(r, w0), dot(r, u));
            float R = a4.w > 0.0 ? a4.w : sc / (2.0 * HALF_TURN);
            float N = max(1.0, floor(2.0 * HALF_TURN * R / sc + 0.5));
            st[0] = vec2(phi / (2.0 * HALF_TURN) * N * sc, dot(d, w)); T[0] = cross(w, rh); Bt[0] = w; wt[0] = 1.0;
        } else {
            float b0 = pow(abs(dot(n, w)), 4.0), b1 = pow(abs(dot(n, u)), 4.0), b2 = pow(abs(dot(n, w0)), 4.0);
            float sum = b0 + b1 + b2;
            if (sum <= 0.0) { b0 = 1.0; sum = 1.0; }
            st[0] = vec2(dot(d, u), dot(d, w0)); T[0] = u; Bt[0] = w0; wt[0] = b0 / sum;
            st[1] = vec2(dot(d, w0), dot(d, w)); T[1] = w0; Bt[1] = w; wt[1] = b1 / sum;
            st[2] = vec2(dot(d, w), dot(d, u)); T[2] = w; Bt[2] = u; wt[2] = b2 / sum;
            np = 3;
        }
        vec4 base = vec4(0.0);
        float rs = 0.0;
        vec3 ns = vec3(0.0);
        for (int i = 0; i < 3; ++i) {
            if (i >= np) break;
            vec2 q = vec2(st[i].x * cs + st[i].y * sn, -st[i].x * sn + st[i].y * cs);
            vec2 uv = vec2((q.x + a5.x) / sc, (q.y + a5.y) / sc);
            vec2 tc = vec2(uv.x, 1.0 - uv.y);
            vec3 Ti = cs * T[i] + sn * Bt[i], Bi = -sn * T[i] + cs * Bt[i];
            if (a5.z >= 0.0) base += wt[i] * texture(srgbTex, vec3(tc, a5.z));
            if (a6.x >= 0.0) rs += wt[i] * texture(linTex, vec3(tc, a6.x)).g;
            if (a5.w >= 0.0) {
                vec3 m = texture(linTex, vec3(tc, a5.w)).rgb * 2.0 - 1.0;
                vec3 Tn = Ti - dot(Ti, n) * n, Bn = Bi - dot(Bi, n) * n;
                if (length(Tn) > 0.0) Tn = normalize(Tn);
                if (length(Bn) > 0.0) Bn = normalize(Bn);
                ns += wt[i] * normalize(n + a1.z * (m.x * Tn + m.y * Bn));
            } else {
                ns += wt[i] * n;
            }
        }
        if (a5.z >= 0.0) { B *= base.rgb; alpha *= base.a; }
        if (a6.x >= 0.0) rough *= rs;
        if (a5.w >= 0.0 && length(ns) > 0.0) n = normalize(ns);
    }
    rough = clamp(rough, 0.04, 1.0);
    float m = a1.x, al = rough * rough;
    float c = max(dot(n, v), 0.0);
    float D = al * al / (HALF_TURN * pow(c * c * (al * al - 1.0) + 1.0, 2.0));
    float k = al / 2.0, g1 = c / (c * (1.0 - k) + k), G = g1 * g1;
    vec3 F0 = 0.04 * (1.0 - m) + B * m;
    vec3 S = F0 * D * G / (4.0 * max(c, 1e-4)) * c;
    vec3 Dif = B * (1.0 - m) * c;
    vec3 col = toSrgb(clamp(AMB * B + (1.0 - AMB) * (Dif + S), 0.0, 1.0));
    frag = vec4(mix(col, tint.rgb, tint.a), clamp(alpha, 0.0, 1.0) * alphaMul);
}
)";
constexpr float WIDE_EDGE_DEPTH_BIAS = 5e-5f;
constexpr int WIDE_FLOATS = 9;
constexpr int INST_LOC = 5;
constexpr int INST_FLOATS = 21;

const char* FLAT_VS = R"(in vec3 pos;
uniform mat4 mvp;
void main() { gl_Position = mvp * PLACE(vec4(pos, 1.0)); }
)";
const char* WIDE_FN = R"(in vec3 pos;
in vec3 other;
in vec2 corner;
uniform mat4 mvp;
uniform vec2 viewport;
uniform float width;
uniform float depthBias;
vec4 widePosition() {
    vec4 p = mvp * PLACE(vec4(pos, 1.0)), o = mvp * PLACE(vec4(other, 1.0));
    vec2 hv = 0.5 * viewport;
    vec2 sp = p.xy / p.w * hv, so = o.xy / o.w * hv;
    vec2 d = corner.x < 0.5 ? so - sp : sp - so;
    float l = length(d);
    vec2 t = l > 1e-6 ? d / l : vec2(1.0, 0.0);
    vec2 n = vec2(-t.y, t.x) * (0.5 * width), e = t * (0.5 * width);
    vec2 s = sp + (corner.x < 0.5 ? -e : e) + corner.y * n;
    return vec4(s / hv * p.w, p.z - depthBias * p.w, p.w);
}
)";
const char* WIDE_VS = R"(void main() { gl_Position = widePosition(); }
)";
const char* WIDE_ID_VS = R"(in float pid;
uniform float base;
flat out float id;
void main() {
    gl_Position = widePosition();
#ifdef INSTANCED
    float b = ibase;
#else
    float b = base;
#endif
    id = pid < 0.5 ? -1.0 : b + pid - 1.0;
}
)";
const char* FLAT_FS = R"(uniform vec4 color;
out vec4 frag;
void main() { frag = color; }
)";
const char* HATCH_FS = R"(uniform vec4 color;
uniform float step;
uniform float width;
out vec4 frag;
void main() {
    if (mod(gl_FragCoord.x + gl_FragCoord.y, step) >= width) discard;
    frag = color;
}
)";
const char* DASH_VS = R"(in vec3 pos;
uniform mat4 mvp;
uniform vec2 viewport;
noperspective out vec2 px;
flat out vec2 startPx;
void main() {
    vec4 p = mvp * vec4(pos, 1.0);
    gl_Position = p;
    vec2 s = (p.xy / p.w * 0.5 + 0.5) * viewport;
    px = s;
    startPx = s;
}
)";
const char* DASH_FS = R"(noperspective in vec2 px;
flat in vec2 startPx;
uniform vec4 color;
uniform vec2 dash;
out vec4 frag;
void main() {
    if (mod(length(px - startPx), dash.x + dash.y) > dash.x) discard;
    frag = color;
}
)";
const char* ID_VS = R"(in vec3 pos;
in float pid;
uniform mat4 mvp;
uniform float base;
flat out float id;
void main() {
    gl_Position = mvp * PLACE(vec4(pos, 1.0));
#ifdef INSTANCED
    float b = ibase;
#else
    float b = base;
#endif
    id = pid < 0.5 ? -1.0 : b + pid - 1.0;
}
)";
const char* ID_FS = R"(flat in float id;
out vec4 frag;
void main() {
    if (id < 0.0) discard;
    frag = vec4(mod(id, 256.0), mod(floor(id / 256.0), 256.0), floor(id / 65536.0), 255.0) / 255.0;
}
)";
const char* BG_VS = R"(out float t;
void main() {
    vec2 p = vec2((gl_VertexID & 1) * 4.0 - 1.0, (gl_VertexID & 2) * 2.0 - 1.0);
    t = p.y * 0.5 + 0.5;
    gl_Position = vec4(p, 0.999, 1.0);
}
)";
const char* BG_FS = R"(in float t;
uniform vec4 top;
uniform vec4 bottom;
out vec4 frag;
void main() { frag = mix(bottom, top, clamp(t, 0.0, 1.0)); }
)";

QVector4D rgba(const QColor& c, float a = 1.0f) { return QVector4D(float(c.redF()), float(c.greenF()), float(c.blueF()), a); }

QVector3D q(const Vec3& v) { return QVector3D(float(v.x()), float(v.y()), float(v.z())); }

QColor mix(const QColor& base, const QColor& over, double a) {
    return QColor::fromRgbF(base.redF() * (1 - a) + over.redF() * a, base.greenF() * (1 - a) + over.greenF() * a,
                            base.blueF() * (1 - a) + over.blueF() * a);
}

}

std::vector<DrawRun> drawRuns(const std::vector<std::pair<int, int>>& ranges, const std::function<int(size_t)>& styleOf) {
    std::vector<DrawRun> out;
    bool open = false;
    for (size_t i = 0; i < ranges.size(); ++i) {
        const int st = styleOf(i);
        if (st < 0) {
            open = false;
            continue;
        }
        const auto [first, count] = ranges[i];
        if (open && out.back().style == st && out.back().first + out.back().count == first) {
            out.back().count += count;
            continue;
        }
        out.push_back({first, count, st});
        open = true;
    }
    return out;
}

QVector4D idColor(uint32_t id) {
    return QVector4D(float(id & 0xFF) / 255.f, float((id >> 8) & 0xFF) / 255.f, float((id >> 16) & 0xFF) / 255.f, 1.f);
}

void GlRenderer::initialize(bool core33) {
    ready_ = false;
    initializeOpenGLFunctions();
    const QByteArray header = core33 ? "#version 330 core\n" : "#version 130\n";
    auto bindInstance = [](QOpenGLShaderProgram& prog) {
        const char* names[] = {"im0", "im1", "im2", "im3", "icolor", "ibase"};
        for (int i = 0; i < 6; ++i) prog.bindAttributeLocation(names[i], INST_LOC + i);
    };
    auto build = [&](QOpenGLShaderProgram& prog, const char* vs, const char* fs, bool normals, bool pid = false, bool inst = false) {
        const QByteArray head = header + (inst ? "#define INSTANCED\n" : "");
        prog.addShaderFromSourceCode(QOpenGLShader::Vertex, head + INSTANCE_IN + vs);
        prog.addShaderFromSourceCode(QOpenGLShader::Fragment, head + fs);
        prog.bindAttributeLocation("pos", 0);
        if (normals) prog.bindAttributeLocation("nrm", 1);
        if (pid) prog.bindAttributeLocation("pid", 2);
        if (inst) bindInstance(prog);
        const bool ok = prog.link();
        if (!ok) log::warn(("OpenGL: shader link failed: " + prog.log()).toStdString());
        return ok;
    };
    bool baseOk = build(meshProg_, MESH_VS, MESH_FS, true);
    baseOk = build(flatProg_, FLAT_VS, FLAT_FS, false) && baseOk;
    baseOk = build(bgProg_, BG_VS, BG_FS, false) && baseOk;
    baseOk = build(dashProg_, DASH_VS, DASH_FS, false) && baseOk;
    baseOk = build(idProg_, ID_VS, ID_FS, false, true) && baseOk;
    baseOk = build(hatchProg_, FLAT_VS, HATCH_FS, false) && baseOk;
    if (!baseOk) {
        log::warn("OpenGL: base shaders not linked — the 3D view is not drawn");
        return;
    }
    auto buildWide = [&](QOpenGLShaderProgram& prog, const char* vs, const char* fs, bool inst = false) {
        const QByteArray head = header + (inst ? "#define INSTANCED\n" : "");
        prog.addShaderFromSourceCode(QOpenGLShader::Vertex, head + INSTANCE_IN + WIDE_FN + vs);
        prog.addShaderFromSourceCode(QOpenGLShader::Fragment, head + fs);
        prog.bindAttributeLocation("pos", 0);
        prog.bindAttributeLocation("pid", 2);
        prog.bindAttributeLocation("other", 3);
        prog.bindAttributeLocation("corner", 4);
        if (inst) bindInstance(prog);
        const bool ok = prog.link();
        if (!ok) log::warn(("OpenGL: wide line shader link failed: " + prog.log()).toStdString());
        return ok;
    };
    wideOk_ = buildWide(wideProg_, WIDE_VS, FLAT_FS);
    wideOk_ = buildWide(wideIdProg_, WIDE_ID_VS, ID_FS) && wideOk_;
    instOk_ = false;
    const QOpenGLContext* ctx = QOpenGLContext::currentContext();
    const bool instExt = ctx && ctx->hasExtension("GL_ARB_instanced_arrays") && ctx->hasExtension("GL_ARB_draw_instanced");
    if (core33 || instExt) {
        instOk_ = build(meshInstProg_, MESH_VS, MESH_FS, true, false, true);
        instOk_ = build(idInstProg_, ID_VS, ID_FS, false, true, true) && instOk_;
        instOk_ = build(flatInstProg_, FLAT_VS, FLAT_FS, false, false, true) && instOk_;
        instOk_ = (!wideOk_ || buildWide(wideIdInstProg_, WIDE_ID_VS, ID_FS, true)) && instOk_;
    }
    texOk_ = textures_.initialize();
    if (texOk_) texOk_ = build(texProg_, TEX_VS, TEX_FS, true, true);
    if (texOk_ && instOk_) texInstOk_ = build(texInstProg_, TEX_VS, TEX_FS, true, true, true);
    log::info(std::string("OpenGL: textured — ") + (texOk_ ? "on" : "off"));
    while (glGetError() != GL_NO_ERROR) {}
    glLineWidth(3.0f);
    GLfloat lw = 0;
    glGetFloatv(GL_LINE_WIDTH, &lw);
    const bool lwError = glGetError() != GL_NO_ERROR;
    glLineWidth(1.0f);
    while (glGetError() != GL_NO_ERROR) {}
    log::info(QString("OpenGL: glLineWidth(3) → %1%2").arg(double(lw)).arg(lwError ? " (error)" : "").toStdString());
    (wideOk_ ? log::info : log::warn)(QString("OpenGL: shaders GLSL %1, wide edges — %2, instancing — %3")
                  .arg(core33 ? "3.30 core" : "1.30", wideOk_ ? "vertex shader quads" : "unavailable (1 px lines)",
                       instOk_ ? "on" : "off")
                  .toStdString());
    bgVao_.create();
    dynVao_.create();
    dynVbo_.create();
    dynVbo_.setUsagePattern(QOpenGLBuffer::StreamDraw);
    instVbo_.create();
    instVbo_.setUsagePattern(QOpenGLBuffer::StreamDraw);
    ready_ = true;
}

void GlRenderer::release() {
    gpu_.clear();
    idFbo_.reset();
    if (ready_) {
        textures_.release();
        texProg_.removeAllShaders();
        texInstProg_.removeAllShaders();
        instVbo_.destroy();
        meshInstProg_.removeAllShaders();
        idInstProg_.removeAllShaders();
        flatInstProg_.removeAllShaders();
        wideIdInstProg_.removeAllShaders();
        dynVbo_.destroy();
        dynVao_.destroy();
        bgVao_.destroy();
        meshProg_.removeAllShaders();
        flatProg_.removeAllShaders();
        bgProg_.removeAllShaders();
        dashProg_.removeAllShaders();
        idProg_.removeAllShaders();
        hatchProg_.removeAllShaders();
        wideProg_.removeAllShaders();
        wideIdProg_.removeAllShaders();
    }
    wideOk_ = false;
    instOk_ = false;
    texOk_ = texInstOk_ = false;
    ready_ = false;
}

int GlRenderer::gpuMeshCount() const {
    std::set<const GpuMesh*> meshes;
    for (const auto& g : gpu_) meshes.insert(g.mesh.get());
    return int(meshes.size());
}

void GlRenderer::uploadBodies(const std::vector<DrawBody>& bodies) {
    std::map<std::string, std::shared_ptr<GpuMesh>> prev, made;
    for (const auto& g : gpu_)
        if (g.mesh) prev.emplace(g.mesh->key, g.mesh);
    std::vector<GpuSlot> next;
    next.reserve(bodies.size());
    for (const auto& b : bodies) {
        const bool shared = instancing_ && b.local && !b.meshKey.empty();
        const std::string& key = shared ? b.meshKey : b.key;
        GpuSlot slot;
        slot.placed = shared;
        if (shared) slot.model = b.model;
        if (auto it = made.find(key); it != made.end()) slot.mesh = it->second;
        else if (auto pt = prev.find(key); pt != prev.end()) slot.mesh = made[key] = pt->second;
        else slot.mesh = made[key] = buildMesh(shared ? *b.local : b.mesh, key);
        next.push_back(std::move(slot));
    }
    gpu_ = std::move(next);
}

std::shared_ptr<GlRenderer::GpuMesh> GlRenderer::buildMesh(const exchange::BodyMesh& m, const std::string& key) {
    {
        auto g = std::make_shared<GpuMesh>();
        g->key = key;
        const size_t nv = m.positions.size() / 3;
        std::vector<float> pid(nv, 0.f);
        for (size_t fi = 0; fi < m.faceRanges.size(); ++fi) {
            if (m.faceRanges[fi].name.empty()) continue;
            const size_t t0 = size_t(m.faceRanges[fi].firstTriangle) * 3, t1 = t0 + size_t(m.faceRanges[fi].count) * 3;
            for (size_t t = t0; t < t1 && t < m.triangles.size(); ++t)
                if (m.triangles[t] < nv) pid[m.triangles[t]] = float(fi + 1);
        }
        std::vector<float> v;
        v.reserve(nv * 7);
        for (size_t i = 0; i < nv; ++i) {
            for (int k = 0; k < 3; ++k) v.push_back(m.positions[3 * i + k]);
            for (int k = 0; k < 3; ++k) v.push_back(i * 3 + k < m.normals.size() ? m.normals[3 * i + k] : 0.f);
            v.push_back(pid[i]);
        }
        g->vao.create();
        g->vao.bind();
        g->vbo.create();
        g->vbo.bind();
        g->vbo.allocate(v.data(), int(v.size() * sizeof(float)));
        g->ibo.create();
        g->ibo.bind();
        g->ibo.allocate(m.triangles.data(), int(m.triangles.size() * sizeof(uint32_t)));
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), nullptr);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 7 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));
        g->vao.release();
        g->indexCount = int(m.triangles.size());
        for (const auto& fr : m.faceRanges) g->faceRanges.push_back({int(fr.firstTriangle * 3), int(fr.count * 3)});
        std::vector<float> e;
        for (size_t ei = 0; ei < m.edges.size(); ++ei) {
            const auto& edge = m.edges[ei];
            const float id = edge.name.empty() ? 0.f : float(ei + 1);
            const int first = int(e.size() / 4);
            for (const auto& pl : edge.polylines)
                for (size_t i = 0; i + 5 < pl.size(); i += 3)
                    for (int j = 0; j < 2; ++j) {
                        for (int k = 0; k < 3; ++k) e.push_back(pl[i + 3 * j + k]);
                        e.push_back(id);
                    }
            g->edgeRanges.push_back({first, int(e.size() / 4) - first});
        }
        g->edgeVertexCount = int(e.size() / 4);
        std::vector<float> wv;
        wv.reserve(size_t(g->edgeVertexCount) * 3 * WIDE_FLOATS);
        for (size_t i = 0; i + 1 < size_t(g->edgeVertexCount); i += 2) {
            const float* a = &e[4 * i];
            const float* b = &e[4 * (i + 1)];
            auto vert = [&](const float* p, const float* o, float atEnd, float side) {
                wv.insert(wv.end(), {p[0], p[1], p[2], o[0], o[1], o[2], atEnd, side, p[3]});
            };
            vert(a, b, 0, 1), vert(a, b, 0, -1), vert(b, a, 1, 1);
            vert(a, b, 0, -1), vert(b, a, 1, -1), vert(b, a, 1, 1);
        }

        g->edgeVao.create();
        g->edgeVao.bind();
        g->edgeVbo.create();
        g->edgeVbo.bind();
        g->edgeVbo.allocate(e.data(), int(e.size() * sizeof(float)));
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 4 * sizeof(float), nullptr);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
        g->edgeVao.release();
        g->wideVao.create();
        g->wideVao.bind();
        g->wideVbo.create();
        g->wideVbo.bind();
        g->wideVbo.allocate(wv.data(), int(wv.size() * sizeof(float)));
        const int stride = WIDE_FLOATS * sizeof(float);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(3 * sizeof(float)));
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(6 * sizeof(float)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*>(8 * sizeof(float)));
        g->wideVao.release();
        return g;
    }
}

uint32_t GlRenderer::pickId(const PickTarget& t) {
    pickTable_.push_back(t);
    return static_cast<uint32_t>(pickTable_.size());
}

uint32_t GlRenderer::pickBlock(const std::vector<PickTarget>& targets) {
    const auto first = static_cast<uint32_t>(pickTable_.size() + 1);
    pickTable_.insert(pickTable_.end(), targets.begin(), targets.end());
    return first;
}

void GlRenderer::drawElements(GLenum mode, int first, int count) {
    ++draws_;
    glDrawElements(mode, count, GL_UNSIGNED_INT, reinterpret_cast<void*>(size_t(first) * sizeof(uint32_t)));
}

void GlRenderer::drawArrays(GLenum mode, int first, int count) {
    ++draws_;
    glDrawArrays(mode, first, count);
}

void GlRenderer::drawElementsInstanced(GLenum mode, int first, int count, int instances) {
    ++draws_;
    glDrawElementsInstanced(mode, count, GL_UNSIGNED_INT, reinterpret_cast<void*>(size_t(first) * sizeof(uint32_t)), instances);
}

void GlRenderer::drawArraysInstanced(GLenum mode, int first, int count, int instances) {
    ++draws_;
    glDrawArraysInstanced(mode, first, count, instances);
}

void GlRenderer::drawBackground() {
    glDisable(GL_DEPTH_TEST);
    bgProg_.bind();
    bgProg_.setUniformValue("top", rgba(COLOR_BG_TOP.color));
    bgProg_.setUniformValue("bottom", rgba(COLOR_BG_BOTTOM.color));
    bgVao_.bind();
    drawArrays(GL_TRIANGLES, 0, 3);
    bgVao_.release();
    glEnable(GL_DEPTH_TEST);
}

void GlRenderer::drawRegions(const RenderScene& s, bool idPass) {
    if (s.regions.empty()) return;
    flatProg_.bind();
    flatProg_.setUniformValue("mvp", s.camera.viewProjection());
    dynVao_.bind();
    dynVbo_.bind();
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    if (idPass && s.regionsOnTop) glDisable(GL_DEPTH_TEST);
    glEnable(GL_POLYGON_OFFSET_FILL);
    if (idPass && !s.regionsOnTop) glPolygonOffset(1.0f, 1.0f);
    else glPolygonOffset(-1.0f, -2.0f);
    if (!idPass) glDepthMask(GL_FALSE);
    for (const auto& r : s.regions) {
        const PickTarget t{PickTarget::Kind::Region, r.sketch, r.regionId};
        QVector4D color;
        if (idPass) color = idColor(pickId(t));
        else if (s.emphasized(t)) color = rgba(COLOR_LIST_HOVER.color, float(LIST_HOVER_ALPHA));
        else if (s.selection.count(t)) color = rgba(COLOR_SELECTED.color, float(FACE_SELECTED_ALPHA));
        else if (s.hovered(t)) color = rgba(COLOR_HOVER.color, float(REGION_HOVER_ALPHA));
        else continue;
        std::vector<float> buf;
        buf.reserve(r.triangles.size() * 3);
        for (const auto& v : r.triangles) buf.insert(buf.end(), {v.x(), v.y(), v.z()});
        flatProg_.setUniformValue("color", color);
        dynVbo_.allocate(buf.data(), int(buf.size() * sizeof(float)));
        drawArrays(GL_TRIANGLES, 0, int(r.triangles.size()));
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_DEPTH_TEST);
    dynVao_.release();
}

void GlRenderer::drawPlanes(const RenderScene& s, bool idPass) {
    if (!s.planesVisible) return;
    flatProg_.bind();
    flatProg_.setUniformValue("mvp", s.camera.viewProjection());
    dynVao_.bind();
    dynVbo_.bind();
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    for (const auto& pd : s.planes) {
        if (!s.planeShown(pd.id)) continue;
        const auto& pl = pd.frame;
        const QVector3D x = q(pl.x) * float(s.planeHalf), y = q(pl.y) * float(s.planeHalf);
        const QVector3D c[4] = {pd.center - x - y, pd.center + x - y, pd.center + x + y, pd.center - x + y};
        float quad[18];
        const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int i = 0; i < 6; ++i)
            for (int k = 0; k < 3; ++k) quad[3 * i + k] = c[order[i]][k];
        float border[24];
        for (int i = 0; i < 4; ++i) {
            for (int k = 0; k < 3; ++k) border[6 * i + k] = c[i][k];
            for (int k = 0; k < 3; ++k) border[6 * i + 3 + k] = c[(i + 1) % 4][k];
        }
        const PickTarget t{PickTarget::Kind::Plane, {}, pd.id};
        QVector4D fill = rgba(COLOR_PLANE_FILL.color, float(PLANE_FILL_OPACITY));
        QVector4D line = rgba(COLOR_PLANE_BORDER.color);
        if (s.emphasized(t)) fill = rgba(COLOR_LIST_HOVER.color, float(LIST_HOVER_ALPHA)), line = rgba(COLOR_LIST_HOVER.color);
        else if (s.selection.count(t)) fill = rgba(COLOR_SELECTED.color, float(FACE_SELECTED_ALPHA)), line = rgba(COLOR_SELECTED.color);
        else if (s.hovered(t)) fill = rgba(COLOR_HOVER.color, float(FACE_HOVER_ALPHA)), line = rgba(COLOR_HOVER.color);
        if (idPass) fill = line = idColor(pickId(t));
        const bool overBodies = !idPass && s.hoverSet && s.hoverSet->count(t);
        if (overBodies) glDisable(GL_DEPTH_TEST);
        glDepthMask(idPass && s.bodies.empty() ? GL_TRUE : GL_FALSE);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);
        flatProg_.setUniformValue("color", fill);
        dynVbo_.allocate(quad, sizeof quad);
        drawArrays(GL_TRIANGLES, 0, 6);
        glDisable(GL_POLYGON_OFFSET_FILL);
        glDepthMask(GL_TRUE);
        flatProg_.setUniformValue("color", line);
        dynVbo_.allocate(border, sizeof border);
        drawArrays(GL_LINES, 0, 8);
        if (overBodies) glEnable(GL_DEPTH_TEST);
    }
    dynVao_.release();
}

std::vector<InstanceGroup> instanceGroups(size_t n, const std::function<std::string(size_t)>& keyOf) {
    std::vector<InstanceGroup> out;
    std::string cur;
    for (size_t i = 0; i < n; ++i) {
        std::string k = keyOf(i);
        if (!k.empty() && !out.empty() && k == cur) {
            ++out.back().count;
            continue;
        }
        out.push_back({i, 1});
        cur = std::move(k);
    }
    return out;
}

QMatrix4x4 GlRenderer::mvpOf(const RenderScene& s, size_t bi) const {
    return gpu_[bi].placed ? s.camera.viewProjection() * gpu_[bi].model : s.camera.viewProjection();
}

namespace {
bool bodyHighlighted(const RenderScene& s, const std::string& body) {
    using K = PickTarget::Kind;
    auto touches = [&](const std::set<PickTarget>& set) {
        for (const K k : {K::Face, K::Edge})
            if (auto it = set.lower_bound(PickTarget{k, body, {}}); it != set.end() && it->kind == k && it->body == body) return true;
        return false;
    };
    if ((s.hover.kind == K::Face || s.hover.kind == K::Edge) && s.hover.body == body) return true;
    return touches(s.selection) || (s.hoverSet && touches(*s.hoverSet));
}
}

std::string GlRenderer::instanceKey(const RenderScene& s, size_t bi, bool idPass) const {
    if (!instOk_ || !gpu_[bi].placed) return {};
    const DrawBody& b = s.bodies[bi];
    const StyleLayout L = styleLayout(s.style);
    if (!b.pickable || b.pickAs || b.alpha < 1.0f || !L.drawFaces || L.edgesOverFacesInId) return {};
    if (!idPass && (s.analysis != ViewAnalysis::None || bodyHighlighted(s, b.mesh.bodyId))) return {};
    if (!idPass && L.textures && b.looks) {
        if (!texturedBody(s, bi) || !texInstOk_ || textures_.transparent(bi)) return {};
        return gpu_[bi].mesh->key + "|tex|" + (b.edgeColor ? b.edgeColor->name(QColor::HexArgb).toStdString() : std::string());
    }
    std::string k = gpu_[bi].mesh->key;
    if (!idPass) {
        k += "|" + (b.edgeColor ? b.edgeColor->name(QColor::HexArgb).toStdString() : std::string());
        for (const auto& [name, c] : b.faceColors) k += "|" + name + "=" + c.name(QColor::HexArgb).toStdString();
    }
    return k;
}

bool GlRenderer::texturedBody(const RenderScene& s, size_t bi) const {
    if (!texOk_ || !styleLayout(s.style).textures || bi >= s.bodies.size()) return false;
    const DrawBody& b = s.bodies[bi];
    return b.pickable && !b.pickAs && textures_.faceBase(bi) >= 0;
}

void GlRenderer::setInstanceArrays(bool on) {
    for (int i = 0; i < 6; ++i) {
        const GLuint loc = GLuint(INST_LOC + i);
        if (!on) {
            glVertexAttribDivisor(loc, 0);
            glDisableVertexAttribArray(loc);
            continue;
        }
        instVbo_.bind();
        const int size = i < 5 ? 4 : 1;
        glEnableVertexAttribArray(loc);
        glVertexAttribPointer(loc, size, GL_FLOAT, GL_FALSE, INST_FLOATS * sizeof(float), reinterpret_cast<void*>(size_t(4 * i) * sizeof(float)));
        glVertexAttribDivisor(loc, 1);
    }
}

void GlRenderer::drawInstanced(const RenderScene& s, const InstanceGroup& gr, bool idPass) {
    const StyleLayout L = styleLayout(s.style);
    const DrawBody& b0 = s.bodies[gr.first];
    GpuMesh& g = *gpu_[gr.first].mesh;
    const QMatrix4x4 vp = s.camera.viewProjection();
    const int n = int(gr.count);
    std::vector<float> data;
    data.reserve(gr.count * INST_FLOATS);
    for (size_t i = gr.first; i < gr.first + gr.count; ++i) {
        const DrawBody& b = s.bodies[i];
        const float* M = gpu_[i].model.constData();
        data.insert(data.end(), M, M + 16);
        QVector4D c = rgba(L.shadedFaces ? b.color : COLOR_HLR_FACE.color, b.alpha);
        if (!idPass && texturedBody(s, i)) c = QVector4D(float(textures_.faceBase(i)), 0, 0, b.alpha);
        data.insert(data.end(), {c.x(), c.y(), c.z(), c.w()});
        float base = 0;
        if (idPass) {
            std::vector<PickTarget> targets;
            targets.reserve(b.mesh.faceRanges.size());
            for (const auto& fr : b.mesh.faceRanges) targets.push_back(PickTarget{PickTarget::Kind::Face, b.mesh.bodyId, fr.name});
            base = float(pickBlock(targets));
        }
        data.push_back(base);
    }
    instVbo_.bind();
    instVbo_.allocate(data.data(), int(data.size() * sizeof(float)));
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 1.0f);
    g.vao.bind();
    setInstanceArrays(true);
    if (idPass) {
        idInstProg_.bind();
        idInstProg_.setUniformValue("mvp", vp);
        drawElementsInstanced(GL_TRIANGLES, 0, g.indexCount, n);
    } else if (texturedBody(s, gr.first)) {
        texInstProg_.bind();
        textures_.bind(texInstProg_);
        texInstProg_.setUniformValue("mvp", vp);
        texInstProg_.setUniformValue("viewDir", s.camera.direction);
        texInstProg_.setUniformValue("tint", QVector4D(0, 0, 0, 0));
        drawElementsInstanced(GL_TRIANGLES, 0, g.indexCount, n);
        textures_.unbind();
    } else {
        meshInstProg_.bind();
        meshInstProg_.setUniformValue("mvp", vp);
        meshInstProg_.setUniformValue("viewDir", s.camera.direction);
        meshInstProg_.setUniformValue("ambient", !L.shadedFaces ? 1.0f : float(AMBIENT));
        meshInstProg_.setUniformValue("mode", 0);
        meshInstProg_.setUniformValue("highlight", 0.0f);
        std::vector<QColor> overrides;
        auto styleOf = [&](size_t fi) -> int {
            if (!L.shadedFaces) return 0;
            const auto fc = b0.faceColors.find(b0.mesh.faceRanges[fi].name);
            if (fc == b0.faceColors.end()) return 0;
            const auto it = std::find(overrides.begin(), overrides.end(), fc->second);
            if (it != overrides.end()) return 1 + int(it - overrides.begin());
            overrides.push_back(fc->second);
            return int(overrides.size());
        };
        const size_t nf = std::min(g.faceRanges.size(), b0.mesh.faceRanges.size());
        const std::vector<std::pair<int, int>> ranges(g.faceRanges.begin(), g.faceRanges.begin() + long(nf));
        for (const DrawRun& run : drawRuns(ranges, styleOf)) {
            meshInstProg_.setUniformValue("instColor", run.style == 0 ? 1.0f : 0.0f);
            if (run.style > 0) meshInstProg_.setUniformValue("color", rgba(overrides[size_t(run.style - 1)], b0.alpha));
            drawElementsInstanced(GL_TRIANGLES, run.first, run.count, n);
        }
    }
    setInstanceArrays(false);
    g.vao.release();
    glDisable(GL_POLYGON_OFFSET_FILL);
    if (idPass) {
        for (size_t i = gr.first; i < gr.first + gr.count; ++i) {
            const DrawBody& b = s.bodies[i];
            std::vector<PickTarget> targets;
            targets.reserve(b.mesh.edges.size());
            for (const auto& e : b.mesh.edges) targets.push_back({PickTarget::Kind::Edge, b.mesh.bodyId, e.name});
            data[(i - gr.first) * INST_FLOATS + INST_FLOATS - 1] = float(pickBlock(targets));
        }
        instVbo_.bind();
        instVbo_.allocate(data.data(), int(data.size() * sizeof(float)));
        if (wideOk_) {
            g.wideVao.bind();
            setInstanceArrays(true);
            wideIdInstProg_.bind();
            setWideUniforms(wideIdInstProg_, vp);
            wideIdInstProg_.setUniformValue("width", float(EDGE_ID_WIDTH_PX) * s.pixelRatio);
            drawArraysInstanced(GL_TRIANGLES, 0, g.edgeVertexCount * 3, n);
            setInstanceArrays(false);
            g.wideVao.release();
        } else {
            g.edgeVao.bind();
            setInstanceArrays(true);
            idInstProg_.bind();
            idInstProg_.setUniformValue("mvp", vp);
            drawArraysInstanced(GL_LINES, 0, g.edgeVertexCount, n);
            setInstanceArrays(false);
            g.edgeVao.release();
        }
    } else if (L.visibleEdges) {
        flatInstProg_.bind();
        flatInstProg_.setUniformValue("mvp", vp);
        flatInstProg_.setUniformValue("color", b0.edgeColor ? rgba(*b0.edgeColor) : rgba(COLOR_EDGE.color));
        glLineWidth(float(EDGE_WIDTH_PX) * s.pixelRatio);
        g.edgeVao.bind();
        setInstanceArrays(true);
        drawArraysInstanced(GL_LINES, 0, g.edgeVertexCount, n);
        setInstanceArrays(false);
        g.edgeVao.release();
        glLineWidth(1.0f);
    }
}

void GlRenderer::drawBodies(const RenderScene& s, bool idPass) {
    const StyleLayout L = styleLayout(s.style);
    const bool deferEdges = L.edgesOverFacesInId;
    if (idPass) glEnable(GL_STENCIL_TEST);
    for (int pass = 0; pass < 2; ++pass) {
        if (idPass && pass == 0) {
            glStencilFunc(GL_ALWAYS, 1, 0xFF);
            glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
        } else if (idPass) {
            glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
            glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        }
        const size_t nb = std::min(s.bodies.size(), gpu_.size());
        for (const InstanceGroup& gr : instanceGroups(nb, [&](size_t bi) { return instanceKey(s, bi, idPass); })) {
            if (gr.count > 1) {
                if (pass == 0) drawInstanced(s, gr, idPass);
                continue;
            }
            const size_t bi = gr.first;
            const DrawBody& b = s.bodies[bi];
            const bool transparent = b.alpha < 1.0f || (!idPass && texturedBody(s, bi) && textures_.transparent(bi));
            if ((pass == 1) != transparent) continue;
            if (idPass && !b.pickable && !b.pickAs) continue;
            GpuMesh& g = *gpu_[bi].mesh;
            const QMatrix4x4 mvp = mvpOf(s, bi);
            const bool styled = b.pickable;
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(1.0f, 1.0f);
            if (transparent && !idPass) glDepthMask(GL_FALSE);
            g.vao.bind();
            if (idPass) {
                std::vector<PickTarget> targets;
                targets.reserve(b.mesh.faceRanges.size());
                for (const auto& fr : b.mesh.faceRanges) targets.push_back(b.pickAs ? *b.pickAs : PickTarget{PickTarget::Kind::Face, b.mesh.bodyId, fr.name});
                idProg_.bind();
                idProg_.setUniformValue("mvp", mvp);
                idProg_.setUniformValue("base", float(pickBlock(targets)));
                drawElements(GL_TRIANGLES, 0, g.indexCount);
            } else if (texturedBody(s, bi)) {
                texProg_.bind();
                textures_.bind(texProg_);
                texProg_.setUniformValue("mvp", mvp);
                texProg_.setUniformValue("model", gpu_[bi].model);
                texProg_.setUniformValue("viewDir", s.camera.direction);
                texProg_.setUniformValue("faceBase", float(textures_.faceBase(bi)));
                texProg_.setUniformValue("alphaMul", b.alpha);
                QMatrix4x4 toPart;
                if (!gpu_[bi].placed) {
                    const appearance::BodyLook& bl = b.looks->bodies[size_t(b.look)];
                    toPart = QMatrix4x4(float(bl.linear(0, 0)), float(bl.linear(0, 1)), float(bl.linear(0, 2)), float(bl.shift.x()),
                                        float(bl.linear(1, 0)), float(bl.linear(1, 1)), float(bl.linear(1, 2)), float(bl.shift.y()),
                                        float(bl.linear(2, 0)), float(bl.linear(2, 1)), float(bl.linear(2, 2)), float(bl.shift.z()),
                                        0, 0, 0, 1);
                }
                texProg_.setUniformValue("toPart", toPart);
                std::vector<QVector4D> tints;
                auto styleOf = [&](size_t fi) -> int {
                    const PickTarget t{PickTarget::Kind::Face, b.mesh.bodyId, b.mesh.faceRanges[fi].name};
                    const bool sel = s.selection.count(t) > 0, hov = s.hovered(t), emph = s.emphasized(t);
                    const QVector4D tint = emph  ? rgba(COLOR_LIST_HOVER.color, float(LIST_HOVER_ALPHA))
                                           : sel ? rgba(COLOR_SELECTED.color, float(FACE_SELECTED_ALPHA))
                                           : hov ? rgba(COLOR_HOVER.color, float(FACE_HOVER_ALPHA))
                                                 : QVector4D(0, 0, 0, 0);
                    const auto it = std::find(tints.begin(), tints.end(), tint);
                    if (it != tints.end()) return int(it - tints.begin());
                    tints.push_back(tint);
                    return int(tints.size() - 1);
                };
                const size_t nf = std::min(g.faceRanges.size(), b.mesh.faceRanges.size());
                const std::vector<std::pair<int, int>> ranges(g.faceRanges.begin(), g.faceRanges.begin() + long(nf));
                for (const DrawRun& run : drawRuns(ranges, styleOf)) {
                    texProg_.setUniformValue("tint", tints[size_t(run.style)]);
                    drawElements(GL_TRIANGLES, run.first, run.count);
                }
                textures_.unbind();
            } else {
                meshProg_.bind();
                meshProg_.setUniformValue("mvp", mvp);
                meshProg_.setUniformValue("model", gpu_[bi].model);
                meshProg_.setUniformValue("viewDir", s.camera.direction);
                meshProg_.setUniformValue("ambient", styled && !L.shadedFaces ? 1.0f : float(AMBIENT));
                const bool analysed = s.analysis != ViewAnalysis::None && styled && L.drawFaces && !transparent &&
                                      (!s.analysisBodies || s.analysisBodies->empty() || s.analysisBodies->count(b.mesh.bodyId));
                meshProg_.setUniformValue("mode", analysed ? int(s.analysis) : 0);
                if (analysed) {
                    auto v3 = [](const QColor& c) { return QVector3D(float(c.redF()), float(c.greenF()), float(c.blueF())); };
                    meshProg_.setUniformValue("pull", s.pull.normalized());
                    meshProg_.setUniformValue("draftSin", float(std::sin(ANALYSIS_DRAFT_DEG * std::numbers::pi / 180)));
                    meshProg_.setUniformValue("curvRef", float(ANALYSIS_CURV_REF_MM));
                    meshProg_.setUniformValue("stripes", float(ANALYSIS_ZEBRA_STRIPES));
                    meshProg_.setUniformValue("cPos", v3(ANALYSIS_POSITIVE));
                    meshProg_.setUniformValue("cNeg", v3(ANALYSIS_NEGATIVE));
                    meshProg_.setUniformValue("cMid", v3(ANALYSIS_NEUTRAL));
                    meshProg_.setUniformValue("cFlat", v3(ANALYSIS_FLAT));
                    meshProg_.setUniformValue("cConvex", v3(ANALYSIS_CONVEX));
                    meshProg_.setUniformValue("cConcave", v3(ANALYSIS_CONCAVE));
                    meshProg_.setUniformValue("cLight", v3(ANALYSIS_ZEBRA_LIGHT));
                    meshProg_.setUniformValue("cDark", v3(ANALYSIS_ZEBRA_DARK));
                }
                struct FaceStyle {
                    QVector4D color;
                    bool noDepth = false;
                    float highlight = 0;
                    bool operator==(const FaceStyle& o) const {
                        return color == o.color && noDepth == o.noDepth && highlight == o.highlight;
                    }
                };
                std::vector<FaceStyle> styles;
                auto styleOf = [&](size_t fi) -> int {
                    const auto& fr = b.mesh.faceRanges[fi];
                    const PickTarget t{PickTarget::Kind::Face, b.mesh.bodyId, fr.name};
                    const bool sel = b.pickAs ? s.selection.count(*b.pickAs) > 0 : b.pickable && s.selection.count(t);
                    const bool hov = b.pickAs ? s.hovered(*b.pickAs) : b.pickable && s.hovered(t);
                    const bool emph = b.pickAs ? s.emphasized(*b.pickAs) : b.pickable && s.emphasized(t);
                    QColor base = b.color;
                    if (styled && !L.shadedFaces) base = COLOR_HLR_FACE.color;
                    else if (styled && L.textures && b.looks && b.look >= 0 && size_t(b.look) < b.looks->bodies.size()) {
                        const auto& c = b.looks->bodies[size_t(b.look)].faceAppearance(fr.name).baseColor;
                        base = QColor(c[0], c[1], c[2]);
                    } else if (const auto fc = b.faceColors.find(fr.name); fc != b.faceColors.end()) base = fc->second;
                    FaceStyle st{rgba(base, b.alpha)};
                    if (styled && !L.drawFaces) {
                        if (!sel && !hov) return -1;
                        st.color = emph  ? rgba(COLOR_LIST_HOVER.color, float(LIST_HOVER_ALPHA))
                                   : sel ? rgba(COLOR_SELECTED.color, float(FACE_SELECTED_ALPHA))
                                         : rgba(COLOR_HOVER.color, float(FACE_HOVER_ALPHA));
                        st.noDepth = true;
                    } else if (analysed && (emph || sel || hov)) {
                        st.color = rgba(emph ? COLOR_LIST_HOVER.color : sel ? COLOR_SELECTED.color : COLOR_HOVER.color, b.alpha);
                        st.highlight = float(emph ? LIST_HOVER_ALPHA : sel ? FACE_SELECTED_ALPHA : FACE_HOVER_ALPHA);
                    } else if (emph) st.color = rgba(mix(base, COLOR_LIST_HOVER.color, LIST_HOVER_ALPHA), b.alpha);
                    else if (sel) st.color = rgba(mix(base, COLOR_SELECTED.color, FACE_SELECTED_ALPHA), b.alpha);
                    else if (hov) st.color = rgba(mix(base, COLOR_HOVER.color, FACE_HOVER_ALPHA), b.alpha);
                    const auto it = std::find(styles.begin(), styles.end(), st);
                    if (it != styles.end()) return int(it - styles.begin());
                    styles.push_back(st);
                    return int(styles.size() - 1);
                };
                const size_t nf = std::min(g.faceRanges.size(), b.mesh.faceRanges.size());
                const std::vector<std::pair<int, int>> ranges(g.faceRanges.begin(), g.faceRanges.begin() + long(nf));
                for (const DrawRun& run : drawRuns(ranges, styleOf)) {
                    const FaceStyle& st = styles[size_t(run.style)];
                    if (st.noDepth) glDepthMask(GL_FALSE);
                    meshProg_.setUniformValue("color", st.color);
                    meshProg_.setUniformValue("highlight", st.highlight);
                    drawElements(GL_TRIANGLES, run.first, run.count);
                }
            }
            g.vao.release();
            glDisable(GL_POLYGON_OFFSET_FILL);
            glDepthMask(GL_TRUE);
            if (!(deferEdges && styled)) drawBodyEdges(s, bi, idPass);
        }
    }
    if (idPass) glDisable(GL_STENCIL_TEST);
    if (idPass) {
        glDisable(GL_DEPTH_TEST);
        for (size_t bi = 0; bi < s.bodies.size() && bi < gpu_.size(); ++bi) {
            const DrawBody& b = s.bodies[bi];
            if (!b.pickFaces || b.pickable || b.pickAs) continue;
            GpuMesh& g = *gpu_[bi].mesh;
            g.vao.bind();
            std::vector<PickTarget> targets;
            targets.reserve(b.mesh.faceRanges.size());
            for (const auto& fr : b.mesh.faceRanges) targets.push_back(PickTarget{PickTarget::Kind::Face, b.mesh.bodyId, fr.name});
            idProg_.bind();
            idProg_.setUniformValue("mvp", mvpOf(s, bi));
            idProg_.setUniformValue("base", float(pickBlock(targets)));
            drawElements(GL_TRIANGLES, 0, g.indexCount);
            g.vao.release();
        }
        glEnable(GL_DEPTH_TEST);
    }
    if (deferEdges) {
        glDisable(GL_DEPTH_TEST);
        for (size_t bi = 0; bi < s.bodies.size() && bi < gpu_.size(); ++bi)
            if (s.bodies[bi].pickable) drawBodyEdges(s, bi, idPass);
        glEnable(GL_DEPTH_TEST);
    }
}

void GlRenderer::drawBodyEdges(const RenderScene& s, size_t bi, bool idPass) {
    const DrawBody& b = s.bodies[bi];
    GpuMesh& g = *gpu_[bi].mesh;
    const QMatrix4x4 mvp = mvpOf(s, bi);
    const StyleLayout L = styleLayout(s.style);
    const bool transparent = b.alpha < 1.0f;
    g.edgeVao.bind();
    if (idPass) {
        std::vector<PickTarget> targets;
        targets.reserve(b.mesh.edges.size());
        for (const auto& e : b.mesh.edges) targets.push_back({PickTarget::Kind::Edge, b.mesh.bodyId, e.name});
        const uint32_t base = pickBlock(targets);
        if (wideOk_) {
            g.edgeVao.release();
            wideIdProg_.bind();
            setWideUniforms(wideIdProg_, mvp);
            wideIdProg_.setUniformValue("width", float(EDGE_ID_WIDTH_PX) * s.pixelRatio);
            wideIdProg_.setUniformValue("base", float(base));
            g.wideVao.bind();
            drawArrays(GL_TRIANGLES, 0, g.edgeVertexCount * 3);
            g.wideVao.release();
            return;
        }
        idProg_.bind();
        idProg_.setUniformValue("mvp", mvp);
        idProg_.setUniformValue("base", float(base));
        drawArrays(GL_LINES, 0, g.edgeVertexCount);
        g.edgeVao.release();
        return;
    }
    flatProg_.bind();
    flatProg_.setUniformValue("mvp", mvp);
    auto styleOf = [&](size_t ei) -> int {
        const PickTarget t{PickTarget::Kind::Edge, b.mesh.bodyId, b.mesh.edges[ei].name};
        if (b.pickable && s.emphasized(t)) return 3;
        if (b.pickable && s.selection.count(t)) return 1;
        if (b.pickable && s.hovered(t)) return 2;
        if (b.pickable && !L.visibleEdges) return -1;
        return 0;
    };
    const QVector4D plain = b.edgeColor ? rgba(*b.edgeColor) : transparent ? rgba(b.color) : rgba(COLOR_EDGE.color);
    const QVector4D colors[4] = {plain, rgba(COLOR_SELECTED.color), rgba(COLOR_HOVER.color), rgba(COLOR_LIST_HOVER.color)};
    const float widths[4] = {float(EDGE_WIDTH_PX), float(EDGE_SELECTED_WIDTH_PX), float(EDGE_HOVER_WIDTH_PX), float(EDGE_SELECTED_WIDTH_PX)};
    for (const DrawRun& run : drawRuns(g.edgeRanges, styleOf)) {
        const float w = widths[run.style] * s.pixelRatio;
        if (run.style == 0 || widths[run.style] <= 1.5f || !wideOk_) {
            flatProg_.bind();
            flatProg_.setUniformValue("color", colors[run.style]);
            glLineWidth(w);
            g.edgeVao.bind();
            drawArrays(GL_LINES, run.first, run.count);
            continue;
        }
        wideProg_.bind();
        setWideUniforms(wideProg_, mvp);
        wideProg_.setUniformValue("width", w);
        wideProg_.setUniformValue("depthBias", WIDE_EDGE_DEPTH_BIAS);
        wideProg_.setUniformValue("color", colors[run.style]);
        g.wideVao.bind();
        drawArrays(GL_TRIANGLES, run.first * 3, run.count * 3);
    }
    glLineWidth(1.0f);
    g.wideVao.release();
    g.edgeVao.release();
}

void GlRenderer::setWideUniforms(QOpenGLShaderProgram& prog, const QMatrix4x4& mvp) {
    GLint vp[4] = {0, 0, 1, 1};
    glGetIntegerv(GL_VIEWPORT, vp);
    prog.setUniformValue("mvp", mvp);
    prog.setUniformValue("viewport", QVector2D(float(std::max(1, vp[2])), float(std::max(1, vp[3]))));
}

void GlRenderer::drawHiddenEdges(const RenderScene& s, const QSize& sz) {
    glDepthFunc(GL_GREATER);
    glDepthMask(GL_FALSE);
    dashProg_.bind();
    dashProg_.setUniformValue("mvp", s.camera.viewProjection());
    dashProg_.setUniformValue("viewport", QVector2D(float(sz.width()), float(sz.height())));
    dashProg_.setUniformValue("dash", QVector2D(HIDDEN_DASH_ON_PX, HIDDEN_DASH_OFF_PX) * s.pixelRatio);
    dashProg_.setUniformValue("color", rgba(COLOR_EDGE_HIDDEN.color));
    glLineWidth(1.0f);
    for (size_t bi = 0; bi < s.bodies.size() && bi < gpu_.size(); ++bi) {
        if (!s.bodies[bi].pickable) continue;
        GpuMesh& g = *gpu_[bi].mesh;
        dashProg_.setUniformValue("mvp", mvpOf(s, bi));
        g.edgeVao.bind();
        drawArrays(GL_LINES, 0, g.edgeVertexCount);
        g.edgeVao.release();
    }
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
}

IdFrame GlRenderer::renderIdPass(const RenderScene& s, const QSize& sz) {
    if (!idFbo_ || idFbo_->size() != sz) {
        QOpenGLFramebufferObjectFormat f;
        f.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
        idFbo_ = std::make_unique<QOpenGLFramebufferObject>(sz, f);
    }
    idFbo_->bind();
    glViewport(0, 0, sz.width(), sz.height());
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    pickTable_.clear();
    drawPlanes(s, true);
    drawBodies(s, true);
    drawRegions(s, true);
    IdFrame out;
    out.depth.assign(size_t(sz.width()) * sz.height(), 1.0f);
    glReadPixels(0, 0, sz.width(), sz.height(), GL_DEPTH_COMPONENT, GL_FLOAT, out.depth.data());
    out.image = idFbo_->toImage().convertToFormat(QImage::Format_RGBA8888);
    idFbo_->release();
    out.table = pickTable_;
    return out;
}

void GlRenderer::drawHatches(const RenderScene& s) {
    if (!styleLayout(s.style).drawFaces) return;
    const size_t nb = std::min(s.bodies.size(), gpu_.size());
    bool any = false;
    for (size_t bi = 0; bi < nb && !any; ++bi) any = !s.bodies[bi].hatchFaces.empty();
    if (!any) return;
    hatchProg_.bind();
    hatchProg_.setUniformValue("color", rgba(COLOR_EDGE.color));
    hatchProg_.setUniformValue("step", float(SECTION_HATCH_STEP_PX * s.pixelRatio));
    hatchProg_.setUniformValue("width", float(std::max(1.0, SECTION_HATCH_WIDTH_PX * s.pixelRatio)));
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(1.0f, 1.0f);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_FALSE);
    for (size_t bi = 0; bi < nb; ++bi) {
        const DrawBody& b = s.bodies[bi];
        if (b.hatchFaces.empty() || !gpu_[bi].mesh) continue;
        GpuMesh& g = *gpu_[bi].mesh;
        hatchProg_.setUniformValue("mvp", mvpOf(s, bi));
        g.vao.bind();
        for (const size_t fi : b.hatchFaces)
            if (fi < g.faceRanges.size()) drawElements(GL_TRIANGLES, g.faceRanges[fi].first, g.faceRanges[fi].second);
        g.vao.release();
    }
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDisable(GL_POLYGON_OFFSET_FILL);
}

void GlRenderer::renderColor(const RenderScene& s, const QSize& sz, GLuint fbo) {
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glViewport(0, 0, sz.width(), sz.height());
    glClearColor(1, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    drawBackground();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    const auto keep = pickTable_;
    draws_ = 0;
    if (texOk_ && styleLayout(s.style).textures) textures_.prepare(s.bodies);
    drawBodies(s, false);
    drawHatches(s);
    if (styleLayout(s.style).hiddenDashed) drawHiddenEdges(s, sz);
    drawPlanes(s, false);
    drawRegions(s, false);
    lastColorDraws_ = draws_;
    pickTable_ = keep;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
}

}
