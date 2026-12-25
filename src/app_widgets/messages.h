// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "base_error/error.h"
#include "base_json/json.h"
#include "doc/types.h"

#include <QString>

#include <functional>
#include <QStringList>

#include <map>
#include <string>

namespace construe::sketch {
enum class EntityType;
}

namespace construe::app {

CONSTRUE_APP_WIDGETS_API QStringList interfaceLanguages();
CONSTRUE_APP_WIDGETS_API QString language();
CONSTRUE_APP_WIDGETS_API bool setLanguage(const QString& lang);
CONSTRUE_APP_WIDGETS_API QString resolveLanguage(const QString& setting, const QStringList& systemUiLanguages);

CONSTRUE_APP_WIDGETS_API QString text(const std::string& key, const std::map<std::string, QString>& subst = {});
CONSTRUE_APP_WIDGETS_API QString textIn(const QString& lang, const std::string& key, const std::map<std::string, QString>& subst = {});
CONSTRUE_APP_WIDGETS_API const char* txt(const char* key);
CONSTRUE_APP_WIDGETS_API QString translatedText(const QString& s, const QString& from, const QString& to,
                       const std::function<QString(const QString&)>& value = {});

CONSTRUE_APP_WIDGETS_API QString undoActionText(const std::string& key, const std::map<std::string, std::string>& params);
CONSTRUE_APP_WIDGETS_API std::string featureUndoGroup(const Json& definition);

CONSTRUE_APP_WIDGETS_API QString entityDisplayName(sketch::EntityType t);

CONSTRUE_APP_WIDGETS_API QString objectName(const doc::Document* d, const std::string& id);

CONSTRUE_APP_WIDGETS_API bool isSilentErrorCode(const std::string& code);

CONSTRUE_APP_WIDGETS_API QString errorText(const Error& e, const doc::Document* d = nullptr, const QString& file = {}, bool fullNames = false);

CONSTRUE_APP_WIDGETS_API QString dimensionDisplay(const std::string& dim);
CONSTRUE_APP_WIDGETS_API QString topologyDisplay(const std::string& name);
CONSTRUE_APP_WIDGETS_API QString fieldLabel(const std::string& field);

CONSTRUE_APP_WIDGETS_API QString cornerProblemText(const std::string& problem, int lines);
CONSTRUE_APP_WIDGETS_API QString cornerErrorText(const Error& e, const doc::Document* d = nullptr);

CONSTRUE_APP_WIDGETS_API QString formatNumber(double v);
CONSTRUE_APP_WIDGETS_API QString plainNumber(double v);
CONSTRUE_APP_WIDGETS_API QString displayExpr(const std::string& stored, const std::string& docUnit);

}
