// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_cut/frame_cut_list.h"

#include "doc/model.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_mass.h"
#include "regen/rebuild.h"
#include "regen/part_queries.h"
#include "regen/connections.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>

namespace construe::drawing {

namespace {

CutAngles cutAngles(const Vec3& local, bool start) {
    const double along = start ? -local.z() : local.z();
    const double deg = 180 / std::numbers::pi;
    CutAngles a;
    a.plan = std::atan2(std::abs(local.x()), along) * deg;
    a.bevel = std::atan2(std::abs(local.y()), along) * deg;
    if (std::abs(a.plan) < 1e-9) a.plan = 0;
    if (std::abs(a.bevel) < 1e-9) a.bevel = 0;
    return a;
}

Vec3 vecOf(const Json& j) { return {j[0].get<double>(), j[1].get<double>(), j[2].get<double>()}; }

Mat3 matOf(const Json& w) {
    Mat3 R;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) R(r, c) = w[size_t(3 * r + c)].get<double>();
    return R;
}

const doc::Element* copyPart(const doc::Document& d, const Json& rec) {
    if (!rec.contains("library") || !rec.contains("element")) return nullptr;
    const doc::LibraryPart* lp = d.libraryPart(rec["library"].get<std::string>());
    if (!lp || !lp->document) return nullptr;
    const int i = lp->document->elementIndex(rec["element"].get<std::string>());
    return i >= 0 ? &lp->document->elements()[size_t(i)] : nullptr;
}

std::shared_ptr<const regen::PartState> memberState(const regen::FrameEntry& fe, const std::string& id) {
    for (const auto& [mid, st] : fe.members)
        if (mid == id) return st;
    return nullptr;
}

void material(CutPiece& p, const Json& rec, const doc::Element* el, const std::vector<const regen::PartState*>& states, const kernel::Kernel& k) {
    const Json* m = rec.contains("material") && rec["material"].is_object() ? &rec["material"] : el && el->material() ? &*el->material() : nullptr;
    if (!m) return;
    p.material = (*m)["name"].get<std::string>();
    double vol = 0;
    for (const auto* st : states)
        for (const auto& b : st->bodies) vol += kernel::mass(k).volume(b.shape);
    p.mass = (*m)["density"].get<double>() * vol * 1e-9;
}

std::string mm(double v) {
    char b[48];
    std::snprintf(b, sizeof(b), "%.6g", std::round(v * 10) / 10);
    return b;
}

}

