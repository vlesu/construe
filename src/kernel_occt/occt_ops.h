// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "kernel/history.h"
#include "kernel/operation_params.h"
#include "kernel/queries.h"
#include "kernel_occt/occt_kernel.h"

#include <BRepAlgoAPI_BooleanOperation.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <Message_ProgressIndicator.hxx>
#include <Message_ProgressRange.hxx>
#include <Message_ProgressScope.hxx>
#include <NCollection_IndexedMap.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS_Shape.hxx>

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace construe::kernel::occt {

class CancelIndicator final : public Message_ProgressIndicator {
public:
    explicit CancelIndicator(const Cancel* cancel) : cancel_(cancel) {}
    bool UserBreak() override { return cancelled(cancel_); }
    void Show(const Message_ProgressScope&, const bool) override {}

private:
    const Cancel* cancel_;
};

inline bool runCancellable(const Cancel* cancel, const std::function<void(const Message_ProgressRange&)>& step) {
    if (cancelled(cancel)) return false;
    CancelIndicator progress(cancel);
    step(progress.Start());
    return !cancelled(cancel);
}

template <class Algo>
bool buildCancellable(Algo& algo, const Cancel* cancel) {
    return runCancellable(cancel, [&](const Message_ProgressRange& r) { algo.Build(r); });
}

inline constexpr int KERNEL_BOOLEAN_PCURVE_EDGES = 100;

inline std::unique_ptr<BRepAlgoAPI_BooleanOperation> makeBoolean(BoolKind kind, const NCollection_List<TopoDS_Shape>& args,
                                                                 const NCollection_List<TopoDS_Shape>& tools, double fuzzy) {
    std::unique_ptr<BRepAlgoAPI_BooleanOperation> op;
    if (kind == BoolKind::Union) op = std::make_unique<BRepAlgoAPI_Fuse>();
    else if (kind == BoolKind::Subtract) op = std::make_unique<BRepAlgoAPI_Cut>();
    else op = std::make_unique<BRepAlgoAPI_Common>();
    op->SetArguments(args);
    op->SetTools(tools);
    op->SetRunParallel(occtParallel());
    op->SetNonDestructive(true);
    op->SetGlue(BOPAlgo_GlueOff);
    op->SetCheckInverted(true);
    op->SetToFillHistory(true);
    op->SetFuzzyValue(fuzzy);
    return op;
}

using ShapeIndexMap = NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher>;

enum class FaceHistoryMode { Standard, UnchangedIfNoModified, ModifiedShape };

template <class Maker>
void recordFaceHistory(Maker& mk, const ShapeIndexMap& in, int operand, const ShapeIndexMap& out, OpResult& r,
                       FaceHistoryMode mode = FaceHistoryMode::Standard, const std::function<bool(int)>& skip = {}) {
    auto add = [&](int fi, int f, bool modified) {
        Origin o;
        o.kind = Origin::Kind::FromFace;
        o.input = {operand, f - 1};
        o.modified = modified;
        r.history.faceOrigins[size_t(fi - 1)].push_back(o);
    };
    for (int f = 1; f <= in.Extent(); ++f) {
        const TopoDS_Shape& F = in(f);
        bool used = false;
        const bool gone = (skip && skip(f - 1)) || (mode != FaceHistoryMode::ModifiedShape && mk.IsDeleted(F));
        if (!gone) {
            const auto& mods = mk.Modified(F);
            for (const TopoDS_Shape& m : mods) {
                const int fi = out.FindIndex(m);
                if (fi <= 0) continue;
                add(fi, f, true);
                used = true;
            }
            if (!used && (mode != FaceHistoryMode::UnchangedIfNoModified || mods.IsEmpty())) {
                TopoDS_Shape same = F;
                if constexpr (requires { mk.ModifiedShape(F); })
                    if (mode == FaceHistoryMode::ModifiedShape) same = mk.ModifiedShape(F);
                if (const int fi = out.FindIndex(same); fi > 0) {
                    add(fi, f, mode == FaceHistoryMode::ModifiedShape && !same.IsSame(F));
                    used = true;
                }
            }
        }
        if (!used) r.history.deletedFaces.push_back({operand, f - 1});
    }
}

template <class Maker>
void recordEdgeFaces(Maker& mk, const CanonicalTopology& ct, const ShapeIndexMap& edges, const ShapeIndexMap& out, int operand,
                     OpResult& r) {
    std::map<int, std::set<int>> fromEdges;
    for (size_t le = 0; le < ct.logicalEdges.size(); ++le)
        for (int ke : ct.logicalEdges[le].edges)
            for (const TopoDS_Shape& g : mk.Generated(edges(ke + 1))) {
                const int fi = out.FindIndex(g);
                if (fi > 0) fromEdges[fi - 1].insert(static_cast<int>(le));
            }
    for (auto& [fi, les] : fromEdges) {
        Origin o;
        o.kind = Origin::Kind::FromEdge;
        o.operand = operand;
        o.edges.assign(les.begin(), les.end());
        r.history.faceOrigins[size_t(fi)].push_back(o);
    }
}

}
