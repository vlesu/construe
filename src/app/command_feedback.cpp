// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/command_feedback.h"

#include "api/core.h"
#include "api_features/features.h"
#include "app_widgets/messages.h"
#include "app/part_tool.h"
#include "doc/model.h"
#include "sketch/data.h"

#include <algorithm>
#include <cctype>

namespace construe::app {

namespace {

bool ownBase(const std::string& base, const std::string& id) {
    const std::string key = id + ".";
    for (size_t p = base.find(key); p != std::string::npos; p = base.find(key, p + 1))
        if (p == 0 || !std::isalnum(static_cast<unsigned char>(base[p - 1]))) return true;
    return false;
}

PlaceLines toLines(const std::vector<std::vector<Point3>>& in) {
    PlaceLines out;
    out.reserve(in.size());
    for (const auto& l : in) {
        std::vector<QVector3D> q;
        q.reserve(l.size());
        for (const auto& p : l) q.emplace_back(float(p.x()), float(p.y()), float(p.z()));
        out.push_back(std::move(q));
    }
    return out;
}

}

ToastKind commandErrorKind(const Error& e) {
    if (e.code == "API_CANCELLED" || isSilentErrorCode(e.code)) return ToastKind::Info;
    return e.code == "DRAWING_BALLOON_ROW_TAKEN" ? ToastKind::Warning : ToastKind::Error;
}

QString commandErrorTitle(const api::Session& s, const std::string& openSketch, const Error& e) {
    if (openSketch.empty()) return {};
    const auto d = api::core(s).document().document;
    if (!d) return {};
    const auto f = d->active().find(openSketch);
    if (!f) return {};
    const QString sketch = QString::fromStdString(f->name());
    const auto* sk = f->sketchData();
    std::string id;
    if (const auto* p = e.stringParam("id")) id = *p;
    else if (auto it = e.params.find("ids"); it != e.params.end())
        if (const auto* l = std::get_if<std::vector<std::string>>(&it->second); l && !l->empty()) id = l->front();
    if (sk && !id.empty() && (sk->findEntity(id) || sk->findConstraint(id))) return sketch + " · " + objectName(d.get(), id);
    return sketch;
}

std::vector<std::string> errorObjectIds(const Error& e) {
    std::vector<std::string> out;
    auto add = [&](const std::string& v) {
        if (!v.empty() && std::find(out.begin(), out.end(), v) == out.end()) out.push_back(v);
    };
    if (const auto* p = e.stringParam("id")) add(*p);
    if (auto it = e.params.find("ids"); it != e.params.end())
        if (const auto* l = std::get_if<std::vector<std::string>>(&it->second))
            for (const auto& v : *l) add(v);
    if (const auto* p = e.stringParam("feature")) add(*p);
    return out;
}

PlaceLines featureObjectLines(const api::Session& s, const std::string& featureId) {
    const auto d = api::core(s).document().document;
    if (!d || featureId.empty()) return {};
    const auto f = d->active().find(featureId);
    if (!f || f->suppressed()) return {};
    if (f->sketchData()) return sketchWorldPolylines(s, featureId);
    const auto pr = api::core(s).regenResult();
    if (!pr || !pr->final) return {};
    std::vector<std::string> faces;
    for (const auto& fc : pr->final->names.faces)
        if (ownBase(fc.base, featureId)) faces.push_back(fc.full);
    if (faces.empty()) return {};
    return toLines(api_features::of(s).errorPlace(Error("CLIENT_OBJECT_PLACE").with("ids", faces), api::ErrorPlace{}));
}

PlaceLines commandErrorPlace(const api::Session& s, const Error& e, const std::string& openSketch) {
    if (e.code.empty()) return {};
    api::ErrorPlace ctx;
    if (!openSketch.empty()) ctx = api_features::of(s).errorPlaceOf(openSketch);
    PlaceLines out = toLines(api_features::of(s).errorPlace(e, ctx));
    for (const auto& id : errorObjectIds(e))
        for (auto& l : featureObjectLines(s, id)) out.push_back(std::move(l));
    return out;
}

CommandNotice CommandFeedback::failNotice(const Error& e, const FailDetails& d) const {
    const api::Session& s = h_.session();
    const std::string sketch = h_.openSketch ? h_.openSketch() : std::string();
    const auto held = api::core(s).document().document;
    CommandNotice n;
    n.text = !d.text.isEmpty() ? d.text : errorText(e, d.names ? d.names : held.get(), d.file);
    n.kind = commandErrorKind(e);
    n.title = !d.title.isEmpty() ? d.title : commandErrorTitle(s, sketch, e);
    n.place = commandErrorPlace(s, e, sketch);
    return n;
}

CommandNotice CommandFeedback::doneNotice(const QString& text) const {
    CommandNotice n;
    n.text = text;
    n.kind = ToastKind::Info;
    auto undo = h_.undo;
    n.actions.push_back({app::text("action.undo"), [undo] { if (undo) undo(); }});
    return n;
}

CommandNotice CommandFeedback::doneNotice(const QString& text, std::function<void()> undo) const {
    CommandNotice n = doneNotice(text);
    n.actions.front().run = [undo = std::move(undo)] { if (undo) undo(); };
    return n;
}

}
