// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/export_internal.h"

#include "base_util/number_format.h"
#include "regen/assembly_model.h"
#include "regen_assembly/assembly_solve.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>

namespace construe::fcstd::xp {

namespace {

using MP = regen::MatePrimitive;

const std::vector<std::string> JOINT_TYPES = {"Fixed",    "Revolute", "Cylindrical",   "Slider", "Ball",
                                              "Distance", "Parallel", "Perpendicular", "Angle",  "RackPinion",
                                              "Screw",    "Gears",    "Belt"};

int jointIndex(const std::string& t) {
    for (size_t i = 0; i < JOINT_TYPES.size(); ++i)
        if (JOINT_TYPES[i] == t) return static_cast<int>(i);
    return 0;
}

Vec3 orthoU(const Vec3& n) {
    int i = 0;
    if (std::abs(n.y()) < std::abs(n[i])) i = 1;
    if (std::abs(n.z()) < std::abs(n[i])) i = 2;
    return n.cross(Vec3::Unit(i)).normalized();
}

write::Placement jcs(const Vec3& O, const Vec3& z) {
    const Vec3 zz = z.normalized(), x = orthoU(zz);
    return write::frame(Point3(O), x, zz.cross(x));
}

write::Placement placementOf(const regen::Motion3& m) { return write::frame(Point3(m.t), m.R.col(0), m.R.col(1)); }

regen::Motion3 inverseOf(const regen::Motion3& m) { return {m.R.transpose(), -(m.R.transpose() * m.t)}; }

struct LeafRef {
    std::string prefix;
    regen::Motion3 L;
    std::string element;
};
std::optional<LeafRef> leafRef(const Ctx& c, const regen::AssemblyState& st, const std::string& ref, const std::string& top) {
    LeafRef out;
    const regen::AssemblyRef ar = regen::parseAssemblyRef(st, ref);
    if (ar.entry && ar.entry->file.empty()) out.element = ar.entry->element;
    if (ar.kind != regen::AssemblyRef::Kind::Part || !ar.entry || ar.path == top) return out;
    if (ar.path.rfind(top + "/", 0) != 0) return std::nullopt;
    const regen::InstanceEntry* t = st.find(top);
    if (!t) return std::nullopt;
    std::string asmEl = t->element, path = top;
    size_t pos = top.size() + 1;
    while (pos <= ar.path.size()) {
        const size_t slash = ar.path.find('/', pos);
        const std::string seg = ar.path.substr(pos, slash == std::string::npos ? std::string::npos : slash - pos);
        auto a = c.linkOfInstance.find(asmEl);
        if (a == c.linkOfInstance.end()) return std::nullopt;
        auto l = a->second.find(seg);
        if (l == a->second.end()) return std::nullopt;
        out.prefix += l->second + ".";
        path += "/" + seg;
        const regen::InstanceEntry* e = st.find(path);
        if (!e) return std::nullopt;
        asmEl = e->element;
        if (slash == std::string::npos) break;
        pos = slash + 1;
    }
    out.L = inverseOf(t->world) * ar.entry->world;
    return out;
}

const char* PROXY_GROUNDED = "                    <Python value=\"bnVsbA==\" encoded=\"yes\" module=\"JointObject\" class=\"GroundedJoint\"/>\n";
const char* PROXY_JOINT = "                    <Python value=\"bnVsbA==\" encoded=\"yes\" module=\"JointObject\" class=\"Joint\"/>\n";
const std::string IND = "                    ";

write::Prop xlinkSub(const std::string& name, const std::string& object, const std::vector<std::string>& subs) {
    std::string x = IND + "<XLink file=\"\" stamp=\"\" name=\"" + write::attr(object) + "\" count=\"" + std::to_string(subs.size()) + "\">\n";
    for (const auto& s : subs) x += IND + "    <Sub value=\"" + write::attr(s) + "\"/>\n";
    x += IND + "</XLink>\n";
    return write::dynamic(write::raw(name, "App::PropertyXLinkSub", x), name == "Reference1" ? "Joint Connector 1" : "Joint Connector 2");
}

struct JointSpec {
    std::string type;
    write::Placement P1, P2;
    double distance = 0, angle = 0;
    std::vector<std::string> subs1{"", ""}, subs2{"", ""};
    std::vector<std::pair<std::string, std::string>> bindings;
};

std::string mmText(double v) { return canonicalNumber(detail::roundValue(v)); }

struct AxisCarrier {
    std::string sub;
    double r = 0;
    bool cylinder = false;
};
std::optional<AxisCarrier> axisCarrier(const Ctx::JointCarriers& k, double R, bool only = false) {
    auto cylinder = [&]() -> std::optional<AxisCarrier> {
        const std::pair<double, std::string>* best = nullptr;
        for (const auto& cy : k.cylinders)
            if (!best || std::abs(cy.first - R) < std::abs(best->first - R)) best = &cy;
        if (!best) return std::nullopt;
        return AxisCarrier{best->second, best->first, true};
    };
    auto line = [&]() -> std::optional<AxisCarrier> {
        if (k.line.empty()) return std::nullopt;
        return AxisCarrier{k.line, 0, false};
    };
    if (R > 0) {
        if (auto c = cylinder()) return c;
        return only ? std::nullopt : line();
    }
    if (auto l = line()) return l;
    return only ? std::nullopt : cylinder();
}

}

void exportAssembly(Ctx& c, const doc::Element& el, const std::string& name) {
    ReportEntry ae{el.id(), el.name(), "assembly", ReportKind::Transferred, {}, name};
    doc::Document copy = c.d;
    copy.activeElement() = el.id();
    regen::Rebuild rg(c.k);
    const regen::LinkMap* linkMap = c.options ? c.options->links : nullptr;
    auto r = rg.regenerate(copy, 1, nullptr, false, linkMap, c.options ? c.options->selfPath : std::string());
    if (!r || !r->assembly) {
        ae.kind = ReportKind::Skipped;
        ae.reasons.push_back("regenFailed");
        ae.feature.clear();
        c.report.push_back(ae);
        return;
    }
    const regen::AssemblyState& st = *r->assembly;
    const std::string originName = c.names.take("Origin");
    auto [origin, originObjects] = makeOrigin(c, originName);
    const std::string groupName = c.names.take("Joints");

    std::vector<ReportEntry> entries;
    std::vector<write::Object> links, joints;
    std::map<std::string, std::string> linkOf;
    std::set<std::string> copyLinks;
    const std::map<std::string, std::string> qualifiers = regen::instanceQualifiers(c.d);
    ExportedAssembly ea{el.id(), name, {}};
    for (const auto& in : el.instances()) {
        ReportEntry e{in.id(), in.name(), "instance", ReportKind::Transferred, {}, {}};
        const regen::InstanceEntry* ie = st.find(in.id());
        auto obj = c.objectOfElement.find(in.refElement());
        std::optional<std::pair<std::string, std::string>> ext;
        if (!in.refFile().empty() && c.options && c.options->externalObject)
            ext = c.options->externalObject(in.refFile(), in.refElement());
        if (in.suppressed()) e.kind = ReportKind::Skipped, e.reasons.push_back("instanceSuppressed");
        else if (!in.refFile().empty() && !ext) e.kind = ReportKind::Skipped, e.reasons.push_back("externalRef");
        else if (!ie || ie->error || (!ext && (obj == c.objectOfElement.end() || obj->second.empty())))
            e.kind = ReportKind::Skipped, e.reasons.push_back("instanceTarget");
        if (e.kind == ReportKind::Skipped) {
            entries.push_back(e);
            continue;
        }
        write::Object lk;
        lk.name = c.names.take("Link");
        lk.type = "App::Link";
        lk.extensions = {"App::LinkExtension"};
        lk.visible = !in.hidden();
        const write::Placement P = placementOf(ie->world);
        lk.props = {write::string("Label", in.name()),
                    write::raw("LinkedObject", "App::PropertyXLink",
                               IND + "<XLink file=\"" + write::attr(ext ? ext->first : std::string()) + "\" stamp=\"\" name=\"" +
                                   write::attr(ext ? ext->second : obj->second) + "\"/>\n"),
                    write::boolean("LinkTransform", false), write::placement("Placement", P)};
        if (in.color()) lk.linkColor = rgbOf(*in.color());
        linkOf[in.id()] = lk.name;
        e.feature = lk.name;
        bool ownVariant = !in.overrides().empty();
        bool rowsKnown = in.refFile().empty();
        std::map<std::string, std::string> rows;
        for (const auto& vr : in.variantRows()) {
            const doc::VariantTable* t = in.refFile().empty() ? c.d.variantTable(vr.table) : nullptr;
            const bool known = t && std::any_of(t->variants.begin(), t->variants.end(), [&](const doc::VariantRow& r) { return r.name == vr.row; });
            if (!known) rowsKnown = false;
            if (!t || t->active != vr.row) ownVariant = true;
            if (known && t->active != vr.row) rows[t->id] = vr.row;
        }
        const bool overridesKnown = in.refFile().empty() && std::all_of(in.overrides().begin(), in.overrides().end(), [&](const doc::Instance::Override& ov) {
            return std::any_of(c.d.variables().begin(), c.d.variables().end(), [&](const doc::Variable& v) { return v.id == ov.variable; });
        });
        if (ownVariant && rowsKnown && overridesKnown && (!rows.empty() || !in.overrides().empty()) && !ext) {
            const auto q = qualifiers.find(in.id());
            const VariantCopy vc = exportVariantCopy(c, in.refElement(), rows, in.overrides(), q == qualifiers.end() ? in.id() : q->second);
            if (!vc.body.empty()) {
                for (const auto& n : vc.fixed) e.kind = ReportKind::Approximate, e.reasons.push_back("expressionFixed:" + n);
                write::Object g;
                g.name = c.names.take("CopyOnChangeGroup");
                g.type = "App::LinkGroup";
                g.extensions = {"App::LinkBaseExtension"};
                std::vector<std::string> members(vc.objects.rbegin(), vc.objects.rend());
                g.props = {write::linkList("ElementList", members), write::string("Label", g.name), write::enumeration("LinkMode", 1)};
                c.objects.push_back(g);
                lk.props[1] = write::raw("LinkedObject", "App::PropertyXLink", IND + "<XLink file=\"\" stamp=\"\" name=\"" + write::attr(vc.body) + "\"/>\n");
                lk.props.push_back(write::raw("LinkCopyOnChange", "App::PropertyEnumeration", IND + "<Integer value=\"2\"/>\n"));
                lk.props.push_back(write::raw("LinkCopyOnChangeSource", "App::PropertyXLink",
                                              IND + "<XLink file=\"\" stamp=\"\" name=\"" + write::attr(obj->second) + "\"/>\n"));
                lk.props.push_back(write::link("LinkCopyOnChangeGroup", g.name));
                for (const auto& [table, part] : c.holderOfTable) {
                    const doc::VariantTable* t = part == in.refElement() ? c.d.variantTable(table) : nullptr;
                    if (!t) continue;
                    std::vector<std::string> names;
                    int index = 0;
                    for (const auto& r : t->variants) names.push_back(r.name);
                    const std::string row = rows.count(table) ? rows.at(table) : t->active;
                    for (size_t k = 0; k < names.size(); ++k)
                        if (names[k] == row) index = int(k);
                    lk.props.push_back(write::dynamic(write::enumeration("Configuration", index, names), "Configuration (ConfigTable)"));
                    c.copyOnChange.push_back({lk.name, "Configuration"});
                }
                ownVariant = false;
                copyLinks.insert(in.id());
            }
        }
        if (ownVariant) e.kind = ReportKind::Approximate, e.reasons.push_back("instanceVariant");
        entries.push_back(e);
        ExportedLink xl;
        xl.object = lk.name;
        xl.placement = {P.base.x(), P.base.y(), P.base.z(), P.rotation.x(), P.rotation.y(), P.rotation.z(), P.rotation.w()};
        xl.fixed = in.fixed();
        xl.determined = ie->freeDof == 0;
        ea.links.push_back(xl);
        if (in.fixed()) {
            write::Object g;
            g.name = c.names.take("GroundedJoint");
            g.type = "App::FeaturePython";
            g.props = {write::string("Label", g.name),
                       write::dynamic(write::link("ObjectToGround", lk.name, "App::PropertyLinkGlobal"), "Ground"),
                       write::raw("Proxy", "App::PropertyPythonObject", PROXY_GROUNDED)};
            joints.push_back(g);
        }
        links.push_back(std::move(lk));
    }

    std::map<std::string, const doc::Mate*> hingePlaneOf;
    std::map<std::string, std::string> hingeOf;
    {
        auto worldPrim = [&](const std::string& ref) -> std::optional<std::pair<std::string, MP>> {
            auto p = regen::matePrimitive(c.k, st, ref);
            const regen::InstanceEntry* ie = p ? st.find(p->first) : nullptr;
            if (!p || !ie) return std::nullopt;
            p->second.w = ie->world.applyDir(p->second.w).normalized();
            return p;
        };
        auto redundant = [&](const std::string& id) {
            const regen::MateStatus* ms = st.mate(id);
            return ms && (ms->warning || ms->error);
        };
        for (const auto& m : el.mates()) {
            if (m.type() != "concentric" || m.noRotation() || m.suppressed() || redundant(m.id())) continue;
            auto a = worldPrim(m.refs()[0]), b = worldPrim(m.refs()[1]);
            if (!a || !b || a->first == b->first || a->second.kind == MP::Kind::Point || b->second.kind == MP::Kind::Point) continue;
            for (const auto& q : el.mates()) {
                if (q.type() != "coincident" || q.suppressed() || q.refs().size() != 2 || hingeOf.count(q.id()) || redundant(q.id())) continue;
                auto qa = worldPrim(q.refs()[0]), qb = worldPrim(q.refs()[1]);
                if (!qa || !qb || qa->second.kind != MP::Kind::Plane || qb->second.kind != MP::Kind::Plane) continue;
                if (!((qa->first == a->first && qb->first == b->first) || (qa->first == b->first && qb->first == a->first))) continue;
                if (qa->second.w.cross(a->second.w).norm() > 1e-7) continue;
                hingePlaneOf[m.id()] = &q;
                hingeOf[q.id()] = m.id();
                break;
            }
        }
    }
    std::set<std::string> hingeWritten;
    for (const auto& m : el.mates()) {
        ReportEntry e{m.id(), m.name(), "mate", ReportKind::Transferred, {}, {}};
        if (hingeOf.count(m.id())) continue;
        auto skip = [&](const std::string& reason) {
            e.kind = ReportKind::Skipped;
            e.reasons.push_back(reason);
            entries.push_back(e);
        };
        const regen::MateStatus* ms = st.mate(m.id());
        auto pa = regen::matePrimitive(c.k, st, m.refs()[0]);
        auto pb = regen::matePrimitive(c.k, st, m.refs()[1]);
        if ((ms && ms->error) || !pa || !pb || pa->first.empty() || pb->first.empty() || !linkOf.count(pa->first) ||
            !linkOf.count(pb->first)) {
            skip("mateRefs");
            continue;
        }
        auto la = leafRef(c, st, m.refs()[0], pa->first), lb = leafRef(c, st, m.refs()[1], pb->first);
        if (!la || !lb) {
            skip("mateRefs");
            continue;
        }
        if (copyLinks.count(pa->first)) la->element.clear();
        if (copyLinks.count(pb->first)) lb->element.clear();
        const auto toLeaf = [](const MP& p, const regen::Motion3& L) {
            MP q = p;
            const regen::Motion3 Li = inverseOf(L);
            q.p = Li.apply(Point3(p.p));
            q.w = Li.applyDir(p.w);
            return q;
        };
        MP A = toLeaf(pa->second, la->L);
        MP B = toLeaf(pb->second, lb->L);
        regen::Motion3 MA = st.find(pa->first)->world * la->L;
        regen::Motion3 MB = st.find(pb->first)->world * lb->L;
        Vec3 wA = MA.applyDir(A.w).normalized(), wB = MB.applyDir(B.w).normalized();
        const double sigma = wA.dot(wB) >= 0 ? 1.0 : -1.0;
        const bool planes = A.kind == MP::Kind::Plane && B.kind == MP::Kind::Plane;
        const bool points = A.kind == MP::Kind::Point && B.kind == MP::Kind::Point;
        const bool axes = (A.kind == MP::Kind::Axis || A.kind == MP::Kind::Line) && (B.kind == MP::Kind::Axis || B.kind == MP::Kind::Line);
        const bool directions = A.kind != MP::Kind::Point && B.kind != MP::Kind::Point;
        c.notes.clear();
        JointSpec js;
        std::string first = linkOf[pa->first], second = linkOf[pb->first];
        auto value = [&](expr::Dim d, const char* field) -> std::optional<double> {
            if (!m.value()) return 0.0;
            auto v = c.value(*m.value(), d);
            if (!v) return std::nullopt;
            if (auto b = c.binding(*m.value(), d, field)) js.bindings.emplace_back(field, *b);
            return *v;
        };
        const std::string& t = m.type();
        bool ok = true;
        if (t == "lock" && m.relative()) {
            const auto& q = *m.relative();
            const Eigen::Matrix3d R = Eigen::Quaterniond(q[0], q[1], q[2], q[3]).normalized().toRotationMatrix();
            const Vec3 tr(q[4], q[5], q[6]);
            const regen::Motion3 rel{R, tr};
            const regen::Motion3 P2 = inverseOf(lb->L) * inverseOf(rel) * la->L;
            js.type = "Fixed";
            js.P2 = placementOf(P2);
        } else if (t == "csys") {
            auto system = [&](const std::string& ref, const LeafRef& l) -> std::optional<std::string> {
                const size_t slash = ref.rfind('/');
                auto it = c.csysObject.find({l.element, ref.substr(slash == std::string::npos ? 0 : slash + 1)});
                if (l.element.empty() || it == c.csysObject.end()) return std::nullopt;
                return it->second + ".";
            };
            auto sa = system(m.refs()[0], *la), sb = system(m.refs()[1], *lb);
            if (!sa || !sb) ok = false;
            else {
                js.type = "Fixed";
                js.subs1 = {*sa, *sa};
                js.subs2 = {*sb, *sb};
            }
        } else if ((t == "coincident" || t == "distance") && planes) {
            auto D = t == "distance" ? value(expr::LENGTH, "Distance") : std::optional<double>(0.0);
            if (!D) ok = false;
            else {
                const double s = m.flip() ? 1.0 : -1.0;
                const double tau = -s * *D >= 0 ? 1.0 : -1.0;
                js.type = "Distance";
                js.distance = std::abs(*D);
                js.P1 = jcs(A.p, tau * A.w);
                js.P2 = jcs(B.p, tau * s * B.w);
                if (*D < 0)
                    for (auto& b : js.bindings) b.second = "-(" + b.second + ")";
            }
        } else if (t == "coincident" && points) {
            js.type = "Ball";
            js.P1 = jcs(A.p, Vec3::UnitZ());
            js.P2 = jcs(B.p, Vec3::UnitZ());
        } else if (t == "distance" && points) {
            auto D = value(expr::LENGTH, "Distance");
            if (!D) ok = false;
            else {
                js.type = "Distance";
                js.distance = *D;
                js.P1 = jcs(A.p, Vec3::UnitZ());
                js.P2 = jcs(B.p, Vec3::UnitZ());
                js.subs1 = {"Vertex1", "Vertex1"};
                js.subs2 = {"Vertex1", "Vertex1"};
            }
        } else if ((t == "concentric" || t == "coincident") && axes) {
            js.type = "Cylindrical";
            js.P1 = jcs(A.p, A.w);
            js.P2 = jcs(B.p, sigma * B.w);
            if (auto hp = hingePlaneOf.find(m.id()); hp != hingePlaneOf.end()) {
                const doc::Mate& q = *hp->second;
                auto meet = [&](const std::string& path, const regen::Motion3& L, const MP& axis) -> std::optional<Vec3> {
                    for (const auto& ref : q.refs()) {
                        auto pp = regen::matePrimitive(c.k, st, ref);
                        if (!pp || pp->first != path) continue;
                        const MP P = toLeaf(pp->second, L);
                        const double den = axis.w.dot(P.w);
                        if (std::abs(den) < 1e-12) return std::nullopt;
                        return Vec3(axis.p + axis.w * ((P.p - axis.p).dot(P.w) / den));
                    }
                    return std::nullopt;
                };
                auto oa = meet(pa->first, la->L, A), ob = meet(pb->first, lb->L, B);
                if (oa && ob) {
                    js.type = "Revolute";
                    js.P1 = jcs(*oa, A.w);
                    js.P2 = jcs(*ob, sigma * B.w);
                }
            } else if (t == "concentric" && m.noRotation()) {
                js.type = "Slider";
                const Vec3 xA = js.P1.rotation * Vec3::UnitX();
                const Vec3 zB = (sigma * B.w).normalized();
                Vec3 xB = MB.R.transpose() * (MA.R * xA);
                xB = (xB - zB * xB.dot(zB)).normalized();
                js.P2 = write::frame(Point3(B.p), xB, zB.cross(xB));
            }
        } else if (t == "parallel" && directions) {
            js.type = "Parallel";
            js.P1 = jcs(A.p, A.w);
            js.P2 = jcs(B.p, sigma * B.w);
        } else if (t == "perpendicular" && directions) {
            js.type = "Perpendicular";
            js.P1 = jcs(A.p, A.w);
            js.P2 = jcs(B.p, B.w);
        } else if (t == "angle" && directions) {
            auto th = value(expr::ANGLE, "Angle");
            if (!th) ok = false;
            else {
                js.type = "Angle";
                js.angle = *th * 180 / std::numbers::pi;
                const double phi = std::acos(std::clamp(wA.dot(wB), -1.0, 1.0));
                const bool supplement = std::abs(phi - (std::numbers::pi - *th)) < std::abs(phi - *th);
                js.P1 = jcs(A.p, A.w);
                js.P2 = jcs(B.p, supplement ? Vec3(-B.w) : B.w);
            }
        } else if (t == "coincident" || t == "distance" || t == "tangent") {
            auto rank = [](const MP& p) { return p.kind == MP::Kind::Plane ? 0 : p.kind == MP::Kind::Point ? 2 : 1; };
            if (rank(B) < rank(A)) {
                std::swap(A, B), std::swap(MA, MB), std::swap(wA, wB), std::swap(la, lb), std::swap(first, second);
            }
            const auto isAxis = [](const MP& p) { return p.kind == MP::Kind::Axis || p.kind == MP::Kind::Line; };
            const bool cylA = A.surface == MP::Surface::Cylinder, cylB = B.surface == MP::Surface::Cylinder;
            const bool surfaceReading = std::any_of(m.refModes().begin(), m.refModes().end(), [](const std::string& r) { return r == "surface"; });
            const Vec3 pAw = MA.apply(Point3(A.p)), pBw = MB.apply(Point3(B.p));
            const double tolL = FCSTD_MATCH_TOL * std::max(1.0, (pBw - pAw).norm());
            const Ctx::JointCarriers none;
            auto carriersOf = [&](const std::optional<LeafRef>& l) -> const Ctx::JointCarriers& {
                if (!l || l->element.empty()) return none;
                auto it = c.carriers.find(l->element);
                return it == c.carriers.end() ? none : it->second;
            };
            const Ctx::JointCarriers &kA = carriersOf(la), &kB = carriersOf(lb);
            enum class Pair { None, PlanePoint, PlaneAxis, AxisPoint, AxisAxis } pair = Pair::None;
            if (A.kind == MP::Kind::Plane && B.kind == MP::Kind::Point && t != "tangent") pair = Pair::PlanePoint;
            else if (A.kind == MP::Kind::Plane && isAxis(B) && (t != "tangent" || cylB)) pair = Pair::PlaneAxis;
            else if (isAxis(A) && B.kind == MP::Kind::Point && t == "distance") pair = Pair::AxisPoint;
            else if (isAxis(A) && isAxis(B) && !m.nonParallel() && (t == "distance" || (t == "tangent" && cylA && cylB))) pair = Pair::AxisAxis;
            if (t == "distance" && surfaceReading) pair = Pair::None;
            if (t == "tangent" && (m.nonParallel() || surfaceReading)) pair = Pair::None;
            std::optional<double> target;
            bool negative = false;
            if (pair != Pair::None) {
                if (t == "coincident") target = 0.0;
                else if (t == "tangent") {
                    if (pair == Pair::PlaneAxis) target = B.R;
                    else {
                        const double tm = (pBw - pAw).cross(wA).norm();
                        const double out = A.R + B.R, in = std::abs(A.R - B.R);
                        target = std::abs(tm - out) <= std::abs(tm - in) ? out : in;
                    }
                } else if (auto D = value(expr::LENGTH, "Distance")) {
                    negative = *D < 0;
                    target = pair == Pair::PlanePoint || pair == Pair::PlaneAxis ? std::abs(*D) : *D;
                    if (pair != Pair::PlanePoint && pair != Pair::PlaneAxis && *D < 0) target.reset();
                }
                if (!target) ok = false;
            }
            const bool radial = pair == Pair::AxisPoint || pair == Pair::AxisAxis;
            if (ok && pair == Pair::AxisAxis && t == "distance" && *target <= tolL) {
                js.type = "Cylindrical";
                js.P1 = jcs(A.p, A.w);
                js.P2 = jcs(B.p, sigma * B.w);
            } else if (ok && pair != Pair::None) {
                std::optional<std::string> s1, s2;
                double offset = 0;
                if (pair == Pair::PlanePoint) {
                    if (!kA.plane.empty()) s1 = kA.plane;
                    if (!kB.vertex.empty()) s2 = kB.vertex;
                } else if (pair == Pair::PlaneAxis) {
                    if (!kA.plane.empty()) s1 = kA.plane;
                    if (auto ax = axisCarrier(kB, cylB ? B.R : 0)) s2 = ax->sub, offset = ax->r;
                } else if (pair == Pair::AxisPoint) {
                    if (auto ax = axisCarrier(kA, cylA ? A.R : 0)) s1 = ax->sub, offset = ax->r;
                    if (!kB.vertex.empty()) s2 = kB.vertex;
                } else {
                    auto a1 = axisCarrier(kA, cylA ? A.R : 0), b1 = axisCarrier(kB, cylB ? B.R : 0);
                    if (a1 && b1 && a1->cylinder != b1->cylinder) {
                        a1 = axisCarrier(kA, 0, true), b1 = axisCarrier(kB, 0, true);
                        if (!a1 || !b1) a1 = axisCarrier(kA, std::max(A.R, 1.0), true), b1 = axisCarrier(kB, std::max(B.R, 1.0), true);
                    }
                    if (a1 && b1 && a1->cylinder == b1->cylinder) s1 = a1->sub, s2 = b1->sub, offset = a1->r + b1->r;
                }
                if (!s1 || !s2) {
                    skip("mateElements:" + t);
                    continue;
                }
                const double dist = *target - offset;
                if (radial && *target <= tolL) {
                    skip("mateNotSupported:" + t);
                    continue;
                }
                js.type = "Distance";
                js.distance = dist;
                js.subs1 = {*s1, *s1};
                js.subs2 = {*s2, *s2};
                if (pair == Pair::PlanePoint || pair == Pair::PlaneAxis) {
                    const double h = (pBw - pAw).dot(wA);
                    const double tau = h >= 0 ? 1.0 : -1.0;
                    js.P1 = jcs(A.p, tau * A.w);
                    const Vec3 z2 = pair == Pair::PlanePoint ? Vec3(MB.R.transpose() * (tau * wA)) : B.w;
                    js.P2 = jcs(B.p, z2);
                } else if (pair == Pair::AxisPoint) {
                    js.P1 = jcs(A.p, A.w);
                    js.P2 = jcs(B.p, Vec3(MB.R.transpose() * wA));
                } else {
                    js.P1 = jcs(A.p, A.w);
                    js.P2 = jcs(B.p, (wA.dot(wB) >= 0 ? 1.0 : -1.0) * B.w);
                }
                for (auto& b : js.bindings) {
                    if (negative) b.second = "-(" + b.second + ")";
                    if (offset != 0) b.second = "(" + b.second + ") - " + mmText(offset) + " mm";
                }
            } else {
                ok = false;
            }
        } else {
            ok = false;
        }
        if (!ok || js.type.empty()) {
            skip("mateNotSupported:" + t);
            continue;
        }
        for (auto& s : js.subs1) s = la->prefix + s;
        for (auto& s : js.subs2) s = lb->prefix + s;
        write::Object j;
        j.name = c.names.take("Joint");
        j.type = "App::FeaturePython";
        j.extensions = {"App::SuppressibleExtensionPython"};
        const write::Placement I;
        j.props = {write::dynamic(write::real("Angle", js.angle, "App::PropertyAngle"), "Joint"),
                   write::dynamic(write::real("AngleMax", 0, "App::PropertyAngle"), "Limits"),
                   write::dynamic(write::real("AngleMin", 0, "App::PropertyAngle"), "Limits"),
                   write::dynamic(write::boolean("Detach1", true), "Joint Connector 1"),
                   write::dynamic(write::boolean("Detach2", true), "Joint Connector 2"),
                   write::dynamic(write::real("Distance", js.distance, "App::PropertyLength"), "Joint"),
                   write::dynamic(write::real("Distance2", 0, "App::PropertyLength"), "Joint"),
                   write::dynamic(write::boolean("EnableAngleMax", false), "Limits"),
                   write::dynamic(write::boolean("EnableAngleMin", false), "Limits"),
                   write::dynamic(write::boolean("EnableLengthMax", false), "Limits"),
                   write::dynamic(write::boolean("EnableLengthMin", false), "Limits"),
                   write::dynamic(write::enumeration("JointType", jointIndex(js.type), JOINT_TYPES), "Joint"),
                   write::string("Label", m.name()),
                   write::dynamic(write::real("LengthMax", 0, "App::PropertyLength"), "Limits"),
                   write::dynamic(write::real("LengthMin", 0, "App::PropertyLength"), "Limits"),
                   write::dynamic(write::placement("Offset1", I), "Joint Connector 1"),
                   write::dynamic(write::placement("Offset2", I), "Joint Connector 2"),
                   write::dynamic(write::placement("Placement1", js.P1), "Joint Connector 1"),
                   write::dynamic(write::placement("Placement2", js.P2), "Joint Connector 2"),
                   write::raw("Proxy", "App::PropertyPythonObject", PROXY_JOINT),
                   xlinkSub("Reference1", first, js.subs1),
                   xlinkSub("Reference2", second, js.subs2),
                   write::boolean("Suppressed", m.suppressed())};
        if (!js.bindings.empty()) j.props.push_back(write::expressions(js.bindings));
        if (!c.notes.empty()) e.kind = ReportKind::Approximate, e.reasons = c.notes;
        e.feature = j.name;
        entries.push_back(e);
        if (auto hp = hingePlaneOf.find(m.id()); hp != hingePlaneOf.end() && js.type == "Revolute") {
            entries.push_back({hp->second->id(), hp->second->name(), "mate", ReportKind::Transferred, {}, j.name});
            hingeWritten.insert(hp->second->id());
        }
        joints.push_back(std::move(j));
    }

    for (const auto& [plane, axis] : hingeOf)
        if (!hingeWritten.count(plane))
            for (const auto& m : el.mates())
                if (m.id() == plane) entries.push_back({m.id(), m.name(), "mate", ReportKind::Skipped, {"mateNotSupported:hinge"}, {}});
    write::Object a;
    a.name = name;
    a.type = "Assembly::AssemblyObject";
    a.extensions = {"App::OriginGroupExtension"};
    a.visible = true;
    std::vector<std::string> group{groupName}, jointNames;
    for (const auto& l : links) group.push_back(l.name);
    for (const auto& j : joints) group.push_back(j.name), jointNames.push_back(j.name);
    a.props = {write::linkList("Group", group), write::string("Label", el.name()), write::link("Origin", originName),
               write::placement("Placement", {})};
    write::Object jg;
    jg.name = groupName;
    jg.type = "Assembly::JointGroup";
    jg.extensions = {"App::GroupExtension"};
    jg.props = {write::linkList("Group", jointNames), write::string("Label", "Joints")};
    c.objects.push_back(std::move(a));
    c.objects.push_back(std::move(origin));
    for (auto& o : originObjects) c.objects.push_back(std::move(o));
    c.objects.push_back(std::move(jg));
    for (auto& o : links) c.objects.push_back(std::move(o));
    for (auto& o : joints) c.objects.push_back(std::move(o));
    c.report.push_back(ae);
    for (auto& e : entries) c.report.push_back(e);
    c.assemblies.push_back(std::move(ea));
    c.linkOfInstance[el.id()] = linkOf;
}

}
