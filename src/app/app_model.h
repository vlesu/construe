// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"
#include "api/core.h"
#include "app_features/panel_model.h"

#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace construe::api {
class Session;
}

namespace construe::app {

class AppModel : public QObject, public PanelModel {
    Q_OBJECT
    Q_MOC_INCLUDE("api_features/features.h")
public:
    explicit AppModel(QObject* parent = nullptr);
    ~AppModel() override;

    api::Session& session() override { return *session_; }
    std::shared_ptr<const doc::Document> doc() const override;

    api::PartResultPtr result() const override { return applied_; }
    QMetaObject::Connection onRegenerated(QObject* receiver, std::function<void()> slot) override;
    bool regenPending() const;
    bool previewPending() const { return !pendingPreview_.isEmpty(); }
    bool exportRunning() const { return exportRunning_; }
    void notePreviewRequested(const QString& id) { pendingPreview_ = id; }
    void notePreviewCancelled() { pendingPreview_.clear(); }
    void noteExportStarted() { exportRunning_ = true; }
    Status startSave(const std::optional<std::string>& path, std::function<void(const Status&)> onDone);
    bool savePending() const { return savesPending_ > 0; }
    void noteRecomputeRequested() { recomputePending_ = true; }
    void setResultDelayForTest(int ms) { resultDelayMs_ = ms; }
    void setResultHoldForTest(bool on);
    enum class SketchUse {
        Regions,
        Curves,
        HolePoints,
    };
    std::optional<std::string> freeSketchAboveMarker(SketchUse use = SketchUse::Regions);

signals:
    void documentChanged();
    void regenerated();
    void previewReady(const QString& id, const api::PreviewResult& r);
    void exportFinished(const QString& id, bool ok, const QString& message);
    void exportCancelled(const QString& id);

private:
    api::SessionPtr session_;
    api::PartResultPtr applied_;
    QString pendingPreview_;
    bool recomputePending_ = false;
    bool exportRunning_ = false;
    int savesPending_ = 0;
    int resultDelayMs_ = 0;
    bool holdResults_ = false;
    std::function<void()> heldApply_;
};

void applyNameBases();

void applyFlatLabelFormat(api::Session& s);

}
