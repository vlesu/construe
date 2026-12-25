// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/drawing_views_export.h"
#include "appearance/look.h"
#include "drawing_views/primitive_builders.h"
#include "drawing_views/sheet_views.h"
#include "drawing_views/standard.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace construe::drawing::detail {

struct Frame {
    Vec3 n, u, r;
};

struct Cut {
    Point3 origin = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
    bool sectionOnly = false;
    std::vector<Point2> path;
    Frame parent{Vec3::UnitZ(), Vec3::UnitY(), Vec3::UnitX()};
    Point2 d{1, 0}, s{0, -1};
    bool broken = false;
    Point2 d1{1, 0}, s1{0, -1};
};

using ToSheet = std::function<Point2(const Point2&)>;

using drawing::makeLine;
using drawing::makeText;

struct ShadeClip {
    Point2 center{0, 0};
    double radius = 0;
    bool operator==(const ShadeClip& o) const { return center.x() == o.center.x() && center.y() == o.center.y() && radius == o.radius; }
};
void appendShading(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies, const std::vector<std::string>& colors,
                   const Frame& f, const ToSheet& toSheet, double scale, const std::string& role, std::vector<Primitive>& out,
                   const std::optional<ShadeClip>& clip = std::nullopt, std::shared_ptr<const appearance::Looks> looks = nullptr);
struct ShadedTriangle {
    Point2 p[3];
    double depth[3] = {0, 0, 0};
    Vec3 normal[3];
    std::array<double, 3> color{};
    const appearance::Appearance* appearance = nullptr;
    const appearance::Looks* looks = nullptr;
    Point3 partP[3];
    Vec3 partN[3];
    Vec3 partView = Vec3::UnitZ();
};
struct ShadedImage {
    Point2 lowerLeft{0, 0}, upperRight{0, 0};
    std::shared_ptr<const RasterImage> image;
};
std::optional<ShadedImage> rasterizeShaded(const std::vector<ShadedTriangle>& tris, double dpi,
                                           const std::optional<ShadeClip>& clip = std::nullopt, double scale = 1);

enum class HatchKind { Metal, Nonmetal, Wood, Stone, Glass, Liquid, Ceramic, Concrete, Ground, Mesh, Backfill };
HatchKind hatchKind(const std::string& s);
struct HatchStyle {
    double angle = std::numbers::pi / 4;
    double step = HATCH_MIN_MM;
};
HatchStyle hatchStyle(int rank, double size, double scale);
std::vector<HatchStyle> partHatchStyles(const kernel::Kernel& k, std::vector<std::string> drawnKeys,
                                        const std::vector<kernel::PlacedShape>& drawn, std::vector<std::string> modelKeys,
                                        const std::vector<kernel::PlacedShape>& modelBodies, double scale);
CONSTRUE_DRAWING_VIEWS_API void appendHatch(const std::vector<kernel::SectionRegion>& regions, const ToSheet& toSheet, const Point2& pos, const std::string& role,
                 std::vector<Primitive>& out, const std::vector<HatchKind>& kinds = {}, const std::vector<HatchStyle>& styles = {},
                 const std::vector<std::pair<Point2, Point2>>& axes = {}, bool blackenNarrow = true, bool edgesLong = false);
double regionArea(const std::vector<std::vector<Point2>>& loops);

void clipToCircle(const Primitive& p, const Point2& c, double R, std::vector<Primitive>& out);

CONSTRUE_DRAWING_VIEWS_API Eigen::AlignedBox2d primitivesBox(const std::vector<Primitive>& prims);

void appendCenterLines(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies, const Frame& f, const ToSheet& toSheet,
                       double scale, const std::optional<Cut>& cut, const std::string& role, std::vector<Primitive>& out);

std::vector<int> wholeOnSection(const doc::Document& d, const kernel::Kernel& k, const std::vector<std::string>& keys,
                                const std::vector<kernel::PlacedShape>& bodies, const Point3& O, const Vec3& n);
struct WholeOnPrisms {
    std::vector<int> first, second;
};
WholeOnPrisms wholeOnPrismSection(const doc::Document& d, const kernel::Kernel& k, const std::vector<std::string>& keys,
                                  const std::vector<kernel::PlacedShape>& bodies, const Cut& c, const Point3& C);
bool partNoSection(const doc::Document& d, const std::string& key);
bool libraryPartNoSection(const doc::LibraryPart& lp);
struct SimplifiedBearing {
    int body = -1;
    kernel::Shape ring;
};
bool partBearing(const doc::Document& d, const std::string& key);
std::vector<SimplifiedBearing> simplifiedBearings(const doc::Document& d, const kernel::Kernel& k, const std::vector<std::string>& keys,
                                                  const std::vector<kernel::PlacedShape>& bodies, const Point3& O, const Vec3& n);
void appendBearingCrosses(const std::vector<kernel::SectionRegion>& regions, const std::vector<int>& items, const ToSheet& toSheet,
                          const std::string& role, std::vector<Primitive>& out);
struct HoleFootprint {
    Point2 a{0, 0}, dir{1, 0};
    double s0 = 0, s1 = 0, half = 0;
};
std::vector<HoleFootprint> holeFootprints(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies, const Point3& O,
                                          const Vec3& n, const Frame& f);
