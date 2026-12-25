// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_view/view_types.h"

#include <QMetaObject>
#include <QString>

#include <functional>
#include <string>
#include <utility>
#include <vector>

class QObject;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {
class PanelModel;
class View;
}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API StudyPanel {
public:
    virtual ~StudyPanel();
    virtual QWidget* widget() = 0;
    virtual void open(const std::string& id, bool results) = 0;
    virtual std::string study() const = 0;
    virtual void close() = 0;
    virtual const std::vector<app::DrawBody>& resultBodies() const = 0;
    virtual void setFileChooser(std::function<QString(const QString&, const QString&, const QString&)> f) = 0;
    virtual QMetaObject::Connection onSceneChanged(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onMaterialRequested(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onStateChanged(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_FEATURES_API StudyPanel* createStudyPanel(app::PanelModel& model, app::View* view);

}

namespace construe::app {

CONSTRUE_APP_FEATURES_API std::pair<QString, QString> studyStateMark(api::Session& s, const std::string& id);

}
