// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/app_model.h"
#include "app_drawing/sheet_output.h"
#include "app_widgets/ui_clock.h"

#include "app_widgets/messages.h"
#include "api/core.h"
#include "api/document_save.h"
#include "api_drawing/presentation.h"
#include "api_features/features.h"
#include "api_local/local_session.h"
#include "api_sheet/sheet_metal.h"
#include "api_sketch/sketch.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "sketch/data.h"

#include <QMetaObject>
#include <QPointer>
#include <QTimer>

#include <utility>

namespace construe::app {

void applyNameBases() {
    std::map<std::string, std::string> table;
    for (const auto& [key, base] : doc::builtinNameBases()) table[key] = text("name." + key).toStdString();
    doc::setNameBases(std::move(table));
}

AppModel::AppModel(QObject* parent) : QObject(parent) {
    applyNameBases();
    QPointer<AppModel> self(this);
    api::Callbacks cb;
    cb.onDocumentChanged = [self](uint64_t) {
        QMetaObject::invokeMethod(self, [self] {
            if (!self) return;
            self->pendingPreview_.clear();
            emit self->documentChanged();
        }, Qt::QueuedConnection);
    };
    cb.onRegenerated = [self](api::PartResultPtr r) {
        QMetaObject::invokeMethod(self, [self, r] {
            if (!self) return;
            auto apply = [self, r] {
                if (!self) return;
                if (r->revision != api::core(*self->session_).revision()) return;
                self->applied_ = r;
                self->recomputePending_ = false;
                emit self->regenerated();
            };
            if (self->holdResults_) self->heldApply_ = apply;
            else if (self->resultDelayMs_ > 0) UiClock::singleShot(self->resultDelayMs_, self, apply);
            else apply();
        }, Qt::QueuedConnection);
    };
    cb.onPreview = [self](const api::PreviewId& id, const api::PreviewResult& res) {
        const QString qid = QString::fromStdString(id);
        QMetaObject::invokeMethod(self, [self, qid, res] {
            if (!self || self->pendingPreview_ != qid) return;
            self->pendingPreview_.clear();
            emit self->previewReady(qid, res);
        }, Qt::QueuedConnection);
    };
    cb.onExportFinished = [self](const api::ExportId& id, const Status& st) {
        const QString qid = QString::fromStdString(id);
        const bool ok = st.ok();
        const Error err = ok ? Error() : st.error();
        QMetaObject::invokeMethod(self, [self, qid, ok, err] {
            if (!self) return;
            self->exportRunning_ = false;
            if (!ok && err.code == "API_CANCELLED") emit self->exportCancelled(qid);
            else emit self->exportFinished(qid, ok, ok ? QString() : errorText(err));
        }, Qt::QueuedConnection);
    };
    session_ = api_local::createSession(std::move(cb));
    api_drawing::of(*session_).setDrawingNameTemplate(text("ui.drawing.autoName", {{"name", QStringLiteral("{name}")}}).toStdString());
    api_drawing::of(*session_).setCutPlanNameTemplate(text("ui.drawing.cutPlanName", {{"name", QStringLiteral("{name}")}}).toStdString());
    app_drawing::applyCutLabelFormat(*session_);
    applyFlatLabelFormat(*session_);
}

void applyFlatLabelFormat(api::Session& s) {
    api_sheet::of(s).setFlatLabelFormat(text("ui.flatDxf.count", {{"count", QStringLiteral("{count}")}}).toStdString(),
                                              text("ui.flatDxf.up").toStdString(), text("ui.flatDxf.down").toStdString());
}

AppModel::~AppModel() {
    session_.reset();
}

std::shared_ptr<const doc::Document> AppModel::doc() const {
    return api::core(*session_).document().document;
}

void AppModel::setResultHoldForTest(bool on) {
    holdResults_ = on;
    if (on || !heldApply_) return;
    QTimer::singleShot(0, this, std::exchange(heldApply_, nullptr));
}

Status AppModel::startSave(const std::optional<std::string>& path, std::function<void(const Status&)> onDone) {
    QPointer<AppModel> self(this);
    ++savesPending_;
    const Status st = api::saveDocumentInBackground(*session_, path, [self, onDone = std::move(onDone)](const Status& written) {
        QMetaObject::invokeMethod(self, [self, onDone, written] {
            if (!self) return;
            --self->savesPending_;
            if (onDone) onDone(written);
        }, Qt::QueuedConnection);
    });
    if (!st) --savesPending_;
    return st;
}

bool AppModel::regenPending() const { return recomputePending_ || !applied_ || applied_->revision != api::core(*session_).revision(); }

std::optional<std::string> AppModel::freeSketchAboveMarker(SketchUse use) {
    const auto d = doc();
    const auto& el = d->active();
    int pos = int(el.features().size());
    if (el.rollback().kind == doc::Rollback::Kind::Start) pos = 0;
    else if (el.rollback().kind == doc::Rollback::Kind::After) pos = el.indexOf(el.rollback().feature) + 1;
    if (pos <= 0 || !el.features()[size_t(pos - 1)]->sketchData()) return std::nullopt;
    const std::string id = el.features()[size_t(pos - 1)]->id();
    if (api_features::of(*session_).featureReferenced(id)) return std::nullopt;
    if (use == SketchUse::HolePoints) {
        const auto pts = api_features::of(*session_).holePoints(id);
        return pts && !pts->empty() ? std::optional<std::string>(id) : std::nullopt;
    }
    auto st = api_sketch::of(*session_).sketchState(id);
    if (!st) return std::nullopt;
    for (const auto& r : st->result.profiles.regions)
        if (r.depth % 2 == 0) return id;
    if (use == SketchUse::Curves)
        for (const auto& e : el.features()[size_t(pos - 1)]->sketchData()->entities)
            if (!e.construction && e.type != sketch::EntityType::Point && e.type != sketch::EntityType::Projected && e.type != sketch::EntityType::Text) return id;
    return std::nullopt;
}

QMetaObject::Connection AppModel::onRegenerated(QObject* receiver, std::function<void()> slot) {
    return connect(this, &AppModel::regenerated, receiver, std::move(slot));
}

}
