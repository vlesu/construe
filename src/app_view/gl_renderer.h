// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/render_rules.h"

#include "app_view/camera.h"
#include "app_widgets/captions.h"
#include "app_view/gl_textures.h"
#include "app_view/viewport_types.h"

#include <QImage>
#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace construe::app {

struct RenderScene {
    const Camera& camera;
    const std::vector<DrawBody>& bodies;
    bool planesVisible;
    double planeHalf;
    const std::vector<DrawRegion>& regions;
    bool regionsOnTop;
    const PickTarget& hover;
    const std::set<PickTarget>& selection;
    const std::set<std::string>& shownPlanes;
    const std::vector<DrawPlane>& planes;
    bool allPlanesShown;
    DisplayStyle style = DisplayStyle::ShadedEdges;
    const std::set<PickTarget>* hoverSet = nullptr;
    bool hoverEmphasis = false;
    float pixelRatio = 1.0f;
    ViewAnalysis analysis = ViewAnalysis::None;
    QVector3D pull{0, 1, 0};
    const std::set<std::string>* analysisBodies = nullptr;
    bool hovered(const PickTarget& t) const { return hover == t || (hoverSet && hoverSet->count(t)); }
    bool emphasized(const PickTarget& t) const { return hoverEmphasis && hoverSet && hoverSet->count(t); }

    bool planeShown(const std::string& id) const {
        if (!planesVisible) return false;
        if (allPlanesShown || bodies.empty() || shownPlanes.count(id)) return true;
        return selection.count(PickTarget{PickTarget::Kind::Plane, {}, id}) > 0;
    }
};

struct IdFrame {
    QImage image;
    std::vector<float> depth;
    std::vector<PickTarget> table;
};

class GlRenderer : protected QOpenGLExtraFunctions {
public:
    void initialize(bool core33);
    void release();
    bool ready() const { return ready_; }
    void uploadBodies(const std::vector<DrawBody>& bodies);
    IdFrame renderIdPass(const RenderScene& s, const QSize& sz);
    void renderColor(const RenderScene& s, const QSize& sz, GLuint fbo);
    void resetIdBuffer() { idFbo_.reset(); }
    int lastColorDrawCalls() const { return lastColorDraws_; }
    void setInstancing(bool on) { instancing_ = on; }
    bool instancing() const { return instancing_; }
    int gpuMeshCount() const;

private:
    struct GpuMesh {
        std::string key;
        QOpenGLVertexArrayObject vao;
        QOpenGLBuffer vbo{QOpenGLBuffer::VertexBuffer};
        QOpenGLBuffer ibo{QOpenGLBuffer::IndexBuffer};
        QOpenGLVertexArrayObject edgeVao;
        QOpenGLBuffer edgeVbo{QOpenGLBuffer::VertexBuffer};
        QOpenGLVertexArrayObject wideVao;
        QOpenGLBuffer wideVbo{QOpenGLBuffer::VertexBuffer};
        int indexCount = 0;
        std::vector<std::pair<int, int>> faceRanges;
        std::vector<std::pair<int, int>> edgeRanges;
        int edgeVertexCount = 0;
    };
    struct GpuSlot {
        std::shared_ptr<GpuMesh> mesh;
        QMatrix4x4 model;
        bool placed = false;
    };
    std::shared_ptr<GpuMesh> buildMesh(const exchange::BodyMesh& m, const std::string& key);
    QMatrix4x4 mvpOf(const RenderScene& s, size_t bi) const;
    std::string instanceKey(const RenderScene& s, size_t bi, bool idPass) const;
    void drawInstanced(const RenderScene& s, const InstanceGroup& gr, bool idPass);
    void setInstanceArrays(bool on);
    void drawBackground();
    void drawBodies(const RenderScene& s, bool idPass);
    void drawBodyEdges(const RenderScene& s, size_t bi, bool idPass);
    void drawHiddenEdges(const RenderScene& s, const QSize& sz);
    void drawPlanes(const RenderScene& s, bool idPass);
    void drawRegions(const RenderScene& s, bool idPass);
    void drawHatches(const RenderScene& s);
    uint32_t pickId(const PickTarget& t);
    uint32_t pickBlock(const std::vector<PickTarget>& targets);
    void drawElements(GLenum mode, int first, int count);
    void drawArrays(GLenum mode, int first, int count);
    void drawElementsInstanced(GLenum mode, int first, int count, int instances);
    void drawArraysInstanced(GLenum mode, int first, int count, int instances);
    void setWideUniforms(QOpenGLShaderProgram& prog, const QMatrix4x4& mvp);

    QOpenGLShaderProgram meshProg_, flatProg_, bgProg_, dashProg_, idProg_, hatchProg_;
    QOpenGLShaderProgram wideProg_, wideIdProg_;
    bool wideOk_ = false;
    QOpenGLShaderProgram meshInstProg_, idInstProg_, flatInstProg_, wideIdInstProg_;
    bool instOk_ = false;
    bool instancing_ = true;
    QOpenGLShaderProgram texProg_, texInstProg_;
    bool texOk_ = false, texInstOk_ = false;
    GlTextures textures_;
    bool texturedBody(const RenderScene& s, size_t bi) const;
    QOpenGLBuffer instVbo_{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject bgVao_, dynVao_;
    QOpenGLBuffer dynVbo_{QOpenGLBuffer::VertexBuffer};
    std::unique_ptr<QOpenGLFramebufferObject> idFbo_;
    std::vector<GpuSlot> gpu_;
    std::vector<PickTarget> pickTable_;
    bool ready_ = false;
    int draws_ = 0, lastColorDraws_ = 0;
};

QVector4D idColor(uint32_t id);

}
