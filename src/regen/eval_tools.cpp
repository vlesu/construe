// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/regen.h"
#include "regen/sketch_free_curve.h"
#include "regen/section_cut.h"
#include "regen/eval_common.h"
#include "regen/resolve_axis.h"
#include "regen/flat_pattern.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_mass.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"
#include "kernel/surface_axis.h"
#include "regen/hole_tables.h"

#include "base_geom/tolerance.h"

#include "base_util/files.h"
#include "base_ids/hash.h"
#include "base_ids/ids.h"
#include "base_util/number_format.h"
#include "base_geom/spline.h"
#include "base_geom/geom2.h"
#include "base_util/thread.h"
#include "kernel/kernel_fwd.h"
#include "sketch/sketch3d.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <cstdint>
#include <cstdio>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <limits>
#include <set>
#include <thread>

namespace construe::regen {

namespace detail {

std::string kernelFailureDetail(const Error& e) {
    std::string out = e.code;
    for (const auto& [name, value] : e.params) {
        out += " " + name + "=";
        if (const auto* s = std::get_if<std::string>(&value)) {
            out += *s;
        } else if (const auto* d = std::get_if<double>(&value)) {
            out += canonicalNumber(*d);
        } else if (const auto* list = std::get_if<std::vector<std::string>>(&value)) {
            for (size_t i = 0; i < list->size(); ++i) out += (i ? "," : "") + (*list)[i];
        }
    }
    return out;
}

void nameTableMessages(Ctx& c, const PartState& in, const PartState& out) {
    auto key = [](const Error& e) {
        std::string k = e.code;
        if (const auto* ids = std::get_if<std::vector<std::string>>(e.params.count("ids") ? &e.params.at("ids") : nullptr))
            for (const auto& i : *ids) k += "|" + i;
        if (const auto* n = e.stringParam("name")) k += "|" + *n;
        return k;
    };
    std::set<std::string> before;
    for (const auto& w : in.names.warnings) before.insert(key(w));
    for (const auto& w : out.names.warnings) {
        if (before.count(key(w))) continue;
        if (w.code == "NAMING_INTERNAL") {
            Error e("REGEN_KERNEL_FAILURE");
            e.with("detail", std::string("NAMING_INTERNAL"));
            if (const std::string* n = w.stringParam("name")) e.with("name", *n);
            c.error(e);
        } else {
            c.warning(w);
        }
    }
}

EvalPtr finish(Ctx& c, StatePtr out, kernel::Shape tool) {
    auto r = std::make_shared<EvalResult>();
    r->messages = c.messages;
    r->stateOut = std::move(out);
    r->tool = tool;
    bool err = false, warn = false;
    for (const auto& m : c.messages) (m.error ? err : warn) = true;
    r->status = err ? FeatureStatus::Error : warn ? FeatureStatus::Warning : FeatureStatus::Ok;
    return r;
}

void rename(const kernel::Kernel& k, PartState& s) {
    if (!s.assemblyParts.empty()) return;
    std::sort(s.bodies.begin(), s.bodies.end(), [](const Body& a, const Body& b) { return bodyIdLess(a.id, b.id); });
    std::vector<naming::NamedBody> nb;
    for (const auto& b : s.bodies) nb.push_back({b.id, b.shape, b.bases});
    s.names = naming::computeNames(k, nb);
}

std::vector<std::string> bodyKeys(const kernel::Kernel& k, const std::vector<Body>& bodies) {
    std::vector<naming::NamedBody> nb;
    for (const auto& b : bodies) nb.push_back({b.id, b.shape, b.bases});
    const naming::NameTable t = naming::computeNames(k, nb);
    std::vector<std::string> keys(bodies.size());
    for (const auto& f : t.faces)
        if (keys[f.body].empty() || f.full < keys[f.body]) keys[f.body] = f.full;
    return keys;
}

std::vector<Body> split(const kernel::Kernel& k, const kernel::Shape& s, const std::vector<std::string>& bases) {
    std::vector<Body> out;
    for (auto& [shape, map] : kernel::booleans(k).components(s)) {
        Body b;
        b.shape = shape;
        for (int fi : map) b.bases.push_back(fi >= 0 && fi < static_cast<int>(bases.size()) ? bases[fi] : std::string());
        out.push_back(b);
    }
    return out;
}

void assignIds(const kernel::Kernel& k, std::vector<Body>& parts, const std::string& prefix, bool sPrefix, bool singleKeepsPrefix) {
    if (parts.size() == 1 && singleKeepsPrefix) {
        parts[0].id = prefix;
        return;
    }
    const auto keys = bodyKeys(k, parts);
    std::vector<size_t> order(parts.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return keys[a] < keys[b]; });
    for (size_t r = 0; r < order.size(); ++r)
        parts[order[r]].id = prefix + (sPrefix ? ".s" : ".") + std::to_string(r + 1);
}

naming::InputNames inputOf(const std::vector<std::string>& bases) {
    naming::InputNames in;
    in.bases = bases;
    return in;
}

naming::InputNames bodyInputNames(const PartState& in, int body, const std::vector<std::string>& bases) {
    naming::InputNames out = inputOf(bases);
    for (const auto& ee : in.names.edges)
        if (ee.body == body) {
            if (static_cast<int>(out.edgeNames.size()) <= ee.logical) out.edgeNames.resize(ee.logical + 1);
            out.edgeNames[ee.logical] = ee.full;
        }
    for (const auto& ve : in.names.vertices)
        if (ve.body == body) out.vertexNames[ve.vertex] = ve.full;
    return out;
}

doc::Profiles profilesFromJson(const Json& d) {
    doc::Profiles p;
    if (d.contains("profiles") && d["profiles"].is_array()) {
        p.all() = false;
        for (const auto& r : d["profiles"]) p.regions().push_back(r);
    }
    return p;
}

std::string pointText(const Point3& p) {
    char b[96];
    std::snprintf(b, sizeof(b), "%.6g; %.6g; %.6g", p.x(), p.y(), p.z());
    return b;
}

bool noSelfIntersection(Ctx& c, const kernel::Shape& s, const std::vector<std::string>& bases) {
    auto r = kernel::healing(c.k).selfIntersection(s, c.cancel);
    if (!r) {
        if (r.error().code != "KERNEL_CANCELLED") return true;
        c.cancelled = true;
        return false;
    }
    if (!*r) return true;
    std::vector<std::string> faces;
    for (const int f : (*r)->faces)
        if (f >= 0 && size_t(f) < bases.size()) faces.push_back(bases[size_t(f)]);
    c.error(Error("REGEN_SELF_INTERSECTION").with("faces", faces).with("at", pointText((*r)->at)));
    return false;
}

ToolBuild generatedTool(Ctx& c, const kernel::OpResult& r) {
    c.kernelWarnings(r.warnings);
    ToolBuild tb;
    std::vector<Error> nw;
    tb.bases = naming::assignBases(naming::OpKind::Generate, c.f.id(), r, {}, &nw);
    for (auto& w : nw) c.warning(w);
    tb.shape = r.shape;
    tb.ok = true;
    return tb;
}

bool uniteInto(Ctx& c, ToolBuild& total, const ToolBuild& piece) {
    if (total.shape.null()) {
        total.shape = piece.shape;
        total.bases = piece.bases;
        total.ok = true;
        return true;
    }
    auto u = kernel::booleans(c.k).boolean(kernel::BoolKind::Union, total.shape, piece.shape, c.cancel);
    if (!u) {
        c.kernelError(u.error());
        return false;
    }
    c.kernelWarnings(u->warnings);
    std::vector<Error> bw;
    total.bases = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *u, {inputOf(total.bases), inputOf(piece.bases)}, &bw);
    for (auto& w : bw) c.warning(w);
    total.shape = u->shape;
    total.ok = true;
    return true;
}

