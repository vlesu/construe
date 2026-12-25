// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/import_internal.h"

#include "base_util/number_format.h"
#include "regen_assembly/assembly_solve.h"
#include "kernel/algorithms.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_geometry.h"
#include "kernel/kernel_measure.h"
#include "kernel/kernel_topology.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <numbers>

namespace construe::fcstd::detail {

namespace {

using MP = regen::MatePrimitive;

Placement compose(const Placement& a, const Placement& b) { return {a.rotation * b.base + a.base, a.rotation * b.rotation}; }
Placement inverse(const Placement& a) {
    const Eigen::Quaterniond r = a.rotation.conjugate();
    return {-(r * a.base), r};
}

const std::vector<std::string> JOINT_TYPES = {"Fixed",   "Revolute",      "Cylindrical", "Slider",    "Ball",
                                              "Distance", "Parallel",     "Perpendicular", "Angle",   "RackPinion",
                                              "Screw",   "Gears",         "Belt"};

std::string proxyClass(const Object& o) {
    const Property* p = o.prop("Proxy");
    if (!p || !p->node) return {};
    if (const auto* py = p->node->child("Python")) return py->attrOr("class");
    return {};
}

bool flag(const Object& o, const char* name, bool fallback) {
    const Property* p = o.prop(name);
    if (!p) return fallback;
    return p->boolean().value_or(fallback);
}

double number(const Object& o, const char* name) {
    const Property* p = o.prop(name);
    return p ? p->number().value_or(0) : 0;
}

using Component = AssemblyComponent;

enum class Need { Any, Axis, AxisOrLine, Point, Plane, Direction };

bool kindFits(Need need, MP::Kind k) {
    switch (need) {
        case Need::Any: return true;
        case Need::Axis: return k == MP::Kind::Axis;
        case Need::AxisOrLine: return k == MP::Kind::Axis || k == MP::Kind::Line;
        case Need::Point: return k == MP::Kind::Point;
        case Need::Plane: return k == MP::Kind::Plane;
        case Need::Direction: return k != MP::Kind::Point;
    }
    return false;
}

struct Fit {
    std::string name;
    MP prim;
};

class AssemblyImport {
public:
    AssemblyImport(Ctx& c, const Object& a) : c_(c), asm_(a) {}

    void run() {
        doc::Element el;
        el.id() = c_.allocate(doc::IdKind::Element);
        el.kind() = "assembly";
        el.name() = doc::uniqueElementName(c_.base, asm_.label());
        ReportEntry ae{asm_.name, asm_.label(), asm_.type, ReportKind::Transferred, {}, el.id()};
        std::vector<const Object*> joints;
        std::set<std::string> jointNames;
        auto addJoint = [&](const Object* o) {
            if (o && o->type == "App::FeaturePython" && jointNames.insert(o->name).second) joints.push_back(o);
        };
        std::vector<std::string> group;
        if (const Property* g = asm_.prop("Group")) group = g->linkList();
        for (const auto& n : group)
            if (const Object* o = c_.fc.find(n); o && o->type == "Assembly::JointGroup")
                if (const Property* jg = o->prop("Group"))
                    for (const auto& j : jg->linkList()) addJoint(c_.fc.find(j));
        for (const auto& n : group) {
            const Object* o = c_.fc.find(n);
            if (!o || o->type == "Assembly::JointGroup" || o->type == "App::Origin") continue;
            if (o->type == "App::FeaturePython") {
                addJoint(o);
                continue;
            }
            component(*o, el);
        }
        c_.report.push_back(ae);
        c_.assemblyComponents[asm_.name] = comps_;
        for (const Object* j : joints) joint(*j, el);
        c_.elementOf[asm_.name] = el.id();
        c_.base.elements().push_back(std::move(el));
    }

private:
    Ctx& c_;
    const Object& asm_;
    std::vector<Component> comps_;
    std::map<std::string, regen::StatePtr> states_;

