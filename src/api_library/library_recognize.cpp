// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_library/library_recognize.h"

#include "doc/model.h"
#include "expr/variables.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "regen/part_model.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"

#include <Eigen/Eigenvalues>

#include <algorithm>
#include <cmath>

namespace construe::api_library {

namespace {

struct RowSizes {
    double a = 0, wMin = 0, wMax = 0;
};

enum class Role { None, Bolt, Nut, Washer, Bearing };

Role roleOf(const library::Package& p) {
    const auto& d = p.description;
    const auto has = [&](const char* c) { return p.sizes.column(c) >= 0; };
    if ((d.kind == "bolt" || d.kind == "screw") && has("l") && has("k") && has("s")) return Role::Bolt;
    if ((d.kind == "nut" || d.kind == "castleNut") && has("h") && has("s")) return Role::Nut;
    if (d.kind == "washer" && has("h") && has("d2")) return Role::Washer;
    const std::string suffix = ".bearing";
    if (d.id.size() > suffix.size() && d.id.compare(d.id.size() - suffix.size(), suffix.size(), suffix) == 0 && has("D") && has("B"))
        return Role::Bearing;
    return Role::None;
}

std::optional<RowSizes> sizesOf(const library::Package& p, Role role, const std::string& row) {
    const expr::VariableTable vars = library::rowVariables(p, row);
    const auto v = [&](const char* name) -> std::optional<double> {
        const auto* e = vars.find(name);
        if (!e || !e->value) return std::nullopt;
        return e->value->value;
    };
    const double hexCorner = 2.0 / std::sqrt(3.0);
    switch (role) {
        case Role::Bolt:
            if (auto l = v("l"), kk = v("k"), s = v("s"); l && kk && s) return RowSizes{*l + *kk, *s, *s * hexCorner};
            break;
        case Role::Nut:
            if (auto h = v("h"), s = v("s"); h && s) return RowSizes{*h, *s, *s * hexCorner};
            break;
        case Role::Washer:
            if (auto h = v("h"), d2 = v("d2"); h && d2) return RowSizes{*h, *d2, *d2};
            break;
        case Role::Bearing:
            if (auto b = v("B"), dd = v("D"); b && dd) return RowSizes{*b, *dd, *dd};
            break;
        case Role::None: break;
    }
    return std::nullopt;
}

bool near(double x, double lo, double hi) {
    return x >= lo - (LIB_REC_TOL * lo + LIB_REC_ABS) && x <= hi + (LIB_REC_TOL * hi + LIB_REC_ABS);
}

int groupOf(const library::Package& p, library::StandardFilter f) {
    for (const auto& s : p.description.standards)
        if (f.enabled(library::standardFamily(s.code))) return 0;
    return library::visibleUnder(p, f) ? 1 : 2;
}

}

std::optional<PrincipalFrame> principalFrame(const Eigen::Matrix3d& inertia) {
    Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> es(inertia);
    if (es.info() != Eigen::Success) return std::nullopt;
    PrincipalFrame f;
    f.moments = es.eigenvalues();
    f.axis = (f.moments[1] - f.moments[0]) > (f.moments[2] - f.moments[1]) ? 0 : 2;
    f.axes = es.eigenvectors();
    if (f.axes.determinant() < 0) f.axes.col(2) = -f.axes.col(2);
    return f;
}

LibraryCandidates::LibraryCandidates(const kernel::Kernel& k, std::shared_ptr<const library::Catalog> catalog,
                                     library::StandardFilter standards)
    : k_(k), catalog_(std::move(catalog)), standards_(standards) {}

std::optional<std::pair<double, double>> LibraryCandidates::extents(const kernel::Shape& s) const {
    const kernel::MassProperties mp = kernel::mass(k_).massProperties(s);
    if (mp.volume <= 0) return std::nullopt;
    const auto f = principalFrame(mp.inertia);
    if (!f) return std::nullopt;
    kernel::Motion m;
    const Eigen::Matrix3d Rt = f->axes.transpose();
    for (int i = 0; i < 9; ++i) m.r[size_t(i)] = Rt(i / 3, i % 3);
    m.t = -(Rt * mp.centroid);
    auto moved = kernel::build(k_).transform(s, m);
    if (!moved) return std::nullopt;
    const BBox3 b = kernel::measure(k_).bbox(moved->shape);
    const Eigen::Vector3d e = b.max() - b.min();
    const double A = e[f->axis];
    const double W = f->axis == 0 ? std::max(e[1], e[2]) : std::max(e[0], e[1]);
    return std::make_pair(A, W);
}

std::vector<RowCandidate> LibraryCandidates::rows(double A, double W) const {
    std::vector<RowCandidate> out;
    if (!catalog_) return out;
    for (int group = 0; group < 3; ++group)
        for (const auto& it : catalog_->items) {
            if (!it.shadowedBy.empty() || groupOf(it.package, standards_) != group) continue;
            const Role role = roleOf(it.package);
            if (role == Role::None) continue;
            for (const auto& r : it.package.sizes.rows) {
                const auto rs = sizesOf(it.package, role, r.name);
                if (rs && near(A, rs->a, rs->a) && near(W, rs->wMin, rs->wMax)) out.push_back({&it.package, r.name});
            }
        }
    return out;
}

const kernel::Shape* LibraryCandidates::rowBody(const library::Package& p, const std::string& row, const Cancel* cancel) {
    const std::string key = p.description.id + "#" + row;
    auto it = bodies_.find(key);
    if (it == bodies_.end()) {
        std::optional<kernel::Shape> body;
        const doc::LibraryPart lp = library::embed(p);
        if (lp.document) {
            doc::Document pd = *lp.document;
            for (auto& vt : pd.variantTables())
                if (vt.id == lp.sizesTable) vt.active = row;
            pd.activeElement() = regen::libraryCopyElement(lp);
            regen::Rebuild rg(k_);
            if (auto pr = rg.regenerate(pd, 0, cancel); pr && pr->final && !pr->final->bodies.empty()) {
                if (pr->final->bodies.size() == 1) body = pr->final->bodies.front().shape;
                else {
                    std::vector<kernel::Shape> shapes;
                    for (const auto& b : pr->final->bodies) shapes.push_back(b.shape);
                    body = kernel::booleans(k_).combine(shapes).shape;
                }
            }
        }
        it = bodies_.emplace(key, std::move(body)).first;
    }
    return it->second ? &*it->second : nullptr;
}

}
