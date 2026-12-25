// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/app_assembly_export.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"

#include <QMetaObject>
#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <string>

class QWidget;

namespace construe::api {
class Session;
}

namespace construe::doc {
struct Element;
}

namespace construe::app_assembly {

CONSTRUE_APP_ASSEMBLY_API std::map<std::string, double> flexStretch(const doc::Element& asmEl, const regen::AssemblyState& a,
                                                                    const std::map<std::string, regen::Motion3>& moved);

class CONSTRUE_APP_ASSEMBLY_API ElasticTable {
public:
    virtual ~ElasticTable();
    virtual QWidget* widget() = 0;
    virtual void refresh() = 0;
    virtual QMetaObject::Connection onSelect(QObject* receiver, std::function<void(const QString&)> slot) = 0;
};

CONSTRUE_APP_ASSEMBLY_API ElasticTable* createElasticTable(api::Session& session, QWidget* parent = nullptr);

}
