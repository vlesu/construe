// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "drawing_annotate/welding.h"

#include "drawing_annotate/weld_geometry.h"

namespace construe::drawing::contract {

namespace {

class WeldContextImpl final : public WeldContext {
public:
    WeldContextImpl(const kernel::Kernel& k, const regen::PartState& s) : lines_(k, s) {}
    WeldPath path(const Json& weld) override { return lines_.path(weld); }
    std::vector<int> contourFaces(int cap, const std::vector<int>& others) override { return lines_.contourFaces(cap, others); }

private:
    WeldLines lines_;
};

}

WeldContext::~WeldContext() = default;
std::unique_ptr<WeldContext> makeWeldContext(const kernel::Kernel& k, const regen::PartState& s) {
    return std::make_unique<WeldContextImpl>(k, s);
}

}
