// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/sketch_core.h"

#include "api/errors.h"
#include "api/feature_commands.h"
#include "doc/document_io.h"
#include "doc/model.h"

#include <algorithm>

namespace construe::api::sketchcore {

Result<doc::Document> withSketch(const doc::Document& base, const std::string& featureId, const sketch::SketchData& s) {
    doc::FeaturePtr f = base.active().find(featureId);
    doc::Feature nf = *f;
    sketch::SketchData sd = s;
    sd.projections.clear();
    std::erase_if(sd.weakAnchors, [&](const std::string& id) {
        const sketch::Entity* e = sd.findEntity(id);
        return !e || e->type != sketch::EntityType::Point;
    });
    std::erase_if(sd.weakChains, [&](const std::string& id) {
        const sketch::Entity* e = sd.findEntity(id);
        return !e || e->type != sketch::EntityType::Point;
    });
    nf.data() = std::move(sd);
    doc::Document nd = replaceFeature(base, nf);
    if (auto v = doc::validate(nd); !v) {
        const std::string* detail = v.error().stringParam("detail");
        const std::string* rid = v.error().stringParam("id");
        return invalidItems(rid ? *rid : "", v.error().code + (detail ? ": " + *detail : std::string()));
    }
    return nd;
}

void addWeakBaseEntities(sketch::SketchData& d, const SketchState& st) {
    for (const auto& [id, src] : st.weakBases) {
        if (d.findEntity(id)) continue;
        sketch::Entity e;
        e.id = id;
        e.type = sketch::EntityType::Projected;
        e.source = src;
        e.construction = true;
        if (const auto p = st.projections.find(id); p != st.projections.end()) {
            d.projections[id] = p->second;
        } else {
            sketch::Projection g;
            g.px = st.result.state.points.at(id).x(), g.py = st.result.state.points.at(id).y();
            d.projections[id] = g;
        }
        d.entities.push_back(std::move(e));
    }
}

}