    void component(const Object& o, doc::Element& el) {
        ReportEntry e{o.name, o.label(), o.type, ReportKind::Transferred, {}, {}};
        const Object* target = &o;
        std::vector<doc::Instance::VariantRow> rows;
        std::vector<doc::Instance::Override> overrides;
        Placement W = c_.placementOf(o);
        if (isAssemblyAuxGroup(o)) return skip(e, "noGeometry");
        if (o.type == "App::Link" || o.type == "Assembly::AssemblyLink") {
            if (o.type == "Assembly::AssemblyLink" && !flag(o, "Rigid", true)) {
                e.kind = ReportKind::Approximate;
                e.reasons.push_back("flexibleSubassembly");
            }
            const Property* lp = o.prop("LinkedObject");
            const XLinkSub x = lp ? lp->xlinkSub() : XLinkSub{};
            if (!x.file.empty()) return externalComponent(o, x, e, el);
            target = c_.fc.find(x.object);
            if (target && c_.copyObjects.count(target->name)) {
                const Property* sp = o.prop("LinkCopyOnChangeSource");
                const Object* src = sp ? c_.fc.find(sp->xlinkSub().object) : nullptr;
                if (!src || c_.copyObjects.count(src->name) || !sp->xlinkSub().file.empty()) return skip(e, "linkTarget");
                target = src;
                rows = copyVariantRows(c_, o);
                overrides = copyOverrides(c_, o);
            } else if (const Property* own = o.prop("Configuration"); target && own && own->type == "App::PropertyEnumeration") {
                auto held = c_.tableOfHolder.find(target->name);
                const auto idx = own->number();
                if (held != c_.tableOfHolder.end() && idx && *idx >= 0 && size_t(*idx) < held->second.variants.size() &&
                    size_t(*idx) != held->second.active)
                    rows.push_back({held->second.table, held->second.variants[size_t(*idx)]});
            }
            if (target && flag(o, "LinkTransform", false)) W = compose(W, c_.placementOf(*target));
        }
        if (!target || !c_.elementOf.count(target->name)) {
            if (o.type == "App::Link" || o.type == "Assembly::AssemblyLink" || o.type == "PartDesign::Body" || o.type.rfind("Part::", 0) == 0)
                return skip(e, "linkTarget");
            return skip(e, "unsupportedType");
        }
        Component cp;
        cp.obj = &o;
        cp.target = target;
        cp.element = c_.elementOf[target->name];
        const Placement Pobj = c_.placementOf(*target);
        const bool ownFrame = target->type == "PartDesign::Body" || target->type == "Assembly::AssemblyObject";
        cp.T = ownFrame ? Placement{} : Pobj;
        cp.G = compose(cp.T, inverse(Pobj));
        cp.M = compose(W, inverse(cp.T));
        doc::Instance in;
        in.id() = c_.allocate(doc::IdKind::Instance);
        in.name() = o.label();
        in.refElement() = cp.element;
        in.position() = {roundValue(cp.M.base.x()), roundValue(cp.M.base.y()), roundValue(cp.M.base.z())};
        Eigen::Quaterniond q = cp.M.rotation.normalized();
        if (q.w() < 0) q.coeffs() *= -1;
        in.rotation() = {roundValue(q.w()), roundValue(q.x()), roundValue(q.y()), roundValue(q.z())};
        in.hidden() = !flag(o, "Visibility", true);
        in.color() = linkColor(o);
        in.variantRows() = std::move(rows);
        in.overrides() = std::move(overrides);
        cp.instance = cp.top = in.id();
        cp.topM = cp.M;
        el.instances().push_back(in);
        comps_.push_back(cp);
        e.feature = in.id();
        c_.report.push_back(e);
    }

    std::optional<std::string> linkColor(const Object& o) const {
        auto it = c_.linkColorOf.find(o.name);
        if (it == c_.linkColorOf.end()) return std::nullopt;
        return hexColor(it->second);
    }

