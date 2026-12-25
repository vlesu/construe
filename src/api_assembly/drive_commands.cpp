// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/core.h"
#include "api/errors.h"
#include "api/theme_host.h"
#include "api_assembly/assembly.h"
#include "doc/document_io.h"
#include "doc/library_standard.h"
#include "doc/variants.h"

#include <algorithm>

namespace construe::api {

namespace {

const doc::Feature* driveFeature(const doc::Document& d, const std::string& id) {
    const int pos = d.active().indexOf(id);
    if (pos < 0) return nullptr;
    const doc::Feature& f = *d.active().features()[size_t(pos)];
    return f.type() == doc::FeatureType::Drive ? &f : nullptr;
}

std::string wheelFeatureOf(const doc::LibraryPart& lp, const std::string& element) {
    if (!lp.document) return {};
    for (const auto& el : lp.document->elements()) {
        if (el.id() != element) continue;
        for (const auto& f : el.features())
            if (f->type() == doc::FeatureType::Sprocket || f->type() == doc::FeatureType::PulleyGroove) return f->id();
    }
    return {};
}

std::string wheelInstance(const std::string& ref) {
    const auto slash = ref.rfind('/');
    return slash == std::string::npos || slash == 0 ? std::string() : ref.substr(0, slash);
}

}

Status AssemblyApi::setDriveWheelVariables(const std::string& instance, const std::map<std::string, std::string>& variables,
                                           const char* step) {
    if (variables.empty()) return okStatus();
    doc::Document nd = self().doc();
    doc::Instance* in = nullptr;
    for (auto& x : nd.active().instances())
        if (x.id() == instance) in = &x;
    const doc::LibraryPart* lp = self().instanceLibraryPart(instance);
    if (!in || !lp || !lp->document) return Error("DRIVE_WHEEL_REF").with("ref", instance);
    for (const auto& [name, value] : variables) {
        const auto v = std::find_if(lp->document->variables().begin(), lp->document->variables().end(),
                                    [&](const doc::Variable& x) { return x.name == name; });
        if (v == lp->document->variables().end()) return Error("API_INVALID_ARGUMENT").with("name", name);
        std::erase_if(in->overrides(), [&](const doc::InstanceOverride& o) { return o.variable == v->id; });
        in->overrides().push_back(doc::InstanceOverride{v->id, value});
    }
    return self().commit(std::move(nd), step, {}, instance);
}

Result<std::string> AssemblyApi::driveWheelOf(const std::string& instance, const std::string& package) const {
    const doc::Instance* in = nullptr;
    for (const auto& x : self().doc().active().instances())
        if (x.id() == instance) in = &x;
    const doc::LibraryPart* lp = self().instanceLibraryPart(instance);
    if (!in || !lp) return Error("DRIVE_WHEEL_REF").with("ref", package.empty() ? instance : package);
    const std::string fid = wheelFeatureOf(*lp, in->refElement());
    if (fid.empty()) return Error("DRIVE_WHEEL_REF").with("ref", package.empty() ? instance : package);
    return instance + "/" + fid;
}

Result<std::string> AssemblyApi::addDrive(const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (def.contains("type") && def["type"] != "drive") return invalidDefinition("type", "/type");
    Json d = def;
    d["type"] = "drive";
    std::string id;
    if (auto s = Core(s_).runInUndoGroup("undo.addDrive", [&]() -> Status {
            auto r = ThemeHost(s_).addFeature(d, {}, nullptr);
            if (!r) return r.error();
            id = *r;
            return okStatus();
        });
        !s)
        return s.error();
    return id;
}

Status AssemblyApi::updateDrive(const std::string& id, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s;
    const doc::Feature* f = driveFeature(self().doc(), id);
    if (!f) return notFound(id);
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    for (const char* k : {"id", "name", "type", "suppressed"})
        if (def.contains(k)) return invalidDefinition(std::string(k) + " not allowed", std::string("/") + k);
    Json record = doc::featureToJsonValue(*f);
    for (auto it = def.begin(); it != def.end(); ++it) {
        if (it.value().is_null()) record.erase(it.key());
        else record[it.key()] = it.value();
    }
    Json check = record;
    for (const char* k : {"id", "name", "suppressed"}) check.erase(k);
    if (auto s = ThemeHost(s_).checkAssemblyFeature(check); !s) return s;
    auto r = ThemeHost::putElementRecord(self().doc(), "features", record, true);
    if (!r) return r.error();
    return self().commit(std::move(*r), "undo.editDrive", {}, id);
}

Status AssemblyApi::deleteDrive(const std::string& id, bool wheels) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s;
    const doc::Feature* f = driveFeature(self().doc(), id);
    if (!f) return notFound(id);
    std::vector<std::string> instances;
    if (wheels && f->pattern())
        for (const auto& w : f->pattern()->def().value("wheels", Json::array())) {
            const std::string inst = wheelInstance(w.value("ref", std::string()));
            if (!inst.empty() && std::find(instances.begin(), instances.end(), inst) == instances.end()) instances.push_back(inst);
        }
    return Core(s_).runInUndoGroup("undo.deleteDrive", [&]() -> Status {
        if (auto s = ThemeHost(s_).deleteFeature(id); !s) return s;
        for (const auto& inst : instances) {
            const auto& all = self().doc().active().instances();
            if (std::none_of(all.begin(), all.end(), [&](const doc::Instance& x) { return x.id() == inst; })) continue;
            if (auto s = deleteInstance(inst); !s) return s;
        }
        return okStatus();
    });
}