void suffixSides(std::vector<std::string>& bases, const std::string& featureId, const std::string& suffix) {
    const std::string key = featureId + ".side(";
    for (auto& b : bases)
        for (size_t pos = b.find(key); pos != std::string::npos; pos = b.find(key, pos + 1)) {
            const size_t close = b.find(')', pos + key.size());
            if (close != std::string::npos) b.insert(close, "/" + suffix);
        }
}

bool removedMaterial(Ctx& c, const std::vector<Body>& bodies, ToolEntry& e) {
    std::vector<kernel::Shape> shapes;
    std::vector<naming::InputNames> ins;
    for (const Body& b : bodies) {
        auto r = kernel::booleans(c.k).boolean(kernel::BoolKind::Subtract, b.shape, e.shape, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return false;
        }
        if (kernel::booleans(c.k).components(r->shape).empty()) continue;
        const auto bases = naming::assignBases(naming::OpKind::Boolean, c.f.id(), *r, {inputOf(b.bases), inputOf(e.bases)});
        shapes.push_back(r->shape);
        ins.push_back(inputOf(bases));
    }
    if (shapes.empty()) return true;
    const kernel::OpResult comb = kernel::booleans(c.k).combine(shapes);
    e.removed = comb.shape;
    e.removedBases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, ins);
    return true;
}

