// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_drawing/drawing.h"

#include "api/errors.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "drawing_views/standards.h"
#include "drawing_views/view_edit.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_drawing {

namespace {

constexpr const char* SPRUE_PACKAGE = "gost-22077.mold-sprue-bush";
constexpr double MOLD_DRAWING_GAP_MM = 20;
constexpr double MOLD_DRAWING_TITLE_MM = 55;
constexpr double MOLD_DRAWING_LINE_MARGIN_MM = 10;

struct MoldOfAssembly {
    Point3 sprue{0, 0, 0};
    Vec3 z{0, 0, 1};
    std::string moving;
};

std::optional<MoldOfAssembly> moldOf(const doc::Document& d, const doc::Element& a) {
    if (!a.isAssembly()) return std::nullopt;
    MoldOfAssembly m;
    std::string movingInstance;
    for (const auto& f : a.features()) {
        if (f->type() != doc::FeatureType::MoldPocket || !f->pattern()) continue;
        const std::string p = f->pattern()->def().value("plate", std::string());
        if (const auto s = p.find('/'); s != std::string::npos) {
            movingInstance = p.substr(0, s);
            break;
        }
    }
    bool sprue = false;
    for (const auto& in : a.instances()) {
        if (in.id() == movingInstance) m.moving = in.refElement();
        if (!doc::isLibraryRef(in.refFile())) continue;
        const doc::LibraryPart* lp = d.libraryPart(doc::libraryRefId(in.refFile()));
        if (!lp || lp->package != SPRUE_PACKAGE) continue;
        const Quat q(in.rotation()[0], in.rotation()[1], in.rotation()[2], in.rotation()[3]);
        m.z = -(q.normalized() * Vec3(0, 1, 0));
        m.sprue = Point3(in.position()[0], in.position()[1], in.position()[2]);
        sprue = true;
    }
    if (!sprue || m.moving.empty() || d.elementIndex(m.moving) < 0) return std::nullopt;
    return m;
}

Vec3 worldAxis(const Vec3& v) {
    int i = 0;
    for (int k = 1; k < 3; ++k)
        if (std::abs(v[k]) > std::abs(v[i])) i = k;
    Vec3 e = Vec3::Zero();
    e[i] = v[i] < 0 ? -1 : 1;
    return e;
}

struct Extent {
    double size = 0, centre = 0;
};
Extent along(const BBox3& b, const Vec3& dir) {
    double lo = 0, hi = 0;
    bool first = true;
    for (int c = 0; c < 8; ++c) {
        const Point3 p((c & 1) ? b.max().x() : b.min().x(), (c & 2) ? b.max().y() : b.min().y(), (c & 4) ? b.max().z() : b.min().z());
        const double t = p.dot(dir);
        if (first || t < lo) lo = t;
        if (first || t > hi) hi = t;
        first = false;
    }
    return {hi - lo, 0.5 * (lo + hi)};
}

Json vec3(const Vec3& v) {
    return Json::array({v.x(), v.y(), v.z()});
}

}

