// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "base_error/cancel.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "doc/types.h"
#include "drawing_views/drawing_views_export.h"
#include "drawing_views/graphics.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/projection.h"
#include "regen/part_model.h"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace construe::appearance {
struct Looks;
}

namespace construe::drawing {
namespace contract {

struct CutPrism {
    Plane plane;
    std::vector<Point2> polygon;
    bool symmetric = false;
    double depth = 0;
    bool cap = true;
};
struct CutGroup {
    std::vector<CutPrism> tools;
    kernel::Motion motion;
};
CONSTRUE_DRAWING_VIEWS_API Result<kernel::SectionCut> computeToolCut(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                               const kernel::ViewDirection& view, const std::vector<CutGroup>& groups,
                                                               const Cancel* cancel = nullptr);

class CONSTRUE_DRAWING_VIEWS_API ComposeMemo {
public:
    virtual ~ComposeMemo();
    virtual void clear() = 0;
    virtual size_t size() const = 0;
    virtual int hits() const = 0;
    virtual int misses() const = 0;
};
CONSTRUE_DRAWING_VIEWS_API std::unique_ptr<ComposeMemo> makeComposeMemo();

class CONSTRUE_DRAWING_VIEWS_API ModelProvider {
public:
    virtual ~ModelProvider();
    virtual Result<regen::StatePtr> model(const std::string& file, const std::string& element) const = 0;
    virtual const kernel::Kernel& kernel() const = 0;
    virtual const doc::Document* linkedDocument(const std::string& file) const;
    virtual regen::AssemblyPtr modelAssembly(const std::string& file, const std::string& element) const;
    virtual Result<std::vector<kernel::PlacedShape>> modelBodies(const std::string& file, const std::string& element) const;
    virtual Result<std::shared_ptr<const kernel::HlrProjection>> projection(const std::vector<kernel::PlacedShape>& bodies,
                                                                          const kernel::ViewDirection& view,
                                                                          const kernel::HlrParams& params) const;
    virtual std::vector<std::string> modelColors(const std::string& file, const std::string& element) const;
    virtual std::shared_ptr<const appearance::Looks> modelAppearances(const std::string& file, const std::string& element) const;
    virtual std::vector<std::string> modelHatches(const std::string& file, const std::string& element) const;
    virtual std::vector<std::string> modelPartKeys(const std::string& file, const std::string& element) const;
    virtual std::vector<std::string> modelBodyInstances(const std::string& file, const std::string& element) const;
    virtual std::vector<std::string> modelWeldHosts(const std::string& file, const std::string& element) const;
    virtual std::vector<regen::DrawingWeld> modelWelds(const std::string& file, const std::string& element) const;
    virtual std::vector<regen::OmittedAxis> modelOmittedAxes(const std::string& file, const std::string& element) const;
    virtual std::vector<regen::DrawingCutFace> modelCutFaces(const std::string& file, const std::string& element) const;
    virtual Result<std::shared_ptr<const kernel::SectionCut>> sectionCut(const std::vector<kernel::PlacedShape>& bodies,
                                                                        const kernel::ViewDirection& view, const Point3& origin,
                                                                        const kernel::HlrParams& params) const;
    virtual Result<std::shared_ptr<const kernel::SectionCut>> toolCut(const std::vector<kernel::PlacedShape>& bodies,
                                                                     const kernel::ViewDirection& view, const std::vector<CutGroup>& groups,
                                                                     const kernel::HlrParams& params) const;
    virtual std::string selfFileName() const;
    virtual std::vector<std::pair<std::string, const doc::Document*>> folderDocuments() const;
    virtual ComposeMemo* memo() const;
};

}
using namespace contract;
}