EvalPtr fail(Ctx& c, const StatePtr& input, bool& cancelledOut, kernel::Shape tool) {
    if (c.cancelled) return cancelledResult(cancelledOut);
    return finish(c, input, std::move(tool));
}

EvalPtr commitTool(Ctx& c, const StatePtr& input, const std::shared_ptr<PartState>& st, const std::string& operation,
                   const ToolBuild& tool, bool& cancelledOut, const CommitOptions& opt) {
    if (c.cancelled) return cancelledResult(cancelledOut);
    if (!tool.ok) return finish(c, input, tool.shape);
    if (speculative()) return finish(c, input, tool.shape);
    const bool applied = opt.apply ? opt.apply() : applyOperation(c, *st, operation, tool);
    if (!applied) return fail(c, input, cancelledOut, tool.shape);
    if (!c.hasError()) {
        ToolEntry entry{tool.shape, tool.bases, operation == "new" ? "add" : operation, {}, {}, {}, {}};
        if (operation == "intersect" && st->assemblyParts.empty() && st->frames.empty() &&
            !removedMaterial(c, input->bodies, entry))
            return fail(c, input, cancelledOut, tool.shape);
        st->tools[c.f.id()] = std::move(entry);
        if (opt.onCommitted) opt.onCommitted();
    }
    rename(c.k, *st);
    nameTableMessages(c, *input, *st);
    return finish(c, st, tool.shape);
}

