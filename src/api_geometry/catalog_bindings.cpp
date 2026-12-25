// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_geometry/geometry.h"

namespace construe::api::catalog {

template <>
struct EnumNames<construe::drive::Seg::Kind> {
    static constexpr const char* title = "drive::Seg::Kind";
    static constexpr std::array<std::pair<construe::drive::Seg::Kind, const char*>, 2> list{{{construe::drive::Seg::Kind::Line, "Line"}, {construe::drive::Seg::Kind::Arc, "Arc"}}};
};
template <>
struct EnumNames<construe::drive::Side> {
    static constexpr const char* title = "drive::Side";
    static constexpr std::array<std::pair<construe::drive::Side, const char*>, 2> list{{{construe::drive::Side::Outer, "Outer"}, {construe::drive::Side::Inner, "Inner"}}};
};
template <>
struct EnumNames<construe::kernel::Curve2::Kind> {
    static constexpr const char* title = "kernel::Curve2::Kind";
    static constexpr std::array<std::pair<construe::kernel::Curve2::Kind, const char*>, 7> list{{{construe::kernel::Curve2::Kind::Point, "Point"}, {construe::kernel::Curve2::Kind::Line, "Line"}, {construe::kernel::Curve2::Kind::Arc, "Arc"}, {construe::kernel::Curve2::Kind::Circle, "Circle"}, {construe::kernel::Curve2::Kind::Spline, "Spline"}, {construe::kernel::Curve2::Kind::Ellipse, "Ellipse"}, {construe::kernel::Curve2::Kind::EllipseArc, "EllipseArc"}}};
};
template <>
struct EnumNames<construe::kernel::CurveInfo::Kind> {
    static constexpr const char* title = "kernel::CurveInfo::Kind";
    static constexpr std::array<std::pair<construe::kernel::CurveInfo::Kind, const char*>, 3> list{{{construe::kernel::CurveInfo::Kind::Line, "Line"}, {construe::kernel::CurveInfo::Kind::Circle, "Circle"}, {construe::kernel::CurveInfo::Kind::Other, "Other"}}};
};
template <>
struct EnumNames<construe::kernel::SurfaceInfo::Kind> {
    static constexpr const char* title = "kernel::SurfaceInfo::Kind";
    static constexpr std::array<std::pair<construe::kernel::SurfaceInfo::Kind, const char*>, 6> list{{{construe::kernel::SurfaceInfo::Kind::Plane, "Plane"}, {construe::kernel::SurfaceInfo::Kind::Cylinder, "Cylinder"}, {construe::kernel::SurfaceInfo::Kind::Cone, "Cone"}, {construe::kernel::SurfaceInfo::Kind::Sphere, "Sphere"}, {construe::kernel::SurfaceInfo::Kind::Torus, "Torus"}, {construe::kernel::SurfaceInfo::Kind::Other, "Other"}}};
};
template <>
struct EnumNames<construe::naming::EntityKind> {
    static constexpr const char* title = "naming::EntityKind";
    static constexpr std::array<std::pair<construe::naming::EntityKind, const char*>, 3> list{{{construe::naming::EntityKind::Face, "Face"}, {construe::naming::EntityKind::Edge, "Edge"}, {construe::naming::EntityKind::Vertex, "Vertex"}}};
};
template <>
struct EnumNames<construe::regen::AssemblyDatum::Kind> {
    static constexpr const char* title = "regen::AssemblyDatum::Kind";
    static constexpr std::array<std::pair<construe::regen::AssemblyDatum::Kind, const char*>, 5> list{{{construe::regen::AssemblyDatum::Kind::Plane, "Plane"}, {construe::regen::AssemblyDatum::Kind::Axis, "Axis"}, {construe::regen::AssemblyDatum::Kind::Sketch, "Sketch"}, {construe::regen::AssemblyDatum::Kind::Point, "Point"}, {construe::regen::AssemblyDatum::Kind::Csys, "Csys"}}};
};
template <>
struct Fields<construe::Plane> {
    static constexpr const char* title = "Plane";
    static constexpr auto list = std::make_tuple(field("origin", &construe::Plane::origin), field("x", &construe::Plane::x), field("y", &construe::Plane::y), field("normal", &construe::Plane::normal));
};
template <>
struct Fields<construe::api::BodyInfo> {
    static constexpr const char* title = "api::BodyInfo";
    static constexpr auto list = std::make_tuple(field("bodyId", &construe::api::BodyInfo::bodyId), field("bbox", &construe::api::BodyInfo::bbox), field("volume", &construe::api::BodyInfo::volume), field("area", &construe::api::BodyInfo::area), field("faces", &construe::api::BodyInfo::faces), field("edges", &construe::api::BodyInfo::edges), field("vertices", &construe::api::BodyInfo::vertices));
};
template <>
struct Fields<construe::api::EdgeBlendFrame> {
    static constexpr const char* title = "api::EdgeBlendFrame";
    static constexpr auto list = std::make_tuple(field("point", &construe::api::EdgeBlendFrame::point), field("toCenter", &construe::api::EdgeBlendFrame::toCenter), field("convex", &construe::api::EdgeBlendFrame::convex));
};
template <>
struct Fields<construe::api::MassInfo> {
    static constexpr const char* title = "api::MassInfo";
    static constexpr auto list = std::make_tuple(field("volume", &construe::api::MassInfo::volume), field("area", &construe::api::MassInfo::area), field("centroid", &construe::api::MassInfo::centroid), field("principalMoments", &construe::api::MassInfo::principalMoments), field("principalAxes", &construe::api::MassInfo::principalAxes), field("density", &construe::api::MassInfo::density), field("mass", &construe::api::MassInfo::mass));
};
template <>
struct Fields<construe::api::MeasureItem> {
    static constexpr const char* title = "api::MeasureItem";
    static constexpr auto list = std::make_tuple(field("kind", &construe::api::MeasureItem::kind), field("value", &construe::api::MeasureItem::value), field("point", &construe::api::MeasureItem::point), field("of", &construe::api::MeasureItem::of), field("span", &construe::api::MeasureItem::span));
};
template <>
struct Fields<construe::api::ReferenceGeometry> {
    static constexpr const char* title = "api::ReferenceGeometry";
    static constexpr auto list = std::make_tuple(field("planes", &construe::api::ReferenceGeometry::planes), field("axes", &construe::api::ReferenceGeometry::axes), field("csys", &construe::api::ReferenceGeometry::csys), field("curves", &construe::api::ReferenceGeometry::curves), field("surfaces", &construe::api::ReferenceGeometry::surfaces), field("surfacesClosed", &construe::api::ReferenceGeometry::surfacesClosed), field("surfacesSolid", &construe::api::ReferenceGeometry::surfacesSolid), field("points", &construe::api::ReferenceGeometry::points));
};
template <>
struct Fields<construe::api::ReferenceGeometry::CurveView> {
    static constexpr const char* title = "api::ReferenceGeometry::CurveView";
    static constexpr auto list = std::make_tuple(field("points", &construe::api::ReferenceGeometry::CurveView::points), field("closed", &construe::api::ReferenceGeometry::CurveView::closed));
};
template <>
struct Fields<construe::api::SelectionCandidate> {
    static constexpr const char* title = "api::SelectionCandidate";
    static constexpr auto list = std::make_tuple(field("rule", &construe::api::SelectionCandidate::rule), field("variant", &construe::api::SelectionCandidate::variant), field("labelKey", &construe::api::SelectionCandidate::labelKey), field("labelParams", &construe::api::SelectionCandidate::labelParams), field("direct", &construe::api::SelectionCandidate::direct), field("confirm", &construe::api::SelectionCandidate::confirm), field("value", &construe::api::SelectionCandidate::value), field("aux", &construe::api::SelectionCandidate::aux), field("preview", &construe::api::SelectionCandidate::preview));
};
template <>
struct Fields<construe::api::SelectionFilter> {
    static constexpr const char* title = "api::SelectionFilter";
    static constexpr auto list = std::make_tuple(field("directOnly", &construe::api::SelectionFilter::directOnly), field("asFeature", &construe::api::SelectionFilter::asFeature), field("inPlane", &construe::api::SelectionFilter::inPlane), field("valueKeys", &construe::api::SelectionFilter::valueKeys));
};
template <>
struct Fields<construe::api::SelectionPreview> {
    static constexpr const char* title = "api::SelectionPreview";
    static constexpr auto list = std::make_tuple(field("plane", &construe::api::SelectionPreview::plane), field("axis", &construe::api::SelectionPreview::axis), field("dir", &construe::api::SelectionPreview::dir), field("point", &construe::api::SelectionPreview::point));
};
template <>
struct Fields<construe::api::SelectionResult> {
    static constexpr const char* title = "api::SelectionResult";
    static constexpr auto list = std::make_tuple(field("status", &construe::api::SelectionResult::status), field("need", &construe::api::SelectionResult::need), field("extensible", &construe::api::SelectionResult::extensible), field("candidates", &construe::api::SelectionResult::candidates));
};
template <>
struct Fields<construe::api::TangentChain> {
    static constexpr const char* title = "api::TangentChain";
    static constexpr auto list = std::make_tuple(field("bodyId", &construe::api::TangentChain::bodyId), field("edges", &construe::api::TangentChain::edges));
};
template <>
struct Fields<construe::api::TopologyInfo> {
    static constexpr const char* title = "api::TopologyInfo";
    static constexpr auto list = std::make_tuple(field("kind", &construe::api::TopologyInfo::kind), field("bodyId", &construe::api::TopologyInfo::bodyId), field("surface", &construe::api::TopologyInfo::surface), field("curve", &construe::api::TopologyInfo::curve), field("position", &construe::api::TopologyInfo::position));
};
template <>
struct Fields<construe::api_geometry::DriveDesign> {
    static constexpr const char* title = "api_geometry::DriveDesign";
    static constexpr auto list = std::make_tuple(field("kind", &construe::api_geometry::DriveDesign::kind), field("chain", &construe::api_geometry::DriveDesign::chain), field("vBelt", &construe::api_geometry::DriveDesign::vBelt), field("flat", &construe::api_geometry::DriveDesign::flat), field("rope", &construe::api_geometry::DriveDesign::rope), field("traction", &construe::api_geometry::DriveDesign::traction));
};
template <>
struct Fields<construe::api_geometry::DriveDesignInput> {
    static constexpr const char* title = "api_geometry::DriveDesignInput";
    static constexpr auto list = std::make_tuple(field("kind", &construe::api_geometry::DriveDesignInput::kind), field("chain", &construe::api_geometry::DriveDesignInput::chain), field("candidates", &construe::api_geometry::DriveDesignInput::candidates), field("vBelt", &construe::api_geometry::DriveDesignInput::vBelt), field("flat", &construe::api_geometry::DriveDesignInput::flat), field("rope", &construe::api_geometry::DriveDesignInput::rope), field("ropes", &construe::api_geometry::DriveDesignInput::ropes), field("traction", &construe::api_geometry::DriveDesignInput::traction));
};
template <>
struct Fields<construe::drive::Chain> {
    static constexpr const char* title = "drive::Chain";
    static constexpr auto list = std::make_tuple(field("t", &construe::drive::Chain::t), field("d", &construe::drive::Chain::d), field("b3", &construe::drive::Chain::b3), field("h", &construe::drive::Chain::h), field("A", &construe::drive::Chain::A), field("rows", &construe::drive::Chain::rows));
};
template <>
struct Fields<construe::drive::ChainCandidate> {
    static constexpr const char* title = "drive::ChainCandidate";
    static constexpr auto list = std::make_tuple(field("name", &construe::drive::ChainCandidate::name), field("chain", &construe::drive::ChainCandidate::chain), field("d2", &construe::drive::ChainCandidate::d2), field("Q", &construe::drive::ChainCandidate::Q), field("q", &construe::drive::ChainCandidate::q));
};
template <>
struct Fields<construe::drive::ChainDesign> {
    static constexpr const char* title = "drive::ChainDesign";
    static constexpr auto list = std::make_tuple(field("candidate", &construe::drive::ChainDesign::candidate), field("z1", &construe::drive::ChainDesign::z1), field("z2", &construe::drive::ChainDesign::z2), field("links", &construe::drive::ChainDesign::links), field("t", &construe::drive::ChainDesign::t), field("k4", &construe::drive::ChainDesign::k4), field("ke", &construe::drive::ChainDesign::ke), field("v", &construe::drive::ChainDesign::v), field("Ft", &construe::drive::ChainDesign::Ft), field("pAllowed", &construe::drive::ChainDesign::pAllowed), field("p", &construe::drive::ChainDesign::p), field("N", &construe::drive::ChainDesign::N), field("safety", &construe::drive::ChainDesign::safety), field("hits", &construe::drive::ChainDesign::hits), field("hitsAllowed", &construe::drive::ChainDesign::hitsAllowed), field("nMax", &construe::drive::ChainDesign::nMax), field("shaftLoad", &construe::drive::ChainDesign::shaftLoad), field("a", &construe::drive::ChainDesign::a), field("warnings", &construe::drive::ChainDesign::warnings));
};
template <>
struct Fields<construe::drive::ChainDesignInput> {
    static constexpr const char* title = "drive::ChainDesignInput";
    static constexpr auto list = std::make_tuple(field("P", &construe::drive::ChainDesignInput::P), field("n1", &construe::drive::ChainDesignInput::n1), field("i", &construe::drive::ChainDesignInput::i), field("z1", &construe::drive::ChainDesignInput::z1), field("z2", &construe::drive::ChainDesignInput::z2), field("k1", &construe::drive::ChainDesignInput::k1), field("k2", &construe::drive::ChainDesignInput::k2), field("k3", &construe::drive::ChainDesignInput::k3), field("a", &construe::drive::ChainDesignInput::a), field("even", &construe::drive::ChainDesignInput::even));
};
template <>
struct Fields<construe::drive::DrivePath> {
    static constexpr const char* title = "drive::DrivePath";
    static constexpr auto list = std::make_tuple(field("arcs", &construe::drive::DrivePath::arcs), field("tangents", &construe::drive::DrivePath::tangents), field("wrap", &construe::drive::DrivePath::wrap), field("length", &construe::drive::DrivePath::length));
};
template <>
struct Fields<construe::drive::FlatDesign> {
    static constexpr const char* title = "drive::FlatDesign";
    static constexpr auto list = std::make_tuple(field("D2", &construe::drive::FlatDesign::D2), field("v", &construe::drive::FlatDesign::v), field("wrap", &construe::drive::FlatDesign::wrap), field("Ft", &construe::drive::FlatDesign::Ft), field("p", &construe::drive::FlatDesign::p), field("c0", &construe::drive::FlatDesign::c0), field("c1", &construe::drive::FlatDesign::c1), field("c2", &construe::drive::FlatDesign::c2), field("c3", &construe::drive::FlatDesign::c3), field("width", &construe::drive::FlatDesign::width), field("rim", &construe::drive::FlatDesign::rim), field("F0", &construe::drive::FlatDesign::F0), field("shaftLoad", &construe::drive::FlatDesign::shaftLoad), field("warnings", &construe::drive::FlatDesign::warnings));
};
template <>
struct Fields<construe::drive::FlatDesignInput> {
    static constexpr const char* title = "drive::FlatDesignInput";
    static constexpr auto list = std::make_tuple(field("P", &construe::drive::FlatDesignInput::P), field("n1", &construe::drive::FlatDesignInput::n1), field("i", &construe::drive::FlatDesignInput::i), field("D1", &construe::drive::FlatDesignInput::D1), field("a", &construe::drive::FlatDesignInput::a), field("plies", &construe::drive::FlatDesignInput::plies), field("thickness", &construe::drive::FlatDesignInput::thickness), field("kind", &construe::drive::FlatDesignInput::kind), field("gamma", &construe::drive::FlatDesignInput::gamma), field("synthetic", &construe::drive::FlatDesignInput::synthetic), field("start", &construe::drive::FlatDesignInput::start), field("shifts", &construe::drive::FlatDesignInput::shifts));
};
template <>
struct Fields<construe::drive::Groove> {
    static constexpr const char* title = "drive::Groove";
    static constexpr auto list = std::make_tuple(field("section", &construe::drive::Groove::section), field("Wp", &construe::drive::Groove::Wp), field("b", &construe::drive::Groove::b), field("h", &construe::drive::Groove::h), field("e", &construe::drive::Groove::e), field("f", &construe::drive::Groove::f), field("r", &construe::drive::Groove::r), field("angle", &construe::drive::Groove::angle), field("dp", &construe::drive::Groove::dp));
};
template <>
struct Fields<construe::drive::RopeCandidate> {
    static constexpr const char* title = "drive::RopeCandidate";
    static constexpr auto list = std::make_tuple(field("name", &construe::drive::RopeCandidate::name), field("d", &construe::drive::RopeCandidate::d), field("F", &construe::drive::RopeCandidate::F));
};
template <>
struct Fields<construe::drive::RopeHoist> {
    static constexpr const char* title = "drive::RopeHoist";
    static constexpr auto list = std::make_tuple(field("blockEfficiency", &construe::drive::RopeHoist::blockEfficiency), field("branchForce", &construe::drive::RopeHoist::branchForce), field("requiredForce", &construe::drive::RopeHoist::requiredForce), field("blockDiameter", &construe::drive::RopeHoist::blockDiameter), field("chosen", &construe::drive::RopeHoist::chosen));
};
template <>
struct Fields<construe::drive::RopeHoistInput> {
    static constexpr const char* title = "drive::RopeHoistInput";
    static constexpr auto list = std::make_tuple(field("Q", &construe::drive::RopeHoistInput::Q), field("eta", &construe::drive::RopeHoistInput::eta), field("safety", &construe::drive::RopeHoistInput::safety), field("e", &construe::drive::RopeHoistInput::e), field("k", &construe::drive::RopeHoistInput::k), field("guides", &construe::drive::RopeHoistInput::guides));
};
template <>
struct Fields<construe::drive::Seg> {
    static constexpr const char* title = "drive::Seg";
    static constexpr auto list = std::make_tuple(field("kind", &construe::drive::Seg::kind), field("a", &construe::drive::Seg::a), field("b", &construe::drive::Seg::b), field("center", &construe::drive::Seg::center), field("radius", &construe::drive::Seg::radius), field("ccw", &construe::drive::Seg::ccw));
};
template <>
struct Fields<construe::drive::SprocketGeometry> {
    static constexpr const char* title = "drive::SprocketGeometry";
    static constexpr auto list = std::make_tuple(field("z", &construe::drive::SprocketGeometry::z), field("lambda", &construe::drive::SprocketGeometry::lambda), field("dd", &construe::drive::SprocketGeometry::dd), field("De", &construe::drive::SprocketGeometry::De), field("Di", &construe::drive::SprocketGeometry::Di), field("Lx", &construe::drive::SprocketGeometry::Lx), field("r", &construe::drive::SprocketGeometry::r), field("r1", &construe::drive::SprocketGeometry::r1), field("r2", &construe::drive::SprocketGeometry::r2), field("alpha", &construe::drive::SprocketGeometry::alpha), field("beta", &construe::drive::SprocketGeometry::beta), field("phi", &construe::drive::SprocketGeometry::phi), field("FG", &construe::drive::SprocketGeometry::FG), field("e", &construe::drive::SprocketGeometry::e), field("K", &construe::drive::SprocketGeometry::K), field("b", &construe::drive::SprocketGeometry::b), field("B", &construe::drive::SprocketGeometry::B), field("r3", &construe::drive::SprocketGeometry::r3), field("h3", &construe::drive::SprocketGeometry::h3), field("r4", &construe::drive::SprocketGeometry::r4), field("Dc", &construe::drive::SprocketGeometry::Dc));
};
template <>
struct Fields<construe::drive::TractionDesign> {
    static constexpr const char* title = "drive::TractionDesign";
    static constexpr auto list = std::make_tuple(field("requiredLoad", &construe::drive::TractionDesign::requiredLoad), field("chosen", &construe::drive::TractionDesign::chosen));
};
template <>
struct Fields<construe::drive::TractionInput> {
    static constexpr const char* title = "drive::TractionInput";
    static constexpr auto list = std::make_tuple(field("F", &construe::drive::TractionInput::F), field("safety", &construe::drive::TractionInput::safety));
};
template <>
struct Fields<construe::drive::VBeltDesign> {
    static constexpr const char* title = "drive::VBeltDesign";
    static constexpr auto list = std::make_tuple(field("section", &construe::drive::VBeltDesign::section), field("d1", &construe::drive::VBeltDesign::d1), field("d2", &construe::drive::VBeltDesign::d2), field("v", &construe::drive::VBeltDesign::v), field("Lp", &construe::drive::VBeltDesign::Lp), field("a", &construe::drive::VBeltDesign::a), field("wrap", &construe::drive::VBeltDesign::wrap), field("Cp", &construe::drive::VBeltDesign::Cp), field("Ca", &construe::drive::VBeltDesign::Ca), field("CL", &construe::drive::VBeltDesign::CL), field("CK", &construe::drive::VBeltDesign::CK), field("P0", &construe::drive::VBeltDesign::P0), field("belts", &construe::drive::VBeltDesign::belts), field("F0", &construe::drive::VBeltDesign::F0), field("shaftLoad", &construe::drive::VBeltDesign::shaftLoad), field("controlForce", &construe::drive::VBeltDesign::controlForce), field("deflection", &construe::drive::VBeltDesign::deflection), field("warnings", &construe::drive::VBeltDesign::warnings));
};
template <>
struct Fields<construe::drive::VBeltDesignInput> {
    static constexpr const char* title = "drive::VBeltDesignInput";
    static constexpr auto list = std::make_tuple(field("P", &construe::drive::VBeltDesignInput::P), field("n1", &construe::drive::VBeltDesignInput::n1), field("i", &construe::drive::VBeltDesignInput::i), field("section", &construe::drive::VBeltDesignInput::section), field("d1", &construe::drive::VBeltDesignInput::d1), field("a", &construe::drive::VBeltDesignInput::a), field("regime", &construe::drive::VBeltDesignInput::regime), field("shifts", &construe::drive::VBeltDesignInput::shifts), field("motor", &construe::drive::VBeltDesignInput::motor), field("slip", &construe::drive::VBeltDesignInput::slip));
};
template <>
struct Fields<construe::drive::Wheel> {
    static constexpr const char* title = "drive::Wheel";
    static constexpr auto list = std::make_tuple(field("c", &construe::drive::Wheel::c), field("r", &construe::drive::Wheel::r), field("side", &construe::drive::Wheel::side));
};
template <>
struct Fields<construe::exchange::BodyMesh> {
    static constexpr const char* title = "exchange::BodyMesh";
    static constexpr auto list = std::make_tuple(field("bodyId", &construe::exchange::BodyMesh::bodyId), field("positions", &construe::exchange::BodyMesh::positions), field("normals", &construe::exchange::BodyMesh::normals), field("triangles", &construe::exchange::BodyMesh::triangles), field("faceRanges", &construe::exchange::BodyMesh::faceRanges), field("edges", &construe::exchange::BodyMesh::edges), field("vertices", &construe::exchange::BodyMesh::vertices), field("failedFaces", &construe::exchange::BodyMesh::failedFaces), field("chordTol", &construe::exchange::BodyMesh::chordTol));
};
template <>
struct Fields<construe::exchange::EdgePolylines> {
    static constexpr const char* title = "exchange::EdgePolylines";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::EdgePolylines::name), field("polylines", &construe::exchange::EdgePolylines::polylines));
};
template <>
struct Fields<construe::exchange::FaceRange> {
    static constexpr const char* title = "exchange::FaceRange";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::FaceRange::name), field("firstTriangle", &construe::exchange::FaceRange::firstTriangle), field("count", &construe::exchange::FaceRange::count));
};
template <>
struct Fields<construe::exchange::VertexPos> {
    static constexpr const char* title = "exchange::VertexPos";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::VertexPos::name), field("position", &construe::exchange::VertexPos::position));
};
template <>
struct Fields<construe::gear::BevelGeometry> {
    static constexpr const char* title = "gear::BevelGeometry";
    static constexpr auto list = std::make_tuple(field("delta", &construe::gear::BevelGeometry::delta), field("deltaMate", &construe::gear::BevelGeometry::deltaMate), field("Re", &construe::gear::BevelGeometry::Re), field("de", &construe::gear::BevelGeometry::de), field("dae", &construe::gear::BevelGeometry::dae), field("dfe", &construe::gear::BevelGeometry::dfe), field("hae", &construe::gear::BevelGeometry::hae), field("hfe", &construe::gear::BevelGeometry::hfe), field("b", &construe::gear::BevelGeometry::b), field("u", &construe::gear::BevelGeometry::u));
};
template <>
struct Fields<construe::gear::BevelParams> {
    static constexpr const char* title = "gear::BevelParams";
    static constexpr auto list = std::make_tuple(field("me", &construe::gear::BevelParams::me), field("z1", &construe::gear::BevelParams::z1), field("z2", &construe::gear::BevelParams::z2), field("sigma", &construe::gear::BevelParams::sigma), field("xe", &construe::gear::BevelParams::xe), field("b", &construe::gear::BevelParams::b));
};
template <>
struct Fields<construe::gear::Geometry> {
    static constexpr const char* title = "gear::Geometry";
    static constexpr auto list = std::make_tuple(field("d", &construe::gear::Geometry::d), field("db", &construe::gear::Geometry::db), field("da", &construe::gear::Geometry::da), field("df", &construe::gear::Geometry::df), field("p", &construe::gear::Geometry::p), field("s", &construe::gear::Geometry::s), field("e", &construe::gear::Geometry::e), field("sa", &construe::gear::Geometry::sa), field("rForm", &construe::gear::Geometry::rForm), field("zMin", &construe::gear::Geometry::zMin), field("undercut", &construe::gear::Geometry::undercut), field("dy", &construe::gear::Geometry::dy), field("alphaW", &construe::gear::Geometry::alphaW), field("aw", &construe::gear::Geometry::aw), field("epsilon", &construe::gear::Geometry::epsilon), field("shaper", &construe::gear::Geometry::shaper), field("mt", &construe::gear::Geometry::mt), field("alphaT", &construe::gear::Geometry::alphaT), field("epsilonBeta", &construe::gear::Geometry::epsilonBeta), field("warnings", &construe::gear::Geometry::warnings));
};
template <>
struct Fields<construe::gear::Shaper> {
    static constexpr const char* title = "gear::Shaper";
    static constexpr auto list = std::make_tuple(field("nominal", &construe::gear::Shaper::nominal), field("type", &construe::gear::Shaper::type), field("m", &construe::gear::Shaper::m), field("z0", &construe::gear::Shaper::z0), field("x0", &construe::gear::Shaper::x0), field("nuQ", &construe::gear::Shaper::nuQ), field("nuL", &construe::gear::Shaper::nuL));
};
template <>
struct Fields<construe::gear::ShaperMesh> {
    static constexpr const char* title = "gear::ShaperMesh";
    static constexpr auto list = std::make_tuple(field("tool", &construe::gear::ShaperMesh::tool), field("d0", &construe::gear::ShaperMesh::d0), field("da0", &construe::gear::ShaperMesh::da0), field("alphaTw02", &construe::gear::ShaperMesh::alphaTw02), field("aw02", &construe::gear::ShaperMesh::aw02), field("dy02", &construe::gear::ShaperMesh::dy02));
};
template <>
struct Fields<construe::gear::WormGeometry> {
    static constexpr const char* title = "gear::WormGeometry";
    static constexpr auto list = std::make_tuple(field("d1", &construe::gear::WormGeometry::d1), field("da1", &construe::gear::WormGeometry::da1), field("df1", &construe::gear::WormGeometry::df1), field("gamma", &construe::gear::WormGeometry::gamma), field("px", &construe::gear::WormGeometry::px), field("pz", &construe::gear::WormGeometry::pz), field("d2", &construe::gear::WormGeometry::d2), field("da2", &construe::gear::WormGeometry::da2), field("df2", &construe::gear::WormGeometry::df2), field("aw", &construe::gear::WormGeometry::aw), field("dw1", &construe::gear::WormGeometry::dw1), field("u", &construe::gear::WormGeometry::u));
};
template <>
struct Fields<construe::gear::WormParams> {
    static constexpr const char* title = "gear::WormParams";
    static constexpr auto list = std::make_tuple(field("m", &construe::gear::WormParams::m), field("q", &construe::gear::WormParams::q), field("z1", &construe::gear::WormParams::z1), field("z2", &construe::gear::WormParams::z2), field("x", &construe::gear::WormParams::x));
};
template <>
struct Fields<construe::kernel::Curve2> {
    static constexpr const char* title = "kernel::Curve2";
    static constexpr auto list = std::make_tuple(field("kind", &construe::kernel::Curve2::kind), field("p", &construe::kernel::Curve2::p), field("p1", &construe::kernel::Curve2::p1), field("p2", &construe::kernel::Curve2::p2), field("center", &construe::kernel::Curve2::center), field("radius", &construe::kernel::Curve2::radius), field("start", &construe::kernel::Curve2::start), field("end", &construe::kernel::Curve2::end), field("minor", &construe::kernel::Curve2::minor), field("angle", &construe::kernel::Curve2::angle), field("spline", &construe::kernel::Curve2::spline));
};
template <>
struct Fields<construe::kernel::CurveInfo> {
    static constexpr const char* title = "kernel::CurveInfo";
    static constexpr auto list = std::make_tuple(field("kind", &construe::kernel::CurveInfo::kind), field("p1", &construe::kernel::CurveInfo::p1), field("p2", &construe::kernel::CurveInfo::p2), field("center", &construe::kernel::CurveInfo::center), field("axis", &construe::kernel::CurveInfo::axis), field("radius", &construe::kernel::CurveInfo::radius), field("closed", &construe::kernel::CurveInfo::closed), field("otherKind", &construe::kernel::CurveInfo::otherKind));
};
template <>
struct Fields<construe::kernel::GeometryEvaluator> {
    static constexpr const char* title = "kernel::GeometryEvaluator";
    static constexpr auto list = std::make_tuple(field("dim", &construe::kernel::GeometryEvaluator::dim), field("lo", &construe::kernel::GeometryEvaluator::lo), field("hi", &construe::kernel::GeometryEvaluator::hi), field("orient", &construe::kernel::GeometryEvaluator::orient));
};
template <>
struct Fields<construe::kernel::SurfaceInfo> {
    static constexpr const char* title = "kernel::SurfaceInfo";
    static constexpr auto list = std::make_tuple(field("kind", &construe::kernel::SurfaceInfo::kind), field("point", &construe::kernel::SurfaceInfo::point), field("dir", &construe::kernel::SurfaceInfo::dir), field("radius", &construe::kernel::SurfaceInfo::radius), field("minorRadius", &construe::kernel::SurfaceInfo::minorRadius), field("halfAngle", &construe::kernel::SurfaceInfo::halfAngle), field("convex", &construe::kernel::SurfaceInfo::convex), field("otherKind", &construe::kernel::SurfaceInfo::otherKind));
};
template <>
struct Fields<construe::regen::AssemblyDatum> {
    static constexpr const char* title = "regen::AssemblyDatum";
    static constexpr auto list = std::make_tuple(field("kind", &construe::regen::AssemblyDatum::kind), field("node", &construe::regen::AssemblyDatum::node), field("id", &construe::regen::AssemblyDatum::id), field("name", &construe::regen::AssemblyDatum::name), field("plane", &construe::regen::AssemblyDatum::plane), field("point", &construe::regen::AssemblyDatum::point), field("dir", &construe::regen::AssemblyDatum::dir), field("polylines", &construe::regen::AssemblyDatum::polylines), field("entities", &construe::regen::AssemblyDatum::entities));
};
template <>
struct Fields<construe::regen::DatumSketch> {
    static constexpr const char* title = "regen::DatumSketch";
    static constexpr auto list = std::make_tuple(field("frame", &construe::regen::DatumSketch::frame), field("points", &construe::regen::DatumSketch::points), field("lines", &construe::regen::DatumSketch::lines), field("circles", &construe::regen::DatumSketch::circles), field("normals", &construe::regen::DatumSketch::normals), field("curves", &construe::regen::DatumSketch::curves));
};
template <>
struct Fields<construe::regen::GearEntry> {
    static constexpr const char* title = "regen::GearEntry";
    static constexpr auto list = std::make_tuple(field("feature", &construe::regen::GearEntry::feature), field("internal", &construe::regen::GearEntry::internal), field("sector", &construe::regen::GearEntry::sector), field("module", &construe::regen::GearEntry::module), field("shift", &construe::regen::GearEntry::shift), field("teeth", &construe::regen::GearEntry::teeth), field("formed", &construe::regen::GearEntry::formed), field("accuracy", &construe::regen::GearEntry::accuracy), field("rack", &construe::regen::GearEntry::rack), field("spline", &construe::regen::GearEntry::spline), field("alpha", &construe::regen::GearEntry::alpha), field("alphaN", &construe::regen::GearEntry::alphaN), field("centering", &construe::regen::GearEntry::centering), field("roundRoot", &construe::regen::GearEntry::roundRoot), field("nominal", &construe::regen::GearEntry::nominal), field("designation", &construe::regen::GearEntry::designation), field("origin", &construe::regen::GearEntry::origin), field("dir", &construe::regen::GearEntry::dir), field("ref", &construe::regen::GearEntry::ref), field("width", &construe::regen::GearEntry::width), field("start", &construe::regen::GearEntry::start), field("angle", &construe::regen::GearEntry::angle), field("d", &construe::regen::GearEntry::d), field("da", &construe::regen::GearEntry::da), field("df", &construe::regen::GearEntry::df), field("beta", &construe::regen::GearEntry::beta), field("left", &construe::regen::GearEntry::left), field("form", &construe::regen::GearEntry::form), field("length", &construe::regen::GearEntry::length), field("mateTeeth", &construe::regen::GearEntry::mateTeeth), field("shaftAngle", &construe::regen::GearEntry::shaftAngle), field("coneAngle", &construe::regen::GearEntry::coneAngle), field("coneDistance", &construe::regen::GearEntry::coneDistance), field("starts", &construe::regen::GearEntry::starts), field("diameterFactor", &construe::regen::GearEntry::diameterFactor), field("lead", &construe::regen::GearEntry::lead), field("workingDistance", &construe::regen::GearEntry::workingDistance), field("wormType", &construe::regen::GearEntry::wormType));
};
template <>
struct Fields<construe::regen::Motion3> {
    static constexpr const char* title = "regen::Motion3";
    static constexpr auto list = std::make_tuple(field("R", &construe::regen::Motion3::R), field("t", &construe::regen::Motion3::t));
};
template <>
struct Fields<construe::regen::RefAxis> {
    static constexpr const char* title = "regen::RefAxis";
    static constexpr auto list = std::make_tuple(field("point", &construe::regen::RefAxis::point), field("dir", &construe::regen::RefAxis::dir));
};
template <>
struct Fields<construe::regen::SketchCurve3> {
    static constexpr const char* title = "regen::SketchCurve3";
    static constexpr auto list = std::make_tuple(field("eval", &construe::regen::SketchCurve3::eval), field("place", &construe::regen::SketchCurve3::place), field("polyline", &construe::regen::SketchCurve3::polyline));
};
template <>
struct Fields<construe::regen::ThreadEntry> {
    static constexpr const char* title = "regen::ThreadEntry";
    static constexpr auto list = std::make_tuple(field("feature", &construe::regen::ThreadEntry::feature), field("designation", &construe::regen::ThreadEntry::designation), field("internal", &construe::regen::ThreadEntry::internal), field("origin", &construe::regen::ThreadEntry::origin), field("dir", &construe::regen::ThreadEntry::dir), field("radius", &construe::regen::ThreadEntry::radius), field("d", &construe::regen::ThreadEntry::d), field("pitch", &construe::regen::ThreadEntry::pitch), field("length", &construe::regen::ThreadEntry::length), field("height", &construe::regen::ThreadEntry::height), field("taper", &construe::regen::ThreadEntry::taper), field("left", &construe::regen::ThreadEntry::left));
};
template <>
struct Fields<construe::sheet::BendLine> {
    static constexpr const char* title = "sheet::BendLine";
    static constexpr auto list = std::make_tuple(field("a", &construe::sheet::BendLine::a), field("b", &construe::sheet::BendLine::b), field("up", &construe::sheet::BendLine::up), field("angle", &construe::sheet::BendLine::angle), field("radius", &construe::sheet::BendLine::radius), field("feature", &construe::sheet::BendLine::feature), field("steps", &construe::sheet::BendLine::steps));
};
template <>
struct Fields<construe::sheet::FlatPattern> {
    static constexpr const char* title = "sheet::FlatPattern";
    static constexpr auto list = std::make_tuple(field("curves", &construe::sheet::FlatPattern::curves), field("bends", &construe::sheet::FlatPattern::bends), field("area", &construe::sheet::FlatPattern::area), field("marks", &construe::sheet::FlatPattern::marks));
};
template <>
struct Fields<construe::sheet::FormMark> {
    static constexpr const char* title = "sheet::FormMark";
    static constexpr auto list = std::make_tuple(field("curves", &construe::sheet::FormMark::curves), field("at", &construe::sheet::FormMark::at), field("kind", &construe::sheet::FormMark::kind), field("feature", &construe::sheet::FormMark::feature));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_geometry;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "geometry";
    t.commands.push_back({"geometry.tessellationCount", true, {}, resultSchema<int>(),
                          "`tessellationCount()` — `int` — число вычисленных сеток показа (промахов кэша `tessellation`, `instanceTessellation`, `contextTessellation`, сеток разрезанных тел) с начала сеанса; диагностика и тесты",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_geometry::Geometry(s).tessellationCount()); }, false});
    t.commands.push_back({"geometry.bodies", true, {param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<std::vector<::construe::api::BodyInfo>>>(),
                          "`bodies(ref)` — `list<BodyInfo>` в порядке тел Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).bodies(arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.flatPattern", true, {}, resultSchema<Result<::construe::sheet::FlatPattern>>(),
                          "`flatPattern()` — Развёртка листовой детали конечного состояния (sheet.md §2.4, §4.8): `{curves: list<Curve2>, bends: list<{a, b, up, angle, radius, feature}>, area}` в плоских координатах развёртки Ошибки: `API_STATE_UNAVAILABLE` (нет результата или не листовая деталь)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_geometry::Geometry(s).flatPattern()); }, false});
    t.commands.push_back({"geometry.sheetOverlaps", true, {param<bool>("flat", true), param<::construe::kernel::TessParams>("params", true)}, resultSchema<Result<std::vector<::construe::exchange::BodyMesh>>>(),
                          "`sheetOverlaps(flat, params)` — Места наложения листовой детали конечного состояния (sheet.md §4.8а): сетки общих тел пар кусков развёртки (`flat`) или согнутого тела, тела `overlap:<n>`; нет наложения или не листовая деталь — пусто Ошибки: Ошибки допуска хорды, как у `tessellation`; `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).sheetOverlaps(arg<bool>(p, "flat"), arg<::construe::kernel::TessParams>(p, "params"))); }, false});
    t.commands.push_back({"geometry.referenceGeometry", true, {param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<::construe::api::ReferenceGeometry>>(),
                          "`referenceGeometry(ref)` — Справочные плоскости и оси состояния (regen.md §2.1): `{planes: map<featureId, Plane>, axes: map<featureId, {point, dir}>, csys: map<featureId, Plane>, curves: map<featureId, {points, closed}>, surfaces: map<featureId, BodyMesh>, surfacesClosed: map<featureId, [closedU, closedV]>, points: map<featureId, Point3>}`; `points` — справочные точки (`PartState.points`, regen.md §4.6д); `curves` — ломаная кривой `paramCurve` по `PARAM_VIEW_CURVE_SAMPLES` = 8 равным шагам параметра на каждый непустой интервал узлов (последняя точка — конец; у замкнутой — равна первой); `surfaces` — сетка поверхности `paramSurface`: по `PARAM_VIEW_SURF_SAMPLES` = 4 шага на интервал узлов по каждому направлению (не больше `PARAM_VIEW_SURF_MAX` = 200 на направление — тогда шагов на интервал меньше, не меньше 1), треугольники `(i,j)(i+1,j)(i+1,j+1)` и `(i,j)(i+1,j+1)(i,j+1)`, нормали — центральные разности сетки, одна грань `<ID>.surface` Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).referenceGeometry(arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.nestedReferenceGeometry", true, {}, resultSchema<std::vector<::construe::regen::AssemblyDatum>>(),
                          "`nestedReferenceGeometry()` — Справочные плоскости, оси и видимые эскизы вложенных подсборок активной сборки в мировом положении (regen_assembly.md §2 «Перечень справочных объектов»): список `{kind: plane / axis / sketch, node, id, name, plane, point, dir, polylines, entities}` (`entities` — система координат, точки, отрезки, окружности и дуги эскиза; всё — мировое); эскиз, ось и точка, скрытые явно в своей подсборке (`visibility` её элемента, doc.md §2.4ж; подсборка другого файла — по её файлу), не выдаются — как в окне подсборки; перечень опор сопряжений их сохраняет. Эскизы и справочная геометрия деталей в сборке не показываются вовсе, при любой их видимости в детали: от детали в сборке видны только тела; не сборка — пусто",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_geometry::Geometry(s).nestedReferenceGeometry()); }, false});
    t.commands.push_back({"geometry.tessellation", false, {param<std::string>("bodyId", true), param<::construe::api::StateRef>("ref", true), param<::construe::kernel::TessParams>("params", true), param<double>("acceptChordTol", false)}, resultSchema<Result<::construe::exchange::BodyMesh>>(),
                          "`tessellation(bodyId, ref, params, acceptChordTol?)` — `BodyMesh` (§5.2); `acceptChordTol` (мм, по умолчанию 0) — правило готовой сетки §5.2 Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`, `KERNEL_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).tessellation(arg<std::string>(p, "bodyId"), arg<::construe::api::StateRef>(p, "ref"), arg<::construe::kernel::TessParams>(p, "params"), (p.contains("acceptChordTol") ? arg<double>(p, "acceptChordTol") : []() -> double { return 0; }()))); }, false});
    t.commands.push_back({"geometry.topologyInfo", true, {param<std::string>("name", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<::construe::api::TopologyInfo>>(),
                          "`topologyInfo(name, ref)` — `TopologyInfo` (ниже) по ссылке — имени или запросу из одной сущности (regen/naming.md §5.7); контекстное имя `<путь>/<имя>` — в контекстном состоянии детали (regen_assembly.md §7в), если оно есть Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).topologyInfo(arg<std::string>(p, "name"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.tangentChain", true, {param<std::string>("edge", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<::construe::api::TangentChain>>(),
                          "`tangentChain(edge, ref)` — Цепочка касательных рёбер контура грани для выбора двойным щелчком (app_view.md §3.5а): `TangentChain { bodyId, edges }` — стабильные имена логических рёбер тела ребра `edge` (имя ребра состояния), первым — само `edge`, затем в порядке обхода в ширину. От каждого ребра цепочки через каждую его концевую вершину (`LogicalEdge.ends` канонической топологии тела) берётся всякое другое логическое ребро того же тела с этой вершиной, кроме швов (`f1 = f2`), у которого есть общая грань с текущим (так цепочка идёт по контуру грани) и которое продолжает текущее касательно: направления кривых от вершины (`edgeEvaluator`, производная в конце параметра, ближнем к вершине; от начала — `+C′`, от конца — `−C′`) противоположны с точностью `TANGENT_CHAIN_ANGLE` = 1° (`dot ≤ −cos TANGENT_CHAIN_ANGLE`); рёбра без концов (окружность) и вершины, где кривая не вычисляется, цепочку не продолжают. Повторов нет Ошибки: `API_NOT_FOUND` (имя), `API_INVALID_ARGUMENT` (`name: \"edge\"`: не " "ребро), `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).tangentChain(arg<std::string>(p, "edge"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.edgeBlendFrame", true, {param<std::string>("edge", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<::construe::api::EdgeBlendFrame>>(),
                          "`edgeBlendFrame(edge, ref)` — Рамка манипулятора скругления и фаски на ребре (app_features.md §5.8): `EdgeBlendFrame { point, toCenter, convex }` — `point` = `edgeMidpoint` среднего ядрового ребра логического ребра (kernel.md §3.8); `n1`, `n2` — внешние нормали `faceNormalAt` двух граней ребра (`f1`, `f2` таблицы имён) в `point`; `convex` — по форме у точки: `t = n1 × n2` (норм.), `a = n2 × t`, шаг `ε = max(EDGE_BLEND_PROBE_MIN = 1e-4 мм, EDGE_BLEND_PROBE_REL = 1e-3 · edgeLength)`; `u2` — то из `±a`, у которого `distanceToFace(f2, point ± a·ε)` меньше (направление поперёк ребра внутрь грани 2; равные — `+a`); `convex = u2·n1 < 0` (грань 2 уходит за касательную плоскость грани 1); `toCenter` — единичный `−(n1 + n2)` у выпуклого, `n1 + n2` у вогнутого (к центру скругления). Контекстное имя — как у `topologyInfo` Ошибки: `API_NOT_FOUND` (имя), `API_INVALID_ARGUMENT` (`name: \"edge\"`, `reason`: `notEdge` — не ребро; `degenerate` — у ребра одна грань, нет ядровых рёбер или `",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).edgeBlendFrame(arg<std::string>(p, "edge"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.measure", true, {param<std::vector<std::string>>("refs", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<std::vector<::construe::api::MeasureItem>>>(),
                          "`measure(refs, ref)` — Замер 1–2 сущностей: `refs` — ссылки на грани, рёбра, вершины состояния — имя или запрос из одной сущности (regen/naming.md §5.7), ID исходной плоскости (`plane:front` …) или справочной плоскости состояния, начало координат `origin`, исходная ось `axis:x Ошибки: Y",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).measure(arg<std::vector<std::string>>(p, "refs"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.selectionCandidates", true, {param<std::string>("input", true), param<std::vector<std::string>>("picks", true), param<::construe::api::StateRef>("ref", true), param<::construe::api::SelectionFilter>("filter", false)}, resultSchema<Result<::construe::api::SelectionResult>>(),
                          "`selectionCandidates(input, picks, ref, filter?)` — Разбор выбранного пользователем в значение входа команды `input` (`plane`, `direction`, `axis`, `point`): `SelectionResult {status, need, extensible, candidates}` — классы, таблицы, порядок и формат кандидатов — app_view.md §2.2, §3, §4, §7.1; `picks` — ссылки выбранного в порядке щелчков; `filter` — `directOnly`, `asFeature`, `inPlane`, `valueKeys` (selection.md §7.1); чистое чтение состояния `ref` (документ не меняется) Ошибки: `API_STATE_UNAVAILABLE`, `API_INVALID_ARGUMENT` (`name: \"input\"` — неизвестный вход; `name: \"picks\"` — больше `SEL_MAX_PICKS`; `name: \"filter\"` — `asFeature` у входа, кроме `plane` и `axis`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).selectionCandidates(arg<std::string>(p, "input"), arg<std::vector<std::string>>(p, "picks"), arg<::construe::api::StateRef>(p, "ref"), (p.contains("filter") ? arg<::construe::api::SelectionFilter>(p, "filter") : []() -> ::construe::api::SelectionFilter { return {}; }()))); }, false});
    t.commands.push_back({"geometry.datumPlane", true, {param<std::string>("datumId", true)}, resultSchema<std::optional<::construe::Plane>>(),
                          "`datumPlane(datumId)` — Плоскость исходной геометрии (`plane:front` / `plane:top` / `plane:right`, doc.md §2.5) или ничего; не зависит от сеанса",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).datumPlane(arg<std::string>(p, "datumId"))); }, false});
    t.commands.push_back({"geometry.massProperties", true, {param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<::construe::api::MassInfo>>(),
                          "`massProperties(ref)` — Масс-характеристики всех тел состояния активного элемента: `volume` (мм³), `area` (мм²), `centroid` (мм), `principalMoments` (3 числа по возрастанию) и `principalAxes` (единичные векторы) тензора инерции относительно центра масс при плотности 1 кг/м³ (кг·мм², для получения при плотности ρ — умножить на ρ), `density` (кг/м³ материала элемента или нет), `mass` (кг = ρ·`volume`·1e-9; нет без материала); пустое состояние — нули. Тензор — сумма тензоров тел относительно общего центра масс (теорема Штейнера) Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).massProperties(arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.threads", true, {param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<std::vector<::construe::regen::ThreadEntry>>>(),
                          "`threads(ref)` — Резьбы состояния (`PartState.threads`, regen.md §2.1) — для условного изображения Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).threads(arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.gears", true, {param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<std::vector<::construe::regen::GearEntry>>>(),
                          "`gears(ref)` — Зубчатые венцы состояния (`PartState.gears`, regen.md §2.1) — параметры, ось, ширина, диаметры; для панели и проверок Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).gears(arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"geometry.gearGeometry", true, {param<double>("module", true), param<int>("teeth", true), param<double>("shift", true), param<bool>("internal", true)}, resultSchema<Result<::construe::gear::Geometry>>(),
                          "`gearGeometry(module, teeth, shift, internal)` — Параметры колеса без документа — `gear.geometry` (gear.md §3): `d, db, da, df, s, e, sa, rForm, undercut, dy, alphaW, aw, epsilon, warnings`; для панели «Зубчатый венец» (app_features.md §5.3л) Ошибки: Ошибки `gear.geometry` (gear.md §7)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).gearGeometry(arg<double>(p, "module"), arg<int>(p, "teeth"), arg<double>(p, "shift"), arg<bool>(p, "internal"))); }, false});
    t.commands.push_back({"geometry.bevelGearGeometry", true, {param<::construe::gear::BevelParams>("p", true)}, resultSchema<Result<::construe::gear::BevelGeometry>>(),
                          "`bevelGearGeometry(p)` — Размеры конического прямозубого колеса без документа (gear.md §3.8): `delta, deltaMate, Re, de, dae, dfe, hae, hfe, b, u`; для панели «Зубчатый венец» Ошибки: Ошибки `gear.bevelGeometry` (gear.md §3.8)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).bevelGearGeometry(arg<::construe::gear::BevelParams>(p, "p"))); }, false});
    t.commands.push_back({"geometry.wormGearGeometry", true, {param<::construe::gear::WormParams>("p", true)}, resultSchema<Result<::construe::gear::WormGeometry>>(),
                          "`wormGearGeometry(p)` — Размеры червячной пары без документа (gear.md §3.9): `d1, da1, df1, gamma, px, pz, d2, da2, df2, aw, dw1, u`; для панели «Зубчатый венец» Ошибки: Ошибки `gear.wormGeometry` (gear.md §3.9)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).wormGearGeometry(arg<::construe::gear::WormParams>(p, "p"))); }, false});
    t.commands.push_back({"geometry.sprocketGeometry", true, {param<double>("t", true), param<double>("d1", true), param<double>("b3", true), param<double>("h", true), param<double>("A", true), param<int>("rows", true), param<int>("z", true), param<bool>("plain", true)}, resultSchema<Result<::construe::drive::SprocketGeometry>>(),
                          "`sprocketGeometry(t, d1, b3, h, A, rows, z, plain)` — Звёздочка ГОСТ 591-69 без документа — `drive.sprocketGeometry` (drive.md §4.1): диаметры, профиль впадины, венец; для панели «Венец» «под цепь» (app_features.md) Ошибки: Ошибки `drive.sprocketGeometry` (`DRIVE_CHAIN`, `DRIVE_LAMBDA`, `DRIVE_TEETH`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).sprocketGeometry(arg<double>(p, "t"), arg<double>(p, "d1"), arg<double>(p, "b3"), arg<double>(p, "h"), arg<double>(p, "A"), arg<int>(p, "rows"), arg<int>(p, "z"), arg<bool>(p, "plain"))); }, false});
    t.commands.push_back({"geometry.pulleyGrooveGeometry", true, {param<std::string>("section", true), param<double>("dp", true)}, resultSchema<Result<::construe::drive::Groove>>(),
                          "`pulleyGrooveGeometry(section, dp)` — Канавка клиноременного шкива по сечению и расчётному диаметру (drive.md §4.2): `Wp, b, h, e, f, r`, угол; для панели «Канавки шкива» Ошибки: `DRIVE_SECTION`, `DRIVE_DIAMETER`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).pulleyGrooveGeometry(arg<std::string>(p, "section"), arg<double>(p, "dp"))); }, false});
    t.commands.push_back({"geometry.drivePath", true, {param<std::vector<::construe::drive::Wheel>>("wheels", true)}, resultSchema<Result<::construe::drive::DrivePath>>(),
                          "`drivePath(wheels)` — Замкнутый путь цепи или ремня по колёсам в порядке обхода (drive.md §4.3): дуги, касательные, углы обхвата, длина Ошибки: Ошибки `drive.drivePath`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).drivePath(arg<std::vector<::construe::drive::Wheel>>(p, "wheels"))); }, false});
    t.commands.push_back({"geometry.driveDesign", true, {param<::construe::api_geometry::DriveDesignInput>("in", true)}, resultSchema<Result<::construe::api_geometry::DriveDesign>>(),
                          "`driveDesign(in)` — Проектный расчёт (drive.md §4.7, §4.9, §4.10): `in.kind` — `chain` (с кандидатами цепей), `vBelt`, `flat`, `rope` (вход полиспаста `rope` и канаты-кандидаты `ropes`) или `traction` (усилие и запас `traction`, кандидаты — цепи `candidates` по возрастанию разрушающей нагрузки) и вход этого вида; ответ — итог этого вида; для окна расчёта передачи Ошибки: `DRIVE_DESIGN_INPUT` (`name: \"kind\"`), ошибки расчёта",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_geometry::Geometry(s).driveDesign(arg<::construe::api_geometry::DriveDesignInput>(p, "in"))); }, false});
    t.excluded.push_back({"geometry.readPointTable", "helper"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("geometry"); }
} registration;

}