    void externalComponent(const Object& o, const XLinkSub& x, ReportEntry e, doc::Element& el) {
        std::optional<LinkedElement> le;
        if (c_.options.resolveLink) le = c_.options.resolveLink(x.file, x.object);
        if (!le) return skip(e, "externalLink");
        Placement W = c_.placementOf(o);
        if (flag(o, "LinkTransform", false)) W = compose(W, le->placement);
        Component cp;
        cp.obj = &o;
        cp.external = true;
        cp.element = le->element;
        cp.refFile = le->file;
        if (c_.options.linkedSource)
            if (auto src = c_.options.linkedSource(x.file); src && src->first && src->second) {
                cp.fcDoc = src->first;
                cp.linkedDoc = src->second;
                cp.target = src->first->find(x.object);
            }
        cp.T = le->solid ? le->placement : Placement{};
        cp.M = compose(W, inverse(cp.T));
        doc::Instance in;
        in.id() = c_.allocate(doc::IdKind::Instance);
        in.name() = o.label();
        in.refElement() = le->element;
        in.refFile() = le->file;
        in.position() = {roundValue(cp.M.base.x()), roundValue(cp.M.base.y()), roundValue(cp.M.base.z())};
        Eigen::Quaterniond q = cp.M.rotation.normalized();
        if (q.w() < 0) q.coeffs() *= -1;
        in.rotation() = {roundValue(q.w()), roundValue(q.x()), roundValue(q.y()), roundValue(q.z())};
        in.hidden() = !flag(o, "Visibility", true);
        in.color() = linkColor(o);
        cp.instance = cp.top = in.id();
        cp.topM = cp.M;
        el.instances().push_back(in);
        comps_.push_back(cp);
        e.feature = in.id();
        c_.report.push_back(e);
    }

    void skip(ReportEntry e, const std::string& reason) {
        e.kind = ReportKind::Skipped;
        e.reasons.push_back(reason);
        c_.report.push_back(e);
    }

    const Component* componentOf(const std::string& object) const {
        for (const auto& cp : comps_)
            if (cp.obj->name == object) return &cp;
        return nullptr;
    }

    std::deque<Component> nested_;
    const Component* nestedComponent(const Component& top, std::string& sub) {
        const Component* cur = &top;
        Placement L;
        std::string path = top.instance;
        for (size_t dot; (dot = sub.find('.')) != std::string::npos;) {
            const std::string name = sub.substr(0, dot);
            sub = sub.substr(dot + 1);
            if (!cur->target || cur->target->type != "Assembly::AssemblyObject") return nullptr;
            std::string comp = name;
            if (cur->obj && cur->obj->type == "Assembly::AssemblyLink")
                if (const Object* il = c_.fc.find(name); il && il->type == "App::Link")
                    if (const Property* lp = il->prop("LinkedObject")) comp = lp->xlinkSub().object;
            auto it = c_.assemblyComponents.find(cur->target->name);
            if (it == c_.assemblyComponents.end()) return nullptr;
            const Component* inner = nullptr;
            for (const auto& x : it->second)
                if (x.obj && x.obj->name == comp) inner = &x;
            if (!inner || inner->external) return nullptr;
            L = compose(L, inner->M);
            path += "/" + inner->instance;
            cur = inner;
        }
        Component n = *cur;
        n.instance = path;
        n.L = L;
        n.top = top.instance;
        n.topM = top.M;
        n.M = compose(top.M, L);
        nested_.push_back(n);
        return &nested_.back();
    }

    regen::StatePtr stateOf(const Component& comp) {
        const doc::Document& base = comp.linkedDoc ? *comp.linkedDoc : c_.base;
        const std::string key = comp.refFile + "|" + comp.element;
        if (auto it = states_.find(key); it != states_.end()) return it->second;
        regen::StatePtr st;
        const int idx = base.elementIndex(comp.element);
        if ((!comp.external || comp.linkedDoc) && idx >= 0 && !base.elements()[size_t(idx)].isAssembly()) {
            doc::Document d = base;
            d.activeElement() = comp.element;
            if (auto r = c_.regen.regenerate(d, c_.revision++, nullptr, false)) st = r->final;
        }
        states_[key] = st;
        return st;
    }
    regen::StatePtr stateOf(const std::string& element) {
        Component cp;
        cp.element = element;
        return stateOf(cp);
    }
    std::optional<kernel::Shape> shapeOf(const Component& comp) {
        if (!comp.target) return std::nullopt;
        if (!comp.fcDoc) return c_.fcShape(*comp.target);
        auto text = comp.fcDoc->shape(*comp.target);
        if (!text) return std::nullopt;
        auto sh = kernel::exchange(c_.k).shapeFromBrep(*text);
        if (!sh) return std::nullopt;
        return *sh;
    }
    std::optional<BrepIndex> indexOf(const Component& comp) {
        if (!comp.target) return std::nullopt;
        if (!comp.fcDoc) return c_.fcIndex(*comp.target);
        auto text = comp.fcDoc->shape(*comp.target);
        if (!text) return std::nullopt;
        return brepIndex(*text);
    }

