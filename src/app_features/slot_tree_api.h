// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_widgets/selection_items_api.h"
#include "base_json/json.h"
#include "kernel/queries.h"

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
class QToolButton;
class QWidget;

namespace construe::app_widgets {
class SelectionItems;
}

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class ViewportTool;

enum class SlotOutcome { Added, Removed, Replaced, Rejected };
struct SlotSpec {
    std::string id;
    QString title;
    std::string type = "any";
    int min = 1;
    int max = 1;
    QString emptyText;
    std::set<std::string> accepts;
    bool autoFill = true;
    bool operator==(const SlotSpec&) const = default;
    bool samePlace(const SlotSpec& o) const {
        return id == o.id && type == o.type && min == o.min && max == o.max && accepts == o.accepts && autoFill == o.autoFill;
    }
};

struct SlotPick {
    enum class What {
        Face,
        Edge,
        Vertex,
        Axis,
        Plane,
        Point,
        Curve,
        Sketch,
    };
    What what = What::Face;
    std::optional<kernel::SurfaceInfo::Kind> surface;
    std::optional<kernel::CurveInfo::Kind> curve;
};

CONSTRUE_APP_FEATURES_API std::set<std::string> slotObjectTypes(const SlotPick& pick);

CONSTRUE_APP_FEATURES_API std::optional<SlotPick> slotPickOf(const PickTarget& t, std::optional<kernel::SurfaceInfo::Kind> surface = std::nullopt,
                                   std::optional<kernel::CurveInfo::Kind> curve = std::nullopt, bool sketchPoint = false);

struct SlotObject {
    std::string ref;
    std::set<std::string> types;
    SelectionItem item;
};

CONSTRUE_APP_FEATURES_API std::optional<std::vector<SlotSpec>> slotSpecsFromJson(const Json& j, std::string* error = nullptr);

CONSTRUE_APP_FEATURES_API QString slotTypeCaption(const std::string& type);

CONSTRUE_APP_FEATURES_API bool slotTypeFits(const std::string& slotType, const std::set<std::string>& types);

CONSTRUE_APP_FEATURES_API std::set<std::string> slotObjectTypes(std::optional<kernel::SurfaceInfo::Kind> kind,
                                                                bool vertex = false);

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API SlotSet {
public:
    virtual ~SlotSet();
    virtual const std::vector<app::SlotSpec>& specs() const = 0;
    virtual int count() const = 0;
    virtual int current() const = 0;
    virtual void setCurrent(int slot) = 0;
    virtual int indexOf(const std::string& id) const = 0;
    virtual int target(const app::SlotObject& obj) const = 0;
    virtual app::SlotOutcome click(const app::SlotObject& obj) = 0;
    virtual void remove(int slot, int index) = 0;
    virtual void setObjects(int slot, std::vector<app::SlotObject> objs) = 0;
    virtual void retitle(const std::vector<app::SlotSpec>& specs) = 0;
    virtual bool complete() const = 0;
    virtual bool missing(int slot) const = 0;
    virtual QString hint() const = 0;
    virtual const std::vector<app::SlotObject>& objects(int slot) const = 0;
    virtual int slotOf(const std::string& ref) const = 0;
    virtual bool fits(int slot, const app::SlotObject& obj) const = 0;
    virtual void clear() = 0;
};

CONSTRUE_APP_FEATURES_API std::unique_ptr<SlotSet> createSlotSet();
CONSTRUE_APP_FEATURES_API std::unique_ptr<SlotSet> createSlotSet(std::vector<app::SlotSpec> specs);

class CONSTRUE_APP_FEATURES_API SlotTree {
public:
    virtual ~SlotTree();
    virtual QWidget* widget() = 0;
    virtual void setSpecs(std::vector<app::SlotSpec> specs) = 0;
    virtual void retitle(const std::vector<app::SlotSpec>& specs) = 0;
    virtual SlotSet& places() = 0;
    virtual const SlotSet& places() const = 0;
    virtual app::SlotOutcome click(const app::SlotObject& obj) = 0;
    virtual void setCurrent(int slot) = 0;
    virtual void refresh() = 0;
    virtual QToolButton* node(int slot) const = 0;
    virtual app_widgets::SelectionItems* items(int slot) const = 0;
    virtual QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) = 0;
    virtual QMetaObject::Connection onObjectRemoved(QObject* receiver, std::function<void(int, const QString&)> slot) = 0;
    virtual QMetaObject::Connection onCurrentChanged(QObject* receiver, std::function<void()> slot) = 0;
};

CONSTRUE_APP_FEATURES_API SlotTree* createSlotTree(const QString& name, QWidget* parent = nullptr);

}
