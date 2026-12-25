// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_sheet/sheet.h"
#include "api_sheet/weld_state.h"

#include "api/model_lookup.h"
#include "api/theme_host.h"
#include "drawing_annotate/welding.h"
#include "kernel/kernel_mass.h"
#include "pmi/weld.h"
#include "regen/assembly_model.h"
#include "regen/drawing_extension.h"
#include "regen/part_model.h"

#include <memory>

namespace construe::api {

using namespace sheet_detail;

namespace {

constexpr const char* WELD_BODY_COLOR = "#C62020";

class WeldBodies final : public regen::DrawingModelContributor {
public:
    void contribute(const kernel::Kernel& k, const doc::Document& pd, const regen::PartResult& pr, const regen::LinkMap* links,
                    regen::DrawingModel& m) const override {
        if (!pr.assembly || !pr.final) return;
        const regen::StatePtr vm = withFrameMembers(k, pr.final, *pr.assembly);
        for (const auto& sw : collectShownWelds(pd, *pr.assembly, links)) {
            if (drawing::weldIsSpot(sw.weld) || !pmi::weldJoining(sw.weld).empty()) continue;
            const auto values = drawing::weldValues(sw.doc ? *sw.doc : pd, sw.weld);
            if (values.error) continue;
            const Json* type = pmi::weldTypeInfo(sw.weld.value("standard", std::string()), sw.weld.value("type", std::string()));
            if (!type) continue;
            const auto path = drawing::weldPath(k, *vm, sw.weld);
            if (path.error) continue;
            const auto body = weldBody(k, *vm, path, *type, sw.weld, values);
            if (body.shape.null()) continue;
            m.bodies.push_back({body.shape, {}});
            m.colors.push_back(WELD_BODY_COLOR);
            m.hatches.push_back("");
            m.partKeys.resize(m.bodies.size() - 1);
            m.partKeys.push_back("weld:" + std::to_string(m.bodies.size() - 1));
            std::string host;
            if (const Json* first = firstWeldRef(sw.weld))
                if (const auto r = regen::parseAssemblyRef(*pr.assembly, first->get<std::string>());
                    r.kind == regen::AssemblyRef::Kind::Part && r.entry)
                    host = r.entry->file + "#" + r.entry->element;
            m.weldHosts.resize(m.bodies.size() - 1);
            m.weldHosts.push_back(host);
            m.welds.push_back({m.bodies.size() - 1, sw.weld.value("name", std::string()),
                               pmi::weldLineText(sw.weld, drawing::weldTexts(values)), path.length(), !pmi::weldSeamType(*type)});
        }
    }
};

std::vector<std::pair<const doc::Element*, kernel::MassProperties>> massesOf(Session& s, const regen::AssemblyState& a) {
    const SheetHost h(s);
    std::vector<std::pair<const doc::Element*, kernel::MassProperties>> out;
    const auto v = weldVirtual(h);
    if (!v) return out;
    const auto doc = ThemeHost(s).document();
    for (const auto& sw : shownWelds(h, a)) {
        if (drawing::weldValues(sw.doc ? *sw.doc : *doc, sw.weld).error) continue;
        const auto g = weldGeom(h, v, sw.weld, sw.doc.get());
        if (g->path.error || g->body.shape.null()) continue;
        const doc::Element* host = nullptr;
        if (const Json* first = firstWeldRef(sw.weld))
            if (const auto r = regen::parseAssemblyRef(a, first->get<std::string>()); r.kind == regen::AssemblyRef::Kind::Part)
                host = entryElement(*doc, &h.links(), *r.entry);
        out.emplace_back(host, kernel::mass(h.kernel()).massProperties(g->body.shape));
    }
    return out;
}

struct Registration {
    std::shared_ptr<const WeldBodies> bodies = std::make_shared<const WeldBodies>();
    Registration() {
        WeldHooks hooks;
        hooks.updateWeld = [](Session& s, const std::string& id, const Json& def) { return SheetApi(s).updateWeld(id, def); };
        hooks.weldMasses = massesOf;
        hooks.weldVirtual = [](Session& s) { return weldVirtual(SheetHost(s)); };
        registerWeldHooks(std::move(hooks));
        regen::addDrawingModelContributor(bodies);
    }
    ~Registration() {
        regen::removeDrawingModelContributor(bodies.get());
        unregisterWeldHooks();
    }
};
const Registration registration;

}

}
