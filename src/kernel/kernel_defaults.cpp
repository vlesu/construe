// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::kernel {

Result<OpResult> KernelBuild::pipeSweepWith(const Profile& p, const std::vector<PathSegment>& path,
    const SweepOptions& o, const Cancel* cancel) const {
    if (o.twist == 0 && !o.fixedOrientation && o.guide.empty()) return pipeSweep(p, path, cancel);
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("pipeSweepWith"));
}

Result<OpResult> KernelBuild::loftAlong(const std::vector<Profile>& sections, const std::vector<PathSegment>& path,
    const SweepOptions& o, const Cancel* cancel) const {
    (void)sections, (void)path, (void)o, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("loftAlong"));
}

Result<Shape> KernelBuild::solidFromSurface(const BSplineSurfaceSpec& surface, const Cancel* cancel) const {
    (void)surface, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("solidFromSurface"));
}

Result<Shape> KernelBuild::prismFromSurface(const BSplineSurfaceSpec& surface, const Vec3& dir,
    const Cancel* cancel) const {
    (void)surface, (void)dir, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("prismFromSurface"));
}

Result<FaceBlend> KernelBoolean::faceBlendTool(const Shape& body, const std::vector<int>& faces1,
    const std::vector<int>& faces2,
    double radius, const Cancel* cancel, int corner) const {
    (void)body, (void)faces1, (void)faces2, (void)radius, (void)cancel, (void)corner;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("faceBlendTool"));
}

Result<OpResult> KernelBoolean::knurlCut(const Shape& target, const Shape& tools, const KnurlSpec& spec,
    const Cancel* cancel) const {
    (void)target, (void)tools, (void)spec, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("knurlCut"));
}

Result<FaceBlend> KernelBoolean::edgeBlendTool(const Shape& body, int edge, const std::vector<std::pair<double,
    double>>& law,
    bool chamfer, const Cancel* cancel) const {
    (void)body, (void)edge, (void)law, (void)chamfer, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("edgeBlendTool"));
}

Result<std::vector<std::pair<double, double>>> KernelBoolean::edgeBlendLimits(const Shape& body, int edge,
    double size, int samples,
    bool chamfer, const Cancel* cancel) const {
    (void)body, (void)edge, (void)size, (void)samples, (void)chamfer, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("edgeBlendLimits"));
}

Result<FaceBlend> KernelBoolean::fullRoundTool(const Shape& body, int spine, int side1, int side2, int middle,
    const Cancel* cancel) const {
    (void)body, (void)spine, (void)side1, (void)side2, (void)middle, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("fullRoundTool"));
}

double KernelMass::volume(const Shape& s) const {
    return massProperties(s).volume;
}

Status KernelExchange::writeIges(const std::string& path, const StepModel& model,
    const IgesWriteOptions& options) const {
    (void)path, (void)model, (void)options;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("iges"));
}

Result<StepModel> KernelExchange::readIges(const std::string& path) const {
    (void)path;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("iges"));
}

Result<std::vector<ShapeDefect>> KernelHealing::analyzeShape(const Shape& s) const {
    (void)s;
    return std::vector<ShapeDefect>{};
}

Result<std::optional<ShapeDefect>> KernelHealing::selfIntersection(const Shape& s, const Cancel* cancel) const {
    (void)s;
    (void)cancel;
    return std::optional<ShapeDefect>{};
}

Result<Shape> KernelHealing::unifyFaces(const Shape& s) const {
    return s;
}

Result<CanonicalFaces> KernelHealing::canonicalFaces(const Shape& s, double tolerance) const {
    (void)tolerance;
    return CanonicalFaces{s, 0, 0};
}

Result<OpResult> KernelDevelop::developedSolid(const DevelopedSpec& spec, const Cancel* cancel) const {
    (void)spec, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("developedSolid"));
}

Result<Developability> KernelDevelop::faceDevelopability(const Shape& s, int face) const {
    (void)s, (void)face;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("faceDevelopability"));
}

Result<std::vector<DevelopedSection>> KernelDevelop::sectionCurvesOnFace(const Shape& tool, const DevelopMap& map,
    const Profile& region, const Cancel* cancel) const {
    (void)tool, (void)map, (void)region, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("sectionCurvesOnFace"));
}

Result<RuledDevelopment> KernelDevelop::developRuled(const Shape& s, int face, double tol, const Cancel* cancel) const {
    (void)s, (void)face, (void)tol, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("developRuled"));
}

Result<OpResult> KernelDevelop::splitFace(const Shape& s, int face, const std::vector<Segment3>& cuts,
    const Cancel* cancel) const {
    (void)s, (void)face, (void)cuts, (void)cancel;
    return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("splitFace"));
}

}
