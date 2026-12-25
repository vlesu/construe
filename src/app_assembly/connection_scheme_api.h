// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/app_assembly_export.h"
#include "api_library/parts.h"
#include "api_solutions/solutions.h"
#include "library/catalog.h"
#include "library/package.h"
#include "library/standards.h"
#include "library/texts.h"
#include "solutions/solutions.h"

#include <QMetaObject>
#include <QObject>
#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QDialog;
class QTreeWidget;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class Session;
class ViewportTool;

inline constexpr int SCHEME_PX = 90;

struct SchemePart {
    std::string role, output, package, row, side;
    QString label;
    double depth = 0;
};

CONSTRUE_APP_ASSEMBLY_API std::vector<SchemePart> connectionSchemeParts(const api::Json& report, const library::Catalog& catalog, const solutions::Definition* def,
                                              const std::function<QString(const std::string&)>& titles = {});

}

namespace construe::app_assembly {

class CONSTRUE_APP_ASSEMBLY_API ConnectionScheme {
public:
    virtual ~ConnectionScheme();
    virtual QWidget* widget() = 0;
    virtual void setParts(std::vector<app::SchemePart> parts) = 0;
    virtual void setInvalid() = 0;
    virtual const std::vector<app::SchemePart>& parts() const = 0;
    virtual bool ready() const = 0;
    virtual std::vector<std::pair<QString, QRectF>> items() const = 0;
    virtual bool grey() const = 0;
    virtual void clear() = 0;
};

CONSTRUE_APP_ASSEMBLY_API ConnectionScheme* createConnectionScheme(api::Session& s, QWidget* parent = nullptr);

}