bool uniteTool(Ctx& c, const std::vector<kernel::Shape>& shapes, const std::vector<std::vector<std::string>>& bases, ToolBuild& tb) {
    const size_t n = shapes.size();
    if (n == 1) {
        tb.shape = shapes[0];
        tb.bases = bases[0];
        return true;
    }
    std::vector<Error> nw;
    auto combine = [&](const std::vector<kernel::Shape>& part, const std::vector<std::vector<std::string>>& partBases,
                       std::vector<std::string>& outBases) {
        std::vector<naming::InputNames> ins;
        for (const auto& b : partBases) ins.push_back(inputOf(b));
        const kernel::OpResult comb = kernel::booleans(c.k).combine(part);
        outBases = naming::assignBases(naming::OpKind::Combine, c.f.id(), comb, ins, &nw);
        return comb.shape;
    };
    std::vector<BBox3> boxes;
    for (const auto& sh : shapes) boxes.push_back(kernel::measure(c.k).bbox(sh));
    auto separated = [](const BBox3& a, const BBox3& b) {
        if (a.isEmpty() || b.isEmpty()) return false;
        for (int k = 0; k < 3; ++k)
            if (a.max()(k) + REGEN_TOOL_GAP < b.min()(k) || b.max()(k) + REGEN_TOOL_GAP < a.min()(k)) return true;
        return false;
    };
    std::vector<size_t> group(n);
    for (size_t i = 0; i < n; ++i) group[i] = i;
    std::function<size_t(size_t)> root = [&](size_t i) { return group[i] == i ? i : group[i] = root(group[i]); };
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j)
            if (!separated(boxes[i], boxes[j])) {
                const size_t a = root(i), b = root(j);
                group[std::max(a, b)] = std::min(a, b);
            }
    std::vector<kernel::Shape> parts;
    std::vector<std::vector<std::string>> partBases;
    for (size_t g = 0; g < n; ++g) {
        if (root(g) != g) continue;
        std::vector<size_t> members;
        for (size_t i = g; i < n; ++i)
            if (root(i) == g) members.push_back(i);
        if (members.size() == 1) {
            parts.push_back(shapes[g]);
            partBases.push_back(bases[g]);
            continue;
        }
        std::vector<kernel::Shape> rest;
        std::vector<std::vector<std::string>> restIn;
        for (size_t k = 1; k < members.size(); ++k) rest.push_back(shapes[members[k]]), restIn.push_back(bases[members[k]]);
        std::vector<std::string> restBases;
        const kernel::Shape restShape = combine(rest, restIn, restBases);
        auto u = kernel::booleans(c.k).boolean(kernel::BoolKind::Union, shapes[g], restShape, c.cancel);
        if (!u) {
            c.kernelError(u.error());
            return false;
        }
        c.kernelWarnings(u->warnings);
        parts.push_back(u->shape);
        partBases.push_back(naming::assignBases(naming::OpKind::Boolean, c.f.id(), *u, {inputOf(bases[g]), inputOf(restBases)}, &nw));
    }
    if (parts.size() == 1) {
        tb.shape = parts[0];
        tb.bases = partBases[0];
    } else {
        tb.shape = combine(parts, partBases, tb.bases);
    }
    for (auto& w : nw) c.warning(w);
    return true;
}

bool booleanChanged(const kernel::OpResult& r) {
    for (const auto& d : r.history.deletedFaces)
        if (d.operand == 0) return true;
    for (const auto& origins : r.history.faceOrigins)
        for (const auto& o : origins)
            if (!(o.kind == kernel::Origin::Kind::FromFace && o.input.operand == 0 && !o.modified)) return true;
    return false;
}

BBox3 knurlBox(const kernel::KnurlSpec& k) {
    BBox3 b;
    const Vec3 a = k.axis.normalized();
    for (double z : {k.z0, k.z1}) {
        const Point3 p = k.origin + z * a;
        for (int i = 0; i < 3; ++i) {
            const double r = k.outer * std::sqrt(std::max(0.0, 1 - a(i) * a(i)));
            Point3 lo = p, hi = p;
            lo(i) -= r, hi(i) += r;
            b.extend(lo), b.extend(hi);
        }
    }
    return b;
}

static bool sheetBody(const kernel::Kernel& k, const kernel::Shape& s) {
    const kernel::Counts n = kernel::topology(k).counts(s);
    return n.solids == 0 && n.faces > 0;
}