    double sizeOf(const regen::PartState& st) const {
        BBox3 box;
        for (const auto& b : st.bodies) box.extend(kernel::measure(c_.k).bbox(b.shape));
        return box.isEmpty() ? 1.0 : std::max(1.0, box.diagonal().norm());
    }

    struct RefFit {
        const Component* comp = nullptr;
        Placement J;
        std::string sub;
        std::optional<Fit> fit;
        std::string anyName;
        bool bad = false;
        enum class Kind { Point, Plane, Line, Cylinder } kind = Kind::Plane;
        double r = 0;
    };

    static bool isAxisKind(RefFit::Kind k) { return k == RefFit::Kind::Line || k == RefFit::Kind::Cylinder; }

    RefFit::Kind fileKind(const Component& comp, const std::string& sub, bool bodySub, double& r) {
        r = 0;
        const std::string elem = sub.substr(sub.rfind('.') == std::string::npos ? 0 : sub.rfind('.') + 1);
        auto number = [&](size_t prefix) { return std::atoi(elem.c_str() + prefix); };
        if (elem.rfind("Vertex", 0) == 0) return RefFit::Kind::Point;
        if (bodySub) return elem.rfind("Edge", 0) == 0 ? RefFit::Kind::Line : RefFit::Kind::Plane;
        auto shape = shapeOf(comp);
        auto index = indexOf(comp);
        if (!shape || !index) return RefFit::Kind::Plane;
        if (elem.rfind("Face", 0) == 0) {
            const int f = number(4) - 1;
            if (f < 0 || f >= kernel::topology(c_.k).counts(*shape).faces) return RefFit::Kind::Plane;
            const kernel::SurfaceInfo si = kernel::geometry(c_.k).faceSurface(*shape, f);
            if (si.kind == kernel::SurfaceInfo::Kind::Cylinder) {
                r = si.radius;
                return RefFit::Kind::Cylinder;
            }
            return RefFit::Kind::Plane;
        }
        if (elem.rfind("Edge", 0) == 0) {
            const int e = number(4) - 1;
            if (e < 0 || e >= int(index->edgeKernel.size()) || index->edgeKernel[size_t(e)] < 0) return RefFit::Kind::Plane;
            const kernel::CanonicalTopology topo = kernel::canonicalTopology(c_.k, *shape);
            for (size_t le = 0; le < topo.logicalEdges.size(); ++le)
                for (int ke : topo.logicalEdges[le].edges)
                    if (ke == index->edgeKernel[size_t(e)])
                        return kernel::geometry(c_.k).edgeCurve(*shape, int(le)).kind == kernel::CurveInfo::Kind::Line ? RefFit::Kind::Line : RefFit::Kind::Plane;
        }
        return RefFit::Kind::Plane;
    }

    bool fits(const MP& p, Need need, const Placement& J, double tol, bool onLine, bool inPlane) const {
        if (!kindFits(need, p.kind)) return false;
        const Vec3 O = J.base, z = J.applyDir(Vec3::UnitZ());
        if (p.kind == MP::Kind::Point) return (p.p - O).norm() <= tol;
        if (need == Need::Any) return true;
        if (p.w.normalized().cross(z).norm() > 1e-7) return false;
        if (onLine && (p.kind == MP::Kind::Axis || p.kind == MP::Kind::Line) && (O - p.p).cross(p.w.normalized()).norm() > tol) return false;
        if (inPlane && p.kind == MP::Kind::Plane && std::abs((O - p.p).dot(p.w.normalized())) > tol) return false;
        return true;
    }

