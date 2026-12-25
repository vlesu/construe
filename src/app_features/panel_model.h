// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "api/session_types.h"
#include "doc/types.h"
#include "base_json/json.h"

#include <QMetaObject>

#include <functional>
#include <memory>

class QObject;

namespace construe::api {
class Session;
}

namespace construe::app {

class CONSTRUE_APP_FEATURES_API PanelModel {
public:
    virtual ~PanelModel();
    virtual api::Session& session() = 0;
    virtual std::shared_ptr<const doc::Document> doc() const = 0;
    virtual api::PartResultPtr result() const = 0;
    virtual QMetaObject::Connection onRegenerated(QObject* receiver, std::function<void()> slot) = 0;
};

}