bool applyOperation(Ctx& c, PartState& st, const std::string& operation, const ToolBuild& tool) {
    if (!st.assemblyParts.empty() || !st.frames.empty()) return applyAssemblyOperation(c, st, operation, tool);
    const std::string fid = c.f.id();
    if ((operation == "new" || operation == "add") && st.bodies.empty()) {
        auto parts = split(c.k, tool.shape, tool.bases);
        assignIds(c.k, parts, "body:" + fid, false, true);
        for (auto& p : parts) st.bodies.push_back(p);
        return true;
    }
    if (st.bodies.empty()) {
        c.error(Error("REGEN_NO_TARGET").with("name", operation));
        return false;
    }
    if (operation == "add" || operation == "new") {
        const size_t toolComps = kernel::booleans(c.k).components(tool.shape).size();
        std::vector<size_t> touching;
        for (size_t i = 0; i < st.bodies.size(); ++i) {
            if (sheetBody(c.k, st.bodies[i].shape)) continue;
            auto u = kernel::booleans(c.k).boolean(kernel::BoolKind::Union, st.bodies[i].shape, tool.shape, c.cancel);
            if (!u) {
                c.kernelError(u.error());
                return false;
            }
            if (kernel::booleans(c.k).components(u->shape).size() < 1 + toolComps) touching.push_back(i);
        }
        if (touching.empty()) {
            auto parts = split(c.k, tool.shape, tool.bases);
            assignIds(c.k, parts, "body:" + fid, false, true);
            for (auto& p : parts) st.bodies.push_back(p);
            return true;
        }
        std::vector<kernel::Shape> shapes;
        std::vector<naming::InputNames> ins;
        for (size_t i : touching) {
            shapes.push_back(st.bodies[i].shape);
            ins.push_back(inputOf(st.bodies[i].bases));
        }
        const kernel::OpResult comb = kernel::booleans(c.k).combine(shapes);
        std::vector<Error> nw;
        const auto combBases = naming::assignBases(naming::OpKind::Combine, fid, comb, ins, &nw);
        auto r = kernel::booleans(c.k).boolean(kernel::BoolKind::Union, comb.shape, tool.shape, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return false;
        }
        c.kernelWarnings(r->warnings);
        const double v0 = kernel::mass(c.k).volume(comb.shape), v1 = kernel::mass(c.k).volume(r->shape);
        if (std::abs(v1 - v0) <= ADD_NO_EFFECT_REL_TOL * std::max(1.0, v0)) c.warning(Error("REGEN_NO_EFFECT").with("name", operation));
        const auto rBases = naming::assignBases(naming::OpKind::Boolean, fid, *r, {inputOf(combBases), inputOf(tool.bases)}, &nw);
        for (auto& w : nw) c.warning(w);
        std::vector<int> combOrigin(comb.history.faceOrigins.size(), -1);
        for (size_t f = 0; f < comb.history.faceOrigins.size(); ++f)
            for (const auto& o : comb.history.faceOrigins[f])
                if (o.kind == kernel::Origin::Kind::FromFace) combOrigin[f] = o.input.operand;
        std::vector<Body> keep;
        for (size_t i = 0; i < st.bodies.size(); ++i)
            if (std::find(touching.begin(), touching.end(), i) == touching.end()) keep.push_back(st.bodies[i]);
        std::vector<Body> fresh;
        for (auto& [shape, map] : kernel::booleans(c.k).components(r->shape)) {
            Body b;
            b.shape = shape;
            std::set<size_t> from;
            for (int fi : map) {
                b.bases.push_back(rBases.at(fi));
                for (const auto& o : r->history.faceOrigins.at(fi))
                    if (o.kind == kernel::Origin::Kind::FromFace && o.input.operand == 0 && combOrigin.at(o.input.face) >= 0)
                        from.insert(touching[combOrigin.at(o.input.face)]);
            }
            if (!from.empty()) {
                std::string best;
                for (size_t i : from)
                    if (best.empty() || bodyIdLess(st.bodies[i].id, best)) best = st.bodies[i].id;
                b.id = best;
                keep.push_back(b);
            } else {
                fresh.push_back(b);
            }
        }
        if (!fresh.empty()) assignIds(c.k, fresh, "body:" + fid, false, true);
        for (auto& b : fresh) keep.push_back(b);
        st.bodies = keep;
        return true;
    }
    const kernel::BoolKind kind = operation == "cut" ? kernel::BoolKind::Subtract : kernel::BoolKind::Intersect;
    std::vector<Body> out;
    std::vector<std::string> removed;
    bool anyEffect = false;
    std::optional<ToolBuild> wholeKnurl;
    for (const Body& b : st.bodies) {
        if (sheetBody(c.k, b.shape)) {
            out.push_back(b);
            continue;
        }
        std::optional<Result<kernel::OpResult>> knurl;
        const ToolBuild* use = &tool;
        if (tool.knurl && kind == kernel::BoolKind::Subtract) {
            const BBox3 tb = knurlBox(tool.knurl->spec), bb = kernel::measure(c.k).bbox(b.shape);
            bool apart = tb.isEmpty() || bb.isEmpty();
            for (int k = 0; k < 3 && !apart; ++k) apart = tb.max()(k) + REGEN_TOOL_GAP < bb.min()(k) || bb.max()(k) + REGEN_TOOL_GAP < tb.min()(k);
            if (apart) {
                out.push_back(b);
                continue;
            }
            knurl = kernel::booleans(c.k).knurlCut(b.shape, tool.shape, tool.knurl->spec, c.cancel);
            if (!*knurl && knurl->error().code == "KERNEL_NOT_SUPPORTED") {
                knurl.reset();
                if (!wholeKnurl) {
                    wholeKnurl.emplace();
                    if (!tool.knurl->full(tool.knurl->motion, *wholeKnurl)) return false;
                }
                use = &*wholeKnurl;
            }
        }
        auto r = knurl ? std::move(*knurl) : kernel::booleans(c.k).boolean(kind, b.shape, use->shape, c.cancel);
        if (!r) {
            c.kernelError(r.error());
            return false;
        }
        c.kernelWarnings(r->warnings);
        const double v0 = kernel::mass(c.k).volume(b.shape), v1 = kernel::mass(c.k).volume(r->shape);
        if (std::abs(v1 - v0) <= ADD_NO_EFFECT_REL_TOL * std::max(1.0, v0)) {
            out.push_back(b);
            continue;
        }
        anyEffect = true;
        std::vector<Error> nw;
        std::vector<naming::InputNames> ins{inputOf(b.bases)};
        if (knurl)
            for (const auto& x : tool.knurl->bases) ins.push_back(inputOf(x));
        else
            ins.push_back(inputOf(use->bases));
        const auto bases = naming::assignBases(naming::OpKind::Boolean, fid, *r, ins, &nw);
        for (auto& w : nw) c.warning(w);
        auto parts = split(c.k, r->shape, bases);
        if (parts.empty()) {
            removed.push_back(b.id);
            continue;
        }
        assignIds(c.k, parts, b.id, true, true);
        for (auto& p : parts) out.push_back(p);
    }
    if (!anyEffect) c.warning(Error("REGEN_NO_EFFECT").with("name", operation));
    if (!removed.empty()) c.warning(Error("REGEN_BODY_REMOVED").with("name", operation).with("ids", removed));
    st.bodies = out;
    return true;
}

