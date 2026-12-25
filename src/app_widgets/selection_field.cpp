// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/selection_field.h"
#include "api/core.h"
#include "api_geometry/geometry.h"

#include "app_widgets/captions.h"
#include "app_widgets/messages.h"

#include <algorithm>

namespace construe::app {

std::optional<CsysPart> csysPartOf(const std::string& name) {
    if (name.rfind("csys:", 0) != 0) return std::nullopt;
    const std::string rest = name.substr(5);
    const size_t colon = rest.find(':');
    if (colon == std::string::npos) return CsysPart{rest, {}};
    return CsysPart{rest.substr(0, colon), rest.substr(colon + 1)};
}

std::string csysPartName(const std::string& csys, const std::string& part) { return "csys:" + csys + (part.empty() ? "" : ":" + part); }

std::optional<std::string> paramCurveOf(const std::string& name) {
    if (name.rfind("pcurve:", 0) != 0) return std::nullopt;
    return name.substr(7);
}

std::string paramCurvePickName(const std::string& id) { return "pcurve:" + id; }

std::optional<std::string> paramSurfaceOf(const std::string& name) {
    if (name.rfind("psurf:", 0) != 0) return std::nullopt;
    return name.substr(6);
}

std::string paramSurfacePickName(const std::string& id) { return "psurf:" + id; }

std::optional<std::string> refPointOf(const std::string& name) {
    if (name.rfind("point:", 0) != 0) return std::nullopt;
    return name.substr(6);
}

std::string refPointPickName(const std::string& id) { return "point:" + id; }

Json planeRefOf(const std::string& name) {
    if (const auto c = csysPartOf(name)) return {{"csys", c->csys}, {"plane", c->part.empty() ? std::string("xy") : c->part}};
    return name.rfind("plane:", 0) == 0 ? Json{{"datum", name}} : Json{{"feature", name}};
}

Json lineRefOf(const std::string& name) {
    if (const auto c = csysPartOf(name)) return {{"csys", c->csys}, {"axis", c->part.empty() ? std::string("z") : c->part}};
    return name.rfind("axis:", 0) == 0 ? Json{{"datum", name}} : Json{{"feature", name}};
}

Json pointRefOf(const PickTarget& t) {
    if (const auto c = csysPartOf(t.name)) return {{"csys", c->csys}};
    if (const auto p = refPointOf(t.name)) return {{"feature", *p}};
    return t.kind == PickTarget::Kind::Origin ? Json{{"datum", "origin"}} : Json{{"vertex", t.name}};
}

std::optional<std::string> csysPickName(const Json& ref) {
    if (!ref.is_object() || !ref.contains("csys") || !ref["csys"].is_string()) return std::nullopt;
    const std::string id = ref["csys"];
    if (ref.contains("plane") && ref["plane"].is_string()) return csysPartName(id, ref["plane"]);
    if (ref.contains("axis") && ref["axis"].is_string()) return csysPartName(id, ref["axis"]);
    return csysPartName(id, {});
}

std::string pickRef(const PickTarget& t) {
    switch (t.kind) {
        case PickTarget::Kind::Origin: return csysPartOf(t.name) ? t.name : "origin";
        case PickTarget::Kind::SketchEntity: return t.body + ":" + t.name;
        case PickTarget::Kind::Plane:
        case PickTarget::Kind::Axis:
        case PickTarget::Kind::Face:
        case PickTarget::Kind::Edge:
        case PickTarget::Kind::Vertex: return t.name;
        default: return {};
    }
}

std::optional<PickTarget> pickTargetOf(const std::string& ref) {
    if (ref == "origin") return PickTarget{PickTarget::Kind::Origin, {}, "origin"};
    if (const auto c = csysPartOf(ref)) {
        const auto kind = c->part.empty() ? PickTarget::Kind::Origin : c->part.size() == 2 ? PickTarget::Kind::Plane : PickTarget::Kind::Axis;
        return PickTarget{kind, {}, ref};
    }
    if (ref.rfind("plane:", 0) == 0) return PickTarget{PickTarget::Kind::Plane, {}, ref};
    if (ref.rfind("axis:", 0) == 0) return PickTarget{PickTarget::Kind::Axis, {}, ref};
    if (const size_t colon = ref.find(':'); colon != std::string::npos && ref.find('(') == std::string::npos && ref.find('.') == std::string::npos)
        return PickTarget{PickTarget::Kind::SketchEntity, ref.substr(0, colon), ref.substr(colon + 1)};
    return std::nullopt;
}

QString candidateLabel(const api::Session& s, const api::SelectionCandidate& c, const api::StateRef& state) {
    std::map<std::string, QString> sub;
    for (auto it = c.labelParams.begin(); it != c.labelParams.end(); ++it)
        if (it.value().is_string()) sub[it.key()] = objectCaption(s, it.value().get<std::string>(), CaptionStyle::Candidate, state);
    return text(c.labelKey, sub);
}

void SelectionField::setInput(std::string input) {
    input_ = std::move(input);
    clear();
}

const api::SelectionCandidate* SelectionField::current() const {
    if (!pending_ || result_.candidates.empty()) return nullptr;
    return &result_.candidates[size_t(index_)];
}

void SelectionField::evaluate(const api::StateRef& state, const api::SelectionFilter& filter) {
    auto r = api_geometry::of(*s_).selectionCandidates(input_, picks_, state, filter);
    result_ = r ? *r : api::SelectionResult{};
    if (!r) result_.status = "invalid";
}

SelectionField::Outcome SelectionField::click(const std::string& ref, const api::StateRef& state, const api::SelectionFilter& filter) {
    if (ref.empty()) return Outcome::Rejected;
    state_ = state;
    filter_ = filter;
    hint_.clear();
    index_ = 0;
    pending_ = false;
    Outcome removed = Outcome::Rejected;
    if (auto it = std::find(picks_.begin(), picks_.end(), ref); it != picks_.end()) {
        picks_.erase(it);
        if (picks_.empty()) {
            clear();
            return Outcome::Removed;
        }
        evaluate(state, filter);
        removed = Outcome::Removed;
    } else {
        const auto prev = picks_;
        const auto prevResult = result_;
        bool taken = false;
        if (picks_.size() < api::SEL_MAX_PICKS) {
            picks_.push_back(ref);
            evaluate(state, filter);
            taken = result_.status == "candidates" || result_.status == "prefix";
        }
        if (!taken) {
            const std::vector<std::string> grownNeed = result_.need;
            picks_ = {ref};
            evaluate(state, filter);
            taken = result_.status == "candidates" || result_.status == "prefix";
            if (!taken) {
                const auto& need = !result_.need.empty() ? result_.need : grownNeed;
                hint_ = need.empty() ? text("ui.sel.need." + input_) : text(need.front());
                picks_ = prev;
                result_ = prevResult;
                return Outcome::Rejected;
            }
        }
    }
    if (result_.status == "prefix") {
        hint_ = result_.need.empty() ? QString() : text(result_.need.front());
        return removed == Outcome::Removed ? removed : Outcome::Prefix;
    }
    if (result_.candidates.size() == 1 && result_.candidates[0].direct && !result_.candidates[0].confirm && !alwaysConfirm_) {
        pending_ = true;
        acceptCurrent();
        return removed == Outcome::Removed ? removed : Outcome::Accepted;
    }
    pending_ = true;
    return removed == Outcome::Removed ? removed : Outcome::Pending;
}

std::optional<api::SelectionCandidate> SelectionField::probe(const std::string& ref, const api::StateRef& state) const {
    if (ref.empty() || std::find(picks_.begin(), picks_.end(), ref) != picks_.end()) return std::nullopt;
    auto first = [&](const std::vector<std::string>& picks) -> std::optional<api::SelectionCandidate> {
        auto r = api_geometry::of(*s_).selectionCandidates(input_, picks, state, filter_);
        if (!r || r->candidates.empty()) return std::nullopt;
        return r->candidates.front();
    };
    if (picks_.size() < api::SEL_MAX_PICKS) {
        std::vector<std::string> grown = picks_;
        grown.push_back(ref);
        auto r = api_geometry::of(*s_).selectionCandidates(input_, grown, state, filter_);
        if (r && (r->status == "candidates" || r->status == "prefix"))
            return r->candidates.empty() ? std::nullopt : std::optional(r->candidates.front());
    }
    return first({ref});
}

void SelectionField::acceptCurrent() {
    const auto* c = current();
    if (!c) return;
    value_ = c->value;
    aux_ = c->aux;
    valuePreview_ = c->preview;
    label_ = candidateLabel(*s_, *c, state_);
    pending_ = false;
}

void SelectionField::confirm() {
    if (!pending_) return;
    acceptCurrent();
    picks_.clear();
    result_ = {};
}

void SelectionField::nextVariant(int step) {
    if (!pending_ || result_.candidates.empty()) return;
    const int n = int(result_.candidates.size());
    index_ = ((index_ + step) % n + n) % n;
}

void SelectionField::reset() {
    picks_.clear();
    result_ = {};
    pending_ = false;
    index_ = 0;
    hint_.clear();
}

void SelectionField::clear() {
    reset();
    value_.reset();
    aux_.clear();
    label_.clear();
    valuePreview_.reset();
}

void SelectionField::setValue(const Json& value, const QString& label) {
    clear();
    value_ = value;
    label_ = label;
}

}
