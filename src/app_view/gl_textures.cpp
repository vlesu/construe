// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/gl_textures.h"

#include "appearance/look.h"

#include <QImage>
#include <QOpenGLContext>

#include <algorithm>
#include <cmath>

namespace construe::app {

bool GlTextures::initialize() {
    initializeOpenGLFunctions();
    ready_ = false;
    const QOpenGLContext* ctx = QOpenGLContext::currentContext();
    if (!ctx) return false;
    const auto fmt = ctx->format();
    const bool gl3 = !ctx->isOpenGLES() && (fmt.majorVersion() > 3 || (fmt.majorVersion() == 3 && fmt.minorVersion() >= 0));
    if (!gl3) return false;
    while (glGetError() != GL_NO_ERROR) {}
    glGenTextures(1, &looksTex_);
    glGenTextures(1, &faceTex_);
    for (GLuint t : {looksTex_, faceTex_}) {
        glBindTexture(GL_TEXTURE_2D, t);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    const float probe[4] = {0, 0, 0, 0};
    glBindTexture(GL_TEXTURE_2D, looksTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, 1, 1, 0, GL_RGBA, GL_FLOAT, probe);
    glBindTexture(GL_TEXTURE_2D, 0);
    srgb_.srgb = true;
    linear_.srgb = false;
    ready_ = glGetError() == GL_NO_ERROR;
    return ready_;
}

void GlTextures::release() {
    if (looksTex_) glDeleteTextures(1, &looksTex_);
    if (faceTex_) glDeleteTextures(1, &faceTex_);
    for (Array* a : {&srgb_, &linear_}) {
        if (a->tex) glDeleteTextures(1, &a->tex);
        *a = Array{};
    }
    srgb_.srgb = true;
    linear_.srgb = false;
    looksTex_ = faceTex_ = 0;
    ready_ = false;
}

void GlTextures::grow(Array& a, int capacity) {
    if (a.tex) glDeleteTextures(1, &a.tex);
    glGenTextures(1, &a.tex);
    glBindTexture(GL_TEXTURE_2D_ARRAY, a.tex);
    const int levels = int(std::log2(double(TEXTURE_ARRAY_SIDE))) + 1;
    for (int l = 0, s = TEXTURE_ARRAY_SIDE; l < levels; ++l, s = std::max(1, s / 2))
        glTexImage3D(GL_TEXTURE_2D_ARRAY, l, a.srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, s, s, capacity, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_REPEAT);
    a.capacity = capacity;
    for (int i = 0; i < int(a.layers.size()); ++i) upload(a, i);
}

void GlTextures::upload(Array& a, int layer) {
    const auto& im = a.layers[size_t(layer)].image;
    if (!im || im->width <= 0 || im->height <= 0) return;
    const QImage src(im->rgba.data(), im->width, im->height, im->width * 4, QImage::Format_RGBA8888);
    const QImage img = src.scaled(TEXTURE_ARRAY_SIDE, TEXTURE_ARRAY_SIDE, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_RGBA8888);
    glBindTexture(GL_TEXTURE_2D_ARRAY, a.tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, layer, TEXTURE_ARRAY_SIDE, TEXTURE_ARRAY_SIDE, 1, GL_RGBA, GL_UNSIGNED_BYTE, img.constBits());
    a.dirty = true;
}

int GlTextures::layerOf(Array& a, const std::string& ref, const std::shared_ptr<const appearance::Image>& image) {
    if (!image) return -1;
    for (size_t i = 0; i < a.layers.size(); ++i)
        if (a.layers[i].ref == ref) {
            a.layers[i].used = frame_;
            return int(i);
        }
    int slot = -1;
    if (int(a.layers.size()) < TEXTURE_CACHE_LAYERS) {
        a.layers.push_back({ref, image, frame_});
        slot = int(a.layers.size()) - 1;
        if (slot >= a.capacity) {
            grow(a, std::min(TEXTURE_CACHE_LAYERS, std::max(4, 2 * a.capacity)));
            return slot;
        }
    } else {
        for (size_t i = 0; i < a.layers.size(); ++i)
            if (a.layers[i].used < frame_ && (slot < 0 || a.layers[i].used < a.layers[size_t(slot)].used)) slot = int(i);
        if (slot < 0) return -1;
        a.layers[size_t(slot)] = {ref, image, frame_};
    }
    upload(a, slot);
    return slot;
}

void GlTextures::prepare(const std::vector<DrawBody>& bodies) {
    ++frame_;
    faceBase_.assign(bodies.size(), -1);
    transparent_.assign(bodies.size(), false);
    if (!ready_) return;
    std::vector<float> rows;
    std::map<std::string, int> rowOf;
    std::vector<float> faces;
    auto rowFor = [&](const appearance::Appearance& a, const appearance::Looks& looks) {
        const std::string key = appearance::canonical(a);
        if (auto it = rowOf.find(key); it != rowOf.end()) return it->second;
        const auto layer = [&](Array& arr, const std::string& ref) {
            if (ref.empty()) return -1.0f;
            auto it = looks.images.find(ref);
            return float(layerOf(arr, ref, it == looks.images.end() ? nullptr : it->second));
        };
        const appearance::Projection p = a.projection.value_or(appearance::Projection{});
        const float kind = p.kind == appearance::Projection::Kind::Planar ? 1.0f : p.kind == appearance::Projection::Kind::Cylindrical ? 2.0f : 0.0f;
        const Vec3 u = p.u.normalized(), v = p.v.normalized();
        const float row[LOOK_TEXELS * 4] = {
            a.baseColor[0] / 255.0f, a.baseColor[1] / 255.0f, a.baseColor[2] / 255.0f, float(a.opacity),
            float(a.metallic), float(a.roughness), float(a.normalStrength.value_or(1.0)), kind,
            float(p.origin.x()), float(p.origin.y()), float(p.origin.z()), float(p.scale),
            float(u.x()), float(u.y()), float(u.z()), float(p.rotation),
            float(v.x()), float(v.y()), float(v.z()), float(p.radius.value_or(0.0)),
            float(p.du), float(p.dv), layer(srgb_, a.baseTexture), layer(linear_, a.normalMap),
            layer(linear_, a.roughnessMap), a.projection ? 1.0f : 0.0f, 0.0f, 0.0f};
        rows.insert(rows.end(), row, row + LOOK_TEXELS * 4);
        const int r = int(rowOf.size());
        rowOf[key] = r;
        return r;
    };
    for (size_t bi = 0; bi < bodies.size(); ++bi) {
        const DrawBody& b = bodies[bi];
        if (!b.looks || b.look < 0 || size_t(b.look) >= b.looks->bodies.size()) continue;
        const appearance::BodyLook& bl = b.looks->bodies[size_t(b.look)];
        faceBase_[bi] = int(faces.size());
        const int bodyRow = rowFor(bl.body, *b.looks);
        bool see = bl.body.opacity < 1;
        faces.push_back(float(bodyRow));
        for (const auto& fr : b.mesh.faceRanges) {
            const appearance::Appearance& fa = bl.faceAppearance(fr.name);
            faces.push_back(float(&fa == &bl.body ? bodyRow : rowFor(fa, *b.looks)));
            see = see || fa.opacity < 1;
        }
        transparent_[bi] = see;
    }
    if (rowOf.empty()) return;
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, looksTex_);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, LOOK_TEXELS, int(rowOf.size()), 0, GL_RGBA, GL_FLOAT, rows.data());
    const int h = int((faces.size() + FACE_LOOK_WIDTH - 1) / FACE_LOOK_WIDTH);
    faces.resize(size_t(h) * FACE_LOOK_WIDTH, 0.0f);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, faceTex_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, FACE_LOOK_WIDTH, h, 0, GL_RED, GL_FLOAT, faces.data());
    for (Array* a : {&srgb_, &linear_})
        if (a->dirty && a->tex) {
            glBindTexture(GL_TEXTURE_2D_ARRAY, a->tex);
            glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
            a->dirty = false;
        }
    glActiveTexture(GL_TEXTURE0);
}

void GlTextures::bind(QOpenGLShaderProgram& p) {
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, looksTex_);
    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, faceTex_);
    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D_ARRAY, srgb_.tex);
    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D_ARRAY, linear_.tex);
    glActiveTexture(GL_TEXTURE0);
    p.setUniformValue("looks", 1);
    p.setUniformValue("faceLooks", 2);
    p.setUniformValue("srgbTex", 3);
    p.setUniformValue("linTex", 4);
}

void GlTextures::unbind() {
    for (GLenum u : {GL_TEXTURE1, GL_TEXTURE2}) {
        glActiveTexture(u);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    for (GLenum u : {GL_TEXTURE3, GL_TEXTURE4}) {
        glActiveTexture(u);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
    }
    glActiveTexture(GL_TEXTURE0);
}

}