namespace {
std::string commonPathPrefix(const std::string& a, const std::string& b) {
    size_t end = 0;
    for (size_t i = 0;; ++i) {
        const bool ea = i == a.size() || a[i] == '/', eb = i == b.size() || b[i] == '/';
        if (ea && eb) end = i;
        if (i == a.size() || i == b.size() || a[i] != b[i]) break;
    }
    return a.substr(0, end);
}
}

bool mergeRefError(std::vector<Message>& messages, const Error& e) {
    static const std::string LOST = "REGEN_REF_LOST", AMBIGUOUS = "REGEN_REF_AMBIGUOUS";
    if (e.code != LOST && e.code != AMBIGUOUS) return false;
    for (auto& m : messages) {
        if (!m.error || (m.e.code != LOST && m.e.code != AMBIGUOUS)) continue;
        if (m.e.code == LOST && e.code == AMBIGUOUS) return true;
        if (m.e.code == AMBIGUOUS && e.code == LOST) {
            m.e = e;
            return true;
        }
        auto ids = [](const Error& x) {
            const auto it = x.params.find("ids");
            const auto* v = it == x.params.end() ? nullptr : std::get_if<std::vector<std::string>>(&it->second);
            return v ? *v : std::vector<std::string>{};
        };
        auto all = ids(m.e);
        for (const auto& id : ids(e))
            if (std::find(all.begin(), all.end(), id) == all.end()) all.push_back(id);
        m.e.with("ids", all);
        if (all.size() > 1) dropRefCause(m.e);
        if (m.e.path && e.path) m.e.at(commonPathPrefix(*m.e.path, *e.path));
        return true;
    }
    return false;
}

