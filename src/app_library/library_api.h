// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_library/library_types.h"
#include "library/catalog.h"
#include "library/package.h"
#include "library/standards.h"
#include "app_library/app_library_export.h"
#include "base_json/json.h"
#include "kernel/queries.h"

#include <QMetaObject>
#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

class QObject;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {
class CommandPanel;
}

namespace construe::app_library {

CONSTRUE_APP_LIBRARY_API QString libraryTreeLabel(const library::Description& d, library::StandardFilter f = {},
                                                  const api::Session* s = nullptr);
CONSTRUE_APP_LIBRARY_API QString librarySectionText(const std::string& section, const api::Session* s = nullptr);
CONSTRUE_APP_LIBRARY_API std::vector<std::string> librarySectionPath(const QString& text, const char* defaultKey);
CONSTRUE_APP_LIBRARY_API library::StandardFilter standardFilterOf(const std::vector<bool>& enabled);
CONSTRUE_APP_LIBRARY_API bool solutionVisibleUnder(const Json& definition, library::StandardFilter f);
CONSTRUE_APP_LIBRARY_API QString librarySizeLabel(const library::Package& p, const library::SizeRow& r, const QString& name);
CONSTRUE_APP_LIBRARY_API QString librarySizeLabel(const library::Package& p, const library::SizeRow& r);
CONSTRUE_APP_LIBRARY_API QString libraryAccuracyHtml();
CONSTRUE_APP_LIBRARY_API std::vector<library::SystemAvailability> librarySystemAvailability(const library::Catalog& catalog);
CONSTRUE_APP_LIBRARY_API QString librarySystemName(library::StandardFamily f);
CONSTRUE_APP_LIBRARY_API QString librarySystemMark(const library::SystemAvailability& a);
CONSTRUE_APP_LIBRARY_API QString librarySystemTip(const library::SystemAvailability& a);
CONSTRUE_APP_LIBRARY_API QStringList librarySystemsLines(const std::vector<library::SystemAvailability>& av,
                                                         const library::StandardFilter* enabled = nullptr);

class CONSTRUE_APP_LIBRARY_API LibraryPanel {
public:
    virtual ~LibraryPanel();
    virtual app::CommandPanel* commandPanel() const = 0;
    virtual void reset(bool canInsert) = 0;
    virtual void clearSearch() = 0;
    virtual void reload() = 0;
    virtual void retranslate() = 0;
    virtual void setStandards(library::StandardFilter f) = 0;
    virtual std::string packageId() const = 0;
    virtual std::string size() const = 0;
    virtual std::string designationStandard() const = 0;
    virtual std::map<std::string, std::string> options() const = 0;
    virtual bool canInsert() const = 0;
    virtual bool canSeat() const = 0;
    virtual bool seatIsMain() const = 0;
    virtual void picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind, double diameter,
                        bool vertex = false) = 0;
    virtual const std::map<std::string, std::string>& targets() const = 0;
    virtual void startReplace(const std::string& instance, const std::string& packageId, const std::string& size,
                              const std::map<std::string, std::string>& places) = 0;
    virtual const std::string& replacing() const = 0;
    virtual void setSeatMessage(const QString& m) = 0;
    virtual void setRefLabeler(std::function<QString(const std::string&)> f) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onInsertRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onRefreshRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onSelectionChanged(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onSeatRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onReplaceRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onSeatFacesChanged(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_LIBRARY_API LibraryPanel* createLibraryPanel(api::Session& session, QWidget* parent = nullptr);
CONSTRUE_APP_LIBRARY_API bool hasAttachments(const LibraryPanel& panel);

class CONSTRUE_APP_LIBRARY_API LibrarySavePanel {
public:
    virtual ~LibrarySavePanel();
    virtual QWidget* widget() const = 0;
    virtual void reset() = 0;
    virtual api::LibrarySaveDef definition() const = 0;
    virtual void setMessage(const QString& m) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_LIBRARY_API LibrarySavePanel* createLibrarySavePanel(api::Session& session, QWidget* parent = nullptr);

}
