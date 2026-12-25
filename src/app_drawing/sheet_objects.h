// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_drawing/drawings.h"
#include "api_drawing/drawing_types.h"
#include "app_drawing/app_drawing_export.h"
#include "app_drawing/sheet_canvas.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "base_json/json.h"
#include "doc/model.h"
#include "drawing_annotate/view_objects.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QMenu;
class QTextEdit;
class QObject;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app {
enum class SelectionFilter;
}

namespace construe::app_widgets {
class RichTextField;
}

namespace construe::app_drawing {

struct SheetHost {
    std::function<api::Session&()> session;
    std::function<std::string()> currentSheet;
    std::function<void(const std::string& text, bool error)> toast;
    std::function<void(const Error&)> fail;
    std::function<void(const std::string& text)> status;
    std::function<void()> selected;
    std::function<std::vector<std::string>()> contextViews;
};

class CONSTRUE_APP_DRAWING_API SheetObjects {
public:
    virtual ~SheetObjects();

    virtual std::string kind() const = 0;
    virtual std::vector<std::string> objectsAt(const Point2& at) const = 0;
    virtual bool placing() const = 0;
    virtual std::string caption(const std::string& id) const = 0;
    virtual std::vector<std::string> rolesOf(const std::string& id) const = 0;
    virtual std::vector<std::string> objectIds() const = 0;

    virtual bool hasEditing() const = 0;
    virtual bool canEdit(const std::string& id, std::string* why) const = 0;
    virtual bool swallowsDoubleClick(const std::string& id) const = 0;
    virtual bool edit(const std::string& id) = 0;
    virtual std::string menuName() const = 0;
    virtual void fillMenu(const std::string& id, QMenu& menu) = 0;
    virtual void remove(const std::string& id) = 0;

    virtual std::string selected() const = 0;
    virtual void select(const std::string& id) = 0;
    virtual std::vector<std::string> selection() const = 0;
    virtual void toggle(const std::string& id) = 0;
    virtual void setSelection(const std::vector<std::string>& ids) = 0;
    virtual void setSelectionFilter(app::SelectionFilter f) = 0;

