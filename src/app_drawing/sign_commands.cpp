// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/sign_commands.h"

#include "doc/model.h"

namespace construe::app {

SignPick signPick(const std::string& kind) {
    if (kind == "edgeMark" || kind == "centerHole") return SignPick::Face;
    if (kind == "massCenter") return SignPick::View;
    return SignPick::None;
}

std::optional<Json> signMarkDef(const std::string& kind, const std::string& view, const std::string& face) {
    const SignPick p = signPick(kind);
    if (p == SignPick::None || view.empty() || (p == SignPick::Face && face.empty())) return std::nullopt;
    Json def{{"kind", kind}, {"view", view}};
    if (p == SignPick::Face) def["source"] = face;
    return def;
}

Json signTextPatch(const std::string& text) {
    const auto b = text.find_first_not_of(" \t\n\r");
    if (b == std::string::npos) return Json{{"text", nullptr}};
    const auto e = text.find_last_not_of(" \t\n\r");
    return Json{{"text", text.substr(b, e - b + 1)}};
}

Json signForbiddenPatch(bool on) { return on ? Json{{"forbidden", true}, {"text", nullptr}} : Json{{"forbidden", nullptr}}; }

bool signHasText(const std::string& kind) { return kind == "edgeMark" || kind == "centerHole"; }

bool signHasForbidden(const std::string& kind) { return kind == "centerHole"; }

bool posLabelOffered(const doc::Document& d, const doc::DrawingView& v) {
    if (v.kind() != "base" || !v.refFile().empty() || v.flat()) return false;
    const int ei = d.elementIndex(v.refElement());
    return ei >= 0 && d.elements()[size_t(ei)].kind() == "part";
}

Json posLabelPatch(bool on) { return on ? Json{{"posLabel", true}} : Json{{"posLabel", nullptr}}; }

}
