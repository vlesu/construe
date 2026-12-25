// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_dims_api.h"
#include "app_features/feature_dims.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class FeatureDimensionEditAdapter final : public detail::FeatureDimensionEditFwd<FeatureDimensionEdit, app::FeatureDimensionEdit> {
public:
    using detail::FeatureDimensionEditFwd<FeatureDimensionEdit, app::FeatureDimensionEdit>::FeatureDimensionEditFwd;
};

}

FeatureDimensionEdit::~FeatureDimensionEdit() = default;
FeatureDimensionEdit* createFeatureDimensionEdit(api::Session& session, QWidget& host, QObject* parent) { return detail::adapt<FeatureDimensionEditAdapter>(new app::FeatureDimensionEdit(session, host, parent)); }

QMetaObject::Connection FeatureDimensionEdit::onCommandFailed(QObject* receiver,
                                                             std::function<void(const construe::Error&, const QString&)> slot) {
    auto* a = dynamic_cast<FeatureDimensionEditAdapter*>(this);
    return a ? a->connectCommandFailed(receiver, std::move(slot)) : QMetaObject::Connection();
}

}
