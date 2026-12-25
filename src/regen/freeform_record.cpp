// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "regen/freeform_record.h"

#include "regen/regen.h"
#include "regen/state.h"
#include "sketch/sketch.h"

namespace construe::regen {

FreeformRecord readFreeform(const Json& def) {
    FreeformRecord r;
    if (def.contains("nodes"))
        for (auto it = def["nodes"].begin(); it != def["nodes"].end(); ++it)
            r.cage.nodes[it.key()] = Point3(it.value()[0].get<double>(), it.value()[1].get<double>(), it.value()[2].get<double>());
    if (def.contains("cells"))
        for (auto it = def["cells"].begin(); it != def["cells"].end(); ++it) {
            std::array<std::string, 8> c;
            for (size_t k = 0; k < 8 && k < it.value().size(); ++k) c[k] = it.value()[k].get<std::string>();
            r.cage.cells[it.key()] = c;
        }
    if (def.contains("creases"))
        for (const auto& e : def["creases"]) r.cage.creases.insert(freeform::edgeOf(e[0].get<std::string>(), e[1].get<std::string>()));
    if (def.contains("symmetry"))
        for (const auto& m : def["symmetry"]) {
            r.planes.push_back(m.value("plane", Json::object()));
            std::map<std::string, std::string, freeform::IdLess> p;
            if (m.contains("pairs"))
                for (auto it = m["pairs"].begin(); it != m["pairs"].end(); ++it) p[it.key()] = it.value().get<std::string>();
            r.pairs.push_back(std::move(p));
        }
    if (def.contains("bindings"))
        for (const auto& b : def["bindings"]) r.bindings.push_back(b);
    if (def.contains("faceNames"))
        for (auto it = def["faceNames"].begin(); it != def["faceNames"].end(); ++it) r.faceNames[it.key()] = it.value().get<std::string>();
    r.next = def.value("next", 1);
    return r;
}

void writeFreeform(Json& def, const freeform::Cage& cage, const std::vector<std::map<std::string, std::string, freeform::IdLess>>& pairs,
                   const std::map<std::string, std::string>& faceNames, int next) {
    Json nodes = Json::object(), cells = Json::object();
    for (const auto& [id, p] : cage.nodes) nodes[id] = {p.x(), p.y(), p.z()};
    for (const auto& [id, c] : cage.cells) cells[id] = std::vector<std::string>(c.begin(), c.end());
    def["nodes"] = nodes;
    def["cells"] = cells;
    if (cage.creases.empty()) {
        def.erase("creases");
    } else {
        Json cr = Json::array();
        for (const auto& [a, b] : cage.creases) cr.push_back({a, b});
        def["creases"] = cr;
    }
    if (def.contains("symmetry"))
        for (size_t i = 0; i < def["symmetry"].size() && i < pairs.size(); ++i) {
            Json p = Json::object();
            for (const auto& [a, b] : pairs[i]) p[a] = b;
            def["symmetry"][i]["pairs"] = p;
        }
    if (faceNames.empty()) def.erase("faceNames");
    else def["faceNames"] = faceNames;
    def["next"] = next;
}

freeform::Binding bindingOf(const Json& b) {
    freeform::Binding out;
    out.id = b.value("id", std::string());
    out.name = b.value("name", out.id);
    const std::string kind = b.value("kind", std::string("node"));
    out.kind = kind == "surfacePoint" ? freeform::Binding::Kind::SurfacePoint
               : kind == "edge"       ? freeform::Binding::Kind::Edge
               : kind == "flat"       ? freeform::Binding::Kind::Flat
                                      : freeform::Binding::Kind::Node;
    if (b.contains("nodes"))
        for (const auto& n : b["nodes"]) out.nodes.push_back(n.get<std::string>());
    out.side = b.value("side", std::string());
    out.u = b.value("u", 0.5);
    out.v = b.value("v", 0.5);
    out.fold = b.value("fold", false);
    return out;
}

std::vector<freeform::Mirror> mirrorsOf(const FreeformRecord& r, const std::vector<Plane>& planes) {
    std::vector<freeform::Mirror> out;
    for (size_t i = 0; i < planes.size() && i < r.pairs.size(); ++i) {
        freeform::Mirror m;
        m.point = planes[i].origin;
        m.normal = planes[i].normal.normalized();
        m.pairs = r.pairs[i];
        out.push_back(std::move(m));
    }
    return out;
}

Result<Plane> freeformPlane(const kernel::Kernel& k, const PartState& in, const Json& ref) {
    auto lost = [&] { return Error("REGEN_REF_LOST").with("ids", std::vector<std::string>{ref.dump()}); };
    if (!ref.is_object()) return lost();
    try {
        if (ref.contains("datum") && ref["datum"].is_string()) {
            if (auto p = sketch::datumPlane(ref["datum"].get<std::string>())) return *p;
            return lost();
        }
        if (ref.contains("csys") && ref["csys"].is_string()) {
            auto it = in.csys.find(ref["csys"].get<std::string>());
            if (it == in.csys.end()) return lost();
            return csysPlane(it->second, ref.value("plane", std::string("xy")));
        }
        if (ref.contains("feature") && ref["feature"].is_string()) {
            auto it = in.planes.find(ref["feature"].get<std::string>());
            if (it == in.planes.end()) return lost();
            return it->second;
        }
        if (ref.contains("face") && ref["face"].is_string()) {
            std::vector<Message> warnings;
            return sketchPlaneOnFace(ref["face"].get<std::string>(), in, k, warnings);
        }
    } catch (const std::exception&) {
    }
    return lost();
}

Result<std::vector<freeform::Mirror>> freeformMirrors(const kernel::Kernel& k, const PartState& in, const FreeformRecord& r) {
    std::vector<Plane> planes;
    for (const auto& ref : r.planes) {
        auto p = freeformPlane(k, in, ref);
        if (!p) return p.error();
        planes.push_back(*p);
    }
    return mirrorsOf(r, planes);
}

}
