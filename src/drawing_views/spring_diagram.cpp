// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_views/sheet_views.h"

#include "drawing_views/primitive_builders.h"
#include "drawing_views/standard.h"
#include "elastic/elastic.h"
#include "pmi/pmi.h"
#include "regen/elastic_part.h"
#include "doc/model.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace construe::drawing {

namespace {

std::string num(double v) { return pmi::formatNumber(v, SPRING_DIAGRAM_DECIMALS); }

bool helical(elastic::Kind k) { return k == elastic::Kind::Compression || k == elastic::Kind::Extension || k == elastic::Kind::Torsion; }

std::vector<std::pair<std::string, std::shared_ptr<const regen::ElasticEntry>>> sheetElastics(const doc::Element& drawing, const doc::Sheet* sheet,
                                                                                            const ModelProvider& models) {
    std::vector<std::pair<std::string, std::shared_ptr<const regen::ElasticEntry>>> out;
    std::set<std::string> seen;
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views()) {
            if (v.kind() != "base") continue;
            const std::string key = v.refFile() + "#" + v.refElement();
            if (!seen.insert(key).second || (sheet && &sh != sheet)) continue;
            auto st = models.model(v.refFile(), v.refElement());
            if (!st || !*st || !(*st)->elastic) continue;
            out.emplace_back(key, (*st)->elastic);
        }
    return out;
}

}

std::optional<SpringDiagram> springDiagram(const regen::ElasticEntry& e) {
    if (!e.spring || !(helical(e.params.kind) || e.params.kind == elastic::Kind::Disc)) return std::nullopt;
    SpringDiagram out;
    out.kind = e.params.kind;
    out.angular = elastic::angular(e.params.kind);
    out.free = e.spring->free;
    out.F0 = e.params.kind == elastic::Kind::Extension ? e.params.F0 : 0;
    auto point = [&](const std::string& label, const elastic::State& s) {
        out.points.push_back({label, s.value, s.deformation, s.force});
    };
    if (e.params.kind == elastic::Kind::Disc) {
        int i = 0;
        for (double f : SPRING_DISC_FRACTIONS) {
            auto s = elastic::stateAt(e.params, e.material, f * e.spring->limitDeformation);
            if (!s) return std::nullopt;
            point(std::to_string(++i), *s);
        }
        return out;
    }
    if (e.working) {
        if (e.points.size() >= 1) point("1", e.working->p1);
        if (e.points.size() >= 2) point("2", e.working->p2);
        point("3", e.working->p3);
    } else {
        auto s = elastic::stateAt(e.params, e.material, e.spring->limitDeformation);
        if (!s) return std::nullopt;
        point("3", *s);
    }
    return out;
}

void appendSpringDiagrams(const doc::Document&, const doc::Element& drawing, const doc::Sheet& sheet, const ModelProvider& models,
                          SheetGraphics& out) {
    const auto list = sheetElastics(drawing, &sheet, models);
    if (list.empty()) return;
    const bool gost = drawingStandard(drawing) == font::DrawingStandard::Gost;
    const FrameMargins fm = frameMargins(drawing, sheet, out.width, out.height);
    double top = out.height - fm.top - SPRING_DIAGRAM_PAD;
    for (const auto& [model, e] : list) {
        const auto dg = springDiagram(*e);
        if (!dg || dg->points.empty()) continue;
        const std::string role = "spring:diagram:" + model;
        const double x0 = fm.left + SPRING_DIAGRAM_PAD * 2, y0 = top - SPRING_DIAGRAM_H;
        const double h = SPRING_DIAGRAM_TEXT;
        const std::string F = dg->angular ? "M" : "F", L = dg->kind == elastic::Kind::Disc ? "H" : dg->angular ? "φ" : "L";
        const std::string star = gost && !dg->angular ? "*" : "";
        double sMax = 0, fMax = 0;
        for (const auto& p : dg->points) sMax = std::max(sMax, std::abs(p.deformation)), fMax = std::max(fMax, std::abs(p.force));
        if (!(sMax > 0) || !(fMax > 0)) continue;
        auto at = [&](double s, double f) { return Point2(x0 + SPRING_DIAGRAM_W * std::abs(s) / sMax, y0 + SPRING_DIAGRAM_H * std::abs(f) / fMax); };
        out.primitives.push_back(makeLine({x0, y0}, {x0, top}, LineType::Solid, Weight::Thin, role));
        out.primitives.push_back(makeLine({x0, y0}, {x0 + SPRING_DIAGRAM_W, y0}, LineType::Solid, Weight::Thin, role));
        out.primitives.push_back(makeText({x0 - 1, top}, F + ", " + std::string(dg->angular ? "Н·мм" : "Н"), h, "right top", role));
        out.primitives.push_back(makeText({x0 - 1, y0 - 1}, L + "0 = " + num(dg->free) + star, h, "right top", role));
        Point2 prev = at(0, dg->F0);
        for (const auto& p : dg->points) {
            const Point2 q = at(p.deformation, p.force);
            out.primitives.push_back(makeLine(prev, q, LineType::Solid, Weight::Thick, role));
            out.primitives.push_back(makeLine(q, {q.x(), y0}, LineType::Dashed, Weight::Thin, role));
            out.primitives.push_back(makeLine(q, {x0, q.y()}, LineType::Dashed, Weight::Thin, role));
            out.primitives.push_back(makeText({x0 - 1, q.y()}, F + p.label + " = " + num(p.force), h, "right middle", role));
            out.primitives.push_back(makeText({q.x(), y0 - 1 - h * 1.4 * (std::stoi(p.label) % 2)}, L + p.label + " = " + num(p.value) + star, h,
                                              "center top", role));
            if (!star.empty()) ++out.referenceDimensions;
            prev = q;
        }
        if (!star.empty()) ++out.referenceDimensions;
        top = y0 - SPRING_DIAGRAM_PAD - 3 * h;
    }
}

std::vector<std::string> springRequirements(const doc::Element& drawing, const ModelProvider& models) {
    const auto list = sheetElastics(drawing, nullptr, models);
    if (list.empty()) return {};
    const regen::ElasticEntry& e = *list.front().second;
    if (!e.spring) return {};
    const elastic::Params& p = e.params;
    std::vector<std::string> out;
    if (helical(p.kind)) {
        out.push_back("Число рабочих витков n = " + num(p.n) + ".");
        const double n1 = p.n1 > 0 ? p.n1 : p.kind == elastic::Kind::Compression ? p.n + 1.5 : p.n;
        if (p.kind != elastic::Kind::Torsion) out.push_back("Число витков полное n1 = " + num(n1) + ".");
        out.push_back(std::string("Направление навивки пружины — ") + (p.leftHand ? "левое." : "правое."));
        if (e.spring->developed > 0) out.push_back("Длина развёрнутой пружины L = " + num(e.spring->developed) + " мм.");
        out.push_back("Модуль сдвига G = " + num(e.spring->G) + " МПа.");
        if (p.kind != elastic::Kind::Torsion)
            out.push_back("Пружина класса " + std::string(p.springClass == 1 ? "I" : p.springClass == 2 ? "II" : "III") + ", разряда " +
                          std::to_string(p.grade) + " по ГОСТ 13764-86.");
    } else if (p.kind == elastic::Kind::Disc) {
        out.push_back("Пакет: последовательно " + std::to_string(p.series) + ", параллельно " + std::to_string(p.parallel) + ".");
    }
    return out;
}

}