std::vector<CutPiece> contract::framePieces(const doc::Document& d, const doc::Element& A, const regen::PartState& state, const kernel::Kernel& k) {
    std::map<std::string, std::string> designations;
    std::vector<CutPiece> pieces;
    for (const auto& f : A.features()) {
        if (f->type() != doc::FeatureType::Frame) continue;
        const auto fe = state.frames.find(f->id());
        if (fe == state.frames.end() || !fe->second.report.contains("members")) continue;
        const Json& recs = fe->second.report["members"];
        auto recordOf = [&](const std::string& id) -> const Json* {
            for (const auto& r : recs)
                if (r["id"] == id) return &r;
            return nullptr;
        };
        for (const auto& rec : recs) {
            if (rec.contains("error") || !rec.contains("blank") || rec.contains("chainOf")) continue;
            const std::string id = rec["id"].get<std::string>();
            const auto ms = memberState(fe->second, id);
            if (!ms || ms->bodies.empty()) continue;
            std::vector<const Json*> chain{&rec};
            if (rec.contains("chain"))
                for (size_t q = 1; q < rec["chain"]["members"].size(); ++q)
                    if (const Json* r = recordOf(rec["chain"]["members"][q].get<std::string>())) chain.push_back(r);
            std::vector<const regen::PartState*> states;
            for (const Json* r : chain)
                if (const auto s = memberState(fe->second, (*r)["id"].get<std::string>())) states.push_back(s.get());
            const Json& last = *chain.back();
            CutPiece p;
            p.member = f->id() + "/" + id;
            const std::string lib = rec["library"].get<std::string>(), row = rec["row"].get<std::string>();
            p.profile = lib + "#" + row;
            if (!designations.count(p.profile)) {
                std::string des = rec.value("title", std::string()) + " " + row;
                if (const doc::LibraryPart* lp = d.libraryPart(lib); lp && lp->document && !lp->designation.empty()) {
                    doc::Document dr = *lp->document;
                    for (auto& t : dr.variantTables())
                        if (t.id == lp->sizesTable) t.active = row;
                    des = expr::substitute(lp->designation, regen::documentVariables(dr), regen::documentUnits(dr));
                }
                designations[p.profile] = des;
            }
            p.designation = designations[p.profile];
            p.length = rec.contains("chain") ? rec["chain"]["blank"].get<double>() : rec["blank"].get<double>();
            p.sectionEnds[0] = vecOf(rec["sectionEnds"][0]);
            p.sectionEnds[1] = vecOf(last["sectionEnds"][1]);
            const Mat3 R = matOf(rec["world"]);
            Mat3 RE = R;
            if (rec.contains("bend")) {
                RE = matOf(rec["bend"]["endWorld"]);
                char b[96];
                std::snprintf(b, sizeof(b), "bend R%.6g %.6g°", rec["bend"]["radius"].get<double>(), rec["bend"]["angle"].get<double>() * 180 / std::numbers::pi);
                p.extra = b;
            }
            if (rec.contains("spline")) {
                RE = matOf(rec["spline"]["endWorld"]);
                const auto& w = rec["world"];
                const Vec3 t(w[9].get<double>(), w[10].get<double>(), w[11].get<double>());
                std::string sp = "spline";
                for (const auto& q : rec["spline"]["points"]) {
                    const Vec3 l = R.transpose() * (vecOf(q) - t);
                    char b[96];
                    std::snprintf(b, sizeof(b), " %.1f %.1f %.1f", l.x() + 0.0, l.y() + 0.0, l.z() + 0.0);
                    sp += b;
                }
                p.extra = sp;
            }
            if (chain.size() > 1) {
                std::string sh = "tube";
                for (const Json* r : chain) {
                    char b[96];
                    if (r->contains("bend"))
                        std::snprintf(b, sizeof(b), " R%.6g %.6g°", (*r)["bend"]["radius"].get<double>(), (*r)["bend"]["angle"].get<double>() * 180 / std::numbers::pi);
                    else
                        std::snprintf(b, sizeof(b), " L%.6g", std::round((*r)["length"].get<double>() * 10) / 10);
                    sh += b;
                }
                p.extra = sh;
                RE = last.contains("bend") ? matOf(last["bend"]["endWorld"]) : matOf(last["world"]);
            }
            p.angles[0] = cutAngles(R.transpose() * vecOf(rec["ends"][0]["m"]), true);
            p.angles[1] = cutAngles(RE.transpose() * vecOf(last["ends"][1]["m"]), false);
            for (const auto& s : rec.value("symmetry", Json::array())) p.symmetry.push_back(s.get<std::string>());
            p.mirrored = rec.value("mirror", false);
            for (const Json* r : chain)
                if (r->contains("coped")) {
                    std::string ce = "cope";
                    for (const auto& x : (*r)["coped"]) ce += " " + x.get<std::string>();
                    p.extra = p.extra.empty() ? ce : p.extra + "; " + ce;
                }
            for (const Json* r : chain)
                if (r->contains("cuts")) {
                    std::string ce = "cut";
                    for (const auto& x : (*r)["cuts"]) ce += " " + x.get<std::string>();
                    p.extra = p.extra.empty() ? ce : p.extra + "; " + ce;
                }
            material(p, rec, copyPart(d, rec), states, k);
            pieces.push_back(std::move(p));
        }
        for (const auto& rec : fe->second.report.value("plates", Json::array())) {
            if (rec.contains("error")) continue;
            const std::string id = rec["id"].get<std::string>();
            const auto ms = memberState(fe->second, id);
            if (!ms || ms->bodies.empty()) continue;
            CutPiece p;
            p.member = f->id() + "/" + id;
            p.plate = true;
            p.thickness = rec["thickness"].get<double>();
            char t[48];
            std::snprintf(t, sizeof(t), "%.6g", p.thickness);
            p.profile = std::string("plate#") + t;
            p.designation = doc::nameBase("framePlate") + t;
            const double w = rec["size"][0].get<double>(), h = rec["size"][1].get<double>();
            p.size = {std::max(w, h), std::min(w, h)};
            p.area = rec["area"].get<double>();
            if (rec.contains("cuts")) {
                p.extra = "cut";
                for (const auto& x : rec["cuts"]) p.extra += " " + x.get<std::string>();
            }
            material(p, rec, copyPart(d, rec), {ms.get()}, k);
            pieces.push_back(std::move(p));
        }
    }
    return pieces;
}

CutList contract::assemblyCutList(const doc::Document& d, const std::string& assembly, const regen::PartState* state, const kernel::Kernel& k) {
    const int ai = d.elementIndex(assembly);
    if (!state || ai < 0 || !d.elements()[size_t(ai)].isAssembly()) return {};
    return cutList(framePieces(d, d.elements()[size_t(ai)], *state, k));
}

std::string cutRowName(const CutRow& r) {
    if (r.piece.plate) return r.piece.designation + ", " + mm(r.piece.size[0]) + "×" + mm(r.piece.size[1]);
    return r.piece.designation + ", L = " + mm(r.piece.length);
}

}
