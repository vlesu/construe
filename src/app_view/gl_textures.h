// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/viewport_types.h"

#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace construe::appearance {
struct Image;
}

namespace construe::app {

inline constexpr int TEXTURE_ARRAY_SIDE = 1024;
inline constexpr int TEXTURE_CACHE_LAYERS = 32;
inline constexpr int LOOK_TEXELS = 7;
inline constexpr int FACE_LOOK_WIDTH = 1024;

class GlTextures : protected QOpenGLExtraFunctions {
public:
    bool initialize();
    void release();
    bool ready() const { return ready_; }
    void prepare(const std::vector<DrawBody>& bodies);
    int faceBase(size_t bi) const { return bi < faceBase_.size() ? faceBase_[bi] : -1; }
    bool transparent(size_t bi) const { return bi < transparent_.size() && transparent_[bi]; }
    void bind(QOpenGLShaderProgram& p);
    void unbind();

private:
    struct Layer {
        std::string ref;
        std::shared_ptr<const appearance::Image> image;
        uint64_t used = 0;
    };
    struct Array {
        GLuint tex = 0;
        int capacity = 0;
        std::vector<Layer> layers;
        bool srgb = true;
        bool dirty = false;
    };
    int layerOf(Array& a, const std::string& ref, const std::shared_ptr<const appearance::Image>& image);
    void grow(Array& a, int capacity);
    void upload(Array& a, int layer);

    bool ready_ = false;
    GLuint looksTex_ = 0, faceTex_ = 0;
    Array srgb_, linear_;
    uint64_t frame_ = 0;
    std::vector<int> faceBase_;
    std::vector<bool> transparent_;
};

}
