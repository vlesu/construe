// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/flat_pattern.h"

#include "regen/naming.h"
#include "regen/regen.h"

#include <algorithm>
#include <mutex>
#include <utility>
#include <vector>

namespace construe::regen {

namespace {

struct FlatEntry {
    std::mutex mu;
    std::weak_ptr<const PartState> source;
    StatePtr state;
    std::shared_ptr<const sheet::FlatPattern> pattern;
    std::optional<Error> patternError;
    StatePtr sketchInput;
    bool stateDone = false, patternDone = false;
    std::shared_ptr<const std::vector<kernel::Shape>> overlaps[2];
};

struct FlatCache {
    std::mutex mu;
    std::vector<std::shared_ptr<FlatEntry>> items;
};

FlatCache& cache() {
    static FlatCache c;
    return c;
}

std::shared_ptr<FlatEntry> entryOf(const StatePtr& st) {
    auto& c = cache();
    std::lock_guard lk(c.mu);
    for (const auto& e : c.items)
        if (e->source.lock() == st) return e;
    std::erase_if(c.items, [](const auto& e) { return e->source.expired(); });
    if (c.items.size() >= FLAT_PROVIDER_CACHE) c.items.erase(c.items.begin());
    auto e = std::make_shared<FlatEntry>();
    e->source = st;
    c.items.push_back(e);
    return e;
}

}

bool hasFlatPattern(const PartState& st) { return st.sheet && st.sheet->model && !st.sheet->body.empty() && !st.sheet->flat.null(); }

StatePtr flatState(const kernel::Kernel& k, const StatePtr& st) {
    if (!st || !hasFlatPattern(*st)) return nullptr;
    const auto e = entryOf(st);
    std::lock_guard lk(e->mu);
    if (!e->stateDone) {
        e->state = sheetFlatState(k, *st);
        e->stateDone = true;
    }
    return e->state;
}

StatePtr flatSketchInput(const kernel::Kernel& k, const StatePtr& st) {
    const StatePtr flat = flatState(k, st);
    if (!flat) return st;
    const auto e = entryOf(st);
    std::lock_guard lk(e->mu);
    if (!e->sketchInput) {
        auto in = std::make_shared<PartState>(*st);
        in->bodies = flat->bodies;
        in->names = flat->names;
        e->sketchInput = in;
    }
    return e->sketchInput;
}

std::optional<Plane> flatSketchFrame(const sheet::Model& m, const std::optional<std::array<double, 9>>& local) {
    if (!local) return sheet::flatSketchPlane(m);
    const auto p = planeFromFrame(*local);
    if (!p) return std::nullopt;
    Plane w;
    w.origin = m.root * p->origin;
    w.x = (m.root.linear() * p->x).normalized();
    w.y = (m.root.linear() * p->y).normalized();
    w.normal = w.x.cross(w.y).normalized();
    return w;
}

Result<std::shared_ptr<const sheet::FlatPattern>> flatPatternOf(const kernel::Kernel& k, const StatePtr& st) {
    if (!st || !hasFlatPattern(*st)) return Error("FLAT_PATTERN_NONE");
    const auto e = entryOf(st);
    std::lock_guard lk(e->mu);
    if (!e->patternDone) {
        auto fp = sheet::flatPattern(k, *st->sheet->model, st->sheet->flat);
        if (fp) e->pattern = std::make_shared<const sheet::FlatPattern>(std::move(*fp));
        else e->patternError = fp.error();
        e->patternDone = true;
    }
    if (e->patternError) return *e->patternError;
    return e->pattern;
}

std::shared_ptr<const std::vector<kernel::Shape>> overlapShapes(const kernel::Kernel& k, const StatePtr& st, bool flat) {
    static const auto empty = std::make_shared<const std::vector<kernel::Shape>>();
    if (!st || !hasFlatPattern(*st)) return empty;
    const sheet::Model& m = *st->sheet->model;
    const double tol = sheet::SHEET_OVERLAP_TOL * m.params.thickness;
    if (!((flat ? st->sheet->overlap : st->sheet->foldOverlap) > tol)) return empty;
    const auto e = entryOf(st);
    std::lock_guard lk(e->mu);
    auto& slot = e->overlaps[flat ? 1 : 0];
    if (!slot) {
        std::vector<Error> quiet;
        std::vector<kernel::Shape> out;
        if (auto pieces = sheet::buildPieces(k, m, flat, sheetBooleanBases("overlap", quiet)))
            for (auto& p : sheet::overlapPlaces(k, *pieces, tol)) out.push_back(std::move(p.shape));
        slot = std::make_shared<const std::vector<kernel::Shape>>(std::move(out));
    }
    return slot;
}

std::optional<Error> flatOverlap(const PartState& st, const std::string& name) {
    if (!hasFlatPattern(st)) return std::nullopt;
    const double T = st.sheet->model->params.thickness;
    if (!(st.sheet->overlap > sheet::SHEET_OVERLAP_TOL * T)) return std::nullopt;
    return Error("FLAT_PATTERN_OVERLAP").with("name", name);
}

}
