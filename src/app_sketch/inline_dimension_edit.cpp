// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/inline_dimension_edit.h"
#include "api_sketch/sketch.h"
#include "api_variables/variables.h"
#include "api_annotations/annotations.h"
#include "api/core.h"

#include "api_sketch/sketch_ops.h"
#include "app_widgets/messages.h"
#include "pmi/pmi.h"
#include "doc/model.h"

namespace construe::app {

InlineDimensionEdit::InlineDimensionEdit(api::Session& session, QWidget& host, QObject* parent)
    : QObject(parent),
      session_(session),
      edit_(app_widgets::createInPlaceValueEdit(session, host, {{}, [this](const Entry& e) { commit(e); }, {}}, this)) {
    edit_->onHint(this, [this](const QString& t) { emit hint(t); });
    edit_->onCommandFailed(this, [this](const Error& e, const QString& t) { emit commandFailed(e, t); });
}

void InlineDimensionEdit::open(const std::string& cid, const std::string& original, bool angle, const QRectF& under,
                               const std::optional<std::array<double, 2>>& weakLabel) {
    finish(false);
    weak_ = sketch::isWeakId(cid);
    weakLabel_ = weakLabel;
    constraint_ = cid;
    original_ = original;
    angle_ = angle;
    offsetGroup_.clear();
    QString shownOverride;
    {
        const auto docPtr = api::core(session_).document().document;
        const auto ctx = api::core(session_).editContext().sketch;
        const auto f = ctx && !weak_ ? docPtr->active().find(*ctx) : nullptr;
        const auto* g = f && f->sketchData() ? f->sketchData()->groupOfMember(cid) : nullptr;
        if (g && g->type == "offset")
            if (const auto it = g->params.find("distance"); it != g->params.end()) {
                offsetGroup_ = g->id;
                original_ = it->second.text;
                shownOverride = displayExpr(original_, docPtr->lengthUnit());
            }
    }
    {
        const auto docPtr = api::core(session_).document().document;
        std::string shown = original_;
        if (auto q = api_variables::of(session_).checkExpression(original_, angle ? expr::ANGLE : expr::LENGTH); q && q->value < 0) {
            const QString t = QString::fromStdString(original_).trimmed();
            shown = (t.startsWith('-') ? t.mid(1).trimmed() : "-(" + t + ")").toStdString();
        }
        shownText_ = offsetGroup_.empty() ? displayExpr(shown, angle ? docPtr->angleUnit() : docPtr->lengthUnit()) : shownOverride;
    }
    name_.reset();
    edit_->allowName(!weak_ && offsetGroup_.empty());
    if (!weak_ && offsetGroup_.empty()) {
        const auto docPtr = api::core(session_).document().document;
        const auto ctx = api::core(session_).editContext().sketch;
        const auto f = ctx ? docPtr->active().find(*ctx) : nullptr;
        const auto* c = f && f->sketchData() ? f->sketchData()->findConstraint(cid) : nullptr;
        if (c && c->name) {
            name_ = c->name;
            shownText_ = QString::fromStdString(*c->name) + " = " + shownText_;
        }
    }
    edit_->openValue("dimensionField", shownText_, angle, under);
    tolExisting_.reset();
    sketch_.clear();
    if (!weak_ && offsetGroup_.empty()) {
        const auto docPtr = api::core(session_).document().document;
        const auto ctx = api::core(session_).editContext().sketch;
        const auto f = ctx ? docPtr->active().find(*ctx) : nullptr;
        const auto* c = f && f->sketchData() ? f->sketchData()->findConstraint(cid) : nullptr;
        if (c && pmi::toleranceDimension(c->type)) {
            sketch_ = *ctx;
            QString shownTol;
            for (const auto& a : docPtr->active().annotations())
                if (a.value("type", std::string()) == "fit" && a.contains("dimension") && a["dimension"].value("sketch", std::string()) == sketch_ &&
                    a["dimension"].value("constraint", std::string()) == cid) {
                    tolExisting_ = a["id"].get<std::string>();
                    shownTol = app_widgets::ToleranceField::record(a, api_annotations::Annotations::angularDimension(c->type));
                }
            edit_->openTolerance(shownTol, pmi::sizeDimension(c->type), api_annotations::Annotations::angularDimension(c->type));
        }
    }
}

void InlineDimensionEdit::commit(const Entry& in) {
    const std::string& value = in.value;
    if (weak_ && !value.empty()) {
        std::optional<Point2> label;
        if (weakLabel_) label = Point2((*weakLabel_)[0], (*weakLabel_)[1]);
        const bool same = in.text == shownText_;
        auto r = api_sketch::of(session_).sketchStrengthen(constraint_, same ? std::nullopt : std::optional<std::string>(value), label);
        if (!r) emit commandFailed(r.error());
        emit applied();
        return;
    }
    const bool valueChanged = !value.empty() && in.text != shownText_;
    const bool nameChanged = offsetGroup_.empty() && !value.empty() && in.name != name_;
    if (!valueChanged && !in.toleranceChanged && !nameChanged) return;
    api::core(session_).beginGroup(offsetGroup_.empty() ? "undo.group.dimensionValue" : "undo.group.offset");
    if (nameChanged) {
        auto r = api_sketch::of(session_).sketchUpdate(Json::array(
            {{{"id", constraint_}, {"name", in.name ? Json(*in.name) : Json(nullptr)}}}));
        if (!r) emit commandFailed(r.error());
    }
    if (valueChanged) applyValue(value, in.entered);
    if (in.toleranceChanged) {
        Status r = okStatus();
        if (!in.tolerance) {
            if (tolExisting_) r = api_annotations::of(session_).deleteAnnotation(*tolExisting_);
        } else {
            Json def = {{"type", "fit"}, {"dimension", {{"sketch", sketch_}, {"constraint", constraint_}}}};
            for (auto it = in.tolerance->begin(); it != in.tolerance->end(); ++it) def[it.key()] = it.value();
            if (tolExisting_) r = api_annotations::of(session_).updateAnnotation(*tolExisting_, def);
            else if (auto a = api_annotations::of(session_).addAnnotation(def); !a) r = a.error();
        }
        if (!r) emit commandFailed(r.error());
    }
    api::core(session_).endGroup();
    emit applied();
}

void InlineDimensionEdit::applyValue(const std::string& value, double entered) {
    if (!offsetGroup_.empty()) {
        const auto docPtr = api::core(session_).document().document;
        const auto ctx = api::core(session_).editContext().sketch;
        const auto f = ctx ? docPtr->active().find(*ctx) : nullptr;
        const auto* g = f && f->sketchData() ? f->sketchData()->findGroup(offsetGroup_) : nullptr;
        if (g) {
            const std::vector<std::string> sources = g->sources;
            api::core(session_).beginGroup("undo.group.offset");
            auto r = api_sketch::of(session_).sketchGroupUpdate(offsetGroup_, sources, Json{{"distance", value}});
            api::core(session_).endGroup();
            if (!r) emit commandFailed(r.error(), r.error().code == "API_INVALID_ARGUMENT" ? text("ui.offset.impossible") : QString());
        }
        return;
    }
    Json changes = Json::array({{{"id", constraint_}, {"value", value}}});
    {
        const auto docPtr = api::core(session_).document().document;
        const auto ctx = api::core(session_).editContext().sketch;
        const auto f = ctx ? docPtr->active().find(*ctx) : nullptr;
        const auto* c = f && f->sketchData() ? f->sketchData()->findConstraint(constraint_) : nullptr;
        if (c) {
            double current = 1;
            if (auto q = api_variables::of(session_).checkExpression(original_, angle_ ? expr::ANGLE : expr::LENGTH)) current = q->value;
            changes = api::sketchops::dimensionValueChanges(*c, current, value, entered);
        }
    }
    auto r = api_sketch::of(session_).sketchUpdate(changes);
    if (!r) emit commandFailed(r.error());
}

}
