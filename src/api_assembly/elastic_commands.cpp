// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_assembly/assembly_state.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "elastic/elastic.h"
#include "regen/assembly_model.h"
#include "regen/elastic_part.h"
#include "regen/part_model.h"

#include <string>
#include <variant>

namespace construe::api_assembly {

namespace {

Json errorJson(const Error& e) {
    Json params = Json::object();
    for (const auto& [k, v] : e.params) {
        if (const auto* s = std::get_if<std::string>(&v)) params[k] = *s;
        else if (const auto* x = std::get_if<double>(&v)) params[k] = *x;
        else if (const auto* l = std::get_if<std::vector<std::string>>(&v)) params[k] = *l;
    }
    return {{"code", e.code}, {"params", params}};
}

}

Status AssemblyState::setInstanceFlex(const std::string& id, const Json& flex) {
    ThemeHost h(*s_);
    if (auto s = h.checkNoDrag(); !s) return s;
    const doc::Document d = *h.document();
    if (!d.active().isAssembly()) return notAssembly(d.active().id());
    int index = -1;
    for (size_t i = 0; i < d.active().instances().size(); ++i)
        if (d.active().instances()[i].id() == id) index = int(i);
    if (index < 0) return notFound(id);
    if (!flex.is_null() && !flex.is_object()) return Error("API_INVALID_ARGUMENT").with("name", std::string("flex"));
    Json tree = doc::documentToJsonValue(d);
    Json& in = tree["elements"][size_t(d.activeIndex())]["instances"][size_t(index)];
    if (flex.is_null()) in.erase("flex");
    else in["flex"] = flex;
    auto nd = doc::readDocumentJson(tree);
    if (!nd) {
        if (nd.error().code != "DOC_SCHEMA") return nd.error();
        Error e("API_INVALID_DEFINITION");
        e.params = nd.error().params;
        e.path = nd.error().path;
        return e;
    }
    CommitOptions o;
    o.subject = id;
    return h.commit(std::move(*nd), "undo.setInstanceFlex", o);
}

Result<Json> AssemblyState::elasticElements() const {
    ThemeHost h(*s_);
    const auto d = h.document();
    if (!d->active().isAssembly()) return notAssembly(d->active().id());
    Json rows = Json::array();
    const auto r = h.result();
    if (!r || !r->assembly) return rows;
    for (const auto& e : r->assembly->instances) {
        if (e.suppressed || !e.state || !e.state->elastic) continue;
        const regen::ElasticEntry& el = *e.state->elastic;
        Json row = {{"path", e.path}, {"instance", e.instance}, {"name", e.name}, {"kind", elastic::kindName(el.params.kind)},
                    {"state", el.state}};
        if (e.depth == 0) {
            for (const auto& in : d->active().instances())
                if (in.id() == e.instance && in.flex()) row["flex"] = *in.flex();
        }
        if (el.value) row["value"] = *el.value;
        if (el.current) {
            row["deformation"] = el.current->deformation;
            row["force"] = el.current->force;
            row["stiffness"] = el.current->stiffness;
            row["stress"] = el.current->stress;
            row["free"] = el.current->free;
            row["beyond"] = el.current->beyond;
        }
        if (el.spring) {
            row["freeValue"] = el.spring->free;
            row["limit"] = el.spring->limitValue;
            row["c"] = el.spring->c;
            if (el.value) row["margin"] = elastic::deformationOf(el.params, *el.spring, el.spring->limitValue) -
                                          elastic::deformationOf(el.params, *el.spring, *el.value);
        }
        Json messages = Json::array();
        if (e.error) messages.push_back(errorJson(*e.error));
        if (e.warning) messages.push_back(errorJson(*e.warning));
        for (const auto& m : el.messages) messages.push_back(errorJson(m.e));
        row["messages"] = messages;
        rows.push_back(row);
    }
    return rows;
}

}