bool curveInFootprints(const kernel::ViewCurve& c, const std::vector<HoleFootprint>& fps);
std::vector<Point2> flatMarkCorners(const std::vector<Point2>& points);
void appendSymmetryAxes(const std::vector<kernel::SectionRegion>& regions, const ToSheet& toSheet, const std::string& role,
                        std::vector<Primitive>& out);
CONSTRUE_DRAWING_VIEWS_API bool hasOwnAssemblyDrawing(const doc::Document& d, const std::string& assembly);
CONSTRUE_DRAWING_VIEWS_API std::vector<int> uncutSubassemblyBodies(const doc::Document& d, const std::string& assembly, const std::vector<std::string>& bodyInstances);
CONSTRUE_DRAWING_VIEWS_API std::vector<std::string> weldedHatchKeys(const doc::Document& d, const std::string& assembly, std::vector<std::string> keys,
                                         const std::vector<std::string>& bodyInstances);
bool auxiliaryDesignated(const doc::DrawingView& v);
struct RelationTarget {
    std::string sheet, view;
    Point2 t{0, 0};
};
std::optional<RelationTarget> relationTarget(const doc::Element& drawing, const doc::Sheet& sheet, const doc::DrawingView& v);
struct ModelSectionMark {
    std::string neighbor;
    Point3 origin = Point3::Zero();
    Vec3 normal = Vec3::UnitZ();
};
std::optional<ModelSectionMark> modelSectionMark(const doc::Document& d, const doc::Sheet& sheet, const doc::DrawingView& v,
                                                 const ModelProvider& models);
void dropThreadChamferCircles(const std::vector<regen::ThreadEntry>& threads, const Frame& f, std::vector<kernel::ViewCurve>& curves);
std::vector<regen::ThreadEntry> viewThreads(const regen::PartState& st);
std::vector<std::pair<double, double>> uncoveredThreadSpans(const regen::ThreadEntry& th, const std::vector<regen::ThreadEntry>& threads,
                                                            double t0, double t1);
bool nominalInternalThread(const regen::ThreadEntry& th);
double threadMinorRadius(const regen::ThreadEntry& th);
void dropNominalThreadOutline(const std::vector<regen::ThreadEntry>& threads, const Frame& f, std::vector<kernel::ViewCurve>& curves);
void addNominalThreadBands(const std::vector<regen::ThreadEntry>& threads, const Frame& f, const std::optional<Cut>& cut,
                           std::vector<kernel::SectionRegion>& regions);
CONSTRUE_DRAWING_VIEWS_API double threadThinRadius(const regen::ThreadEntry& th, double scale, double t);
void appendOmittedAxes(const std::vector<regen::OmittedAxis>& axes, const Frame& f, const ToSheet& toSheet, double scale, const std::string& role,
                       std::vector<Primitive>& out);
void appendThreads(const std::vector<regen::ThreadEntry>& threads, const Frame& f, const ToSheet& toSheet, double scale,
                   const std::optional<Cut>& cut, bool hiddenLines, const std::vector<kernel::ViewCurve>* visible, const std::string& role,
                   std::vector<Primitive>& out);

void appendDrives(const std::map<std::string, regen::DriveEntry>& drives, const Frame& f, const ToSheet& toSheet, double scale,
                  bool scheme, const std::string& role, std::vector<Primitive>& out);
void appendSchemeParts(const doc::Document& d, const regen::PartState& st, const Frame& f, const ToSheet& toSheet, double scale,
                       const std::string& role, std::vector<Primitive>& out);
std::vector<regen::GearEntry> sprocketRims(const std::vector<regen::SprocketEntry>& sprockets);
CONSTRUE_DRAWING_VIEWS_API std::vector<regen::GearEntry> conventionalRims(const regen::PartState& st);
CONSTRUE_DRAWING_VIEWS_API std::vector<regen::GearEntry> dimensionRims(const regen::PartState& st);
CONSTRUE_DRAWING_VIEWS_API std::vector<kernel::PlacedShape> gearConventionalBodies(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                        const std::vector<regen::GearEntry>& gears);
void appendGears(const std::vector<regen::GearEntry>& gears, const Frame& f, const ToSheet& toSheet, double scale,
                 const std::optional<Cut>& cut, bool iso, const std::string& role, std::vector<Primitive>& out);
std::vector<std::vector<Point2>> gearToothZones(const std::vector<regen::GearEntry>& gears, const Frame& f, const ToSheet& toSheet,
                                                const std::optional<Cut>& cut);
std::vector<regen::SpringEntry> viewSprings(const regen::PartState& st);
std::vector<kernel::PlacedShape> springConventionalBodies(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                          const std::vector<regen::SpringEntry>& springs);
void appendSprings(const std::vector<regen::SpringEntry>& springs, const Frame& f, const ToSheet& toSheet,
                   const std::optional<Cut>& cut, const std::string& role, std::vector<Primitive>& out);
void clipHatchByOcclusion(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                          const std::vector<kernel::SectionRegion>& regions, const std::vector<std::pair<Point3, Vec3>>& planes,
                          const Frame& f, double scale, const Point2& anchor, const Point2& pos, std::vector<Primitive>& prims,
                          size_t from);
void clipHatchByZones(std::vector<Primitive>& prims, size_t from, const std::vector<std::vector<Point2>>& zones);

using drawing::scaleText;

}
