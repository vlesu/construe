// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api/core.h"

#include "api_sketch/sketch_ops.h"
#include "app_widgets/expr_input.h"
#include "app_sketch/sketch_tool_traits.h"
#include "app_widgets/messages.h"
#include "base_geom/geom2.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"

#include <cmath>
#include <numbers>

namespace construe::app {

namespace {
constexpr double STAR_INNER_RATIO = 0.5;
constexpr double SLOT_DEFAULT_WIDTH_RATIO = 0.4;
}

void SketchEditor::setStarRays(int n) {
    starRays_ = std::clamp(n, 3, 40);
    view_.update();
    emit statusChanged();
}

bool SketchEditor::createPrimitive(const char* undoKey, const std::string& type, const Json& params,
                                   const std::vector<std::pair<std::string, Snap>>& snaps) {
    auto& s = session_;
    if (capturing_) {
        const auto* d = data();
        if (!d) return false;
        auto gi = api::sketchops::groupItems(*d, type, {}, params, api_variables::of(s).units(), api_variables::of(s).variableValues().env());
        if (!gi) return false;
        std::map<std::string, std::string> byRole;
        Json items = api::sketchops::groupAddItems(*gi, &byRole);
        for (const auto& [role, snap] : snaps)
            if (byRole.count(role)) snapConstraint(items, byRole.at(role), snap);
        return commitItems(items, undoKey);
    }
    api::core(s).beginGroup(undoKey);
    auto g = api_sketch::of(s).sketchGroupCreate(type, {}, params);
    bool ok = g.ok();
    if (!ok) emit commandFailed(g.error());
    if (ok) {
        lastDrawn_.clear();
        Json kinds = Json::array();
        if (const auto* d = data())
            if (const auto* grp = d->findGroup(*g))
                for (const auto& m : grp->members)
                    if (const auto* e = d->findEntity(m.id)) {
                        lastDrawn_.insert(e->id);
                        if (drawConstruction_ && e->type != sketch::EntityType::Point && !e->construction)
                            kinds.push_back({{"id", e->id}, {"construction", true}});
                    }
        if (!kinds.empty())
            if (auto r = api_sketch::of(s).sketchUpdate(kinds); !r) emit commandFailed(r.error());
        Json items = Json::array();
        if (const auto* d = data())
            if (const auto* grp = d->findGroup(*g))
                for (const auto& [role, snap] : snaps)
                    if (const auto* m = grp->member(role)) snapConstraint(items, m->id, snap);
        int next = 1;
        std::vector<std::string> autoTemp;
        for (const auto& it : items)
            if (it.contains("id")) next = std::max(next, std::stoi(it["id"].get<std::string>().substr(1)) + 1);
        for (auto& it : items)
            if (!it.contains("id")) it["id"] = "t" + std::to_string(next++), autoTemp.push_back(it["id"]);
        if (!items.empty()) {
            auto r = api_sketch::of(s).sketchAdd(items);
            if (!r) {
                emit commandFailed(r.error());
            } else {
                std::vector<std::string> autoIds;
                for (const auto& t : autoTemp)
                    if (auto it = r->find(t); it != r->end()) autoIds.push_back(it->second);
                for (int guard = 0; guard < 64 && !autoIds.empty(); ++guard) {
                    const auto victim = api_sketch::of(s).sketchYieldAuto(autoIds);
                    if (!victim || victim->empty()) break;
                    std::erase(autoIds, *victim);
                }
            }
        }
    }
    api::core(s).endGroup();
    refresh();
    return ok;
}

void SketchEditor::clickPolygon(const QPointF& sp, bool suppress) {
    const Snap sn = snapAt(sp, suppress);
    if (clicks_.empty()) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        return;
    }
    const Point2 c = clicks_[0];
    if ((toScreen(sn.at) - toScreen(c)).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    const Point2 v = sn.at - c;
    const Json params = {{"sides", polygonSides_}, {"inscribed", polygonInscribed_}, {"x", c.x()}, {"y", c.y()},
                              {"size", v.norm()}, {"angle", std::atan2(v.y(), v.x())}};
    std::vector<std::pair<std::string, Snap>> snaps = {{"center", clickSnaps_[0]}};
    if (polygonInscribed_) snaps.push_back({"side0/p1", sn});
    createPrimitive("undo.group.polygon", "polygon", params, snaps);
    resetToolState();
}

void SketchEditor::clickStar(const QPointF& sp, bool suppress) {
    const Snap sn = snapAt(sp, suppress);
    if (clicks_.empty()) {
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        return;
    }
    const Point2 c = clicks_[0];
    if ((toScreen(sn.at) - toScreen(c)).manhattanLength() < MIN_ELEMENT_PX) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    const Point2 v = sn.at - c;
    const double d1 = 2 * v.norm();
    const Json params = {{"rays", starRays_}, {"d1", drawSize_.empty() ? lengthText(d1) : drawSize_}, {"d2", lengthText(d1 * STAR_INNER_RATIO)},
                              {"x", c.x()}, {"y", c.y()}, {"angle", std::atan2(v.y(), v.x())}};
    createPrimitive("undo.group.star", "star", params, {{"center", clickSnaps_[0]}});
    resetToolState();
}

void SketchEditor::setSlotTool(SlotMode m) {
    slotMode_ = m;
    setTool(Tool::Slot);
}

std::optional<Json> SketchEditor::slotParams(const Point2& cur, std::optional<double> typedWidth) const {
    const size_t n = clicks_.size();
    if (n == 0) return std::nullopt;
    auto small = [&](const Point2& p, const Point2& q) { return (toScreen(p) - toScreen(q)).manhattanLength() < MIN_ELEMENT_PX; };
    if (slotMode_ != SlotMode::Arc) {
        const Point2 p0 = clicks_[0], p1 = n >= 2 ? clicks_[1] : cur;
        if (small(p0, p1)) return std::nullopt;
        const bool fromCenter = slotMode_ == SlotMode::Center;
        const Point2 mid = fromCenter ? p0 : Point2((p0 + p1) / 2);
        const Point2 dir = (p1 - p0).normalized();
        const double length = (fromCenter ? 2.0 : 1.0) * (p1 - p0).norm();
        double width = SLOT_DEFAULT_WIDTH_RATIO * length;
        if (n >= 2) {
            const Point2 v = cur - mid;
            width = typedWidth ? *typedWidth : 2 * std::abs(dir.x() * v.y() - dir.y() * v.x());
        }
        if (!(width > 0)) return std::nullopt;
        return Json{{"shape", "straight"}, {"width", lengthText(width)}, {"length", lengthText(length)},
                         {"x", mid.x()}, {"y", mid.y()}, {"angle", std::atan2(dir.y(), dir.x())}};
    }
    if (n < 2) return std::nullopt;
    const Point2 c = clicks_[0], s0 = clicks_[1], e = n >= 3 ? clicks_[2] : cur;
    if (small(c, s0) || small(c, e)) return std::nullopt;
    const double R = (s0 - c).norm(), a0 = std::atan2(s0.y() - c.y(), s0.x() - c.x());
    double phi = std::atan2(e.y() - c.y(), e.x() - c.x()) - a0;
    while (phi <= 0) phi += 2 * std::numbers::pi;
    while (phi > 2 * std::numbers::pi) phi -= 2 * std::numbers::pi;
    const double length = R * phi;
    double width = std::min(SLOT_DEFAULT_WIDTH_RATIO * length, R);
    if (n >= 3) width = typedWidth ? *typedWidth : 2 * std::abs((cur - c).norm() - R);
    if (!(width > 0)) return std::nullopt;
    return Json{{"shape", "arc"}, {"width", lengthText(width)}, {"length", lengthText(length)},
                     {"x", c.x()}, {"y", c.y()}, {"angle", a0}, {"radius", R}};
}

void SketchEditor::clickSlot(const QPointF& sp, bool suppress) {
    const Snap sn = snapAt(sp, suppress);
    const size_t need = slotMode_ == SlotMode::Arc ? 3 : 2;
    if (clicks_.size() < need) {
        if (!clicks_.empty() && (toScreen(sn.at) - toScreen(clicks_[0])).manhattanLength() < MIN_ELEMENT_PX) {
            emit hint(text("ui.status.tooSmall"));
            return;
        }
        clicks_.push_back(sn.at);
        clickSnaps_.push_back(sn);
        return;
    }
    auto params = slotParams(sn.at);
    if (!params) {
        emit hint(text("ui.status.tooSmall"));
        return;
    }
    if (!drawSize_.empty() && slotMode_ != SlotMode::Arc) (*params)["length"] = drawSize_;
    const char* r0 = slotMode_ == SlotMode::Centers ? "axis/p1" : "center";
    const char* r1 = slotMode_ == SlotMode::Arc ? "axis/s" : "axis/p2";
    createPrimitive("undo.group.slot", "slot", *params, {{r0, clickSnaps_[0]}, {r1, clickSnaps_[1]}});
    resetToolState();
}

bool SketchEditor::applySlotInput(const QString& typed) {
    const std::string t = normalizeExprInput(typed);
    auto q = api_variables::of(session_).checkExpression(t, expr::LENGTH);
    if (!q || !(q->value > 0)) {
        emit hint(q ? text("ui.status.tooSmall") : errorText(q.error()));
        return false;
    }
    const bool arc = slotMode_ == SlotMode::Arc;
    if (clicks_.size() == 1) {
        const Point2 a = clicks_[0];
        const auto cur = toLocal(cursor_);
        Point2 dir = cur ? Point2(*cur - a) : Point2(1, 0);
        if (geom2::isZeroVec(dir)) dir = Point2(1, 0);
        const double d = slotMode_ == SlotMode::Center ? q->value / 2 : q->value;
        clicks_.push_back(a + dir.normalized() * d);
        clickSnaps_.push_back(Snap{});
        if (!arc) drawSize_ = t;
        view_.update();
        return true;
    }
    const auto cur = toLocal(cursor_);
    auto params = slotParams(cur ? *cur : clicks_.back(), q->value);
    if (!params) {
        emit hint(text("ui.status.tooSmall"));
        return false;
    }
    (*params)["width"] = t;
    if (!drawSize_.empty() && !arc) (*params)["length"] = drawSize_;
    const char* r0 = slotMode_ == SlotMode::Centers ? "axis/p1" : "center";
    const char* r1 = arc ? "axis/s" : "axis/p2";
    createPrimitive("undo.group.slot", "slot", *params, {{r0, clickSnaps_[0]}, {r1, clickSnaps_[1]}});
    resetToolState();
    return true;
}

bool SketchEditor::sizeInputStep() const {
    if (!sketchToolTraits(tool_).sizeInput) return false;
    if (tool_ == Tool::Slot)
        return slotMode_ == SlotMode::Arc ? clicks_.size() == 1 || clicks_.size() == 3 : clicks_.size() == 1 || clicks_.size() == 2;
    return clicks_.size() == 1;
}

bool SketchEditor::openPrimitiveBox(const std::string& memberId, const QPointF& at) {
    const auto* d = data();
    const auto* g = d ? d->groupOfMember(memberId) : nullptr;
    if (!g || (g->type != "polygon" && g->type != "star" && g->type != "slot")) return false;
    PrimitiveBoxValues v;
    v.star = g->type == "star";
    v.slot = g->type == "slot";
    auto num = [&](const char* k, double def) {
        const auto it = g->params.find(k);
        return it == g->params.end() ? def : it->second.number;
    };
    auto txt = [&](const char* k) {
        const auto it = g->params.find(k);
        return it == g->params.end() ? QString() : QString::fromStdString(it->second.text);
    };
    v.count = int(num(v.star ? "rays" : "sides", 6));
    if (const auto it = g->params.find("inscribed"); it != g->params.end()) v.inscribed = it->second.flag;
    v.d1 = v.slot ? txt("width") : txt("d1"), v.d2 = v.slot ? txt("length") : txt("d2");
    setTool(Tool::Select);
    primitiveEditing_ = g->id;
    primitiveBox_->open(at.toPoint(), v);
    return true;
}

void SketchEditor::primitiveAccepted() {
    const auto* d = data();
    const auto* g = d ? d->findGroup(primitiveEditing_) : nullptr;
    if (!g) {
        primitiveClosed();
        return;
    }
    const PrimitiveBoxValues v = primitiveBox_->values();
    Json params = Json::object();
    for (const auto& [k, p] : g->params) {
        if (p.kind == sketch::GroupParam::Kind::Number) params[k] = p.number;
        else if (p.kind == sketch::GroupParam::Kind::Flag) params[k] = p.flag;
        else params[k] = p.text;
    }
    if (v.slot) {
        params["width"] = v.d1.toStdString();
        params["length"] = v.d2.toStdString();
    } else if (v.star) {
        params["rays"] = v.count;
        params["d1"] = v.d1.toStdString();
        params["d2"] = v.d2.toStdString();
    } else {
        params["sides"] = v.count;
        params["inscribed"] = v.inscribed;
    }
    auto& s = session_;
    api::core(s).beginGroup("undo.group.primitive");
    auto st = api_sketch::of(s).sketchGroupUpdate(primitiveEditing_, {}, params);
    api::core(s).endGroup();
    if (!st) {
        if (const auto* n = st.error().stringParam("name")) primitiveBox_->markError(*n);
        emit commandFailed(st.error());
        return;
    }
    primitiveClosed();
    refresh();
}

void SketchEditor::primitiveClosed() {
    primitiveBox_->widget()->hide();
    primitiveEditing_.clear();
    view_.setFocus();
}

}