Result<PreviewId> AssemblyApi::previewDrive(const Json& def, const std::optional<std::string>& editing) {
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (editing && !driveFeature(self().doc(), *editing)) return notFound(*editing);
    Json d = def;
    d["type"] = "drive";
    if (auto s = ThemeHost(s_).checkAssemblyFeature(d); !s) return s.error();
    return ThemeHost(s_).previewFeature(d, editing, {});
}

Result<Json> AssemblyApi::driveInfo(const std::string& id) {
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (!driveFeature(self().doc(), id)) return notFound(id);
    self().currentAssembly();
    const auto v = self().assemblyVirtual();
    if (!v) return Error("API_STATE_UNAVAILABLE");
    const auto it = v->drives.find(id);
    if (it == v->drives.end()) return Error("API_STATE_UNAVAILABLE").with("id", id);
    return it->second.report;
}

Result<std::string> AssemblyApi::createDriveFromShafts(const std::vector<DriveShaft>& wheels, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s.error();
    if (auto s = self().requireAssembly(); !s) return s.error();
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    if (wheels.size() < 2) return invalidDefinition("wheels", "/wheels");
    std::string id;
    if (auto s = Core(s_).runInUndoGroup("undo.createDrive", [&]() -> Status {
            Json d = def;
            d["type"] = "drive";
            d["wheels"] = Json::array();
            for (const auto& w : wheels) {
                std::string ref;
                if (!w.wheel.empty()) {
                    const std::string inst = wheelInstance(w.wheel);
                    auto r = driveWheelOf(inst, {});
                    if (!r) return Error("DRIVE_WHEEL_REF").with("ref", w.wheel);
                    if (auto v = setDriveWheelVariables(inst, w.variables, "undo.createDrive"); !v) return v;
                    ref = w.wheel;
                } else {
                    auto inst = attachLibraryPart(w.package, w.size, {{"axis", w.shaft}});
                    if (!inst) return inst.error();
                    auto r = driveWheelOf(*inst, w.package);
                    if (!r) return r.error();
                    if (auto v = setDriveWheelVariables(*inst, w.variables, "undo.createDrive"); !v) return v;
                    ref = *r;
                }
                d["wheels"].push_back(Json{{"ref", ref}, {"role", w.role}, {"side", w.side}});
            }
            auto r = ThemeHost(s_).addFeature(d, {}, nullptr);
            if (!r) return r.error();
            id = *r;
            return okStatus();
        });
        !s)
        return s.error();
    return id;
}

Status AssemblyApi::updateDriveFromShafts(const std::string& id, const std::vector<DriveShaft>& wheels, const Json& def) {
    if (auto s = self().checkNoDrag(); !s) return s;
    if (auto s = self().requireAssembly(); !s) return s;
    const doc::Feature* f = driveFeature(self().doc(), id);
    if (!f || !f->pattern()) return notFound(id);
    if (!def.is_object()) return invalidDefinition("definition must be an object");
    const Json old = f->pattern()->def().value("wheels", Json::array());
    if (wheels.size() != old.size()) return invalidDefinition("wheels", "/wheels");
    return Core(s_).runInUndoGroup("undo.editDrive", [&]() -> Status {
        Json d = def;
        Json refs = old;
        for (size_t i = 0; i < wheels.size(); ++i) {
            const auto& w = wheels[i];
            const std::string inst = wheelInstance(old[i].value("ref", std::string()));
            if (inst.empty()) return Error("DRIVE_WHEEL_REF").with("ref", old[i].value("ref", std::string()));
            if (!w.package.empty() && !w.size.empty()) {
                const doc::Instance* in = nullptr;
                for (const auto& x : self().doc().active().instances())
                    if (x.id() == inst) in = &x;
                const doc::LibraryPart* lp = self().instanceLibraryPart(inst);
                if (!in || !lp) return Error("DRIVE_WHEEL_REF").with("ref", inst);
                if (lp->package != w.package || doc::libraryInstanceRow(*lp, *in) != w.size) {
                    if (auto r = replaceLibraryPart(inst, w.package, w.size); !r) return r;
                    auto r = driveWheelOf(inst, w.package);
                    if (!r) return r.error();
                    refs[i]["ref"] = *r;
                }
            }
            if (auto v = setDriveWheelVariables(inst, w.variables, "undo.editDrive"); !v) return v;
        }
        if (refs != old) d["wheels"] = refs;
        return updateDrive(id, d);
    });
}

}
