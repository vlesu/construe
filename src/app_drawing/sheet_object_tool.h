// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "app_drawing/drawing_view.h"
#include "app_drawing/sheet_objects.h"
#include "app_widgets/pick_target.h"

#include "api/geometry_types.h"
#include "drawing_annotate/dimensioning.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

class QMenu;

namespace construe::app {

inline QWidget* toolPanelBlock(QObject* tool) {
    auto* bar = new QWidget;
    QObject::connect(tool, &QObject::destroyed, bar, [b = QPointer<QWidget>(bar)] {
        if (b && !b->parent()) delete b.data();
    });
    return bar;
}

using SheetRef = app_drawing::SheetRef;
SheetRef sheetRef(std::shared_ptr<const doc::Document> d, const std::string& sheetId);

bool filterTakesEntity(SelectionFilter f, const drawing::ViewEntity& e);

using SheetHost = app_drawing::SheetHost;
void failed(const SheetHost& h, const Error& e);
void toast(const SheetHost& h, const QString& text, bool error);
void status(const SheetHost& h, const QString& text);

class SheetObjectTool : public QObject, public DrawingView::Tool {
    Q_OBJECT
public:
    SheetObjectTool(DrawingView* view, SheetHost host, QObject* parent = nullptr);

    virtual const char* kind() const = 0;
    virtual std::vector<std::string> objectsAt(const Point2& at) const = 0;
    virtual bool placing() const { return false; }
    virtual QString caption(const std::string& id) const = 0;
    virtual std::vector<std::string> rolesOf(const std::string& id) const = 0;
    virtual bool canEdit(const std::string& id, QString* why = nullptr) const;
    virtual bool swallowsDoubleClick(const std::string& ) const { return false; }
    virtual bool edit(const std::string& id);
    virtual int editVariant() const;
    void fillMenu(const std::string& id, QMenu& menu);
    virtual bool hasEditing() const { return false; }
    virtual QString menuName() const { return QString::fromLatin1(kind()) + "ContextMenu"; }
    virtual void addMenuItems(const std::string& , QMenu& ) {}
    void remove(const std::string& id);

    const std::string& selected() const { return selected_; }
    void select(const std::string& id);
    const std::vector<std::string>& selection() const { return selection_; }
    void toggle(const std::string& id);
    void setSelection(const std::vector<std::string>& ids);
    virtual std::vector<std::string> objectIds() const = 0;
    Status erase(const std::string& id);
    virtual Status moveBy(const std::string& , const Point2& ) { return okStatus(); }
    void setSelectionFilter(SelectionFilter f);
    SelectionFilter selectionFilter() const { return filter_; }
    virtual void refresh();
    virtual bool escape();

    bool key(int key) override;

protected:
    virtual bool exists(const SheetRef& s, const std::string& id) const = 0;
    virtual Status deleteObject(const std::string& id) = 0;
    virtual void selectionChanged() {}
    virtual void filterChanged() {}

    std::shared_ptr<const doc::Document> document() const;
    SheetRef sheet() const;
    const std::vector<drawing::ViewEntity>& entitiesOf(const std::string& viewId) const;
    void dropEntities() { entities_.clear(); }
    double tolMm(int px) const;
    QString drawnText(const std::vector<std::string>& roles, const std::string& fallback) const;

    DrawingView* view_;
    SheetHost h_;
    std::string selected_;
    std::vector<std::string> selection_;
    SelectionFilter filter_ = SelectionFilter::All;

private:
    mutable std::map<std::string, std::vector<drawing::ViewEntity>> entities_;
};

}
