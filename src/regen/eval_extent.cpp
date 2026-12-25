// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/eval_common.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_fwd.h"

#include <limits>

namespace construe::regen::detail {

std::optional<kernel::Shape> throughAllBounds(Ctx& c, const PartState& st) {
    const std::vector<kernel::Shape> shapes = operationBounds(c, st);
    if (shapes.empty()) {
        c.error(Error("REGEN_THROUGH_ALL_NO_BODIES"), "/end");
        return std::nullopt;
    }
    return kernel::booleans(c.k).combine(shapes).shape;
}

std::optional<double> blindDepth(Ctx& c, const std::string& text, const std::string& name, const std::string& sub, double min) {
    const auto v = c.field(text, expr::LENGTH, sub);
    if (!v) return std::nullopt;
    if (*v <= min) {
        c.badValue(name, *v, sub);
        return std::nullopt;
    }
    return v;
}

std::optional<kernel::Extent> resolveExtent(Ctx& c, const PartState& st, const std::string& type, const std::string& depth,
                                            const ExtentOptions& opt) {
    const size_t mark = c.messages.size();
    auto resolve = [&]() -> std::optional<kernel::Extent> {
        kernel::Extent e;
        if (type == "throughAll" || type == "throughAllBoth") {
            if (type == "throughAllBoth" && !opt.bothAllowed) {
                c.badValue("end.type", "/end/type");
                return std::nullopt;
            }
            e.kind = type == "throughAll" ? kernel::Extent::Kind::ThroughAll : kernel::Extent::Kind::ThroughAllBoth;
            if (opt.bounds) {
                auto b = throughAllBounds(c, st);
                if (!b) return std::nullopt;
                e.bounds = *b;
            }
            return e;
        }
        const auto d = blindDepth(c, depth, "end.depth", "/end/depth", opt.minDepth);
        if (!d) return std::nullopt;
        e.kind = type == "symmetric" ? kernel::Extent::Kind::Symmetric : kernel::Extent::Kind::Blind;
        e.depth = *d;
        return e;
    };
    auto r = resolve();
    if (opt.quiet) c.messages.resize(mark);
    return r;
}

std::pair<double, double> extentInterval(const kernel::Extent& e, bool reverse) {
    const double inf = std::numeric_limits<double>::infinity();
    const double sgn = reverse ? -1 : 1;
    switch (e.kind) {
        case kernel::Extent::Kind::Blind: return {std::min(0.0, sgn * e.depth), std::max(0.0, sgn * e.depth)};
        case kernel::Extent::Kind::Symmetric: return {-e.depth / 2, e.depth / 2};
        case kernel::Extent::Kind::ThroughAll: return {reverse ? -inf : 0.0, reverse ? 0.0 : inf};
        case kernel::Extent::Kind::ThroughAllBoth: break;
    }
    return {-inf, inf};
}

}