std::optional<naming::EntityRef> resolveOne(Ctx& c, const PartState& in, const std::string& name, naming::EntityKind kind,
                                            const std::string& sub, SplitPolicy policy) {
    auto r = resolveRef(c.k, in, name, kind, policy);
    if (r.fate != naming::RefFate::Resolved) {
        c.error(r.error(name), sub);
        return std::nullopt;
    }
    for (auto& w : r.warnings) c.messages.push_back(std::move(w));
    return r.entities.front();
}

ResolvedRefs resolveMany(Ctx& c, const PartState& in, const std::vector<std::string>& names, naming::EntityKind kind,
                         const std::string& sub) {
    ResolvedRefs out;
    std::optional<Error> lostOne, ambiguousOne;
    for (const auto& name : names) {
        auto r = resolveRef(c.k, in, name, kind, SplitPolicy::All);
        if (r.fate == naming::RefFate::Lost) {
            out.lost.push_back(name);
            if (!lostOne) lostOne = r.error(name);
            continue;
        }
        if (r.fate == naming::RefFate::Ambiguous) {
            out.ambiguous.push_back(name);
            if (!ambiguousOne) ambiguousOne = r.error(name);
            continue;
        }
        for (auto& w : r.warnings) c.messages.push_back(std::move(w));
        out.refs.push_back({name, std::move(r.entities)});
    }
    if (out.lost.size() == 1) c.error(*lostOne, sub);
    else if (!out.lost.empty()) c.error(Error("REGEN_REF_LOST").with("ids", out.lost), sub);
    else if (out.ambiguous.size() == 1) c.error(*ambiguousOne, sub);
    else if (!out.ambiguous.empty()) c.error(Error("REGEN_REF_AMBIGUOUS").with("ids", out.ambiguous), sub);
    return out;
}

std::optional<CylinderFace> cylinderFaceRef(Ctx& c, const PartState& part, const std::string& name, const std::string& sub) {
    const PartState& in = refStateOf(part, Json{{"face", name}});
    const auto fr = resolveOne(c, in, name, naming::EntityKind::Face, sub);
    if (!fr) return std::nullopt;
    CylinderFace cf;
    cf.face = &in.names.faces.at(fr->index);
    cf.shape = &in.bodies.at(cf.face->body).shape;
    cf.surface = kernel::geometry(c.k).faceSurface(*cf.shape, cf.face->face);
    if (cf.surface.kind != kernel::SurfaceInfo::Kind::Cylinder) {
        c.error(refGeometry("face", "face not cylindrical"), sub);
        return std::nullopt;
    }
    cf.axis = cf.surface.dir.normalized();
    const Vec3 u = cf.axis.unitOrthogonal();
    cf.internal = kernel::geometry(c.k).faceNormalAt(*cf.shape, cf.face->face, cf.surface.point + cf.surface.radius * u).dot(u) < 0;
    return cf;
}

Error refGeometry(const std::string& name, const std::string& detail) {
    return Error("REGEN_REF_GEOMETRY").with("name", name).with("detail", detail);
}