    RefFit reference(const Object& j, int k, Need need, bool onLine, bool inPlane, bool kindOnly = false) {
        RefFit r;
        const Property* rp = j.prop(k == 1 ? "Reference1" : "Reference2");
        const XLinkSub x = rp ? rp->xlinkSub() : XLinkSub{};
        r.comp = componentOf(x.object);
        if (!r.comp || !x.file.empty()) {
            r.bad = true;
            return r;
        }
        r.sub = x.subs.empty() ? std::string() : x.subs[0];
        bool bodySub = false;
        if (r.sub.find('.') != std::string::npos) {
            const Object* first = (r.comp->fcDoc ? *r.comp->fcDoc : c_.fc).find(r.sub.substr(0, r.sub.find('.')));
            bodySub = r.comp->target && r.comp->target->type != "Assembly::AssemblyObject" && first && first->type != "App::Link";
            if (!bodySub) r.comp = nestedComponent(*r.comp, r.sub);
            if (!r.comp) {
                r.bad = true;
                return r;
            }
        }
        r.kind = fileKind(*r.comp, r.sub, bodySub, r.r);
        if (kindOnly) return r;
        if (bodySub) r.sub.clear();
        Placement P;
        if (const Property* pp = j.prop(k == 1 ? "Placement1" : "Placement2"))
            if (auto pl = pp->placement()) P = *pl;
        r.J = compose(r.comp->T, P);
        auto st = stateOf(*r.comp);
        if (!st) {
            r.bad = true;
            return r;
        }
        if (!st->names.faces.empty()) r.anyName = st->names.faces.front().full;
        const double tol = FCSTD_MATCH_TOL * sizeOf(*st);
        if (!r.sub.empty()) {
            auto shape = shapeOf(*r.comp);
            auto index = indexOf(*r.comp);
            if (shape && index)
                if (auto name = matchSubElement(c_.k, *st, *shape, *index, r.sub, r.comp->G))
                    if (auto p = regen::partPrimitive(c_.k, *st, *name); p && fits(*p, need, r.J, tol, onLine, inPlane))
                        r.fit = Fit{*name, *p};
        }
        if (!r.fit) {
            std::optional<Fit> first;
            auto consider = [&](const std::string& name) {
                auto p = regen::partPrimitive(c_.k, *st, name);
                if (!p || !fits(*p, need, r.J, tol, onLine, inPlane)) return false;
                if (!first) first = Fit{name, *p};
                if ((p->p - r.J.base).norm() <= tol) {
                    r.fit = Fit{name, *p};
                    return true;
                }
                return false;
            };
            bool done = false;
            for (const auto& f : st->names.faces)
                if (!done) done = consider(f.full);
            for (const auto& e : st->names.edges)
                if (!done) done = consider(e.full);
            for (const auto& v : st->names.vertices)
                if (!done) done = consider(v.full);
            if (!r.fit) r.fit = first;
        }
        return r;
    }