Result<MoldDrawing> DrawingApi::addMoldDrawing() {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    const doc::Document& D = self().doc();
    const doc::Element& A = D.active();
    if (!A.isAssembly()) return notAssembly(A.id());
    const auto mold = moldOf(D, A);
    if (!mold) return Error("API_MOLD_NOT_MOLD").with("id", A.id());
    const std::string assembly = A.id(), moving = mold->moving;
    const Vec3 up = worldAxis(mold->z);
    const Vec3 n = std::abs(up.z()) > 0.5 ? Vec3(0, 1, 0) : Vec3(0, 0, 1);
    const Vec3 right = up.cross(n);
    const Vec3 upMoving = up.cross(right);
    const Point3 sprue = mold->sprue;
    return self().inGroup<MoldDrawing>("undo.addMoldDrawing", [&]() -> Result<MoldDrawing> {
        MoldDrawing out;
        for (const auto& e : self().doc().elements())
            if (e.kind() == "specification" && e.specAssembly() == assembly) {
                out.specification = e.id();
                break;
            }
        if (out.specification.empty()) {
            doc::Document nd = self().doc();
            doc::Element e;
            e.id() = doc::allocate(nd, doc::IdKind::Element);
            e.kind() = "specification";
            e.name() = doc::defaultElementName(nd, e.kind());
            e.specAssembly() = assembly;
            out.specification = e.id();
            nd.elements().push_back(std::move(e));
            if (auto s = self().commit(std::move(nd), "undo.addElement", {}, out.specification); !s) return s.error();
        }
        auto id = self().addDrawing();
        if (!id) return id.error();
        out.drawing = *id;
        out.sheet = self().doc().active().sheets().front().id();
        auto box = modelBox({}, assembly);
        if (!box) return box.error();
        auto movingBox = modelBox({}, moving);
        if (!movingBox) return movingBox.error();
        const Extent wr = along(*box, right), hu = along(*box, up), dn = along(*box, n);
        const Extent mr = along(*movingBox, right), mu = along(*movingBox, upMoving);
        if (auto s = updateSheet(out.sheet, Json{{"format", "A1"}, {"orientation", "landscape"}}); !s) return s.error();
        const doc::Element& el = self().doc().active();
        const drawing::SheetField field = drawing::sheetField(el, el.sheets().front(), 0);
        const double W = field.frame.max.x() - field.frame.min.x(), H = field.frame.max.y() - field.frame.min.y();
        const double g = MOLD_DRAWING_GAP_MM;
        std::string scale;
        double k = 0, smallest = 0;
        std::string smallestText;
        for (const auto& t : drawing::standardScales()) {
            const double v = doc::scaleValue(t).value_or(0);
            if (v <= 0) continue;
            if (smallestText.empty() || v < smallest) smallest = v, smallestText = t;
            if (v > 1 + 1e-12 || v <= k) continue;
            const bool fits = v * (wr.size + dn.size) <= W - 3 * g && v * (hu.size + mu.size) <= H - 3 * g &&
                              v * hu.size <= H - MOLD_DRAWING_TITLE_MM - 3 * g;
            if (fits) k = v, scale = t;
        }
        if (scale.empty()) k = smallest, scale = smallestText;
        if (auto s = updateSheet(out.sheet, Json{{"scale", scale}, {"scaleManual", true}}); !s) return s.error();
        const double left = field.frame.min.x() + g, top = field.frame.max.y() - g;
        const Point2 mainPos(left + 0.5 * k * wr.size, top - 0.5 * k * hu.size);
        Json ref{{"element", assembly}};
        auto main = addView(out.sheet, Json{{"kind", "base"}, {"ref", ref}, {"orientation", "plane"}, {"normal", vec3(n)}, {"up", vec3(up)},
                                            {"position", {mainPos.x(), mainPos.y()}}});
        if (!main) return main.error();
        out.mainView = *main;
        const double lo = -0.5 * hu.size - MOLD_DRAWING_LINE_MARGIN_MM, hi = 0.5 * hu.size + MOLD_DRAWING_LINE_MARGIN_MM;
        const double cx = sprue.dot(right), cy = hu.centre;
        const Point2 sectionPos(left + k * wr.size + g + 0.5 * k * dn.size, mainPos.y());
        auto section = addView(out.sheet, Json{{"kind", "section"}, {"parent", out.mainView}, {"line", {{cx, cy + lo}, {cx, cy + hi}}},
                                               {"position", {sectionPos.x(), sectionPos.y()}}});
        if (!section) return section.error();
        out.sectionView = *section;
        const Point2 movingPos(mainPos.x() + k * (mr.centre - wr.centre), top - k * hu.size - g - 0.5 * k * mu.size);
        auto mv = addView(out.sheet, Json{{"kind", "base"}, {"ref", Json{{"element", moving}}}, {"orientation", "plane"}, {"normal", vec3(up)},
                                          {"up", vec3(upMoving)}, {"position", {movingPos.x(), movingPos.y()}}});
        if (!mv) return mv.error();
        out.movingView = *mv;
        return out;
    });
}

}