std::optional<Plane> refPlane(Ctx& c, const PartState& in, const Json& r, const std::string& sub) {
    if (r.contains("datum")) return sketch::datumPlane(r["datum"].get<std::string>());
    if (r.contains("csys")) {
        const auto cs = csysRecord(c, in, r, sub);
        if (!cs) return std::nullopt;
        return csysPlane(*cs, r.value("plane", std::string("xy")));
    }
    if (r.contains("feature")) {
        auto it = in.planes.find(r["feature"].get<std::string>());
        if (it == in.planes.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", r["feature"].get<std::string>()), sub + "/feature");
            return std::nullopt;
        }
        return it->second;
    }
    std::vector<Message> warnings;
    auto pl = sketchPlaneOnFace(r["face"].get<std::string>(), in, c.k, warnings);
    for (auto& w : warnings) c.messages.push_back(w);
    if (!pl) {
        c.error(pl.error(), sub + "/face");
        return std::nullopt;
    }
    return *pl;
}

std::optional<Point3> refPoint(Ctx& c, const PartState& part, const Json& r, const std::string& sub) {
    const PartState& in = refStateOf(part, r);
    if (r.contains("datum")) return Point3::Zero();
    if (r.contains("cageNode")) {
        const std::string fid = r["cageNode"].value("feature", std::string()), node = r["cageNode"].value("node", std::string());
        auto it = in.freeforms.find(fid);
        if (it == in.freeforms.end() || !it->second.nodes.count(node)) {
            c.error(Error("REGEN_REF_LOST").with("ref", fid + ":" + node), sub + "/cageNode");
            return std::nullopt;
        }
        return it->second.nodes.at(node);
    }
    if (r.contains("csys")) {
        const auto cs = csysRecord(c, in, r, sub);
        if (!cs) return std::nullopt;
        return cs->origin;
    }
    if (r.contains("vertex")) {
        auto v = resolveOne(c, in, r["vertex"].get<std::string>(), naming::EntityKind::Vertex, sub + "/vertex");
        if (!v) return std::nullopt;
        const auto& ve = in.names.vertices.at(v->index);
        return kernel::measure(c.k).vertexPoint(in.bodies.at(ve.body).shape, ve.vertex);
    }
    if (r.contains("curvePoint") && r["curvePoint"].is_object()) {
        const Json& cp = r["curvePoint"];
        const std::string id = cp.value("feature", std::string());
        auto it = in.curves.find(id);
        if (it == in.curves.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", id), sub + "/curvePoint/feature");
            return std::nullopt;
        }
        return approx::eval(it->second, cp.value("at", std::string()) == "end" ? it->second.t1() : it->second.t0());
    }
    if (r.contains("feature")) {
        const std::string id = r["feature"].get<std::string>();
        auto it = in.points.find(id);
        if (it == in.points.end()) {
            c.error(Error("REGEN_INPUT_ERROR").with("id", id), sub + "/feature");
            return std::nullopt;
        }
        return it->second;
    }
    const std::string sk = r["sketchPoint"]["sketch"], ent = r["sketchPoint"]["entity"];
    auto it = in.sketches.find(sk);
    if (it != in.sketches.end() && it->second.space) {
        const auto& pts = it->second.space->points;
        if (auto p = pts.find(ent); p != pts.end()) return p->second;
        c.error(Error("REGEN_INPUT_ERROR").with("id", ent), sub + "/sketchPoint");
        return std::nullopt;
    }
    if (it == in.sketches.end() || !it->second.result.state.points.count(ent)) {
        c.error(Error("REGEN_INPUT_ERROR").with("id", it == in.sketches.end() ? sk : ent), sub + "/sketchPoint");
        return std::nullopt;
    }
    return it->second.frame.toWorld(it->second.result.state.points.at(ent));
}

}

}
