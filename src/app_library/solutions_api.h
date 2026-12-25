// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "library/catalog.h"
#include "library/standards.h"
#include "api_solutions/solutions.h"
#include "app_library/app_library_export.h"
#include "base_json/json.h"
#include "kernel/queries.h"
#include "solutions/solutions.h"

#include <QMetaObject>
#include <QString>
#include <QStringList>

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QObject;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {
class CommandPanel;
}

namespace construe::app_features {
class SlotTree;
}

namespace construe::app_library {

CONSTRUE_APP_LIBRARY_API QStringList solutionPlanLines(const Json& report, const api::Session* s = nullptr);
CONSTRUE_APP_LIBRARY_API bool solutionVariantVisibleUnder(const solutions::Definition& def, const std::string& variant,
                                                          const library::Catalog& catalog, library::StandardFilter f);
CONSTRUE_APP_LIBRARY_API std::vector<size_t> solutionListOrder(const std::vector<std::pair<QString, std::string>>& items);
inline constexpr const char* DEFAULT_SOLUTION_ID = "bolted-joint";
CONSTRUE_APP_LIBRARY_API int defaultSolutionIndex(const std::vector<std::string>& ids);

class CONSTRUE_APP_LIBRARY_API SolutionWizard {
public:
    virtual ~SolutionWizard();
    virtual app::CommandPanel* commandPanel() const = 0;
    virtual void start(const std::optional<std::string>& editing) = 0;
    virtual const std::optional<std::string>& editing() const = 0;
    virtual std::string packageId() const = 0;
    virtual Json inputs() const = 0;
    virtual bool mixedPoints() const = 0;
    virtual Json commandPoints() const = 0;
    virtual const std::vector<std::string>& axes() const = 0;
    virtual Json choices() const = 0;
    virtual std::string cut() const = 0;
    virtual void setDefaultCut(const std::string& c) = 0;
    virtual void setStandards(library::StandardFilter f) = 0;
    virtual bool checkPending() const = 0;
    virtual bool picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind,
                        const std::optional<std::array<double, 3>>& at) = 0;
    virtual void pickedAxes(const std::vector<std::string>& faces, bool toggle = true) = 0;
    virtual bool toPlacesStep() = 0;
    virtual bool pickedEdge(const std::string& ref) = 0;
    virtual bool pickedPointsSketch(const std::string& sketch) = 0;
    virtual std::string frameFaceRef() const = 0;
    virtual QString hint() const = 0;
    virtual void setMessage(const QString& m) = 0;
    virtual void retranslate() = 0;
    virtual void setRefLabeler(std::function<QString(const std::string&)> f) = 0;
    virtual QMetaObject::Connection onSameHolesRequested(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_LIBRARY_API SolutionWizard* createSolutionWizard(api::Session& session, QWidget* parent = nullptr);
CONSTRUE_APP_LIBRARY_API const std::vector<std::array<double, 3>>& points(const SolutionWizard& wizard);
CONSTRUE_APP_LIBRARY_API const std::string& pointsSketch(const SolutionWizard& wizard);
CONSTRUE_APP_LIBRARY_API const std::vector<Json>& positions(const SolutionWizard& wizard);
CONSTRUE_APP_LIBRARY_API bool axisPlaceCurrent(const SolutionWizard& wizard);
CONSTRUE_APP_LIBRARY_API app_features::SlotTree* places(const SolutionWizard& wizard);

class CONSTRUE_APP_LIBRARY_API SolutionRecorder {
public:
    virtual ~SolutionRecorder();
    virtual app::CommandPanel* commandPanel() const = 0;
    virtual void retranslate() = 0;
    virtual void reset() = 0;
    virtual void load(const solutions::Recording& r, const std::string& dir) = 0;
    virtual void setEditable(std::vector<std::pair<QString, std::string>> items) = 0;
    virtual const std::string& editDir() const = 0;
    virtual std::map<std::string, std::string> files() const = 0;
    virtual const std::optional<Json>& definition() const = 0;
    virtual bool canSave() const = 0;
    virtual QString title() const = 0;
    virtual QString folder() const = 0;
    virtual bool picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind,
                        const std::optional<std::array<double, 3>>& at) = 0;
    virtual void setMessage(const QString& m) = 0;
    virtual void setRefLabeler(std::function<QString(const std::string&)> f) = 0;
    virtual QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onOpenSaved(QObject* receiver, std::function<void(const QString&)> slot) = 0;
    virtual QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
};
CONSTRUE_APP_LIBRARY_API SolutionRecorder* createSolutionRecorder(api::Session& session, QWidget* parent = nullptr);

}