    virtual void refresh() = 0;
    virtual bool escape() = 0;
    virtual bool key(int key) = 0;
};

class CONSTRUE_APP_DRAWING_API DimensionObjects : public SheetObjects {
public:
    struct MeasurePick {
        std::string view;
        doc::DimensionRef ref;
    };
    virtual QWidget* bar() const = 0;
    virtual bool active() const = 0;
    virtual void setActive(bool on) = 0;
    virtual void setGroupMode(const std::string& kind) = 0;
    virtual bool measuring() const = 0;
    virtual void setMeasuring(bool on) = 0;
    virtual void setMeasureChanged(std::function<void()> f) = 0;
    virtual std::vector<MeasurePick> measurePicks() const = 0;
    virtual std::optional<std::pair<std::string, std::string>> faceAt(const Point2& at) const = 0;
    virtual std::vector<std::pair<std::string, std::string>> facesAt(const Point2& at) const = 0;
    virtual std::vector<drawing::Primitive> partLines(const std::string& view, const std::string& instance,
                                                      const std::string& face) const = 0;
    virtual void setShowUndimensioned(bool on) = 0;
    virtual bool adoptUndimensioned(const Point2& at) = 0;
};

class CONSTRUE_APP_DRAWING_API TextObjects : public SheetObjects {
public:
    virtual QWidget* bar() const = 0;
    virtual void setPlacing(bool on) = 0;
};

class CONSTRUE_APP_DRAWING_API TableObjects : public SheetObjects {
public:
    virtual QWidget* bar() const = 0;
    virtual void setPlacing(bool on) = 0;
    virtual void addBendTable(const std::string& viewId) = 0;
    virtual void addCutTable(const std::string& viewId, const std::string& assembly) = 0;
    virtual void addWeldTable(const std::string& viewId, const std::string& assembly) = 0;
    virtual void setExportCsv(std::function<void(const std::string& tableId)> f) = 0;
    virtual void addHoleTable(const std::string& viewId) = 0;
};

class CONSTRUE_APP_DRAWING_API MarkObjects : public SheetObjects {
public:
    virtual void setEditing(std::function<bool(const std::string&, std::string*)> can, std::function<bool(const std::string&)> open) = 0;
};

class CONSTRUE_APP_DRAWING_API ConstructionObjects : public SheetObjects {
public:
    virtual QWidget* bar() const = 0;
    virtual void setPlacing(const std::string& kind) = 0;
    virtual std::string placingKind() const = 0;
};

CONSTRUE_APP_DRAWING_API DimensionObjects* createDimensionObjects(SheetCanvas& canvas, SheetHost host, std::function<void(bool)> changed,
                                                                  QObject* parent);
CONSTRUE_APP_DRAWING_API TextObjects* createTextObjects(SheetCanvas& canvas, SheetHost host, std::function<void(bool)> changed, QObject* parent);
CONSTRUE_APP_DRAWING_API TableObjects* createTableObjects(SheetCanvas& canvas, SheetHost host, std::function<void(bool)> changed, QObject* parent);
CONSTRUE_APP_DRAWING_API MarkObjects* createMarkObjects(SheetCanvas& canvas, SheetHost host, QObject* parent);
CONSTRUE_APP_DRAWING_API ConstructionObjects* createConstructionObjects(SheetCanvas& canvas, SheetHost host, std::function<void(bool)> changed,
                                                                        std::function<bool()> busy, QObject* parent);

CONSTRUE_APP_DRAWING_API bool filterTakesEntity(app::SelectionFilter f, const drawing::ViewEntity& e);

CONSTRUE_APP_DRAWING_API app::SelectionFilter sheetObjectsSelectionFilter(const SheetObjects& tool);
CONSTRUE_APP_DRAWING_API const std::vector<drawing::DimensionPreview>& dimensionUndimensioned(const DimensionObjects& tool);
CONSTRUE_APP_DRAWING_API int dimensionUndimensionedAt(const DimensionObjects& tool, const Point2& at);
CONSTRUE_APP_DRAWING_API const std::vector<drawing::MarkPreview>& dimensionUnplacedMarks(const DimensionObjects& tool);
CONSTRUE_APP_DRAWING_API int dimensionUnplacedMarkAt(const DimensionObjects& tool, const Point2& at);
CONSTRUE_APP_DRAWING_API bool dimensionShowsUndimensioned(const DimensionObjects& tool);
CONSTRUE_APP_DRAWING_API std::vector<std::array<std::string, 3>> dimensionLinesAt(const DimensionObjects& tool, const Point2& at);
CONSTRUE_APP_DRAWING_API std::string dimensionLastPickName(const DimensionObjects& tool);
CONSTRUE_APP_DRAWING_API std::string dimensionHoverName(const DimensionObjects& tool);
CONSTRUE_APP_DRAWING_API std::string dimensionHoverRef(const DimensionObjects& tool);
CONSTRUE_APP_DRAWING_API std::string dimensionGroupMode(const DimensionObjects& tool);
CONSTRUE_APP_DRAWING_API bool dimensionPrefetchPending(const DimensionObjects& tool);
CONSTRUE_APP_DRAWING_API std::string constructionSnapKindAt(const ConstructionObjects& tool, const Point2& at);
CONSTRUE_APP_DRAWING_API std::optional<Point2> constructionHoverMid(const ConstructionObjects& tool);
CONSTRUE_APP_DRAWING_API size_t constructionPickedCount(const ConstructionObjects& tool);
CONSTRUE_APP_DRAWING_API const std::vector<drawing::Primitive>& constructionPreview(const ConstructionObjects& tool);
CONSTRUE_APP_DRAWING_API std::string sheetMarkAt(const MarkObjects& tool, const Point2& at);
CONSTRUE_APP_DRAWING_API QTextEdit* sheetTextEditor(const TextObjects& tool);
CONSTRUE_APP_DRAWING_API app_widgets::RichTextField* sheetTextEditorField(const TextObjects& tool);
CONSTRUE_APP_DRAWING_API std::string sheetTextAt(const TextObjects& tool, const Point2& at);
CONSTRUE_APP_DRAWING_API std::optional<std::array<Point2, 4>> sheetTextFrame(const TextObjects& tool, const std::string& id);
struct SheetCellRange {
    int row = 0, col = 0, rowSpan = 1, colSpan = 1;
};
CONSTRUE_APP_DRAWING_API app_widgets::RichTextField* sheetTableEditorField(const TableObjects& tool);
CONSTRUE_APP_DRAWING_API std::optional<SheetCellRange> sheetTableCellRange(const TableObjects& tool);

struct SheetRef {
    std::shared_ptr<const doc::Document> doc;
    const doc::Sheet* sheet = nullptr;
    explicit operator bool() const { return sheet != nullptr; }
    const doc::Sheet* operator->() const { return sheet; }
    const doc::Sheet& operator*() const { return *sheet; }
};
CONSTRUE_APP_DRAWING_API SheetRef sheetRef(std::shared_ptr<const doc::Document> d, const std::string& sheetId);

struct SheetObjectPick {
    SheetObjects* tool = nullptr;
    std::string id;
    bool operator==(const SheetObjectPick&) const = default;
};
struct SheetGroupResult {
    int done = 0;
    std::optional<Error> error;
};
CONSTRUE_APP_DRAWING_API std::vector<SheetObjectPick> selectedSheetObjects(const std::vector<SheetObjects*>& tools);
CONSTRUE_APP_DRAWING_API size_t sheetSelectionSize(const std::vector<SheetObjects*>& tools, const SheetCanvas& canvas);
CONSTRUE_APP_DRAWING_API std::vector<SheetObjectPick> sheetObjectsInside(const std::vector<SheetObjects*>& tools, const SheetCanvas& canvas,
                                                                         const std::optional<BBox2>& box);
CONSTRUE_APP_DRAWING_API void selectSheetObjects(const std::vector<SheetObjects*>& tools, const std::vector<SheetObjectPick>& picks, bool add);
CONSTRUE_APP_DRAWING_API std::vector<std::string> sheetGroupRoles(const std::vector<SheetObjects*>& tools, const SheetCanvas& canvas);
CONSTRUE_APP_DRAWING_API SheetGroupResult deleteSheetSelection(api::Session& s, const std::vector<SheetObjects*>& tools,
                                                               const std::vector<std::string>& views);
CONSTRUE_APP_DRAWING_API SheetGroupResult moveSheetSelection(api::Session& s, const std::vector<SheetObjects*>& tools, const std::string& sheetId,
                                                             const std::vector<std::string>& views, const Point2& delta);

struct ViewConventionItems {
    bool half = false;
    std::string halfSide;
    bool halfExtra = false;
    double halfExtraMm = 0;
    bool flatMarks = false;
    bool overlay = false;
    bool overlayOn = false;
};
inline constexpr double FLAT_MARK_SPAN_MM = 1e-3;
CONSTRUE_APP_DRAWING_API ViewConventionItems viewConventionItems(const doc::DrawingView& v);
CONSTRUE_APP_DRAWING_API Json halfFields(const std::string& side);
CONSTRUE_APP_DRAWING_API Json halfExtraFields(double mm);
CONSTRUE_APP_DRAWING_API Json overlayFields(bool on);
CONSTRUE_APP_DRAWING_API std::optional<Json> flatMarkFields(const doc::DrawingView& v, const std::vector<drawing::ViewEntity>& entities,
                                                           const std::vector<std::string>& faces);

}