    void joint(const Object& j, doc::Element& el) {
        ReportEntry e{j.name, j.label(), j.type, ReportKind::Transferred, {}, {}};
        const std::string cls = proxyClass(j);
        if (cls == "GroundedJoint" || j.prop("ObjectToGround")) {
            const Property* g = j.prop("ObjectToGround");
            const Component* cp = g ? componentOf(g->link()) : nullptr;
            if (!cp) return skip(e, "jointRefs");
            for (auto& in : el.instances())
                if (in.id() == cp->instance) in.fixed() = true;
            e.feature = cp->instance;
            c_.report.push_back(e);
            return;
        }
        const Property* tp = j.prop("JointType");
        if (cls != "Joint" || !tp) return skip(e, "unsupportedType");
        const std::string type = tp->enumName(JOINT_TYPES).value_or("");
        c_.notes.clear();
        for (const char* r : {"Reference1", "Reference2"})
            if (const Property* rp = j.prop(r))
                if (const Component* cp = componentOf(rp->xlinkSub().object); cp && cp->external && !cp->linkedDoc) return skip(e, "jointExternal");

        Need need = Need::Any;
        bool onLine = false, inPlane = false;
        if (type == "Cylindrical") need = Need::Axis, onLine = true;
        else if (type == "Slider" || type == "Revolute") need = Need::AxisOrLine, onLine = true;
        else if (type == "Ball") need = Need::Point;
        else if (type == "Parallel" || type == "Perpendicular" || type == "Angle") need = Need::Direction;
        else if (type == "Distance") inPlane = true;
        RefFit a, b;
        if (type == "Distance") {
            const Property* r1 = j.prop("Reference1");
            const Property* r2 = j.prop("Reference2");
            (void)r1, (void)r2;
            auto byKind = [&](int k) {
                const RefFit kr = reference(j, k, Need::Any, false, false, true);
                if (kr.bad) return kr;
                if (kr.kind == RefFit::Kind::Point) return reference(j, k, Need::Point, false, true);
                if (kr.kind == RefFit::Kind::Plane) return reference(j, k, Need::Plane, false, true);
                RefFit out = reference(j, k, Need::AxisOrLine, true, false);
                out.kind = kr.kind, out.r = kr.r;
                return out;
            };
            a = byKind(1);
            b = byKind(2);
        } else {
            a = reference(j, 1, need, onLine, inPlane);
            b = reference(j, 2, need, onLine, inPlane);
        }
        if (a.bad || b.bad || (!a.fit && a.anyName.empty()) || (!b.fit && b.anyName.empty())) return skip(e, "jointRefs");

        doc::Mate m;
        std::optional<doc::Mate> hingePlane;
        m.name() = j.label();
        m.suppressed() = flag(j, "Suppressed", false);
        auto ref = [](const RefFit& r) { return r.comp->instance + "/" + (r.fit ? r.fit->name : r.anyName); };
        auto worldP = [](const RefFit& r) { return Vec3(r.comp->M.apply(Point3(r.fit->prim.p))); };
        auto worldW = [](const RefFit& r) { return Vec3(r.comp->M.applyDir(r.fit->prim.w).normalized()); };
        bool mapped = false;
        const double distance = number(j, "Distance");
        const double tolA = a.fit ? FCSTD_MATCH_TOL * sizeOf(*stateOf(*a.comp)) : 0;
        const double tolB = b.fit ? FCSTD_MATCH_TOL * sizeOf(*stateOf(*b.comp)) : 0;
        const double tol = std::max(tolA, tolB);
        auto withValue = [&](double v, const std::string& path, bool length) {
            const std::string num = length ? mm(v) : degValue(v);
            if (auto ex = c_.boundExpression(j, path)) return v < 0 ? "-(" + *ex + ")" : *ex;
            return num;
        };
        auto system = [&](int k, const RefFit& r) -> std::optional<std::string> {
            const Property* rp = j.prop(k == 1 ? "Reference1" : "Reference2");
            const Property* pp = j.prop(k == 1 ? "Placement1" : "Placement2");
            const XLinkSub x = rp ? rp->xlinkSub() : XLinkSub{};
            if (x.subs.empty() || x.subs[0].size() < 2 || x.subs[0].back() != '.' || !r.comp) return std::nullopt;
            const std::string path = x.subs[0].substr(0, x.subs[0].size() - 1);
            const std::string object = path.substr(path.rfind('.') == std::string::npos ? 0 : path.rfind('.') + 1);
            const Placement P = pp ? pp->placement().value_or(Placement{}) : Placement{};
            if (P.base.norm() > FCSTD_GEOM_TOL || P.rotation.angularDistance(Eigen::Quaterniond::Identity()) > 1e-9) return std::nullopt;
            if (r.comp->linkedDoc) {
                const Object* cs = r.comp->fcDoc ? r.comp->fcDoc->find(object) : nullptr;
                const int ei = r.comp->linkedDoc->elementIndex(r.comp->element);
                if (!cs || cs->type != "PartDesign::CoordinateSystem" || ei < 0) return std::nullopt;
                for (const auto& f : r.comp->linkedDoc->elements()[size_t(ei)].features())
                    if (f->type() == doc::FeatureType::Csys && f->name() == cs->label()) return r.comp->instance + "/" + f->id();
                return std::nullopt;
            }
            auto it = c_.csysOf.find(object);
            if (it == c_.csysOf.end() || it->second.first != r.comp->element) return std::nullopt;
            return r.comp->instance + "/" + it->second.second;
        };
        const auto sysA = type == "Fixed" ? system(1, a) : std::nullopt;
        const auto sysB = type == "Fixed" ? system(2, b) : std::nullopt;
        if (sysA && sysB) {
            m.type() = "csys";
            mapped = true;
            m.refs() = {*sysA, *sysB};
        } else if (type == "Fixed") {
            m.type() = "lock";
            Placement Pa, Pb;
            if (const Property* p = j.prop("Placement1")) Pa = p->placement().value_or(Placement{});
            if (const Property* p = j.prop("Placement2")) Pb = p->placement().value_or(Placement{});
            relative(m, compose(compose(a.comp->L, compose(compose(a.comp->T, Pa), inverse(compose(b.comp->T, Pb)))), inverse(b.comp->L)));
            mapped = true;
            m.refs() = {ref(a), ref(b)};
        } else if ((type == "Cylindrical" || type == "Revolute" || type == "Slider") && a.fit && b.fit) {
            m.type() = "concentric";
            if (type == "Slider") m.noRotation() = true;
            if (type == "Revolute") {
                auto fa = planeAt(a), fb = planeAt(b);
                if (fa && fb) {
                    doc::Mate p;
                    p.name() = j.label() + " 2";
                    p.suppressed() = m.suppressed();
                    p.type() = "coincident";
                    p.refs() = {a.comp->instance + "/" + fa->name, b.comp->instance + "/" + fb->name};
                    const Vec3 nA = a.comp->M.applyDir(fa->prim.w).normalized(), nB = b.comp->M.applyDir(fb->prim.w).normalized();
                    p.flip() = nA.dot(nB) > 0;
                    hingePlane = p;
                } else {
                    c_.notes.push_back("jointApproximate:" + type);
                }
            }
            mapped = true;
        } else if (type == "Ball" && a.fit && b.fit) {
            m.type() = "coincident";
            mapped = true;
        } else if (type == "Distance" && a.fit && b.fit && (isAxisKind(a.kind) || isAxisKind(b.kind))) {
            auto rank = [](RefFit::Kind k) { return k == RefFit::Kind::Plane ? 0 : k == RefFit::Kind::Point ? 2 : 1; };
            if (rank(b.kind) < rank(a.kind)) std::swap(a, b);
            auto valueOf = [&](double v, double offset) {
                if (auto ex = c_.boundExpression(j, "Distance")) {
                    std::string e = *ex;
                    if (offset != 0) {
                        const std::string tail = ") - " + mm(offset);
                        if (e.size() > tail.size() + 1 && e.front() == '(' && e.compare(e.size() - tail.size(), tail.size(), tail) == 0)
                            e = e.substr(1, e.size() - tail.size() - 1);
                        else e = "(" + e + ") + " + mm(offset);
                    }
                    return v < 0 ? "-(" + e + ")" : e;
                }
                return mm(v);
            };
            const Vec3 pA = worldP(a), pB = worldP(b), wA = worldW(a);
            const double t = (pB - pA).cross(wA).norm();
            if (a.kind == RefFit::Kind::Plane && isAxisKind(b.kind) && std::abs(worldW(b).dot(wA)) <= 1e-7) {
                const double h = (pB - pA).dot(wA), target = distance + b.r;
                if (m.suppressed() || std::abs(std::abs(h) - std::abs(target)) <= tol) {
                    mapped = true;
                    if (b.kind == RefFit::Kind::Cylinder && std::abs(distance) <= tol) m.type() = "tangent";
                    else if (std::abs(target) <= tol) m.type() = "coincident";
                    else m.type() = "distance", m.value() = valueOf((h >= 0 ? 1 : -1) * std::abs(target), b.r);
                }
            } else if (isAxisKind(a.kind) && b.kind == RefFit::Kind::Point) {
                const double target = distance + a.r;
                if (target > tol && (m.suppressed() || std::abs(t - target) <= tol)) {
                    mapped = true;
                    m.type() = "distance", m.value() = valueOf(target, a.r);
                }
            } else if (a.kind == b.kind && isAxisKind(a.kind) && worldW(b).cross(wA).norm() <= 1e-7) {
                const double target = distance + a.r + b.r;
                if (target > tol && (m.suppressed() || std::abs(t - target) <= tol)) {
                    mapped = true;
                    if (a.kind == RefFit::Kind::Cylinder && std::abs(distance) <= tol) m.type() = "tangent";
                    else m.type() = "distance", m.value() = valueOf(target, a.r + b.r);
                }
            }
        } else if (type == "Distance" && a.fit && b.fit) {
            const auto ka = a.fit->prim.kind, kb = b.fit->prim.kind;
            if (ka == MP::Kind::Plane && kb == MP::Kind::Plane) {
                const Vec3 nA = worldW(a), nB = worldW(b);
                const double s = nA.dot(nB) >= 0 ? 1.0 : -1.0;
                const double meas = (worldP(b) - worldP(a)).dot(nA);
                if (m.suppressed() || std::abs(std::abs(meas) - distance) <= tol) {
                    mapped = true;
                    m.flip() = s > 0;
                    if (std::abs(distance) <= tol) m.type() = "coincident";
                    else m.type() = "distance", m.value() = withValue((-s * meas >= 0 ? 1 : -1) * distance, "Distance", true);
                }
            } else if (ka == MP::Kind::Point && kb == MP::Kind::Point) {
                const double meas = (worldP(b) - worldP(a)).norm();
                if (m.suppressed() || std::abs(meas - distance) <= tol) {
                    mapped = true;
                    if (std::abs(distance) <= tol) m.type() = "coincident";
                    else m.type() = "distance", m.value() = withValue(distance, "Distance", true);
                }
            } else if ((ka == MP::Kind::Plane) != (kb == MP::Kind::Plane)) {
                if (kb == MP::Kind::Plane) std::swap(a, b);
                const double meas = (worldP(b) - worldP(a)).dot(worldW(a));
                if (m.suppressed() || std::abs(std::abs(meas) - distance) <= tol) {
                    mapped = true;
                    if (std::abs(distance) <= tol) m.type() = "coincident";
                    else m.type() = "distance", m.value() = withValue((meas >= 0 ? 1 : -1) * distance, "Distance", true);
                }
            }
        } else if ((type == "Parallel" || type == "Perpendicular") && a.fit && b.fit) {
            m.type() = type == "Parallel" ? "parallel" : "perpendicular";
            mapped = true;
        } else if (type == "Angle" && a.fit && b.fit) {
            const double angle = number(j, "Angle");
            const double cosv = std::cos(angle * std::numbers::pi / 180), d = worldW(a).dot(worldW(b));
            if (m.suppressed() || std::min(std::abs(d - cosv), std::abs(d + cosv)) <= 1e-7) {
                m.type() = "angle";
                m.flip() = std::abs(d + cosv) < std::abs(d - cosv);
                m.value() = withValue(angle, "Angle", false);
                mapped = true;
            }
        }
        if (!mapped) {
            m = doc::Mate{};
            m.name() = j.label();
            m.suppressed() = flag(j, "Suppressed", false);
            m.type() = "lock";
            relative(m, compose(inverse(a.comp->topM), b.comp->topM));
            c_.notes.clear();
            c_.notes.push_back("jointLocked:" + type);
            m.refs() = {ref(a), ref(b)};
        } else if (m.refs()[0].empty()) {
            m.refs() = {ref(a), ref(b)};
        }
        if (flag(j, "EnableLengthMin", false) || flag(j, "EnableLengthMax", false) || flag(j, "EnableAngleMin", false) ||
            flag(j, "EnableAngleMax", false))
            c_.notes.push_back("jointLimits");
        m.id() = c_.allocate(doc::IdKind::Mate);
        e.feature = m.id();
        if (!c_.notes.empty()) e.kind = ReportKind::Approximate, e.reasons = c_.notes;
        el.mates().push_back(m);
        if (hingePlane && m.type() == "concentric") {
            hingePlane->id() = c_.allocate(doc::IdKind::Mate);
            el.mates().push_back(*hingePlane);
        }
        c_.report.push_back(e);
    }

    std::optional<Fit> planeAt(const RefFit& r) {
        auto st = stateOf(*r.comp);
        if (!st) return std::nullopt;
        const double tol = FCSTD_MATCH_TOL * sizeOf(*st);
        for (const auto& f : st->names.faces) {
            auto p = regen::partPrimitive(c_.k, *st, f.full);
            if (p && p->kind == MP::Kind::Plane && fits(*p, Need::Plane, r.J, tol, false, true)) return Fit{f.full, *p};
        }
        return std::nullopt;
    }

    static void relative(doc::Mate& m, const Placement& rel) {
        Eigen::Quaterniond q = rel.rotation.normalized();
        if (q.w() < 0) q.coeffs() *= -1;
        m.relative() = std::array<double, 7>{roundValue(q.w()), roundValue(q.x()), roundValue(q.y()), roundValue(q.z()),
                                           roundValue(rel.base.x()), roundValue(rel.base.y()), roundValue(rel.base.z())};
    }
};

}

void importAssembly(Ctx& c, const Object& assembly) { AssemblyImport(c, assembly).run(); }

}
