// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_tree.h"
#include "app_features/freeform_panel.h"

#include "app_widgets/command_menu.h"
#include "app_features/delete_dependents.h"
#include "app_widgets/selection_field_api.h"
#include "app_features/tree_node_ops.h"

#include "app_features/panel_model.h"
#include "app_widgets/captions.h"
#include "app_widgets/icons.h"
#include "app_widgets/keys.h"
#include "app_widgets/messages.h"
#include "app_widgets/pick_cycle.h"
#include "app_view/annotations.h"
#include "app_widgets/theme.h"
#include "api_drawing/drawings.h"
#include "api_drawing/drawing_types.h"
#include "api_drawing/presentation.h"
#include "api_assembly/assembly_state.h"
#include "regen/inactive.h"
#include "api_sheet/sheet_metal.h"
#include "kernel/tessellation.h"
#include "sheet/layouts.h"
#include "sheet/model.h"
#include "api_sketch/sketch.h"
#include "api_sketch/sketch_tools_types.h"
#include "api_annotations/annotations.h"
#include "api_elements/elements.h"
#include "api_features/features.h"
#include "api_geometry/geometry.h"
#include "api/owned_cuts.h"
#include "api_sections/sections.h"
#include "app_features/study_panel_api.h"
#include "api_library/catalogs.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/sheet_objects.h"
#include "doc/unknown_fields.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QFileDialog>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QPainter>
#include <QTimer>
#include <QToolTip>
#include <QTreeWidgetItemIterator>

#include <algorithm>
#include <functional>
#include <map>
#include <set>

namespace construe::app {

namespace {

const std::vector<const char*>& treePartKindItems(bool sheetPart) {
    static const std::vector<const char*> sheet = {"tree_convertToPart"};
    static const std::vector<const char*> plain = {"tree_convertToSheet", "tree_shellSheets", "tree_platesByPlane",
                                                   "tree_developSheets"};
    return sheetPart ? sheet : plain;
}

const char* sheetMarkIcon(const doc::SheetMark& m) {
    if (m.kind == "balloon") return "drawingBalloon";
    if (m.kind == "partsList") return "partsList";
    if (m.kind == "restRoughness") return "drawingRestRoughness";
    if (m.kind == "annotation" && m.local && m.def) {
        const std::string type = m.def->value("type", std::string());
        return type == "roughness" ? "drawingRoughness" : type == "datum" ? "drawingDatum" : "drawingGeometric";
    }
    return "modelMarks";
}

constexpr int TREE_TEXT_CHARS = 32;
QString treeTextStart(const std::string& text) {
    QString line = QString::fromStdString(text).section(QChar('\n'), 0, 0).trimmed();
    if (line.size() > TREE_TEXT_CHARS) line = line.left(TREE_TEXT_CHARS) + QString::fromUtf8("…");
    return line;
}

}

namespace {
class RenameField : public QLineEdit {
public:
    using QLineEdit::QLineEdit;

protected:
    bool event(QEvent* e) override {
        if ((e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress) && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
            e->accept();
            cancel();
            return true;
        }
        return QLineEdit::event(e);
    }
    void cancel() {
        if (!isVisible()) return;
        QWidget* tree = parentWidget() ? parentWidget()->parentWidget() : nullptr;
        hide();
        deleteLater();
        if (tree) tree->setFocus();
    }
    void keyPressEvent(QKeyEvent* e) override {
        QLineEdit::keyPressEvent(e);
        if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) e->accept();
    }
};

QString sketchPrefix(sketch::SketchStatus s) {
    switch (s) {
        case sketch::SketchStatus::UnderConstrained: return "(−) ";
        case sketch::SketchStatus::Conflict:
        case sketch::SketchStatus::OverConstrainedRedundant: return "(+) ";
        case sketch::SketchStatus::NotConverged:
        case sketch::SketchStatus::Error: return "(?) ";
        default: return {};
    }
}

QString stripPrefixes(QString t) {
    for (bool stripped = true; stripped;) {
        stripped = false;
        for (const QString& p : {QString("(−) "), QString("(+) "), QString("(?) ")})
            if (t.startsWith(p)) t = t.mid(p.size()), stripped = true;
    }
    for (const QString& sfx : {QString::fromUtf8(" →*"), QString::fromUtf8(" →")})
        if (t.endsWith(sfx)) return t.left(t.size() - sfx.size());
    return t;
}

std::string sketchOf(const doc::Feature& f) {
    if (const auto* x = f.extrude()) return x->sketch();
    if (const auto* r = f.revolve()) return r->sketch();
    if (f.type() == doc::FeatureType::Sweep || f.type() == doc::FeatureType::Hole || f.type() == doc::FeatureType::SheetWall ||
        f.type() == doc::FeatureType::SheetBend || f.type() == doc::FeatureType::SheetCut || f.type() == doc::FeatureType::Rib ||
        f.type() == doc::FeatureType::SheetForm)
        return f.pattern()->def().value("sketch", std::string());
    return {};
}

std::vector<std::string> sketchesOf(const doc::Feature& f) {
    std::vector<std::string> out;
    if (std::string s = sketchOf(f); !s.empty()) out.push_back(std::move(s));
    if (f.type() == doc::FeatureType::Sweep) {
        const auto& def = f.pattern()->def();
        if (auto p = def.find("path"); p != def.end() && p->is_object())
            if (auto ps = p->find("sketch"); ps != p->end() && ps->is_string() && ps->get<std::string>() != (out.empty() ? "" : out[0]))
                out.push_back(ps->get<std::string>());
    }
    return out;
}

std::string singleModelOf(const doc::Element& drawing) {
    std::string model;
    for (const auto& sh : drawing.sheets())
        for (const auto& v : sh.views()) {
            if (v.kind() != "base") continue;
            if (!v.refFile().empty() || v.refElement().empty() || (!model.empty() && model != v.refElement())) return {};
            model = v.refElement();
        }
    return model;
}

int rollbackLimit(const doc::Element& el) {
    if (el.rollback().kind == doc::Rollback::Kind::Start) return -1;
    if (el.rollback().kind == doc::Rollback::Kind::After) return el.indexOf(el.rollback().feature);
    return int(el.features().size()) - 1;
}

}

std::vector<std::string> nestedSketches(const doc::Feature& f) { return sketchesOf(f); }

regen::FeatureResult shownFeatureStatus(const doc::Element&, const std::string&, const regen::FeatureResult& r) {
    return r;
}

FeatureTree::FeatureTree(PanelModel& model, QWidget* parent) : QTreeWidget(parent), model_(model) {
    setHeaderHidden(true);
    setColumnCount(2);
    header()->setStretchLastSection(false);
    header()->setSectionResizeMode(0, QHeaderView::Stretch);
    header()->setSectionResizeMode(STATUS_COLUMN, QHeaderView::Fixed);
    header()->resizeSection(STATUS_COLUMN, TREE_STATUS_COLUMN_PX);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setRootIsDecorated(true);
    setExpandsOnDoubleClick(false);
    setMouseTracking(true);
    setObjectName("featureTree");
    connect(this, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* it) {
        if (signalsBlocked()) return;
        if (it->data(0, KindRole).toString() == "folder") return folderToggled(it, false);
        collapsed_.erase(expandKey(it));
        expanded_.insert(expandKey(it));
    });
    connect(this, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* it) {
        if (signalsBlocked()) return;
        if (it->data(0, KindRole).toString() == "folder") return folderToggled(it, true);
        expanded_.erase(expandKey(it));
        collapsed_.insert(expandKey(it));
    });
    createSearchField();
    rebuild();
}

void FeatureTree::keepFirstPlaneAndFeature() {
    const auto f = selectedFeature();
    const auto pl = selectedPlane();
    const std::string active = api::core(model_.session()).document().document->active().id();
    const QSignalBlocker block(this);
    for (auto* it : selectedItems()) {
        const QString k = it->data(0, KindRole).toString();
        const std::string id = it->data(0, IdRole).toString().toStdString();
        const bool keep = (k == "feature" && f && id == *f) ||
                          (k == "plane" && pl && id == *pl && it->data(0, ElementRole).toString().toStdString() == active);
        if (!keep) it->setSelected(false);
    }
    viewport()->update();
}

std::set<QString> FeatureTree::selectionKeys() const {
    std::set<QString> out;
    for (auto* it : selectedItems()) out.insert(expandKey(it));
    return out;
}

QString FeatureTree::expandKey(const QTreeWidgetItem* it) {
    return it->data(0, KindRole).toString() + "|" + it->data(0, ElementRole).toString() + "|" + it->data(0, IdRole).toString() +
           (it->data(0, RefRole).toBool() ? "|ref" : "");
}

const std::map<std::string, api_sheet::WeldInfo>& FeatureTree::weldInfos() {
    auto& s = model_.session();
    const std::pair<uint64_t, const void*> key{api::core(s).revision(), api::core(s).regenResult().get()};
    if (weldInfosOf_ == key || (weldTask_ && !weldTask_->ended())) return weldInfos_;
    if (!weldMirror_) weldMirror_ = api::core(s).mirror();
    else api::core(*weldMirror_).mirrorOf(s);
    weldFound_.reset();
    auto take = [this, key] {
        std::map<std::string, api_sheet::WeldInfo> now;
        if (weldFound_ && *weldFound_)
            for (auto& wi : **weldFound_) now[wi.id] = std::move(wi);
        weldFound_.reset();
        auto text = [](const std::optional<Error>& e) {
            std::string t = e ? e->code : std::string();
            if (e)
                for (const auto& param : e->params) {
                    const std::string& k = param.first;
                    const std::string* str = e->stringParam(k);
                    const auto num = e->numberParam(k);
                    t += "|" + k + "=" + (str ? *str : num ? std::to_string(*num) : std::string());
                }
            return t;
        };
        auto shown = [&text](const api_sheet::WeldInfo& w) { return w.label + "|" + text(w.error) + "|" + text(w.warning); };
        bool changed = now.size() != weldInfos_.size();
        for (const auto& [id, w] : now) {
            const auto old = weldInfos_.find(id);
            changed = changed || old == weldInfos_.end() || shown(old->second) != shown(w);
        }
        weldInfosOf_ = key;
        weldInfos_ = std::move(now);
        return changed;
    };
    weldTask_ = app_widgets::createBusyTask([this] { weldFound_.emplace(api_sheet::of(*weldMirror_).welds()); }, nullptr, 0, this,
                                            [this, take] {
                                                if (take()) rebuild(lastEditing_);
                                            });
    if (weldTask_->ended()) take();
    return weldInfos_;
}

void FeatureTree::rebuild(const std::optional<std::string>& editing) {
    lastEditing_ = editing;
    syncVisibility();
    const std::set<QString> before = selectionKeys();
    const std::string activeNow = api::core(model_.session()).document().document->active().id();
    const bool elementChanged = !lastActive_.empty() && lastActive_ != activeNow;
    lastActive_ = activeNow;
    std::set<QString> after;
    {
    const QSignalBlocker block(this);
    clear();
    const auto info = api::core(model_.session()).document();
    const doc::Document& d = *info.document;
    const auto pr = model_.result();
    const std::string activeId = d.active().id();
    std::vector<std::pair<QTreeWidgetItem*, bool>> defaults;
    std::map<std::string, QTreeWidgetItem*> elementRoots;
    std::vector<std::pair<QTreeWidgetItem*, std::string>> specs;
    auto make = [&](QTreeWidgetItem* parent, const QString& text, const QString& kind, const QString& id, const std::string& el) {
        auto* it = new QTreeWidgetItem(parent, QStringList{text, QString()});
        it->setData(0, KindRole, kind);
        it->setData(0, IdRole, id);
        it->setData(0, ElementRole, QString::fromStdString(el));
        return it;
    };
    auto addSectionsGroup = [&](QTreeWidgetItem* root, const doc::Element& el) {
        auto* group = make(root, txt("ui.common.sections"), "sections", "sections", el.id());
        group->setIcon(0, commandIcon("section"));
        defaults.push_back({group, true});
        for (const auto& si : api_sections::of(model_.session()).sections()) {
            auto* it = make(group, QString::fromStdString(si.name), "section", QString::fromStdString(si.id), el.id());
            it->setIcon(0, commandIcon("section"));
            if (si.error) {
                const QString tip = errorText(*si.error, &d);
                it->setForeground(0, COLOR_ERROR_TEXT.color);
                it->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                it->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                it->setToolTip(0, tip);
                it->setToolTip(STATUS_COLUMN, tip);
            } else {
                it->setIcon(STATUS_COLUMN, commandIcon(si.hidden ? "eyeOff" : "eye"));
                it->setData(STATUS_COLUMN, Qt::UserRole, "sectionEye");
                it->setToolTip(STATUS_COLUMN, si.hidden ? txt("ui.tree.sectionOffShow") : txt("ui.tree.sectionOnHide"));
            }
        }
    };
    auto addStudiesGroup = [&](QTreeWidgetItem* root, const doc::Element& el) {
        auto* group = make(root, txt("ui.tree.analysis"), "studies", "studies", el.id());
        group->setIcon(0, commandIcon("study"));
        defaults.push_back({group, true});
        for (const auto& st : el.studies()) {
            const QString id = QString::fromStdString(st.value("id", std::string()));
            auto* it = make(group, QString::fromStdString(st.value("name", std::string())), "study", id, el.id());
            it->setIcon(0, commandIcon("study"));
            const auto [mark, tip] = studyStateMark(model_.session(), id.toStdString());
            it->setText(STATUS_COLUMN, mark);
            it->setToolTip(0, tip);
            it->setToolTip(STATUS_COLUMN, tip);
            if (st.value("suppressed", false)) it->setForeground(0, COLOR_DISABLED_TEXT.color);
        }
    };
    for (const auto& el : d.elements()) {
        const bool active = el.id() == activeId;
        auto* root = new QTreeWidgetItem(this, QStringList{QString::fromStdString(el.name()), QString()});
        std::set<std::string> ctxFeatures;
        bool ctxFrozen = false;
        if (el.context()) {
            ctxFrozen = el.context()->frozen().has_value();
            root->setText(0, root->text(0) + QString::fromUtf8(ctxFrozen ? " →*" : " →"));
            if (auto ci = api_assembly::of(model_.session()).contextInfo(el.id()); ci && *ci) {
                ctxFeatures.insert((*ci)->features.begin(), (*ci)->features.end());
                QStringList used;
                for (const auto& p : (*ci)->used) used << QString::fromStdString(p);
                root->setToolTip(0, txt("ui.tree.referencesTo") + used.join(", "));
            }
        }
        if (el.generated() && api_sheet::of(model_.session()).generatedOutdated(el.id())) {
            root->setText(0, root->text(0) + " " + txt("ui.tree.generatedOutdated"));
            root->setToolTip(0, txt("ui.tree.generatedOutdatedTip"));
        }
        root->setData(0, KindRole, "element");
        root->setData(0, IdRole, QString::fromStdString(el.id()));
        root->setData(0, ElementRole, QString::fromStdString(el.id()));
        root->setIcon(0, commandIcon(el.isBody() ? "body" : "part"));
        if (el.isBody()) root->setToolTip(0, txt("ui.tree.importedBody"));
        if (active) {
            QFont f = root->font(0);
            f.setBold(true);
            root->setFont(0, f);
        }
        defaults.push_back({root, active});
        elementRoots[el.id()] = root;
        if (el.isDrawing()) {
            root->setIcon(0, commandIcon("drawing"));
            if (const std::string m = singleModelOf(el); !m.empty()) specs.push_back({root, m});
            for (const auto& sh : el.sheets()) {
                auto* si = make(root, QString::fromStdString(sh.name()), "sheet", QString::fromStdString(sh.id()), el.id());
                si->setIcon(0, commandIcon("sheet"));
                defaults.push_back({si, true});
                std::map<std::string, std::pair<Error, bool>> issues;
                std::map<std::string, std::string> dimTexts;
                std::map<std::string, std::string> markTexts;
                if (active)
                    if (auto g = api_drawing::drawingsOf(model_.session()).sheetGraphics(sh.id())) {
                        for (const auto& w : g->warnings) issues.insert({w.view, {w.error, false}});
                        for (const auto& e : g->errors) issues[e.view] = {e.error, true};
                        std::map<std::string, std::string> roleText;
                        for (const auto& p : g->primitives)
                            if (p.kind == drawing::PrimitiveKind::Text) {
                                if (p.role.rfind("dim:", 0) == 0) dimTexts[p.role.substr(4)] = p.text;
                                if (!p.text.empty() && !roleText.count(p.role)) roleText[std::string(p.role)] = p.text;
                            }
                        for (const auto& m : g->marks)
                            for (const auto& r : m.roles)
                                if (auto t = roleText.find(r); t != roleText.end() && !markTexts.count(m.mark)) markTexts[std::string(m.mark)] = t->second;
                    }
                auto showIssue = [&](QTreeWidgetItem* vi, const std::string& id) {
                    const auto it = issues.find(id);
                    if (it == issues.end()) return;
                    const QString tip = errorText(it->second.first, &d);
                    vi->setToolTip(0, tip);
                    vi->setToolTip(STATUS_COLUMN, tip);
                    if (it->second.second) {
                        vi->setForeground(0, COLOR_ERROR_TEXT.color);
                        vi->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                        vi->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                    } else {
                        vi->setText(STATUS_COLUMN, QString::fromUtf8("⚠"));
                        vi->setForeground(STATUS_COLUMN, COLOR_WARNING.color);
                    }
                };
                std::set<std::string> viewIds;
                for (const auto& v : sh.views()) viewIds.insert(v.id());
                auto object = [&](QTreeWidgetItem* parent, const QString& label, const char* kind, const std::string& id, const char* icon) {
                    auto* oi = make(parent, label, kind, QString::fromStdString(id), el.id());
                    oi->setIcon(0, commandIcon(icon));
                    showIssue(oi, id);
                };
                auto sheetObjects = [&](QTreeWidgetItem* parent, const std::string& view) {
                    const auto here = [&](const std::string& v) { return view.empty() ? !viewIds.count(v) : v == view; };
                    for (const auto& a : sh.dimensions())
                        if (here(a.view)) {
                            const auto t = dimTexts.find(a.id);
                            object(parent, t != dimTexts.end() ? QString::fromStdString(t->second) : QString(txt("ui.common.dimension")), "dimension",
                                   a.id, "drawingDimension");
                        }
                    for (const auto& m : sh.marks())
                        if (here(m.view)) {
                            const auto t = markTexts.find(m.id);
                            const QString name = t != markTexts.end() ? QString::fromStdString(t->second) : QString();
                            object(parent, text(m.kind == "balloon" ? "ui.sel.sheetBalloon" : "ui.sel.sheetMark", {{"name", name}}).trimmed(), "sheetMark",
                                   m.id, sheetMarkIcon(m));
                        }
                    for (const auto& c : sh.constructions())
                        if (here(c.view))
                            object(parent, text("ui.sel.sheetConstruction", {{"name", QString::fromStdString(c.id)}}), "sheetConstruction", c.id,
                                   c.kind == "circle" ? "consCircle" : c.kind == "arc" ? "consArc" : c.kind == "pitchCircle" ? "consPitch"
                                   : c.kind == "axis" ? "consAxis" : "consLine");
                    if (view.empty())
                        for (const auto& t : sh.texts())
                            object(parent, text("ui.sel.sheetText", {{"name", treeTextStart(t.text())}}), "sheetText", t.id(), "sheetText");
                    for (const auto& t : sh.tables())
                        if (here(t.view()))
                            object(parent, text("ui.sel.sheetTable", {{"rows", QString::number(t.rows().size())}, {"columns", QString::number(t.columns().size())}}),
                                   "sheetTable", t.id(), "sheetTable");
                };
                for (const auto& v : sh.views()) {
                    auto* vi = make(si, QString::fromStdString(v.name()), "view", QString::fromStdString(v.id()), el.id());
                    vi->setIcon(0, commandIcon(v.kind() == "section" ? "sectionView" : v.kind() == "detail" ? "detailView" : v.kind() == "auxiliary" ? "auxView" : "view"));
                    showIssue(vi, v.id());
                    sheetObjects(vi, v.id());
                }
                sheetObjects(si, {});
            }
            continue;
        }
        if (el.isSpecification()) {
            root->setIcon(0, commandIcon("specification"));
            specs.push_back({root, el.specAssembly()});
            int pages = 1;
            if (auto info = api_drawing::drawingsOf(model_.session()).specification(el.id())) {
                pages = info->pages;
                if (!info->content.errors.empty()) {
                    QStringList tips;
                    for (const auto& e : info->content.errors) tips << errorText(e, &d);
                    const QString tip = tips.join("\n");
                    root->setToolTip(0, tip);
                    root->setToolTip(STATUS_COLUMN, tip);
                    root->setForeground(0, COLOR_ERROR_TEXT.color);
                    root->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                    root->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                }
            }
            for (int pg = 0; pg < pages; ++pg) {
                auto* si = make(root, QString(txt("ui.tree.sheetN")).arg(pg + 1), "sheet", QString::fromStdString(drawing::specPageId(pg)), el.id());
                si->setIcon(0, commandIcon("sheet"));
            }
            continue;
        }
        auto* basis = make(root, txt("ui.tree.basis"), "basis", "basis", el.id());
        defaults.push_back({basis, true});
        auto* origin = make(basis, txt("ui.common.origin"), "origin", "origin", el.id());
        if (active) {
            origin->setIcon(STATUS_COLUMN, commandIcon(originHidden_ ? "eyeOff" : "eye"));
            origin->setData(STATUS_COLUMN, Qt::UserRole, "originEye");
            origin->setToolTip(STATUS_COLUMN, originHidden_ ? txt("ui.tree.originHiddenShow") : txt("ui.tree.originShownHide"));
        }
        for (const auto& [id, name] : DATUM_PLANES) {
            auto* p = make(basis, QString::fromUtf8(txt(name)), "plane", id, el.id());
            if (active) {
                const bool pinned = pinnedPlanes_.count(id) > 0;
                p->setIcon(STATUS_COLUMN, commandIcon(pinned ? "eye" : "eyeOff"));
                p->setToolTip(STATUS_COLUMN, pinned ? txt("ui.tree.planePinnedVisible") : txt("ui.tree.planeShownOnHover3"));
            }
        }
        for (const auto& [id, name] : DATUM_AXES) {
            auto* ax = make(basis, QString::fromUtf8(txt(name)), "axis", id, el.id());
            if (active) {
                const bool pinned = pinnedPlanes_.count(id) > 0;
                ax->setIcon(STATUS_COLUMN, commandIcon(pinned ? "eye" : "eyeOff"));
                ax->setData(STATUS_COLUMN, Qt::UserRole, "eye");
                ax->setToolTip(STATUS_COLUMN, pinned ? txt("ui.tree.axisPinnedVisible") : txt("ui.tree.axisShownOnHover"));
            }
        }
        if (el.isAssembly()) {
            root->setIcon(0, commandIcon("assembly"));
            const auto a = active ? api_assembly::of(model_.session()).assembly() : nullptr;
            const std::set<std::string> inactive = a ? regen::inactiveObjects(el, *a) : std::set<std::string>{};
            auto markInactive = [&](QTreeWidgetItem* it) {
                it->setForeground(0, COLOR_DISABLED_TEXT.color);
                it->setToolTip(0, txt("ui.tree.inactiveSuppressed"));
            };
            std::map<std::string, QTreeWidgetItem*> byPath;
            auto decorateInstance = [&](QTreeWidgetItem* it, const regen::InstanceEntry* e, bool top, bool hidden) {
                if (e && e->error) {
                    const QString tip = errorText(*e->error, &d);
                    it->setForeground(0, COLOR_ERROR_TEXT.color);
                    it->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                    it->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                    it->setToolTip(0, tip);
                    it->setToolTip(STATUS_COLUMN, tip);
                } else if (e && e->warning) {
                    const QString tip = errorText(*e->warning, &d);
                    it->setText(STATUS_COLUMN, QString::fromUtf8("⚠"));
                    it->setForeground(STATUS_COLUMN, COLOR_WARNING.color);
                    it->setToolTip(0, tip);
                    it->setToolTip(STATUS_COLUMN, tip);
                } else if (top && active) {
                    it->setIcon(STATUS_COLUMN, commandIcon(hidden ? "eyeOff" : "eye"));
                    it->setData(STATUS_COLUMN, Qt::UserRole, "instanceEye");
                }
                if (e && e->suppressed) it->setForeground(0, COLOR_DISABLED_TEXT.color);
                if (!a || !e || e->error || e->kind != "assembly") return;
                const std::string pre = e->path + "/";
                QStringList errors;
                for (const auto& m : a->nestedMates) {
                    if (m.id.compare(0, pre.size(), pre) != 0) continue;
                    if (m.error) errors << QString::fromStdString(m.name.empty() ? m.id : m.name) + ": " + errorText(*m.error, &d);
                    if (m.id.find('/', pre.size()) != std::string::npos) continue;
                    auto* mi = make(it, QString::fromStdString(m.name), "nestedMate", QString::fromStdString(m.id), el.id());
                    mi->setIcon(0, commandIcon("mate"));
                    const std::optional<Error>& st = m.error ? m.error : m.warning;
                    if (!st) continue;
                    const QString tip = errorText(*st, &d);
                    if (m.error) mi->setForeground(0, COLOR_ERROR_TEXT.color);
                    mi->setText(STATUS_COLUMN, QString::fromUtf8(m.error ? "ⓧ" : "⚠"));
                    mi->setForeground(STATUS_COLUMN, m.error ? COLOR_ERROR.color : COLOR_WARNING.color);
                    mi->setToolTip(0, tip);
                    mi->setToolTip(STATUS_COLUMN, tip);
                }
                if (errors.isEmpty()) return;
                it->setForeground(0, COLOR_ERROR_TEXT.color);
                it->setToolTip(0, (it->toolTip(0).isEmpty() ? QString() : it->toolTip(0) + "\n") + errors.join("\n"));
            };
            for (const auto& in : el.instances()) {
                const int ri = in.refFile().empty() ? d.elementIndex(in.refElement()) : -1;
                const bool sub = ri >= 0 && d.elements()[size_t(ri)].isAssembly();
                const bool fromLibrary = doc::isLibraryRef(in.refFile());
                auto* it = make(root, QString::fromStdString(in.name()), "instance", QString::fromStdString(in.id()), el.id());
                const auto* ae = a ? a->find(in.id()) : nullptr;
                it->setIcon(0, commandIcon(sub || (ae && ae->kind == "assembly") ? "assembly" : "part"));
                if (ae && !ae->fixed && ae->freeDof > 0) it->setText(0, QString::fromUtf8("(−) ") + it->text(0));
                if (!in.refFile().empty() && !fromLibrary) it->setToolTip(0, QString::fromStdString(in.refFile()));
                if (ae && !ae->error)
                    if (auto inf = api_assembly::of(model_.session()).instanceInfo(in.id())) {
                        const QString dash = QString::fromUtf8("—");
                        QStringList lines{txt("ui.tree.name") + QString::fromStdString(inf->name),
                                          txt("ui.tree.designation") + (inf->designation ? QString::fromStdString(*inf->designation) : dash),
                                          txt("ui.tree.material") + (inf->material ? QString::fromStdString(api_library::of(model_.session()).libraryText(*inf->material)) : dash),
                                          txt("ui.tree.mass") + (inf->mass ? formatNumber(*inf->mass) + txt("ui.tree.kg") : dash)};
                        if (inf->library) lines << txt("ui.tree.library") + QString::fromStdString(*inf->library);
                        else if (!in.refFile().empty()) lines << txt("ui.tree.file") + QString::fromStdString(in.refFile());
                        it->setToolTip(0, lines.join("\n"));
                    }
                byPath[in.id()] = it;
                decorateInstance(it, a ? a->find(in.id()) : nullptr, true, in.hidden());
            }
            if (active && !el.sections().empty()) addSectionsGroup(root, el);
            if (active && !el.studies().empty()) addStudiesGroup(root, el);
            if (active && !el.motions().empty()) {
                auto* group = make(root, txt("ui.tree.motion"), "motions", "motions", el.id());
                group->setIcon(0, commandIcon("motion"));
                defaults.push_back({group, true});
                for (const auto& m : el.motions()) {
                    auto* it = make(group, QString::fromStdString(m.name()), "motion", QString::fromStdString(m.id()), el.id());
                    it->setIcon(0, commandIcon("motion"));
                }
            }
            if (active && !el.welds().empty()) {
                auto* group = make(root, txt("ui.tree.welds"), "welds", "welds", el.id());
                group->setIcon(0, commandIcon("weld"));
                defaults.push_back({group, true});
                const auto& infos = weldInfos();
                for (const auto& w : el.welds()) {
                    const std::string wid = w.value("id", std::string());
                    auto* it = make(group, QString::fromStdString(w.value("name", std::string())), "weld", QString::fromStdString(wid), el.id());
                    it->setIcon(0, commandIcon("weld"));
                    if (inactive.count(wid)) {
                        markInactive(it);
                        continue;
                    }
                    const auto inf = infos.find(wid);
                    if (inf == infos.end()) continue;
                    it->setToolTip(0, QString::fromStdString(inf->second.label));
                    if (inf->second.error) {
                        const QString tip = errorText(*inf->second.error, &d);
                        it->setForeground(0, COLOR_ERROR_TEXT.color);
                        it->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                        it->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                        it->setToolTip(0, QString::fromStdString(inf->second.label) + "\n" + tip);
                        it->setToolTip(STATUS_COLUMN, tip);
                    } else if (inf->second.warning) {
                        const QString tip = errorText(*inf->second.warning, &d);
                        it->setText(STATUS_COLUMN, QString::fromUtf8("⚠"));
                        it->setForeground(STATUS_COLUMN, COLOR_WARNING.color);
                        it->setToolTip(0, QString::fromStdString(inf->second.label) + "\n" + tip);
                        it->setToolTip(STATUS_COLUMN, tip);
                    }
                }
            }
            if (!el.mates().empty()) {
                std::map<std::string, int> order;
                for (size_t i = 0; i < el.instances().size(); ++i) order[el.instances()[i].id()] = int(i);
                for (const auto& m : el.mates()) {
                    QTreeWidgetItem* owner = root;
                    int best = -1;
                    for (const auto& r : m.refs()) {
                        const std::string top = api_assembly::AssemblyState::refTopInstance(r);
                        if (top.empty()) continue;
                        const auto o = order.find(top);
                        if (o != order.end() && o->second > best && byPath.count(o->first)) {
                            best = o->second;
                            owner = byPath[o->first];
                        }
                    }
                    if (owner != root) defaults.push_back({owner, true});
                    auto* it = make(owner, QString::fromStdString(m.name()), "mate", QString::fromStdString(m.id()), el.id());
                    it->setIcon(0, commandIcon("mate"));
                    const auto* ms = a ? a->mate(m.id()) : nullptr;
                    if (el.mateSuppressedShown(m)) it->setForeground(0, COLOR_DISABLED_TEXT.color);
                    if (inactive.count(m.id())) {
                        markInactive(it);
                    } else if (ms && ms->error) {
                        const QString tip = errorText(*ms->error, &d);
                        it->setForeground(0, COLOR_ERROR_TEXT.color);
                        it->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                        it->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                        it->setToolTip(0, tip);
                        it->setToolTip(STATUS_COLUMN, tip);
                    } else if (ms && ms->warning) {
                        const QString tip = errorText(*ms->warning, &d);
                        it->setText(STATUS_COLUMN, QString::fromUtf8("⚠"));
                        it->setForeground(STATUS_COLUMN, COLOR_WARNING.color);
                        it->setToolTip(0, tip);
                        it->setToolTip(STATUS_COLUMN, tip);
                    }
                }
            }
            for (const auto& p : el.patterns()) {
                auto* it = make(root, QString::fromStdString(p.name()), "instancePattern", QString::fromStdString(p.id()), el.id());
                it->setIcon(0, commandIcon("asmPattern"));
                if (p.suppressed()) it->setForeground(0, COLOR_DISABLED_TEXT.color);
                if (inactive.count(p.id())) {
                    markInactive(it);
                } else if (const auto* ps = a ? a->patternStatus(p.id()) : nullptr; ps && ps->error) {
                    const QString tip = errorText(*ps->error, &d);
                    it->setForeground(0, COLOR_ERROR_TEXT.color);
                    it->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                    it->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                    it->setToolTip(0, tip);
                    it->setToolTip(STATUS_COLUMN, tip);
                }
                byPath[p.id()] = it;
            }
            if (a)
                for (const auto& e : a->instances) {
                    if (e.depth == 0) continue;
                    const std::string parent = e.path.substr(0, e.path.rfind('/'));
                    auto pit = byPath.find(parent);
                    if (pit == byPath.end()) continue;
                    auto* it = make(pit->second, QString::fromStdString(e.name), "subinstance", QString::fromStdString(e.path), el.id());
                    it->setIcon(0, commandIcon(e.kind == "assembly" ? "assembly" : "part"));
                    byPath[e.path] = it;
                    decorateInstance(it, &e, false, e.hidden);
                }
            if (a && partConstruction_)
                for (const auto& e : a->instances) {
                    if (!e.state || e.error || !e.pattern.empty() || !e.connection.empty()) continue;
                    auto pit = byPath.find(e.path);
                    if (pit == byPath.end()) continue;
                    auto* group = make(pit->second, txt("ui.tree.construction"), "constructionGroup", QString::fromStdString(e.path), el.id());
                    const int pe = e.file.empty() ? d.elementIndex(e.element) : -1;
                    auto nameOf = [&](const std::string& id) {
                        const auto f = pe >= 0 ? d.elements()[size_t(pe)].find(id) : nullptr;
                        return QString::fromStdString(f ? f->name() : id);
                    };
                    auto add = [&](const QString& text, const char* kind, const std::string& name) {
                        pinEye(make(group, text, kind, QString::fromStdString(e.path + "/" + name), el.id()), kind);
                    };
                    for (const auto& [id, name] : DATUM_PLANES) add(QString::fromUtf8(txt(name)), "partPlane", id);
                    for (const auto& [id, name] : DATUM_AXES) add(QString::fromUtf8(txt(name)), "partAxis", id);
                    add(txt("ui.common.origin"), "partOrigin", "origin");
                    for (const auto& [id, pl] : e.state->planes) add(nameOf(id), "partPlane", id);
                    for (const auto& [id, ax] : e.state->axes) add(nameOf(id), "partAxis", id);
                    for (const auto& [id, cs] : e.state->csys) add(nameOf(id), "partOrigin", id);
                    for (const auto& g : e.state->gears) add(nameOf(g.feature) + txt("ui.tree.pitchCylinder"), "partAxis", g.feature);
                    for (const auto& [id, sk] : e.state->sketches) add(nameOf(id) + txt("ui.common.plane2"), "partPlane", id);
                    const auto faceAxes = api_assembly::of(model_.session()).faceAxes(e.path);
                    if (!faceAxes.empty()) {
                        auto* sub = make(group, txt("ui.tree.faceAxes"), "faceAxesGroup", QString::fromStdString(e.path), el.id());
                        for (const auto& fa : faceAxes)
                            pinEye(make(sub, faceAxisCaption(model_.session(), fa), "partAxis", QString::fromStdString(fa.ref), el.id()), "partAxis");
                        defaults.push_back({sub, false});
                    }
                }
            if (a && partConstruction_) {
                const auto nested = api_geometry::of(model_.session()).nestedReferenceGeometry();
                for (const auto& e : a->instances) {
                    if (e.kind != "assembly" || e.error || !e.pattern.empty()) continue;
                    auto pit = byPath.find(e.path);
                    if (pit == byPath.end()) continue;
                    QTreeWidgetItem* group = nullptr;
                    for (const auto& nd : nested) {
                        if (nd.node != e.path) continue;
                        if (!group) group = make(pit->second, txt("ui.tree.construction"), "constructionGroup", QString::fromStdString(e.path), el.id());
                        const bool plane = nd.kind == regen::AssemblyDatum::Kind::Plane || nd.kind == regen::AssemblyDatum::Kind::Sketch;
                        const char* kind = plane ? "partPlane" : nd.kind == regen::AssemblyDatum::Kind::Axis ? "partAxis" : "partOrigin";
                        const QString text = QString::fromStdString(nd.name) +
                                             (nd.kind == regen::AssemblyDatum::Kind::Sketch ? QString(txt("ui.common.plane2")) : QString());
                        const std::string id = e.path + "/" + nd.id;
                        auto* it = make(group, text, kind, QString::fromStdString(id), el.id());
                        if (plane) {
                            pinEye(it, kind);
                            continue;
                        }
                        const bool shown = hiddenRefs_.count(id) == 0, axis = std::string(kind) == "partAxis";
                        it->setIcon(STATUS_COLUMN, commandIcon(shown ? "eye" : "eyeOff"));
                        it->setData(STATUS_COLUMN, Qt::UserRole, "refEye");
                        it->setToolTip(STATUS_COLUMN, axis ? txt(shown ? "ui.tree.refAxisShownHide" : "ui.tree.refAxisHiddenShow")
                                                           : txt(shown ? "ui.tree.refPointShownHide" : "ui.tree.refPointHiddenShow"));
                    }
                }
            }
        }

        const int limit = rollbackLimit(el);
        std::map<std::string, int> firstUse;
        for (size_t i = 0; i < el.features().size(); ++i)
            for (const std::string& s : sketchesOf(*el.features()[i]))
                if (!firstUse.count(s) && el.indexOf(s) >= 0) firstUse[s] = int(i);
        std::set<std::string> nested;
        for (const auto& [s, user] : firstUse) {
            const int si = el.indexOf(s);
            if (!(user > limit && si <= limit)) nested.insert(s);
        }
        bool belowEditing = false;
        auto decorate = [&](QTreeWidgetItem* it, const doc::Feature& f, int index) {
            const std::string iconMode = doc::isHelicalSweep(f) ? std::string("helix")
                                         : f.pattern() && f.pattern()->def().contains("mode") && f.pattern()->def()["mode"].is_string()
                                             ? f.pattern()->def()["mode"].get<std::string>()
                                         : f.pattern() && f.pattern()->def().contains("hem") ? std::string("hem")
                                         : f.pattern() && f.pattern()->def().contains("jog") ? std::string("jog")
                                         : f.pattern() && f.pattern()->def().contains("loft") ? std::string("loft")
                                                                                            : std::string();
            it->setIcon(0, featureIcon(doc::featureTypeName(f.type()), iconMode));
            if (!active) return;
            QString text = QString::fromStdString(f.name());
            if (f.sketchData())
                if (auto st = api_sketch::of(model_.session()).sketchState(f.id())) text = sketchPrefix(st->result.status) + text;
            it->setText(0, text);
            QFont font = it->font(0);
            regen::FeatureStatus status = regen::FeatureStatus::Ok;
            QStringList tips;
            if (pr) {
                auto fs = pr->featureStatus.find(f.id());
                if (fs != pr->featureStatus.end()) {
                    const regen::FeatureResult shown = shownFeatureStatus(el, f.id(), fs->second);
                    status = shown.status;
                    for (const auto& m : shown.messages) tips << errorText(m.e, &d, {}, true);
                }
            }
            if (belowEditing && !(editing && *editing == f.id())) status = regen::FeatureStatus::RolledBack;
            if (status == regen::FeatureStatus::Suppressed && !f.suppressed()) tips << txt("ui.tree.inactiveSuppressed");
            (void)index;
            switch (status) {
                case regen::FeatureStatus::Error:
                    it->setForeground(0, COLOR_ERROR_TEXT.color);
                    it->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                    it->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                    break;
                case regen::FeatureStatus::Warning:
                    it->setText(STATUS_COLUMN, QString::fromUtf8("⚠"));
                    it->setForeground(STATUS_COLUMN, COLOR_WARNING.color);
                    break;
                case regen::FeatureStatus::Suppressed: it->setForeground(0, COLOR_DISABLED_TEXT.color); break;
                case regen::FeatureStatus::RolledBack:
                    it->setForeground(0, COLOR_DISABLED_TEXT.color);
                    font.setItalic(true);
                    break;
                default: break;
            }
            if (status == regen::FeatureStatus::Suppressed || status == regen::FeatureStatus::Warning || status == regen::FeatureStatus::Error)
                it->setIcon(0, featureIcon(doc::featureTypeName(f.type()), iconMode,
                                           status == regen::FeatureStatus::Suppressed ? FeatureIconLook::Suppressed
                                           : status == regen::FeatureStatus::Warning  ? FeatureIconLook::Warning
                                                                                      : FeatureIconLook::Error));
            if (editing && *editing == f.id()) font.setBold(true);
            it->setFont(0, font);
            if (ctxFeatures.count(f.id()) && it->text(STATUS_COLUMN).isEmpty()) {
                it->setText(STATUS_COLUMN, QString::fromUtf8(ctxFrozen ? "→*" : "→"));
                it->setToolTip(STATUS_COLUMN, root->toolTip(0));
            }
            if ((f.sketchData() || f.type() == doc::FeatureType::Sketch3d) && it->text(STATUS_COLUMN).isEmpty()) {
                const bool shown = sketchShown(f.id());
                it->setIcon(STATUS_COLUMN, commandIcon(shown ? "eye" : "eyeOff"));
                it->setData(STATUS_COLUMN, Qt::UserRole, "sketchEye");
                it->setToolTip(STATUS_COLUMN, shown ? txt("ui.tree.sketchShownHide") : txt("ui.tree.sketchHiddenShow"));
            }
            if (f.type() == doc::FeatureType::Import && api::core(model_.session()).document().document->active().kind() == "part" &&
                it->text(STATUS_COLUMN).isEmpty()) {
                const bool shown = shownBases_.count(f.id()) > 0;
                it->setIcon(STATUS_COLUMN, commandIcon(shown ? "eye" : "eyeOff"));
                it->setData(STATUS_COLUMN, Qt::UserRole, "baseEye");
                it->setToolTip(STATUS_COLUMN, shown ? txt("ui.tree.baseBodyShownHide") : txt("ui.tree.baseBodyHiddenShowFor"));
                if (!shown) it->setForeground(0, COLOR_DISABLED_TEXT.color);
            }
            if (f.type() == doc::FeatureType::Plane && it->text(STATUS_COLUMN).isEmpty()) {
                const bool pinned = pinnedPlanes_.count(f.id()) > 0;
                it->setIcon(STATUS_COLUMN, commandIcon(pinned ? "eye" : "eyeOff"));
                it->setData(STATUS_COLUMN, Qt::UserRole, "eye");
            }
            if ((f.type() == doc::FeatureType::Axis || f.type() == doc::FeatureType::Point) && it->text(STATUS_COLUMN).isEmpty()) {
                const bool shown = hiddenRefs_.count(f.id()) == 0;
                const bool axis = f.type() == doc::FeatureType::Axis;
                it->setIcon(STATUS_COLUMN, commandIcon(shown ? "eye" : "eyeOff"));
                it->setData(STATUS_COLUMN, Qt::UserRole, "refEye");
                it->setToolTip(STATUS_COLUMN, axis ? (shown ? txt("ui.tree.refAxisShownHide") : txt("ui.tree.refAxisHiddenShow"))
                                                   : (shown ? txt("ui.tree.refPointShownHide") : txt("ui.tree.refPointHiddenShow")));
            }
            if (f.type() == doc::FeatureType::ConnectionCut && f.pattern() && f.pattern()->def()["owner"].contains("detached")) {
                tips.prepend(construe::app::text("ui.solution.detached",
                                                 {{"name", QString::fromStdString(f.pattern()->def()["owner"].value("name", std::string()))}}));
            } else if (f.type() == doc::FeatureType::ConnectionCut && f.pattern()) {
                it->setIcon(0, commandIcon("asmSolution"));
                tips.prepend(construe::app::text("ui.solution.owned",
                                                 {{"name", QString::fromStdString(f.pattern()->def()["owner"].value("name", std::string()))}}));
            }
            if (!tips.isEmpty()) {
                it->setToolTip(0, tips.join("\n"));
                it->setToolTip(STATUS_COLUMN, tips.join("\n"));
            }
        };
        int editingIndex = editing && active ? el.indexOf(*editing) : -1;
        for (size_t i = 0; i < el.features().size(); ++i) {
            const doc::Feature& f = *el.features()[i];
            if (nested.count(f.id())) continue;
            belowEditing = editingIndex >= 0 && int(i) > editingIndex;
            auto* row = make(root, QString::fromStdString(f.name()), "feature", QString::fromStdString(f.id()), el.id());
            decorate(row, f, int(i));
            if (f.type() == doc::FeatureType::Csys) {
                for (const char* pl : {"xy", "yz", "zx"})
                    make(row, QString::fromLatin1(pl).toUpper(), "plane", QString::fromStdString(csysPartName(f.id(), pl)), el.id())
                        ->setIcon(0, commandIcon("planeOffset"));
                for (const char* ax : {"x", "y", "z"})
                    make(row, QString::fromLatin1(ax).toUpper(), "axis", QString::fromStdString(csysPartName(f.id(), ax)), el.id())
                        ->setIcon(0, commandIcon("axisTwoPoints"));
                make(row, txt("ui.csys.origin"), "origin", QString::fromStdString(csysPartName(f.id(), {})), el.id());
                defaults.push_back({row, false});
            }
            if ((f.type() == doc::FeatureType::Connection || f.type() == doc::FeatureType::Frame) && active && el.isAssembly())
                if (const auto a = api_assembly::of(model_.session()).assembly())
                    for (const auto& e : a->instances)
                        if (e.connection == f.id() || e.frame == f.id()) {
                            auto* it = make(row, QString::fromStdString(e.name), "subinstance", QString::fromStdString(e.path), el.id());
                            it->setIcon(0, commandIcon("part"));
                        }
            if (f.type() == doc::FeatureType::Freeform && active) {
                for (const auto& b : freeformBindingRows(model_.session(), f.id())) {
                    auto* it = make(row, b.text, "freeformBinding", QString::fromStdString(f.id() + "#" + b.id), el.id());
                    if (b.lost) {
                        it->setText(STATUS_COLUMN, QString::fromUtf8("⚠"));
                        it->setForeground(STATUS_COLUMN, COLOR_WARNING.color);
                        it->setToolTip(0, txt("ui.freeform.supportLost"));
                        it->setToolTip(STATUS_COLUMN, txt("ui.freeform.supportLost"));
                    }
                }
            }
            bool hasSketch = false;
            for (const std::string& s : sketchesOf(f)) {
                if (el.indexOf(s) < 0) continue;
                hasSketch = true;
                const doc::Feature& sk = *el.find(s);
                const bool primary = nested.count(s) && firstUse[s] == int(i);
                auto* child = make(row, QString::fromStdString(sk.name()), "feature", QString::fromStdString(sk.id()), el.id());
                belowEditing = editingIndex >= 0 && el.indexOf(s) > editingIndex;
                decorate(child, sk, el.indexOf(s));
                if (!primary) {
                    child->setData(0, RefRole, true);
                    child->setIcon(STATUS_COLUMN, QIcon());
                    child->setData(STATUS_COLUMN, Qt::UserRole, QVariant());
                    child->setText(STATUS_COLUMN, QString::fromUtf8("↗"));
                    child->setToolTip(STATUS_COLUMN, txt("ui.tree.sharedSketchAlsoShownIn"));
                }
            }
            if (hasSketch) defaults.push_back({row, false});
        }
        if (active && !el.sections().empty() && !el.isAssembly()) addSectionsGroup(root, el);
        if (active && !el.studies().empty() && !el.isAssembly()) addStudiesGroup(root, el);
        auto inTree = [](const api::Json& a) { return api_annotations::Annotations::annotationInTree(a); };
        if (active && std::any_of(el.annotations().begin(), el.annotations().end(), inTree)) {
            auto* group = make(root, txt("ui.tree.annotations"), "annotations", "annotations", el.id());
            group->setIcon(0, commandIcon("pmiRoughness"));
            defaults.push_back({group, true});
            std::vector<api::AnnotationInfo> infos;
            if (auto r = api_annotations::of(model_.session()).annotations(api::StateRef::final())) infos = *r;
            const auto asmState = el.isAssembly() ? api_assembly::of(model_.session()).assembly() : nullptr;
            const std::set<std::string> inactive = asmState ? regen::inactiveObjects(el, *asmState) : std::set<std::string>{};
            for (const auto& a : el.annotations()) {
                if (!inTree(a)) continue;
                api::AnnotationInfo info;
                info.id = a["id"].get<std::string>();
                info.def = a;
                for (const auto& x : infos)
                    if (x.id == info.id) info = x;
                const std::string type = a["type"].get<std::string>();
                const char* icon = type == "roughness" ? "pmiRoughness" : type == "fit" ? "pmiFit" : type == "geometric" ? "pmiGeometric" : "pmiDatum";
                auto* it = make(group, annotationTitle(info), "annotation", QString::fromStdString(info.id), el.id());
                it->setIcon(0, commandIcon(icon));
                if (inactive.count(info.id)) {
                    it->setForeground(0, COLOR_DISABLED_TEXT.color);
                    it->setToolTip(0, txt("ui.tree.inactiveSuppressed"));
                } else if (info.error) {
                    const QString tip = errorText(*info.error, &d);
                    it->setForeground(0, COLOR_ERROR_TEXT.color);
                    it->setText(STATUS_COLUMN, QString::fromUtf8("ⓧ"));
                    it->setForeground(STATUS_COLUMN, COLOR_ERROR.color);
                    it->setToolTip(0, tip);
                    it->setToolTip(STATUS_COLUMN, tip);
                } else {
                    const bool hidden = hiddenAnnotations_.count(info.id) > 0;
                    it->setIcon(STATUS_COLUMN, commandIcon(hidden ? "eyeOff" : "eye"));
                    it->setData(STATUS_COLUMN, Qt::UserRole, "annotationEye");
                    it->setToolTip(STATUS_COLUMN, hidden ? txt("ui.tree.annotationHiddenShow") : txt("ui.tree.annotationShownHide"));
                }
            }
        }
    }
    for (const auto& [it, asmId] : specs) {
        const auto r = elementRoots.find(asmId);
        if (r == elementRoots.end() || r->second->parent()) continue;
        const int ai = d.elementIndex(asmId);
        if (ai < 0) continue;
        const auto& target = d.elements()[size_t(ai)];
        const int ni = d.elementIndex(it->data(0, IdRole).toString().toStdString());
        const bool spec = ni >= 0 && d.elements()[size_t(ni)].isSpecification();
        if (spec ? !target.isAssembly() : (target.isDrawing() || target.isSpecification())) continue;
        if (ni >= 0 && d.elements()[size_t(ni)].group() != target.group()) continue;
        r->second->addChild(takeTopLevelItem(indexOfTopLevelItem(it)));
    }
    for (const auto& el : d.elements()) {
        const auto r = elementRoots.find(el.id());
        if (el.folders().empty() || r == elementRoots.end()) continue;
        QTreeWidgetItem* root = r->second;
        auto findMember = [&](const std::string& id) {
            static const std::set<QString> kinds{"feature", "instance", "mate", "weld", "instancePattern"};
            QTreeWidgetItem* found = nullptr;
            auto walk = [&](auto&& self, QTreeWidgetItem* it) -> void {
                for (int i = 0; i < it->childCount() && !found; ++i) {
                    QTreeWidgetItem* c = it->child(i);
                    if (kinds.count(c->data(0, KindRole).toString()) && c->data(0, IdRole).toString().toStdString() == id) found = c;
                    else self(self, c);
                }
            };
            walk(walk, root);
            return found;
        };
        for (const auto& fo : el.folders()) {
            std::vector<QTreeWidgetItem*> members;
            for (const auto& m : fo.members)
                if (auto* it = findMember(m)) members.push_back(it);
            if (members.empty()) continue;
            QTreeWidgetItem* anchor = members.front();
            while (anchor->parent() != root) anchor = anchor->parent();
            auto* fi = new QTreeWidgetItem(QStringList{QString::fromStdString(fo.name), QString()});
            fi->setData(0, KindRole, "folder");
            fi->setData(0, IdRole, QString::fromStdString(fo.id));
            fi->setData(0, ElementRole, QString::fromStdString(el.id()));
            fi->setIcon(0, commandIcon("elementGroup"));
            root->insertChild(root->indexOfChild(anchor), fi);
            for (auto* m : members) fi->addChild(m->parent()->takeChild(m->parent()->indexOfChild(m)));
            fi->setExpanded(!fo.collapsed);
            defaults.push_back({fi, !fo.collapsed});
        }
    }
    for (const auto& g : d.elementGroups()) {
        std::vector<QTreeWidgetItem*> members;
        for (const auto& el : d.elements()) {
            if (el.group() != g.id) continue;
            if (auto r = elementRoots.find(el.id()); r != elementRoots.end() && !r->second->parent()) members.push_back(r->second);
        }
        if (members.empty()) continue;
        auto* gi = new QTreeWidgetItem(QStringList{QString::fromStdString(g.name), QString()});
        gi->setData(0, KindRole, "group");
        gi->setData(0, IdRole, QString::fromStdString(g.id));
        gi->setIcon(0, commandIcon("elementGroup"));
        gi->setToolTip(0, text("ui.tree.groupTip").arg(QString::fromStdString(g.name)));
        insertTopLevelItem(indexOfTopLevelItem(members.front()), gi);
        for (auto* m : members) gi->addChild(takeTopLevelItem(indexOfTopLevelItem(m)));
        defaults.push_back({gi, true});
    }
    for (auto [it, open] : defaults) {
        const QString k = expandKey(it);
        if (expanded_.count(k)) open = true;
        if (collapsed_.count(k)) open = false;
        it->setExpanded(open);
    }
    if (auto* a = activeElementItem())
        for (auto* p = a->parent(); p; p = p->parent()) p->setExpanded(true);
    if (!elementChanged && !before.empty())
        for (QTreeWidgetItemIterator i(this); *i; ++i)
            if (before.count(expandKey(*i)) && !after.count(expandKey(*i))) {
                (*i)->setSelected(true);
                after.insert(expandKey(*i));
            }
    }
    if (after != before) {
        selCause_ = elementChanged ? SelectionCause::Replace : SelectionCause::Restore;
        emit itemSelectionChanged();
        selCause_ = SelectionCause::Replace;
    }
    if (!query_.isEmpty()) applySearch();
    viewport()->update();
}

QTreeWidgetItem* FeatureTree::activeElementItem() const {
    const std::string active = api::core(model_.session()).document().document->active().id();
    std::function<QTreeWidgetItem*(QTreeWidgetItem*)> find = [&](QTreeWidgetItem* it) -> QTreeWidgetItem* {
        const QString k = it->data(0, KindRole).toString();
        if (k != "element" && k != "group") return nullptr;
        if (k == "element" && it->data(0, IdRole).toString().toStdString() == active) return it;
        for (int i = 0; i < it->childCount(); ++i)
            if (auto* f = find(it->child(i))) return f;
        return nullptr;
    };
    for (int i = 0; i < topLevelItemCount(); ++i)
        if (auto* f = find(topLevelItem(i))) return f;
    return nullptr;
}

QTreeWidgetItem* FeatureTree::itemByName(const QString& name) const {
    QTreeWidgetItem* found = nullptr;
    auto visit = [&](auto&& self, QTreeWidgetItem* it) -> void {
        if (found) return;
        if (!it->data(0, RefRole).toBool() && stripPrefixes(it->text(0)) == name) {
            found = it;
            return;
        }
        for (int i = 0; i < it->childCount(); ++i) self(self, it->child(i));
    };
    if (auto* a = activeElementItem()) visit(visit, a);
    for (int i = 0; i < topLevelItemCount() && !found; ++i) visit(visit, topLevelItem(i));
    return found;
}

QTreeWidgetItem* FeatureTree::itemById(const std::string& id) const {
    QTreeWidgetItem* found = nullptr;
    auto visit = [&](auto&& self, QTreeWidgetItem* it) -> void {
        if (found) return;
        const QString k = it->data(0, KindRole).toString();
        if (k != "element" && !it->data(0, RefRole).toBool() && it->data(0, IdRole).toString().toStdString() == id) {
            found = it;
            return;
        }
        for (int i = 0; i < it->childCount(); ++i) self(self, it->child(i));
    };
    if (auto* a = activeElementItem()) visit(visit, a);
    return found;
}

std::optional<std::string> FeatureTree::selectedId(const QString& kind) const {
    for (auto* it : selectedItems())
        if (it->data(0, KindRole).toString() == kind) return it->data(0, IdRole).toString().toStdString();
    return std::nullopt;
}

std::vector<std::string> FeatureTree::selectedIds(const QString& kind) const {
    std::vector<std::string> ids;
    for (QTreeWidgetItemIterator i(const_cast<FeatureTree*>(this)); *i; ++i)
        if ((*i)->isSelected() && (*i)->data(0, KindRole).toString() == kind) {
            const std::string id = (*i)->data(0, IdRole).toString().toStdString();
            if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        }
    return ids;
}

void FeatureTree::resetViewState() {
    expanded_.clear();
    collapsed_.clear();
    if (!shownBases_.empty()) {
        shownBases_.clear();
        emit baseVisibilityChanged();
    }
    if (!sketchShown_.empty() || !hiddenAnnotations_.empty()) {
        sketchShown_.clear();
        hiddenAnnotations_.clear();
        emit visibilityChanged();
    }
    if (originHidden_) {
        originHidden_ = false;
        emit originHiddenChanged(false);
    }
    if (!hiddenRefs_.empty()) {
        hiddenRefs_.clear();
        emit refVisibilityChanged();
    }
    if (pinnedPlanes_.empty()) return;
    pinnedPlanes_.clear();
    emit pinnedPlanesChanged();
}

bool FeatureTree::sketchShown(const std::string& id) const {
    const auto d = api::core(model_.session()).document().document;
    const auto f = d->active().find(id);
    if (!f || (!f->sketchData() && f->type() != doc::FeatureType::Sketch3d) || f->suppressed()) return false;
    if (auto it = sketchShown_.find(id); it != sketchShown_.end()) return it->second;
    const auto vis = api_features::of(model_.session()).visibleSketches();
    return std::find(vis.begin(), vis.end(), id) != vis.end();
}

std::vector<std::string> FeatureTree::shownSketches() const {
    std::vector<std::string> out;
    const auto d = api::core(model_.session()).document().document;
    const auto vis = api_features::of(model_.session()).visibleSketches();
    for (const auto& f : d->active().features()) {
        if ((!f->sketchData() && f->type() != doc::FeatureType::Sketch3d) || f->suppressed()) continue;
        const auto it = sketchShown_.find(f->id());
        if (it != sketchShown_.end() ? it->second : std::find(vis.begin(), vis.end(), f->id()) != vis.end()) out.push_back(f->id());
    }
    return out;
}

bool FeatureTree::writeVisible(const std::string& id, bool shown) {
    const auto d = api::core(model_.session()).document().document;
    const doc::Element& el = d->active();
    if (!el.find(id) && el.annotationIndex(id) < 0) return false;
    if (auto s = api_features::of(model_.session()).setVisible({id}, shown); !s) {
        emit commandFailed(s.error());
        return true;
    }
    rebuild();
    return true;
}

void FeatureTree::syncVisibility() {
    const auto d = api::core(model_.session()).document().document;
    const doc::Element& el = d->active();
    std::map<std::string, bool> sketches;
    std::set<std::string> annotations, refs, pins;
    for (const auto& [id, shown] : sketchShown_)
        if (!el.find(id)) sketches[id] = shown;
    for (const auto& id : hiddenAnnotations_)
        if (el.annotationIndex(id) < 0) annotations.insert(id);
    for (const auto& id : hiddenRefs_)
        if (!el.find(id)) refs.insert(id);
    for (const auto& id : pinnedPlanes_)
        if (!el.find(id)) pins.insert(id);
    for (const auto& [id, shown] : el.visibility()) {
        if (const auto f = el.find(id)) {
            if (f->type() == doc::FeatureType::Sketch || f->type() == doc::FeatureType::Sketch3d) sketches[id] = shown;
            else if (f->type() == doc::FeatureType::Plane && shown) pins.insert(id);
            else if ((f->type() == doc::FeatureType::Axis || f->type() == doc::FeatureType::Point) && !shown) refs.insert(id);
        } else if (el.annotationIndex(id) >= 0 && !shown) {
            annotations.insert(id);
        }
    }
    const bool vis = sketches != sketchShown_ || annotations != hiddenAnnotations_;
    const bool ref = refs != hiddenRefs_, pin = pins != pinnedPlanes_;
    sketchShown_ = std::move(sketches);
    hiddenAnnotations_ = std::move(annotations);
    hiddenRefs_ = std::move(refs);
    pinnedPlanes_ = std::move(pins);
    if (vis) emit visibilityChanged();
    if (ref) emit refVisibilityChanged();
    if (pin) emit pinnedPlanesChanged();
}

void FeatureTree::hideReferenceGeometry() {
    if (auto s = api_features::of(model_.session()).hideReferenceGeometry(); !s) {
        emit commandFailed(s.error());
        return;
    }
    for (auto& [id, shown] : sketchShown_) shown = false;
    pinnedPlanes_.clear();
    emit pinnedPlanesChanged();
    if (!originHidden_) {
        originHidden_ = true;
        emit originHiddenChanged(true);
    }
    rebuild();
}

void FeatureTree::folderToggled(QTreeWidgetItem* it, bool collapsed) {
    const std::string id = it->data(0, IdRole).toString().toStdString(), el = it->data(0, ElementRole).toString().toStdString();
    QTimer::singleShot(0, this, [this, id, el, collapsed] {
        if (api::core(model_.session()).document().document->active().id() != el) return;
        if (auto s = api_features::of(model_.session()).setFolderCollapsed(id, collapsed); !s) emit commandFailed(s.error());
    });
}

bool FeatureTree::dropIntoFolder(QTreeWidgetItem* dragged, const QPoint& at) {
    QTreeWidgetItem* t = itemAt(at);
    if (t && t->data(0, KindRole).toString() != "folder") t = t->parent();
    QTreeWidgetItem* from = dragged->parent();
    const bool inFolder = from && from->data(0, KindRole).toString() == "folder";
    if (t && t->data(0, KindRole).toString() != "folder") t = nullptr;
    if (t == from) return false;
    const auto d = api::core(model_.session()).document().document;
    auto members = [&](QTreeWidgetItem* f) {
        for (const auto& fo : d->active().folders())
            if (fo.id == f->data(0, IdRole).toString().toStdString()) return fo.members;
        return std::vector<std::string>{};
    };
    const std::string id = dragged->data(0, IdRole).toString().toStdString();
    auto& s = model_.session();
    if (t) {
        auto m = members(t);
        m.push_back(id);
        if (auto r = api_features::of(s).setFolderMembers(t->data(0, IdRole).toString().toStdString(), m); !r) emit commandFailed(r.error());
        return true;
    }
    if (!inFolder || d->active().kind() == "part") return false;
    auto m = members(from);
    std::erase(m, id);
    const std::string fid = from->data(0, IdRole).toString().toStdString();
    const Status r = m.empty() ? api_features::of(s).dissolveFolder(fid) : api_features::of(s).setFolderMembers(fid, m);
    if (!r) emit commandFailed(r.error());
    return true;
}

void FeatureTree::setSketchShown(const std::string& id, bool shown) {
    if (writeVisible(id, shown)) return;
    sketchShown_[id] = shown;
    emit visibilityChanged();
    rebuild();
}

std::vector<std::string> FeatureTree::shownBases() const {
    std::vector<std::string> out;
    const auto d = api::core(model_.session()).document().document;
    if (d->active().kind() != "part") return out;
    for (const auto& f : d->active().features())
        if (f->type() == doc::FeatureType::Import && !f->suppressed() && shownBases_.count(f->id())) out.push_back(f->id());
    return out;
}

void FeatureTree::setBaseShown(const std::string& id, bool shown) {
    if (shown) shownBases_.insert(id);
    else shownBases_.erase(id);
    emit baseVisibilityChanged();
    rebuild();
}

void FeatureTree::pinEye(QTreeWidgetItem* it, const char* kind) const {
    const bool pinned = pinnedPlanes_.count(it->data(0, IdRole).toString().toStdString()) > 0;
    const std::string k = kind;
    const char* on = k == "partPlane" ? "ui.tree.planePinnedVisible" : k == "partAxis" ? "ui.tree.axisPinnedVisible" : "ui.tree.pointPinnedVisible";
    const char* off = k == "partPlane" ? "ui.tree.planeShownOnHover3" : k == "partAxis" ? "ui.tree.axisShownOnHover" : "ui.tree.pointShownOnHover";
    it->setIcon(STATUS_COLUMN, commandIcon(pinned ? "eye" : "eyeOff"));
    it->setData(STATUS_COLUMN, Qt::UserRole, "eye");
    it->setToolTip(STATUS_COLUMN, txt(pinned ? on : off));
}

void FeatureTree::setRefHidden(const std::string& id, bool hidden) {
    if (hidden == (hiddenRefs_.count(id) > 0)) return;
    if (writeVisible(id, !hidden)) return;
    if (hidden)
        hiddenRefs_.insert(id);
    else
        hiddenRefs_.erase(id);
    emit refVisibilityChanged();
    rebuild();
}

void FeatureTree::setAnnotationHidden(const std::string& id, bool hidden) {
    if (writeVisible(id, !hidden)) return;
    if (hidden) hiddenAnnotations_.insert(id);
    else hiddenAnnotations_.erase(id);
    emit visibilityChanged();
    rebuild();
}

std::vector<std::pair<QTreeWidgetItem*, std::string>> FeatureTree::rows() const {
    std::vector<std::pair<QTreeWidgetItem*, std::string>> out;
    auto add = [&](QTreeWidgetItem* it) {
        if (it->data(0, KindRole).toString() == "feature") out.push_back({it, it->data(0, IdRole).toString().toStdString()});
    };
    if (auto* a = activeElementItem())
        for (int i = 0; i < a->childCount(); ++i) {
            QTreeWidgetItem* c = a->child(i);
            if (c->data(0, KindRole).toString() == "folder")
                for (int k = 0; k < c->childCount(); ++k) add(c->child(k));
            else
                add(c);
        }
    return out;
}

int FeatureTree::bottomOf(QTreeWidgetItem* it) const {
    if (QTreeWidgetItem* p = it->parent(); p && p->data(0, KindRole).toString() == "folder" && !p->isExpanded()) it = p;
    while (it->isExpanded() && it->childCount() > 0) it = it->child(it->childCount() - 1);
    return visualItemRect(it).bottom() + 1;
}

int FeatureTree::gapY(int gap) const {
    const auto r = rows();
    QTreeWidgetItem* a = activeElementItem();
    if (!a) return 0;
    if (gap <= 0 && !r.empty() && api::core(model_.session()).document().document->active().isAssembly()) return visualItemRect(r.front().first).top();
    if (gap <= 0 || r.empty()) {
        QTreeWidgetItem* basis = a->childCount() ? a->child(0) : a;
        return a->isExpanded() ? bottomOf(basis) : visualItemRect(a).bottom() + 1;
    }
    return bottomOf(r[std::min<size_t>(size_t(gap), r.size()) - 1].first);
}

int FeatureTree::barY() const {
    const auto docPtr = api::core(model_.session()).document().document;
    const auto& el = docPtr->active();
    const auto r = rows();
    int gap = int(r.size());
    if (el.rollback().kind == doc::Rollback::Kind::Start) gap = 0;
    else if (el.rollback().kind == doc::Rollback::Kind::After) {
        gap = 0;
        for (size_t i = 0; i < r.size(); ++i) {
            if (r[i].second == el.rollback().feature) gap = int(i) + 1;
            for (int c = 0; c < r[i].first->childCount(); ++c)
                if (r[i].first->child(c)->data(0, IdRole).toString().toStdString() == el.rollback().feature) gap = int(i);
        }
    }
    return gapY(gap);
}

int FeatureTree::gapIndexAt(int y) const {
    const int n = int(rows().size());
    int best = 0, bestD = 1 << 30;
    for (int g = 0; g <= n; ++g) {
        const int dd = std::abs(gapY(g) - y);
        if (dd < bestD) bestD = dd, best = g;
    }
    return best;
}

std::vector<QTreeWidgetItem*> FeatureTree::instanceRows() const {
    std::vector<QTreeWidgetItem*> out;
    auto add = [&](QTreeWidgetItem* it) {
        if (it->data(0, KindRole).toString() == "instance") out.push_back(it);
    };
    if (auto* a = activeElementItem())
        for (int i = 0; i < a->childCount(); ++i) {
            QTreeWidgetItem* c = a->child(i);
            if (c->data(0, KindRole).toString() == "folder")
                for (int k = 0; k < c->childCount(); ++k) add(c->child(k));
            else
                add(c);
        }
    return out;
}

int FeatureTree::instanceGapY(int gap) const {
    const auto r = instanceRows();
    if (r.empty()) return 0;
    if (gap <= 0) return visualItemRect(r.front()).top();
    return bottomOf(r[std::min<size_t>(size_t(gap), r.size()) - 1]);
}

int FeatureTree::instanceGapAt(int y) const {
    const int n = int(instanceRows().size());
    int best = 0, bestD = 1 << 30;
    for (int g = 0; g <= n; ++g) {
        const int dd = std::abs(instanceGapY(g) - y);
        if (dd < bestD) bestD = dd, best = g;
    }
    return best;
}

std::optional<std::pair<std::string, Status>> FeatureTree::instanceDropAt(int gap) const {
    const auto r = instanceRows();
    int from = -1;
    for (size_t i = 0; i < r.size(); ++i)
        if (r[i]->data(0, IdRole).toString().toStdString() == pressInstance_) from = int(i);
    if (from < 0 || gap == from || gap == from + 1) return std::nullopt;
    const std::string& id = pressInstance_;
    const std::string before = gap < int(r.size()) ? r[size_t(gap)]->data(0, IdRole).toString().toStdString() : std::string();
    auto next = api_assembly::of(model_.session()).reorderedInstances(id, before);
    return std::pair<std::string, Status>{before, next ? okStatus() : Status(next.error())};
}

QRect FeatureTree::rollbackBarRect() const {
    const int y = barY();
    return QRect(0, y - 2, viewport()->width(), ROLLBACK_BAR_H_PX + 2);
}

std::optional<int> FeatureTree::gapYAfter(const QString& featureName) const {
    const auto r = rows();
    for (size_t i = 0; i < r.size(); ++i)
        if (stripPrefixes(r[i].first->text(0)) == featureName) return gapY(int(i) + 1);
    return std::nullopt;
}

std::optional<int> FeatureTree::gapYBefore(const QString& featureName) const {
    const auto r = rows();
    for (size_t i = 0; i < r.size(); ++i)
        if (stripPrefixes(r[i].first->text(0)) == featureName) return gapY(int(i));
    return std::nullopt;
}

int FeatureTree::gapYStart() const { return gapY(0); }
int FeatureTree::gapYEnd() const { return gapY(int(rows().size())); }

FeatureTree::DependentsChoice FeatureTree::askDeleteDependents(const std::vector<TreeNodeRef>& deps, size_t removed) {
    constexpr size_t DELETE_DEPENDENTS_LISTED = 10;
    QStringList lines;
    for (size_t i = 0; i < deps.size() && i < DELETE_DEPENDENTS_LISTED; ++i)
        lines << QString::fromUtf8("«") + deps[i].name + QString::fromUtf8("»");
    if (deps.size() > DELETE_DEPENDENTS_LISTED)
        lines << text("ui.delete.dependentsMore", {{"count", QString::number(deps.size() - DELETE_DEPENDENTS_LISTED)}});
    QMessageBox box(QMessageBox::Question, txt("ui.delete.dependentsTitle"),
                    text("ui.delete.dependentsAsk", {{"count", QString::number(deps.size())}}) + "\n\n" + lines.join("\n"),
                    QMessageBox::NoButton, this);
    box.setObjectName("deleteDependentsBox");
    QAbstractButton* with = box.addButton(txt("ui.delete.withDependents"), QMessageBox::DestructiveRole);
    QAbstractButton* only = box.addButton(txt(removed == 1 ? "ui.delete.onlyThis" : "ui.delete.onlySelected"), QMessageBox::AcceptRole);
    QAbstractButton* cancel = box.addButton(txt("ui.common.cancel"), QMessageBox::RejectRole);
    with->setObjectName("deleteWithDependents");
    only->setObjectName("deleteOnlySelected");
    cancel->setObjectName("deleteCancel");
    box.setDefaultButton(qobject_cast<QPushButton*>(cancel));
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() == with) return DependentsChoice::WithDependents;
    if (box.clickedButton() == only) return DependentsChoice::OnlySelected;
    return DependentsChoice::Cancel;
}

std::vector<TreeNodeRef> FeatureTree::driveWheelInstances(const doc::Element& el, const std::vector<TreeNodeRef>& removed) {
    std::vector<TreeNodeRef> out;
    auto listed = [&](const std::string& id) {
        auto same = [&](const TreeNodeRef& n) { return n.kind == "instance" && n.id == id; };
        return std::any_of(removed.begin(), removed.end(), same) || std::any_of(out.begin(), out.end(), same);
    };
    for (const auto& n : removed) {
        if (n.kind != "feature") continue;
        const auto f = el.find(n.id);
        if (!f || f->type() != doc::FeatureType::Drive || !f->pattern()) continue;
        for (const auto& w : f->pattern()->def().value("wheels", Json::array())) {
            const std::string ref = w.value("ref", std::string());
            const auto slash = ref.rfind('/');
            if (slash == std::string::npos || slash == 0) continue;
            const std::string id = ref.substr(0, slash);
            const auto in = std::find_if(el.instances().begin(), el.instances().end(), [&](const doc::Instance& x) { return x.id() == id; });
            if (in == el.instances().end() || listed(id)) continue;
            out.push_back({"instance", id, QString::fromStdString(in->name().empty() ? id : in->name())});
        }
    }
    return out;
}

FeatureTree::DependentsChoice FeatureTree::askDeleteDriveWheels(size_t wheels) {
    QMessageBox box(QMessageBox::Question, txt("ui.delete.dependentsTitle"), text("ui.delete.driveWheelsAsk", {{"count", QString::number(wheels)}}),
                    QMessageBox::NoButton, this);
    box.setObjectName("deleteDriveWheelsBox");
    QAbstractButton* withWheels = box.addButton(txt("ui.delete.withDriveWheels"), QMessageBox::DestructiveRole);
    QAbstractButton* keep = box.addButton(txt("ui.delete.keepDriveWheels"), QMessageBox::AcceptRole);
    QAbstractButton* cancel = box.addButton(txt("ui.common.cancel"), QMessageBox::RejectRole);
    withWheels->setObjectName("deleteDriveWithWheels");
    keep->setObjectName("deleteDriveKeepWheels");
    cancel->setObjectName("deleteCancel");
    box.setDefaultButton(qobject_cast<QPushButton*>(keep));
    box.setEscapeButton(cancel);
    box.exec();
    if (box.clickedButton() == withWheels) return DependentsChoice::WithDependents;
    if (box.clickedButton() == keep) return DependentsChoice::OnlySelected;
    return DependentsChoice::Cancel;
}

bool FeatureTree::openSketchKept(const std::string& id) {
    const auto open = api::core(model_.session()).editContext().sketch;
    if (!open || *open != id) return false;
    emit message(txt("ui.tree.openSketchKept"), false);
    return true;
}

bool FeatureTree::rollbackKept(const doc::Rollback& rb) {
    const auto open = api::core(model_.session()).editContext().sketch;
    if (!open) return false;
    const auto d = api::core(model_.session()).document().document;
    const int at = d->active().indexOf(*open);
    if (at < 0) return false;
    const bool hides = rb.kind == doc::Rollback::Kind::Start || (rb.kind == doc::Rollback::Kind::After && d->active().indexOf(rb.feature) < at);
    if (hides) emit message(txt("ui.tree.openSketchKept"), false);
    return hides;
}

void FeatureTree::sendRollbackForGap(int gap) {
    const auto docPtr = api::core(model_.session()).document().document;
    const auto& el = docPtr->active();
    const auto r = rows();
    doc::Rollback rb;
    if (gap >= int(r.size())) rb = {doc::Rollback::Kind::End, {}};
    else if (gap == 0) rb = {doc::Rollback::Kind::Start, {}};
    else rb = {doc::Rollback::Kind::After, r[size_t(gap) - 1].second};
    if (rb.kind == doc::Rollback::Kind::After && el.indexOf(rb.feature) == int(el.features().size()) - 1) rb = {doc::Rollback::Kind::End, {}};
    if (rb == el.rollback() || rollbackKept(rb)) return;
    auto s = api_features::of(model_.session()).setRollback(rb);
    if (!s) emit commandFailed(s.error());
}

std::vector<std::string> FeatureTree::rowBlock(QTreeWidgetItem* row) const {
    std::vector<std::string> ids{row->data(0, IdRole).toString().toStdString()};
    for (int c = 0; c < row->childCount(); ++c)
        if (!row->child(c)->data(0, RefRole).toBool()) ids.push_back(row->child(c)->data(0, IdRole).toString().toStdString());
    return ids;
}

void FeatureTree::sendMoveForGap(int gap) {
    const auto r = rows();
    int from = -1;
    for (size_t i = 0; i < r.size(); ++i)
        if (r[i].first == pressRow_) from = int(i);
    if (from < 0 || gap == from || gap == from + 1) return;
    const auto docPtr = api::core(model_.session()).document().document;
    const auto& el = docPtr->active();
    const auto block = rowBlock(pressRow_);
    std::vector<std::string> rest;
    for (const auto& f : el.features())
        if (std::find(block.begin(), block.end(), f->id()) == block.end()) rest.push_back(f->id());
    int index = int(rest.size());
    if (gap < int(r.size())) {
        int first = int(el.features().size());
        for (const auto& id : rowBlock(r[size_t(gap)].first)) first = std::min(first, el.indexOf(id));
        if (first < int(el.features().size()))
            index = int(std::find(rest.begin(), rest.end(), el.features()[size_t(first)]->id()) - rest.begin());
    }
    auto s = api_features::of(model_.session()).moveFeatures(block, index);
    if (!s) emit commandFailed(s.error());
}

std::string faceCreator(const doc::Element& el, const std::string& base) {
    std::vector<std::string> starts;
    const std::string head = "merge(";
    if (base.rfind(head, 0) == 0 && base.size() > head.size() && base.back() == ')') {
        const std::string inner = base.substr(head.size(), base.size() - head.size() - 1);
        int depth = 0;
        size_t from = 0;
        for (size_t i = 0; i <= inner.size(); ++i) {
            const char ch = i < inner.size() ? inner[i] : ',';
            if (ch == '(' || ch == '{') ++depth;
            else if (ch == ')' || ch == '}') --depth;
            else if (ch == ',' && depth == 0) {
                starts.push_back(inner.substr(from, i - from));
                from = i + 1;
            }
        }
    } else {
        starts.push_back(base);
    }
    std::string best;
    int bestIndex = -1;
    for (const auto& m : starts) {
        const std::string id = m.substr(0, m.find('.'));
        const int i = el.indexOf(id);
        if (i >= 0 && (bestIndex < 0 || i < bestIndex)) best = id, bestIndex = i;
    }
    return best;
}

std::string treeRowOf(const PickTarget& t, const TreeRowSource& src) {
    using K = PickTarget::Kind;
    auto has = [&](const std::string& id) { return !id.empty() && (!src.hasRow || src.hasRow(id)); };
    auto instanceRow = [&](std::string path) -> std::string {
        while (!path.empty()) {
            if (has(path)) return path;
            const auto slash = path.rfind('/');
            if (slash == std::string::npos) break;
            path.resize(slash);
        }
        return {};
    };
    if (isInstanceLevel(t)) return instanceRow(t.body);
    const bool bodyObject = t.kind == K::Face || t.kind == K::Edge || t.kind == K::Vertex;
    const auto slash = t.body.rfind('/');
    if (bodyObject && slash != std::string::npos && slash > 0) return instanceRow(t.body.substr(0, slash));
    std::string row;
    if (t.kind == K::Face && src.element && src.faceBase) {
        row = faceCreator(*src.element, src.faceBase(t.body, t.name));
    } else if (t.kind == K::Edge && src.element && src.edgeFaceBases) {
        const auto [fa, fb] = src.edgeFaceBases(t.body, t.name);
        const std::string a = faceCreator(*src.element, fa), b = faceCreator(*src.element, fb);
        row = a.empty() ? b : b.empty() ? a : src.element->indexOf(b) > src.element->indexOf(a) ? b : a;
    } else if (t.kind == K::SketchEntity || t.kind == K::Region) {
        row = t.body;
    } else if ((t.kind == K::Plane || t.kind == K::Axis || t.kind == K::Origin) && t.body.empty()) {
        row = t.name;
    } else if (t.kind == K::Weld) {
        row = t.name;
    }
    return has(row) ? row : std::string();
}

bool doubleClickOpensRow(const PickTarget& t) {
    return t.kind != PickTarget::Kind::None && t.kind != PickTarget::Kind::Edge && t.body.find('/') == std::string::npos;
}

TreeRowHighlight treeRowHighlightOf(const QString& kind, const doc::Feature* f) {
    using H = TreeRowHighlight;
    if (kind == "plane" || kind == "axis" || kind == "origin" || kind == "partPlane" || kind == "partAxis" || kind == "partOrigin") return H::Object;
    if (kind == "feature") {
        if (f && (f->type() == doc::FeatureType::Axis || f->type() == doc::FeatureType::Plane)) return H::Object;
        if (f && f->type() == doc::FeatureType::Sketch && f->sketchData()) return H::Sketch;
        return H::FeatureGeometry;
    }
    if (kind == "instance" || kind == "subinstance" || kind == "instancePattern") return H::InstanceFaces;
    if (kind == "mate") return H::MateRefs;
    if (kind == "weld") return H::Weld;
    if (kind == "section") return H::SectionPlane;
    return H::None;
}

void FeatureTree::setFaceFeature(const std::string& id) {
    if (id == faceFeature_) return;
    faceFeature_ = id;
    if (auto* it = id.empty() ? nullptr : itemById(id)) {
        for (auto* p = it->parent(); p; p = p->parent()) p->setExpanded(true);
        scrollToItem(it);
    }
    viewport()->update();
}

void FeatureTree::setBasisPinned(const std::string& id, bool pinned) {
    if (pinned == (pinnedPlanes_.count(id) > 0)) return;
    if (writeVisible(id, pinned)) return;
    if (pinned) pinnedPlanes_.insert(id);
    else pinnedPlanes_.erase(id);
    emit pinnedPlanesChanged();
    rebuild();
}

void FeatureTree::setHoverFeature(const std::string& id) {
    if (id == hoverFeature_) return;
    hoverFeature_ = id;
    viewport()->update();
}

QColor FeatureTree::rollbackBarColor() const {
    const auto d = api::core(model_.session()).document().document;
    if (d && d->active().rollback().kind == doc::Rollback::Kind::End) return QColor(Qt::transparent);
    return COLOR_ROLLBACK.color;
}

bool FeatureTree::hasRollbackBar() const {
    return !rows().empty();
}

std::vector<QTreeWidgetItem*> FeatureTree::elementSiblings() const {
    QTreeWidgetItem* node = nullptr;
    std::function<void(QTreeWidgetItem*)> find = [&](QTreeWidgetItem* it) {
        if (node) return;
        if (it->data(0, KindRole).toString() == "element" && it->data(0, IdRole).toString().toStdString() == pressElement_) node = it;
        for (int i = 0; i < it->childCount() && !node; ++i) find(it->child(i));
    };
    for (int i = 0; i < topLevelItemCount() && !node; ++i) find(topLevelItem(i));
    std::vector<QTreeWidgetItem*> out;
    if (!node) return out;
    QTreeWidgetItem* parent = node->parent();
    const int n = parent ? parent->childCount() : topLevelItemCount();
    for (int i = 0; i < n; ++i) {
        QTreeWidgetItem* c = parent ? parent->child(i) : topLevelItem(i);
        if (c->data(0, KindRole).toString() == "element") out.push_back(c);
    }
    return out;
}

int FeatureTree::elementGapY(const std::vector<QTreeWidgetItem*>& sib, int gap) const {
    if (sib.empty()) return 0;
    if (gap < int(sib.size())) return visualItemRect(sib[size_t(gap)]).top();
    return bottomOf(sib.back());
}

int FeatureTree::elementGapAt(const std::vector<QTreeWidgetItem*>& sib, int y) const {
    int best = 0, bestD = 1 << 30;
    for (int g = 0; g <= int(sib.size()); ++g) {
        const int dd = std::abs(elementGapY(sib, g) - y);
        if (dd < bestD) bestD = dd, best = g;
    }
    return best;
}

void FeatureTree::sendElementMove(const std::vector<QTreeWidgetItem*>& sib, int gap) {
    int from = -1;
    for (size_t i = 0; i < sib.size(); ++i)
        if (sib[i]->data(0, IdRole).toString().toStdString() == pressElement_) from = int(i);
    if (from < 0 || gap == from || gap == from + 1) return;
    const auto docPtr = api::core(model_.session()).document().document;
    const int i = docPtr->elementIndex(pressElement_);
    if (i < 0) return;
    int index = 0;
    if (gap < int(sib.size())) {
        const int j = docPtr->elementIndex(sib[size_t(gap)]->data(0, IdRole).toString().toStdString());
        index = i < j ? j - 1 : j;
    } else {
        const int j = docPtr->elementIndex(sib.back()->data(0, IdRole).toString().toStdString());
        index = i < j ? j : j + 1;
    }
    index = std::clamp(index, 0, int(docPtr->elements().size()) - 1);
    if (index == i) return;
    if (auto s = api_elements::of(model_.session()).moveElement(pressElement_, index); !s) emit commandFailed(s.error());
}

QTreeWidgetItem* FeatureTree::pressedNode() const {
    const QString kind = pressGroup_ ? "group" : "element";
    std::function<QTreeWidgetItem*(QTreeWidgetItem*)> find = [&](QTreeWidgetItem* it) -> QTreeWidgetItem* {
        if (it->data(0, KindRole).toString() == kind && it->data(0, IdRole).toString().toStdString() == pressElement_) return it;
        for (int i = 0; i < it->childCount(); ++i)
            if (auto* f = find(it->child(i))) return f;
        return nullptr;
    };
    for (int i = 0; i < topLevelItemCount(); ++i)
        if (auto* f = find(topLevelItem(i))) return f;
    return nullptr;
}

bool FeatureTree::pressNested() const {
    const QTreeWidgetItem* n = pressedNode();
    return n && n->parent() && n->parent()->data(0, KindRole).toString() == "element";
}

std::vector<FeatureTree::ElementSlot> FeatureTree::elementSlots() const {
    std::vector<ElementSlot> out;
    QTreeWidgetItem* last = nullptr;
    for (int i = 0; i < topLevelItemCount(); ++i) {
        QTreeWidgetItem* t = topLevelItem(i);
        const QString k = t->data(0, KindRole).toString();
        if (k != "element" && k != "group") continue;
        const QRect r = visualItemRect(t);
        out.push_back({r.top(), {}, t->data(0, IdRole).toString().toStdString(), {}});
        last = t;
        if (k != "group" || pressGroup_) continue;
        const std::string g = t->data(0, IdRole).toString().toStdString();
        out.push_back({r.center().y(), g, {}, r});
        if (!t->isExpanded()) continue;
        for (int c = 0; c < t->childCount(); ++c)
            if (t->child(c)->data(0, KindRole).toString() == "element")
                out.push_back({visualItemRect(t->child(c)).top(), g, t->child(c)->data(0, IdRole).toString().toStdString(), {}});
    }
    if (last) out.push_back({bottomOf(last), {}, {}, {}});
    return out;
}

int FeatureTree::elementSlotAt(const std::vector<ElementSlot>& places, int y) {
    int best = -1, bestD = 1 << 30;
    for (int i = 0; i < int(places.size()); ++i)
        if (const int dd = std::abs(places[size_t(i)].y - y); dd < bestD) bestD = dd, best = i;
    return best;
}

void FeatureTree::sendElementPlace(const ElementSlot& slot) {
    if (slot.before == pressElement_) return;
    const auto docPtr = api::core(model_.session()).document().document;
    auto s = pressGroup_ ? api_elements::of(model_.session()).moveElementGroup(pressElement_, slot.before)
                         : api_elements::of(model_.session()).placeElement(pressElement_, slot.group, slot.before);
    if (!s) emit commandFailed(s.error());
}

void FeatureTree::paintEvent(QPaintEvent* e) {
    QTreeWidget::paintEvent(e);
    QPainter p(viewport());
    if (!faceFeature_.empty())
        if (auto* it = itemById(faceFeature_)) {
            QColor c = COLOR_SELECTED.color;
            c.setAlphaF(0.25);
            p.fillRect(QRect(0, visualItemRect(it).top(), viewport()->width(), visualItemRect(it).height()), c);
        }
    if (!hoverFeature_.empty())
        if (auto* it = itemById(hoverFeature_); it && !visualItemRect(it).isEmpty()) {
            QColor c = COLOR_HOVER.color;
            c.setAlphaF(0.25);
            p.fillRect(QRect(0, visualItemRect(it).top(), viewport()->width(), visualItemRect(it).height()), c);
        }
    if (hasRollbackBar()) p.fillRect(QRect(0, barY() - 1, viewport()->width(), ROLLBACK_BAR_H_PX), rollbackBarColor());
    if (draggingBar_) {
        QColor c = COLOR_ROLLBACK.color;
        c.setAlphaF(0.5);
        p.fillRect(QRect(0, gapY(gapIndexAt(dragY_)) - 1, viewport()->width(), ROLLBACK_BAR_H_PX), c);
    }
    if (draggingRow_) p.fillRect(QRect(0, gapY(gapIndexAt(dragY_)) - 1, viewport()->width(), ROLLBACK_BAR_H_PX), COLOR_SELECTED.color);
    if (draggingElement_ && pressNested()) {
        const auto sib = elementSiblings();
        p.fillRect(QRect(0, elementGapY(sib, elementGapAt(sib, dragY_)) - 1, viewport()->width(), ROLLBACK_BAR_H_PX), COLOR_SELECTED.color);
    } else if (draggingElement_) {
        const auto places = elementSlots();
        if (const int k = elementSlotAt(places, dragY_); k >= 0) {
            const auto& sl = places[size_t(k)];
            if (sl.onto.isNull()) p.fillRect(QRect(0, sl.y - 1, viewport()->width(), ROLLBACK_BAR_H_PX), COLOR_SELECTED.color);
            else p.setPen(QPen(COLOR_SELECTED.color, ROLLBACK_BAR_H_PX)), p.setBrush(Qt::NoBrush), p.drawRect(sl.onto.adjusted(1, 1, -1, -1));
        }
    }
    if (draggingInstance_) {
        const int g = instanceGapAt(dragY_);
        const auto drop = instanceDropAt(g);
        p.fillRect(QRect(0, instanceGapY(g) - 1, viewport()->width(), ROLLBACK_BAR_H_PX),
                   drop && !drop->second ? COLOR_ERROR.color : COLOR_SELECTED.color);
    }
}

bool FeatureTree::activateElementOf(QTreeWidgetItem* it) {
    const std::string el = it->data(0, ElementRole).toString().toStdString();
    const auto docPtr = api::core(model_.session()).document().document;
    if (el.empty() || el == docPtr->active().id()) return false;
    if (elementSwitchBlocked_) {
        emit message(txt("ui.tree.panelOpen"), false);
        return true;
    }
    auto s = api_elements::of(model_.session()).setActiveElement(el);
    if (!s) emit commandFailed(s.error());
    return true;
}

void FeatureTree::mousePressEvent(QMouseEvent* e) {
    selCause_ = (e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) ? SelectionCause::Add : SelectionCause::Replace;
    const int y = int(e->position().y());
    QTreeWidgetItem* it = itemAt(e->position().toPoint());
    pressElement_.clear();
    if (commandsEnabled_ && e->button() == Qt::LeftButton && hasRollbackBar() && std::abs(y - barY()) <= 3) {
        draggingBar_ = true;
        dragY_ = y;
        viewport()->update();
        return;
    }
    if (e->button() == Qt::LeftButton && it) {
        const bool onArrow = e->position().x() < visualItemRect(it).left();
        const QString kindAt = it->data(0, KindRole).toString(), idAt = it->data(0, IdRole).toString();
        if (!onArrow && commandsEnabled_ && (kindAt == "element" || kindAt == "group"))
            pressElement_ = idAt.toStdString(), pressGroup_ = kindAt == "group", pressPos_ = e->position().toPoint();
        const bool addObject = (e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) && kindAt == "element";
        if (!onArrow && !addObject && activateElementOf(it)) {
            if (kindAt == "sheet") emit sheetSelected(idAt);
            if (kindAt == "view") emit viewSelected(idAt);
            if (kindAt == "dimension" || kindAt.startsWith("sheet"))
                if (QTreeWidgetItem* n = itemById(idAt.toStdString()); n && n->data(0, KindRole).toString() == kindAt) setCurrentItem(n);
            return;
        }
        if (!onArrow && kindAt == "sheet") emit sheetSelected(idAt);
        if (!onArrow && kindAt == "view") emit viewSelected(idAt);
        if (!onArrow && columnAt(int(e->position().x())) == STATUS_COLUMN && it->data(STATUS_COLUMN, Qt::UserRole).toString() == "instanceEye") {
            const std::string id = it->data(0, IdRole).toString().toStdString();
            const auto d = api::core(model_.session()).document().document;
            for (const auto& in : d->active().instances())
                if (in.id() == id)
                    if (auto s = api_assembly::of(model_.session()).setInstanceFlags(id, Json{{"hidden", !in.hidden()}}); !s) emit commandFailed(s.error());
            return;
        }
        if (!onArrow && columnAt(int(e->position().x())) == STATUS_COLUMN && it->data(STATUS_COLUMN, Qt::UserRole).toString() == "sectionEye") {
            const std::string id = it->data(0, IdRole).toString().toStdString();
            for (const auto& si : api_sections::of(model_.session()).sections())
                if (si.id == id) {
                    auto s = api_sections::of(model_.session()).setSectionHidden(id, !si.hidden);
                    if (!s) emit commandFailed(s.error());
                }
            return;
        }
        if (!onArrow && columnAt(int(e->position().x())) == STATUS_COLUMN && it->data(STATUS_COLUMN, Qt::UserRole).toString() == "sketchEye") {
            const std::string id = it->data(0, IdRole).toString().toStdString();
            setSketchShown(id, !sketchShown(id));
            return;
        }
        if (!onArrow && columnAt(int(e->position().x())) == STATUS_COLUMN && it->data(STATUS_COLUMN, Qt::UserRole).toString() == "baseEye") {
            const std::string id = it->data(0, IdRole).toString().toStdString();
            setBaseShown(id, !shownBases_.count(id));
            return;
        }
        if (!onArrow && columnAt(int(e->position().x())) == STATUS_COLUMN && it->data(STATUS_COLUMN, Qt::UserRole).toString() == "annotationEye") {
            const std::string id = it->data(0, IdRole).toString().toStdString();
            setAnnotationHidden(id, !hiddenAnnotations_.count(id));
            return;
        }
        if (!onArrow && columnAt(int(e->position().x())) == STATUS_COLUMN && it->data(STATUS_COLUMN, Qt::UserRole).toString() == "refEye") {
            const std::string id = it->data(0, IdRole).toString().toStdString();
            setRefHidden(id, !hiddenRefs_.count(id));
            return;
        }
        if (!onArrow && columnAt(int(e->position().x())) == STATUS_COLUMN && it->data(STATUS_COLUMN, Qt::UserRole).toString() == "originEye") {
            originHidden_ = !originHidden_;
            emit originHiddenChanged(originHidden_);
            rebuild();
            return;
        }
        const bool eye = it->data(0, KindRole).toString() == "plane" || it->data(STATUS_COLUMN, Qt::UserRole).toString() == "eye";
        if (!onArrow && columnAt(int(e->position().x())) == STATUS_COLUMN && eye) {
            const std::string id = it->data(0, IdRole).toString().toStdString();
            setBasisPinned(id, !pinnedPlanes_.count(id));
            return;
        }
        if (it->data(0, KindRole).toString() == "axis") emit axisClicked(it->data(0, IdRole).toString());
    }
    pressRow_ = nullptr;
    pressInstance_.clear();
    if (commandsEnabled_ && reorderEnabled_ && e->button() == Qt::LeftButton && it) {
        for (const auto& row : rows())
            if (row.first == it) pressRow_ = it, pressPos_ = e->position().toPoint();
        for (auto* row : instanceRows())
            if (row == it) pressInstance_ = it->data(0, IdRole).toString().toStdString(), pressPos_ = e->position().toPoint();
    }
    QTreeWidget::mousePressEvent(e);
}

void FeatureTree::mouseMoveEvent(QMouseEvent* e) {
    const int y = int(e->position().y());
    if (!pressElement_.empty() && !draggingElement_ && (e->buttons() & Qt::LeftButton) &&
        std::abs(y - pressPos_.y()) >= QApplication::startDragDistance())
        draggingElement_ = true;
    if (draggingBar_ || draggingRow_ || draggingElement_) {
        dragY_ = y;
        viewport()->update();
        return;
    }
    if (!pressInstance_.empty() && !draggingInstance_ && (e->buttons() & Qt::LeftButton) &&
        std::abs(y - pressPos_.y()) >= QApplication::startDragDistance())
        draggingInstance_ = true;
    if (draggingInstance_) {
        dragY_ = y;
        const auto drop = instanceDropAt(instanceGapAt(y));
        if (drop && !drop->second) {
            viewport()->setCursor(Qt::ForbiddenCursor);
            QToolTip::showText(e->globalPosition().toPoint(), errorText(drop->second.error()), viewport());
        } else {
            viewport()->setCursor(Qt::ArrowCursor);
            QToolTip::hideText();
        }
        viewport()->update();
        return;
    }
    if (pressRow_ && (e->buttons() & Qt::LeftButton) && std::abs(y - pressPos_.y()) >= QApplication::startDragDistance()) {
        draggingRow_ = true;
        dragY_ = y;
        viewport()->update();
        return;
    }
    viewport()->setCursor(hasRollbackBar() && std::abs(y - barY()) <= 3 ? Qt::SizeVerCursor : Qt::ArrowCursor);
    const QTreeWidgetItem* it = itemAt(e->position().toPoint());
    const bool planeNode = it && (it->data(0, KindRole).toString() == "plane" ||
                                  (it->data(STATUS_COLUMN, Qt::UserRole).toString() == "eye" && it->data(0, KindRole).toString() != "axis"));
    emit planeHovered(planeNode ? it->data(0, IdRole).toString() : QString());
    const QString hk = it ? it->data(0, KindRole).toString() : QString();
    const bool plain = hk == "feature" || hk == "axis" || hk == "origin" || hk == "plane";
    const bool geometry = it && (treeRowHighlightOf(hk) != TreeRowHighlight::None || hk == "view" || hk == "dimension");
    emit featureHovered(geometry ? it->data(0, IdRole).toString() : QString(), geometry && !plain ? hk : QString());
    QTreeWidget::mouseMoveEvent(e);
}

TreeHighlight treeHighlightOf(const std::string& hovered, const QString& hoveredKind, const std::pair<std::string, QString>& pinned) {
    if (!hovered.empty()) return {hovered, hoveredKind, true};
    return {pinned.first, pinned.second, false};
}

void FeatureTree::leaveEvent(QEvent* e) {
    emit planeHovered(QString());
    emit featureHovered(QString(), QString());
    QTreeWidget::leaveEvent(e);
}

void FeatureTree::mouseReleaseEvent(QMouseEvent* e) {
    if (draggingElement_) {
        draggingElement_ = false;
        viewport()->update();
        if (pressNested()) {
            const auto sib = elementSiblings();
            sendElementMove(sib, elementGapAt(sib, int(e->position().y())));
        } else {
            const auto places = elementSlots();
            if (const int k = elementSlotAt(places, int(e->position().y())); k >= 0) sendElementPlace(places[size_t(k)]);
        }
        pressElement_.clear();
        return;
    }
    pressElement_.clear();
    if (draggingBar_) {
        draggingBar_ = false;
        viewport()->update();
        sendRollbackForGap(gapIndexAt(int(e->position().y())));
        return;
    }
    if (draggingRow_) {
        draggingRow_ = false;
        viewport()->update();
        if (!dropIntoFolder(pressRow_, e->position().toPoint())) sendMoveForGap(gapIndexAt(int(e->position().y())));
        pressRow_ = nullptr;
        return;
    }
    if (draggingInstance_) {
        draggingInstance_ = false;
        viewport()->setCursor(Qt::ArrowCursor);
        QToolTip::hideText();
        viewport()->update();
        QTreeWidgetItem* pressed = nullptr;
        for (auto* row : instanceRows())
            if (row->data(0, IdRole).toString().toStdString() == pressInstance_) pressed = row;
        if (pressed && dropIntoFolder(pressed, e->position().toPoint())) {
            pressInstance_.clear();
            return;
        }
        if (const auto drop = instanceDropAt(instanceGapAt(int(e->position().y())))) {
            const std::string id = pressInstance_;
            pressInstance_.clear();
            if (!drop->second) emit commandFailed(drop->second.error());
            else if (auto s = api_assembly::of(model_.session()).reorderInstance(id, drop->first); !s) emit commandFailed(s.error());
        }
        pressInstance_.clear();
        return;
    }
    pressInstance_.clear();
    pressRow_ = nullptr;
    QTreeWidget::mouseReleaseEvent(e);
    selCause_ = SelectionCause::Replace;
    if (e->button() == Qt::LeftButton && itemAt(e->position().toPoint())) emit selectionPicked(e->position().toPoint());
}

void FeatureTree::addPart(bool sheet) {
    auto r = api_elements::of(model_.session()).addElement(sheet ? "sheetPart" : "part");
    if (!r) emit commandFailed(r.error());
}

QString FeatureTree::nodeCaption(QTreeWidgetItem* it) const {
    const QString kind = it->data(0, KindRole).toString();
    const std::string id = it->data(0, IdRole).toString().toStdString();
    const auto d = api::core(model_.session()).document().document;
    if (kind == "feature")
        if (const auto f = d->active().find(id)) return QString::fromStdString(f->name());
    if (kind == "element")
        if (const int i = d->elementIndex(id); i >= 0) return QString::fromStdString(d->elements()[size_t(i)].name());
    const TreeNodeOps* ops = treeNodeOps(kind);
    return ops && ops->stripPrefixes ? stripPrefixes(it->text(0)) : it->text(0);
}

void FeatureTree::deleteSelectedFeatures() {
    auto& s = model_.session();
    std::vector<TreeNodeRef> selected;
    for (QTreeWidgetItemIterator i(this); *i; ++i)
        if ((*i)->isSelected()) selected.push_back({(*i)->data(0, KindRole).toString(), (*i)->data(0, IdRole).toString().toStdString(), nodeCaption(*i)});
    TreeDeletionPlan plan = treeDeletionPlan(selected);
    skipAliveOwnedCuts(plan, *api::core(s).document().document);
    auto keepOpenSketch = [&](bool hint) {
        if (const auto open = api::core(s).editContext().sketch) {
            const auto kept = std::find_if(plan.remove.begin(), plan.remove.end(), [&](const TreeNodeRef& n) { return n.kind == "feature" && n.id == *open; });
            if (kept != plan.remove.end()) {
                if (hint) openSketchKept(*open);
                plan.remove.erase(kept);
            }
        }
    };
    keepOpenSketch(true);
    if (plan.remove.empty()) return;
    const auto before = api::core(s).document().document;
    if (const auto deps = deletionDependents(before->active(), plan.remove); !deps.empty()) {
        const DependentsChoice c = askDeleteDependents(deps, plan.remove.size());
        if (c == DependentsChoice::Cancel) return;
        if (c == DependentsChoice::WithDependents) {
            std::vector<TreeNodeRef> all = plan.remove;
            all.insert(all.end(), deps.begin(), deps.end());
            const auto skipped = plan.skipped;
            plan = treeDeletionPlan(all);
            plan.skipped = skipped;
            skipAliveOwnedCuts(plan, *before);
            keepOpenSketch(false);
        }
    }
    if (const auto wheels = driveWheelInstances(before->active(), plan.remove); !wheels.empty()) {
        const DependentsChoice c = askDeleteDriveWheels(wheels.size());
        if (c == DependentsChoice::Cancel) return;
        if (c == DependentsChoice::WithDependents) plan.remove.insert(plan.remove.end(), wheels.begin(), wheels.end());
    }
    std::vector<std::string> users;
    std::vector<TreeNodeRef> deleted;
    std::vector<std::pair<TreeNodeRef, Error>> failed;
    api::core(s).beginGroup(plan.undoKey);
    for (const auto& n : plan.remove) {
        if (auto r = treeNodeOps(n.kind)->remove(s, n.id); !r) {
            if (r.error().code != "API_NOT_FOUND" || std::find_if(deleted.begin(), deleted.end(), [](const TreeNodeRef& x) { return x.kind == "instance"; }) == deleted.end())
                failed.push_back({n, r.error()});
            continue;
        }
        deleted.push_back(n);
        if (n.kind == "element")
            for (const auto& u : elementUsers(*before, n.id))
                if (std::find(users.begin(), users.end(), u) == users.end() &&
                    std::none_of(plan.remove.begin(), plan.remove.end(), [&](const TreeNodeRef& x) { return x.kind == "element" && x.name.toStdString() == u; }))
                    users.push_back(u);
    }
    api::core(s).endGroup();
    std::vector<TreeNodeRef> notDeleted = plan.skipped;
    for (const auto& f : failed) notDeleted.push_back(f.first);
    if (deleted.empty() && failed.size() == 1 && plan.skipped.empty()) emit commandFailed(failed.front().second);
    else if (!notDeleted.empty()) {
        QStringList names;
        for (const auto& n : notDeleted) names << QString::fromUtf8("«") + n.name + QString::fromUtf8("»");
        emit message(text("ui.delete.skipped", {{"names", names.join(", ")}}), deleted.empty());
    }
    if (deleted.empty()) return;
    QString done = deleted.size() == 1 ? text("ui.delete.done", {{"name", deleted.front().name}})
                                       : text("ui.delete.doneMany", {{"count", QString::number(deleted.size())}});
    if (!users.empty()) {
        QStringList names;
        for (const auto& u : users) names << QString::fromUtf8("«") + QString::fromStdString(u) + QString::fromUtf8("»");
        done += " " + text("ui.delete.referenced", {{"users", names.join(", ")}});
    }
    const bool features = std::any_of(deleted.begin(), deleted.end(), [](const TreeNodeRef& n) { return treeNodeOps(n.kind)->feature; });
    if (features) emit featuresDeleted(done);
    else emit undoableDone(done);
}

void FeatureTree::forSelected(const QString& kind, const char* undoKey, const std::function<Status(const std::string&)>& f) {
    auto& s = model_.session();
    std::optional<Error> first;
    api::core(s).beginGroup(undoKey);
    for (const auto& id : selectedIds(kind))
        if (auto r = f(id); !r && !first) first = r.error();
    api::core(s).endGroup();
    if (first) emit commandFailed(*first);
}

MultiSuppressItems multiSuppressItems(const std::vector<bool>& suppressed) {
    MultiSuppressItems m;
    for (bool sup : suppressed) (sup ? m.unsuppress : m.suppress) = true;
    return m;
}

void FeatureTree::setSelectedSuppressed(bool on) {
    auto& s = model_.session();
    const auto d = api::core(s).document().document;
    std::vector<std::string> change;
    for (const auto& id : selectedFeatureIds())
        if (const auto f = d->active().find(id); f && f->suppressed() != on && !openSketchKept(id)) change.push_back(id);
    if (change.empty()) return;
    api::core(s).beginGroup("undo.setSuppressed");
    for (const auto& id : change)
        if (auto r = api_features::of(s).setSuppressed(id, on); !r) emit commandFailed(r.error());
    api::core(s).endGroup();
}

void FeatureTree::addSuppressWithDependents(QMenu& menu, const std::vector<std::string>& ids, bool suppress, bool unsuppress) {
    auto& s = model_.session();
    for (const bool value : {true, false}) {
        if (!(value ? suppress : unsuppress) || api_features::of(s).suppressionDependents(ids, value).empty()) continue;
        addCommandItem(menu, "tree_suppressWithDependents", value ? 0 : 1, [this, ids, value] {
            for (const auto& id : ids)
                if (openSketchKept(id)) return;
            if (auto r = api_features::of(model_.session()).setSuppressedWithDependents(ids, value); !r) emit commandFailed(r.error());
        });
    }
}

void FeatureTree::toggleSuppressSelected() {
    const auto id = selectedFeature();
    if (!id) return;
    const auto d = api::core(model_.session()).document().document;
    const auto f = d->active().find(*id);
    if (!f) return;
    if (selectedFeatureIds().size() > 1) return setSelectedSuppressed(!f->suppressed());
    if (openSketchKept(*id)) return;
    if (auto r = api_features::of(model_.session()).setSuppressed(*id, !f->suppressed()); !r) emit commandFailed(r.error());
}

void FeatureTree::openItem(QTreeWidgetItem* it) {
    const QString kind = it->data(0, KindRole).toString();
    const QString id = it->data(0, IdRole).toString();
    if (kind == "plane") {
        emit sketchOnPlane(id);
        return;
    }
    if (kind == "section") {
        emit editSection(id);
        return;
    }
    if (kind == "annotation") {
        emit editAnnotation(id);
        return;
    }
    if (kind == "instance") {
        emit openInstance(id);
        return;
    }
    if (kind == "mate") {
        emit editMate(id);
        return;
    }
    if (kind == "weld") {
        emit editWeld(id);
        return;
    }
    if (kind == "instancePattern") {
        emit editInstancePattern(id);
        return;
    }
    if (kind != "feature") return;
    const auto f = api::core(model_.session()).document().document->active().find(id.toStdString());
    if (f && f->sketchData()) emit editSketch(id);
    else emit editFeature(id);
}

void FeatureTree::mouseDoubleClickEvent(QMouseEvent* e) {
    if (QTreeWidgetItem* it = itemAt(e->position().toPoint())) activateNode(it);
}

void FeatureTree::activateNode(QTreeWidgetItem* it) {
    const bool drawingNode = it->data(0, KindRole).toString() == "element" && [&] {
        const auto dp = api::core(model_.session()).document().document;
        const int i = dp->elementIndex(it->data(0, ElementRole).toString().toStdString());
        return i >= 0 && dp->elements()[size_t(i)].isDrawing();
    }();
    if (activateElementOf(it)) {
        if (drawingNode) emit drawingPanelRequested();
        return;
    }
    if (drawingNode) {
        emit drawingPanelRequested();
        return;
    }
    if (it->data(0, KindRole).toString() == "element" || it->data(0, KindRole).toString() == "basis" ||
        it->data(0, KindRole).toString() == "sections") {
        it->setExpanded(!it->isExpanded());
        return;
    }
    if (!commandsEnabled_) return;
    openItem(it);
}

bool FeatureTree::addShowHide(QMenu& menu, QTreeWidgetItem* it) {
    const QString kind = it->data(0, KindRole).toString();
    const std::string id = it->data(0, IdRole).toString().toStdString();
    bool shown = false;
    std::function<void()> toggle;
    const bool construction = kind == "partPlane" || kind == "partAxis" || kind == "partOrigin";
    if (construction && it->data(STATUS_COLUMN, Qt::UserRole).toString() == "refEye") {
        shown = hiddenRefs_.count(id) == 0;
        toggle = [this, id, shown] { setRefHidden(id, shown); };
    } else if (construction) {
        shown = pinnedPlanes_.count(id) > 0;
        toggle = [this, id, shown] {
            if (shown) pinnedPlanes_.erase(id);
            else pinnedPlanes_.insert(id);
            emit pinnedPlanesChanged();
            rebuild();
        };
    } else if (kind == "feature") {
        const auto d = api::core(model_.session()).document().document;
        const auto f = d->active().find(id);
        if (!f) return false;
        if (f->sketchData() || f->type() == doc::FeatureType::Sketch3d) {
            shown = sketchShown(id);
            toggle = [this, id, shown] { setSketchShown(id, !shown); };
        } else if (f->type() == doc::FeatureType::Import && d->active().kind() == "part") {
            shown = shownBases_.count(id) > 0;
            toggle = [this, id, shown] { setBaseShown(id, !shown); };
        } else if (f->type() == doc::FeatureType::Plane) {
            shown = pinnedPlanes_.count(id) > 0;
            toggle = [this, id, shown] { setBasisPinned(id, !shown); };
        } else if (f->type() == doc::FeatureType::Axis || f->type() == doc::FeatureType::Point) {
            shown = hiddenRefs_.count(id) == 0;
            toggle = [this, id, shown] { setRefHidden(id, shown); };
        }
    }
    if (!toggle) return false;
    addCommandItem(menu, "tree_showHide", toggle, shown ? 1 : 0);
    return true;
}

void FeatureTree::renameNode(const QString& key) {
    QTreeWidgetItem* it = nullptr;
    for (QTreeWidgetItemIterator i(this); *i && !it; ++i)
        if (expandKey(*i) == key) it = *i;
    if (!it) return renameSelected();
    const TreeNodeOps* ops = treeNodeOps(it->data(0, KindRole).toString());
    if (!ops || !ops->rename) return renameSelected();
    openRenameField(it, ops);
}

void FeatureTree::renameSelected() {
    QTreeWidgetItem* it = nullptr;
    const TreeNodeOps* ops = nullptr;
    for (const QString& kind : treeNodeKinds()) {
        const TreeNodeOps* k = treeNodeOps(kind);
        if (!k->rename) continue;
        for (auto* x : selectedItems())
            if (x->data(0, KindRole).toString() == kind) {
                it = x;
                break;
            }
        if (it) {
            ops = k;
            break;
        }
    }
    if (!it) return;
    openRenameField(it, ops);
}

void FeatureTree::openRenameField(QTreeWidgetItem* it, const TreeNodeOps* ops) {
    for (QTreeWidgetItem* p = it->parent(); p; p = p->parent()) p->setExpanded(true);
    scrollToItem(it);
    auto* ed = new RenameField(nodeCaption(it), viewport());
    ed->setObjectName("renameField");
    ed->setGeometry(visualItemRect(it));
    ed->selectAll();
    ed->show();
    ed->setFocus();
    auto done = [this, ed, rename = ops->rename, id = it->data(0, IdRole).toString().toStdString()](bool apply) {
        if (!ed->isVisible()) return;
        const QString t = ed->text().trimmed();
        ed->hide();
        ed->deleteLater();
        if (apply && !t.isEmpty())
            if (auto r = rename(model_.session(), id, t.toStdString()); !r) emit commandFailed(r.error());
        setFocus();
    };
    connect(ed, &QLineEdit::returnPressed, this, [done] { done(true); });
    connect(ed, &QLineEdit::editingFinished, this, [done] { done(true); });
}

bool FeatureTree::event(QEvent* e) {
    if (e->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape &&
        (draggingBar_ || draggingRow_ || draggingInstance_ || draggingElement_)) {
        e->accept();
        return true;
    }
    return QTreeWidget::event(e);
}

bool isTreeViewKey(int physicalKey, Qt::KeyboardModifiers modifiers) {
    const Qt::KeyboardModifiers m = modifiers & ~Qt::KeypadModifier;
    if (physicalKey == Qt::Key_F) return m == Qt::NoModifier;
    if (physicalKey == Qt::Key_Z) return m == Qt::NoModifier || m == Qt::ShiftModifier;
    return false;
}

void FeatureTree::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape && (draggingBar_ || draggingRow_ || draggingInstance_ || draggingElement_)) {
        draggingBar_ = draggingRow_ = draggingInstance_ = draggingElement_ = false;
        pressRow_ = nullptr;
        pressInstance_.clear();
        pressElement_.clear();
        viewport()->setCursor(Qt::ArrowCursor);
        QToolTip::hideText();
        viewport()->update();
        return;
    }
    if (commandsEnabled_ && e->key() == Qt::Key_F2) {
        renameSelected();
        return;
    }
    if (commandsEnabled_ && isDeleteKey(e)) {
        deleteSelectedFeatures();
        return;
    }
    if (commandsEnabled_ && e->matches(QKeySequence::Copy)) {
        emit copyRequested();
        return;
    }
    if (commandsEnabled_ && e->matches(QKeySequence::Paste)) {
        emit pasteRequested();
        return;
    }
    if (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) {
        if (auto* it = currentItem()) activateNode(it);
        return;
    }
    if (isTreeViewKey(physicalKey(e), e->modifiers())) {
        emit viewKeyPressed(e);
        return;
    }
    QTreeWidget::keyPressEvent(e);
}

void FeatureTree::addCutPlanItem(QMenu& menu, const std::vector<std::string>& elements, const std::string& file,
                                 const std::function<QAction*(QAction*, const char*, std::optional<TreeElementKind>)>& rule) {
    auto& s = model_.session();
    api::Json targets = api::Json::array();
    bool any = false;
    for (const auto& e : elements) {
        api::Json t{{"element", e}};
        if (!file.empty()) t["file"] = file;
        targets.push_back(t);
        any = any || api_drawing::drawingsOf(s).hasSheetParts(e, file);
    }
    QAction* a = rule(addCommandItem(menu, "tree_createCutPlan", [this, &s, targets] {
                          if (auto r = api_drawing::drawingsOf(s).createCutPlan(targets); !r) emit commandFailed(r.error());
                      }),
                      "tree_createCutPlan", std::nullopt);
    if (!any) {
        a->setEnabled(false);
        a->setToolTip(txt("ui.tree.noSheetParts"));
        menu.setToolTipsVisible(true);
    }
}

void FeatureTree::contextMenuEvent(QContextMenuEvent* e) {
    QTreeWidgetItem* it = itemAt(e->pos());
    QMenu menu(this);
    auto& s = model_.session();
    auto rule = [this](QAction* a, const char* name, std::optional<TreeElementKind> subject = std::nullopt) {
        a->setObjectName(name);
        if (available_) {
            TreeElementKind k = TreeElementKind::Part;
            if (subject) k = *subject;
            else {
                const auto d = api::core(model_.session()).document().document;
                const auto& el = d->active();
                k = el.isAssembly() ? TreeElementKind::Assembly : el.isDrawing() ? TreeElementKind::Drawing : el.isSpecification() ? TreeElementKind::Specification
                  : el.isBody() ? TreeElementKind::Body : TreeElementKind::Part;
            }
            a->setEnabled(available_(QString::fromLatin1(name), k));
        }
        return a;
    };
    if (it && activateElementOf(it)) return;
    const QString kind = it ? it->data(0, KindRole).toString() : QString();
    if (kind == "freeformBinding") {
        const QString row = it->data(0, IdRole).toString();
        rule(addCommandItem(menu, "tree_freeformReassign", [this, row] { emit freeformReassignRequested(row); }), "tree_freeformReassign");
        menu.exec(e->globalPos());
        return;
    }
    if (!it || kind == "basis") {
        if (!commandsEnabled_) return;
        rule(addCommandItem(menu, "tree_newPart", [this] { addPart(); }), "tree_newPart");
        rule(addCommandItem(menu, "tree_newSheetPart", [this] { addPart(true); }), "tree_newSheetPart");
        rule(addCommandItem(menu, "tree_newAssembly", [this] { emit addAssemblyRequested(); }), "tree_newAssembly");
        addCommandItem(menu, "tree_rollToEnd", [&s] { api_features::of(s).setRollback({}); });
        addCommandItem(menu, "tree_rebuild", [&s] { api::core(s).rebuild(); });
        addCommandItem(menu, "tree_hideReference", [this] { hideReferenceGeometry(); });
        if (menuHook_) menuHook_(menu, "basis", {});
        menu.exec(e->globalPos());
        return;
    }
    if (!it->isSelected()) {
        clearSelection();
        it->setSelected(true);
    }
    const std::string id = it->data(0, IdRole).toString().toStdString();
    auto addGrouping = [this, &s, &menu] {
        const auto held = api::core(s).document().document;
        const doc::Element& el = held->active();
        std::vector<std::string> ids, inst;
        for (auto* x : selectedItems()) {
            const QString k = x->data(0, KindRole).toString();
            const std::string xid = x->data(0, IdRole).toString().toStdString();
            if (x->data(0, ElementRole).toString().toStdString() != el.id() || !doc::isFolderObject(el, xid)) continue;
            if (k == "feature" || k == "instance" || k == "mate" || k == "weld" || k == "instancePattern") ids.push_back(xid);
            if (k == "instance") inst.push_back(xid);
        }
        if (ids.empty()) return;
        menu.addSeparator();
        addCommandItem(menu, "tree_createFolder", [this, &s, ids, n = el.folders().size() + 1] {
            if (auto r = api_features::of(s).createFolder(ids, text("ui.tree.newFolderName").arg(n).toStdString()); !r) emit commandFailed(r.error());
        });
        if (el.isAssembly() && !inst.empty())
            addCommandItem(menu, "tree_extractSubassembly", [this, &s, inst] {
                if (auto r = api_assembly::of(s).extractSubassembly(inst); !r) emit commandFailed(r.error());
            });
    };
    if (kind == "folder") {
        if (!commandsEnabled_) return;
        const auto held = api::core(s).document().document;
        const doc::Element& el = held->active();
        const doc::TreeFolder* fo = nullptr;
        for (const auto& x : el.folders())
            if (x.id == id) fo = &x;
        if (!fo || it->data(0, ElementRole).toString().toStdString() != el.id()) return;
        addCommandItem(menu, "tree_rename", [this, key = expandKey(it)] { renameNode(key); });
        bool any = false, all = true;
        std::string last;
        for (const auto& m : fo->members)
            if (const auto f = el.find(m)) {
                any = true;
                all = all && f->suppressed();
                if (last.empty() || el.indexOf(m) > el.indexOf(last)) last = m;
            }
        if (any)
            addCommandItem(menu, "tree_suppressFolder", all ? 1 : 0, [this, &s, id, v = !all] {
                if (auto r = api_features::of(s).setFolderSuppressed(id, v); !r) emit commandFailed(r.error());
            });
        if (!el.isAssembly() && !last.empty())
            addCommandItem(menu, "tree_rollbackToFolder", [this, &s, last] {
                const doc::Rollback rb{doc::Rollback::Kind::After, last};
                if (!rollbackKept(rb)) api_features::of(s).setRollback(rb);
            });
        menu.addSeparator();
        addCommandItem(menu, "tree_dissolveFolder", [this, &s, id] {
            if (auto r = api_features::of(s).dissolveFolder(id); !r) emit commandFailed(r.error());
        });
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "element") {
        if (!commandsEnabled_) return;
        const auto d = api::core(s).document().document;
        const int i = d->elementIndex(id);
        rule(addCommandItem(menu, "tree_newPart", [this] { addPart(); }), "tree_newPart");
        rule(addCommandItem(menu, "tree_newSheetPart", [this] { addPart(true); }), "tree_newSheetPart");
        addCommandItem(menu, "tree_rename", [this, key = expandKey(it)] { renameNode(key); });
        if (id == d->active().id() && !d->active().isDrawing() && !d->active().isSpecification())
            addCommandItem(menu, "tree_hideReference", [this] { hideReferenceGeometry(); });
        if (i >= 0) {
            const auto& el = d->elements()[size_t(i)];
            const TreeElementKind k = el.isAssembly() ? TreeElementKind::Assembly : el.isDrawing() ? TreeElementKind::Drawing
                                : el.isSpecification() ? TreeElementKind::Specification : el.isBody() ? TreeElementKind::Body : TreeElementKind::Part;
            rule(addCommandItem(menu, "tree_properties", [this] { emit propertiesRequested(); }), "tree_properties", k);
            if (el.isBody()) rule(addCommandItem(menu, "tree_recognize", [this] { emit recognizeRequested(); }), "tree_recognize");
            if (el.isBody()) {
                const QString qid = QString::fromStdString(id);
                rule(addCommandItem(menu, "tree_convertToSheet", [this, qid] { emit convertPartRequested(qid, true); }), "tree_convertToSheet");
            }
            if (el.isAssembly())
                rule(addCommandItem(menu, "tree_newSpecification", [this, &s] {
                         if (auto r = api_elements::of(s).addElement("specification"); !r) emit commandFailed(r.error());
                     }),
                     "tree_newSpecification", k);
            if (el.kind() == "part") {
                const QString qid = QString::fromStdString(id);
                for (const char* item : treePartKindItems(el.isSheetPart())) {
                    const std::string_view n = item;
                    if (n == "tree_convertToPart")
                        rule(addCommandItem(menu, item, [this, qid] { emit convertPartRequested(qid, false); }), item);
                    else if (n == "tree_convertToSheet")
                        rule(addCommandItem(menu, item, [this, qid] { emit convertPartRequested(qid, true); }), item);
                    else if (n == "tree_shellSheets")
                        rule(addCommandItem(menu, item, [this, qid] { emit shellSheetsRequested(qid, QString()); }), item);
                    else if (n == "tree_platesByPlane")
                        rule(addCommandItem(menu, item, [this, qid] { emit platesRequested(qid, QString()); }), item);
                    else if (n == "tree_developSheets")
                        rule(addCommandItem(menu, item, [this, qid] { emit developRequested(qid, QString()); }), item);
                }
                QStringList gens;
                for (const auto& g : d->elements())
                    if (g.isAssembly() && g.generated() && g.generated()->value("source", "") == id) gens << QString::fromStdString(g.id());
                if (!gens.isEmpty())
                    rule(addCommandItem(menu, "tree_updateGenerated", [this, gens] {
                             for (const QString& g : gens) emit updateGeneratedRequested(g);
                         }),
                         "tree_updateGenerated");
            }
            if (el.kind() == "part" || el.isAssembly()) {
                std::vector<std::string> ids{id};
                for (auto* x : selectedItems())
                    if (x->data(0, KindRole).toString() == "element" && x->data(0, IdRole).toString().toStdString() != id)
                        ids.push_back(x->data(0, IdRole).toString().toStdString());
                addCutPlanItem(menu, ids, {}, rule);
            }
            const bool detached = el.isAssembly() && el.generated() && el.generated()->value("detached", false);
            auto gen = [this, detached, &menu](QAction* a) {
                if (detached) {
                    a->setEnabled(false);
                    a->setToolTip(txt("ui.tree.generatedDetachedTip"));
                    menu.setToolTipsVisible(true);
                }
                return a;
            };
            if (el.isAssembly() && el.generated() && el.generated()->value("kind", "") == "plates") {
                const QString qid = QString::fromStdString(id), src = QString::fromStdString(el.generated()->value("source", ""));
                gen(rule(addCommandItem(menu, "tree_platesEdit", [this, qid, src] { emit platesRequested(src, qid); }), "tree_platesEdit", k));
                gen(rule(addCommandItem(menu, "tree_updateGenerated", [this, qid] { emit updateGeneratedRequested(qid); }), "tree_updateGenerated", k));
            }
            if (el.isAssembly() && el.generated() && el.generated()->value("kind", "") == "develop") {
                const QString qid = QString::fromStdString(id), src = QString::fromStdString(el.generated()->value("source", ""));
                gen(rule(addCommandItem(menu, "tree_developEdit", [this, qid, src] { emit developRequested(src, qid); }), "tree_developEdit", k));
                gen(rule(addCommandItem(menu, "tree_updateGenerated", [this, qid] { emit updateGeneratedRequested(qid); }), "tree_updateGenerated", k));
            }
            if (el.isAssembly() && el.generated() && el.generated()->value("kind", "") == "shellSheets") {
                const QString qid = QString::fromStdString(id), src = QString::fromStdString(el.generated()->value("source", ""));
                gen(rule(addCommandItem(menu, "tree_shellSheetsEdit", [this, qid, src] { emit shellSheetsRequested(src, qid); }), "tree_shellSheetsEdit", k));
                gen(rule(addCommandItem(menu, "tree_updateGenerated", [this, qid] { emit updateGeneratedRequested(qid); }), "tree_updateGenerated", k));
            }
        }
        if (i >= 0 && d->elements()[size_t(i)].context()) {
            const bool frozen = d->elements()[size_t(i)].context()->frozen().has_value();
            menu.addSeparator();
            addCommandItem(menu, "tree_freezeRefs", frozen ? 1 : 0, [this, &s, id, frozen] {
                if (auto r = api_assembly::of(s).freezeContext(id, !frozen); !r) emit commandFailed(r.error());
            });
            addCommandItem(menu, "tree_breakRefs", [this, &s, id] {
                if (auto r = api_assembly::of(s).breakContext(id); !r) emit commandFailed(r.error());
                else emit undoableDone(text("ui.context.broken"));
            });
            menu.addSeparator();
        }
        if (menuHook_) menuHook_(menu, "element", id);
        if (i >= 0 && d->elements()[size_t(i)].group().empty()) {
            std::vector<std::string> ids{id};
            for (auto* x : selectedItems())
                if (x->data(0, KindRole).toString() == "element" && x->data(0, IdRole).toString().toStdString() != id)
                    ids.push_back(x->data(0, IdRole).toString().toStdString());
            addCommandItem(menu, "tree_groupElements", [this, &s, ids] {
                if (auto r = api_elements::of(s).createElementGroup(ids); !r) emit commandFailed(r.error());
            });
        } else if (i >= 0) {
            QTreeWidgetItem* g = it;
            while (g && g->data(0, KindRole).toString() != "group") g = g->parent();
            const int gi = g ? indexOfTopLevelItem(g) : -1;
            const std::string after = gi >= 0 && gi + 1 < topLevelItemCount() ? topLevelItem(gi + 1)->data(0, IdRole).toString().toStdString() : "";
            addCommandItem(menu, "tree_removeFromGroup", [this, &s, id, after] {
                if (auto r = api_elements::of(s).placeElement(id, {}, after); !r) emit commandFailed(r.error());
            });
        }
        QAction* up = addCommandItem(menu, "tree_moveUp", [&s, id, i] { api_elements::of(s).moveElement(id, i - 1); });
        up->setEnabled(i > 0);
        QAction* down = addCommandItem(menu, "tree_moveDown", [&s, id, i] { api_elements::of(s).moveElement(id, i + 1); });
        down->setEnabled(i + 1 < int(d->elements().size()));
        menu.addSeparator();
        QAction* del = addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
        del->setEnabled(d->elements().size() > 1);
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "group") {
        if (!commandsEnabled_) return;
        const int gi = indexOfTopLevelItem(it);
        const auto nodeId = [this](int k) { return topLevelItem(k)->data(0, IdRole).toString().toStdString(); };
        addCommandItem(menu, "tree_renameGroup", [this, key = expandKey(it)] { renameNode(key); });
        addCommandItem(menu, "tree_dissolveGroup", [this, &s, id] {
            if (auto r = api_elements::of(s).dissolveElementGroup(id); !r) emit commandFailed(r.error());
        });
        menu.addSeparator();
        const std::string upBefore = gi > 0 ? nodeId(gi - 1) : "";
        const std::string downBefore = gi + 2 < topLevelItemCount() ? nodeId(gi + 2) : "";
        addCommandItem(menu, "tree_moveUp", [&s, id, upBefore] { api_elements::of(s).moveElementGroup(id, upBefore); })->setEnabled(gi > 0);
        addCommandItem(menu, "tree_moveDown", [&s, id, downBefore] { api_elements::of(s).moveElementGroup(id, downBefore); })
            ->setEnabled(gi >= 0 && gi + 1 < topLevelItemCount());
        if (menuHook_) menuHook_(menu, "group", id);
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "partPlane" || kind == "partAxis" || kind == "partOrigin") {
        if (addShowHide(menu, it)) menu.exec(e->globalPos());
        return;
    }
    if (kind == "plane") {
        rule(addCommandItem(menu, "tree_sketch", [this, id] { emit sketchOnPlane(QString::fromStdString(id)); }), "tree_sketch");
        addCommandItem(menu, "tree_normalTo", [this] { emit normalToRequested(); });
        const bool pinned = pinnedPlanes_.count(id) > 0;
        addCommandItem(menu, "tree_showHide", [this, id, pinned] { setBasisPinned(id, !pinned); }, pinned ? 1 : 0);
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "axis" || kind == "origin") {
        const bool shown = kind == "origin" ? !originHidden_ : pinnedPlanes_.count(id) > 0;
        addCommandItem(menu, "tree_showHide", [this, id, shown, origin = kind == "origin"] {
                if (origin) {
                    originHidden_ = shown;
                    emit originHiddenChanged(originHidden_);
                    rebuild();
                } else {
                    setBasisPinned(id, !shown);
                }
            }, shown ? 1 : 0);
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "weld") {
        if (!commandsEnabled_) return;
        rule(addCommandItem(menu, "tree_edit", [this, id] { emit editWeld(QString::fromStdString(id)); }), "tree_edit");
        if (const auto ws = api_sheet::of(s).welds())
            for (const auto& w : *ws)
                if (w.id == id && w.error && (w.error->code == "WELD_EDGE_LOST" || w.error->code == "WELD_FACE_LOST" || w.error->code == "WELD_VERTEX_LOST"))
                    addCommandItem(menu, "tree_repair", [this, id] { emit repairRequested(QString::fromStdString(id)); });
        addCommandItem(menu, "tree_rename", [this, key = expandKey(it)] { renameNode(key); });
        menu.addSeparator();
        addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
        addGrouping();
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "instancePattern") {
        if (!commandsEnabled_) return;
        const auto dm = api::core(s).document().document;
        const int pi = dm->active().patternIndex(id);
        if (pi < 0) return;
        const bool sup = dm->active().patterns()[size_t(pi)].suppressed();
        rule(addCommandItem(menu, "tree_edit", [this, id] { emit editInstancePattern(QString::fromStdString(id)); }), "tree_edit");
        addCommandItem(menu, "tree_suppress", sup ? 1 : 0, [this, &s, v = !sup] {
            forSelected("instancePattern", "undo.instancePatternSuppressed", [&s, v](const std::string& x) { return api_assembly::of(s).setInstancePatternSuppressed(x, v); });
        });
        addCommandItem(menu, "tree_rename", [this, key = expandKey(it)] { renameNode(key); });
        menu.addSeparator();
        addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
        addGrouping();
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "mate") {
        if (!commandsEnabled_) return;
        const doc::Mate* m = nullptr;
        const auto dm = api::core(s).document().document;
        for (const auto& x : dm->active().mates())
            if (x.id() == id) m = &x;
        if (!m) return;
        rule(addCommandItem(menu, "tree_edit", [this, id] { emit editMate(QString::fromStdString(id)); }), "tree_edit");
        if (api_assembly::of(s).mateHasSide(m->type(), api_assembly::AssemblyState::mateSidePair(m->type(), m->refs()), m->refModes(), regen::MateOptions{m->nonParallel(), m->contact() == "point"}))
            addCommandItem(menu, "tree_flipMate", [this, &s, id] {
                if (auto r = api_assembly::of(s).updateMate(id, Json{{"flip", true}}); !r) emit commandFailed(r.error());
            });
        const bool sup = dm->active().mateSuppressedShown(*m);
        addCommandItem(menu, "tree_suppress", sup ? 1 : 0, [this, &s, v = !sup] {
            forSelected("mate", "undo.mateSuppressed", [&s, v](const std::string& x) { return api_assembly::of(s).setMateSuppressed(x, v); });
        });
        if (const auto a = api_assembly::of(s).assembly())
            if (const auto* ms = a->mate(id); ms && ms->error && ms->error->code == "ASM_MATE_REF_LOST")
                addCommandItem(menu, "tree_repair", [this, id] { emit repairRequested(QString::fromStdString(id)); });
        if (menuHook_) menuHook_(menu, "mate", id);
        addCommandItem(menu, "tree_rename", [this, key = expandKey(it)] { renameNode(key); });
        menu.addSeparator();
        addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
        addGrouping();
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "subinstance") {
        if (!commandsEnabled_) return;
        const auto a = api_assembly::of(s).assembly();
        const auto* ae = a ? a->find(id) : nullptr;
        if (!ae || ae->frame.empty()) return;
        rule(addCommandItem(menu, "tree_extractMember", [this, &s, id] {
                 if (auto r = api_assembly::of(s).extractFrameMember(id); !r) emit commandFailed(r.error());
             }),
             "tree_extractMember");
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "instance") {
        if (!commandsEnabled_) return;
        const doc::Instance* in = nullptr;
        const auto d = api::core(s).document().document;
        for (const auto& x : d->active().instances())
            if (x.id() == id) in = &x;
        if (!in) return;
        const auto a = api_assembly::of(s).assembly();
        const auto* ae = a ? a->find(id) : nullptr;
        const bool sub = ae && ae->kind == "assembly";
        QAction* open = addCommandItem(menu, "tree_open", sub ? 1 : 0, [this, id] { emit openInstance(QString::fromStdString(id)); });
        open->setEnabled(ae && (!ae->error || doc::isLibraryRef(in->refFile())));
        if (doc::isLibraryRef(in->refFile())) open->setToolTip(text("ui.library.noOpen", {{"name", QString::fromStdString(in->name())}}));
        if (!sub && in->refFile().empty()) {
            QAction* ctx = addCommandItem(menu, "tree_editInContext", [this, id] { emit editInContext(QString::fromStdString(id)); });
            const int pi = d->elementIndex(in->refElement());
            const doc::Element* pe = pi >= 0 ? &d->elements()[size_t(pi)] : nullptr;
            bool other = false;
            if (pe && pe->context() && (pe->context()->assembly() != d->active().id() || pe->context()->instance() != id))
                if (auto ci = api_assembly::of(s).contextInfo(pe->id()); ci && *ci && !(*ci)->features.empty()) other = true;
            ctx->setEnabled(pe && !pe->isAssembly() && !other && !(ae && ae->error));
            if (other) ctx->setToolTip(txt("ui.tree.thePartIsDesignedIn"));
        }
        addCommandItem(menu, "tree_rename", [this, key = expandKey(it)] { renameNode(key); });
        rule(addCommandItem(menu, "tree_properties", [this, id] { emit instanceProperties(QString::fromStdString(id)); }), "tree_properties", TreeElementKind::Part);
        menu.addSeparator();
        auto flag = [this, &s](const char* key, bool v) {
            forSelected("instance", "undo.instanceProperties", [&s, key, v](const std::string& x) { return api_assembly::of(s).setInstanceFlags(x, Json{{key, v}}); });
        };
        addCommandItem(menu, "tree_fix", in->fixed() ? 1 : 0, [flag, v = !in->fixed()] { flag("fixed", v); });
        addCommandItem(menu, "tree_showHide", [flag, v = !in->hidden()] { flag("hidden", v); }, in->hidden() ? 0 : 1);
        addCommandItem(menu, "tree_suppress", in->suppressed() ? 1 : 0, [flag, v = !in->suppressed()] { flag("suppressed", v); });
        QAction* tr = addCommandItem(menu, "tree_transparent", [flag, v = !in->transparent()] { flag("transparent", v); });
        tr->setCheckable(true);
        tr->setChecked(in->transparent());
        if (!doc::isLibraryRef(in->refFile())) addCutPlanItem(menu, {in->refElement()}, in->refFile(), rule);
        if (const int pi = in->refFile().empty() ? d->elementIndex(in->refElement()) : -1;
            pi >= 0 && d->elements()[size_t(pi)].kind() == "part" && !d->elements()[size_t(pi)].isSheetPart()) {
            QStringList ids{QString::fromStdString(id)};
            for (const auto& x : selectedIds("instance"))
                if (x != id) ids << QString::fromStdString(x);
            rule(addCommandItem(menu, "tree_developSheets", [this, ids] { emit developInstancesRequested(ids); }), "tree_developSheets");
        }
        if (menuHook_) menuHook_(menu, "instance", id);
        addGrouping();
        if (sub && in->refFile().empty())
            addCommandItem(menu, "tree_dissolveSubassembly", [this, &s, id] {
                if (auto r = api_assembly::of(s).dissolveSubassembly(id); !r) emit commandFailed(r.error());
            });
        menu.addSeparator();
        addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "view") {
        if (!commandsEnabled_) return;
        emit viewMenuRequested(QString::fromStdString(id), e->globalPos());
        return;
    }
    if (kind == "dimension") {
        if (!commandsEnabled_) return;
        addCommandItem(menu, "tree_delete", [this, &s, id] {
            if (auto r = api_drawing::drawingsOf(s).deleteDimension(id); !r) emit commandFailed(r.error());
        });
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "sheetMark" || kind == "sheetConstruction" || kind == "sheetText" || kind == "sheetTable" || kind == "study" || kind == "studies" ||
        kind == "motion" || kind == "motions") {
        if (!commandsEnabled_) return;
        if (menuHook_) menuHook_(menu, kind, id);
        if (!menu.isEmpty()) menu.exec(e->globalPos());
        return;
    }
    if (kind == "sheet") {
        if (!commandsEnabled_) return;
        const auto d = api::core(model_.session()).document().document;
        const int ei = d->elementIndex(it->data(0, ElementRole).toString().toStdString());
        if (ei >= 0 && d->elements()[size_t(ei)].isSpecification()) return;
        addCommandItem(menu, "tree_delete", [this, &s, id] {
            if (auto r = api_drawing::drawingsOf(s).deleteSheet(id); !r) emit commandFailed(r.error());
        });
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "annotation") {
        if (!commandsEnabled_) return;
        rule(addCommandItem(menu, "tree_edit", [this, id] { emit editAnnotation(QString::fromStdString(id)); }), "tree_edit");
        const bool hidden = hiddenAnnotations_.count(id) > 0;
        addCommandItem(menu, "tree_showHide", [this, hidden] {
            for (const auto& x : selectedIds("annotation")) setAnnotationHidden(x, !hidden);
        }, hidden ? 0 : 1);
        menu.addSeparator();
        addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
        menu.exec(e->globalPos());
        return;
    }
    if (kind == "section") {
        if (!commandsEnabled_) return;
        bool hidden = false;
        for (const auto& si : api_sections::of(s).sections())
            if (si.id == id) hidden = si.hidden;
        rule(addCommandItem(menu, "tree_edit", [this, id] { emit editSection(QString::fromStdString(id)); }), "tree_edit");
        addCommandItem(menu, "tree_rename", [this, key = expandKey(it)] { renameNode(key); });
        addCommandItem(menu, "tree_showHide", [this, &s, hidden] {
            forSelected("section", "undo.sectionVisibility", [&s, hidden](const std::string& x) { return api_sections::of(s).setSectionHidden(x, !hidden); });
        }, hidden ? 0 : 1);
        menu.addSeparator();
        addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
        menu.exec(e->globalPos());
        return;
    }
    if (kind != "feature" || !commandsEnabled_) return;
    const auto f = api::core(s).document().document->active().find(id);
    if (!f) return;
    auto addUpdateReferences = [this, &s, &menu](const std::vector<std::string>& ids) {
        bool any = false;
        for (const auto& fid : ids) any = any || !api_features::of(s).remappedReferences(fid).empty();
        if (!any) return;
        addCommandItem(menu, "tree_updateRefs", [this, &s, ids] {
            const auto r = api_features::of(s).updateReferences(ids);
            if (!r) emit commandFailed(r.error());
            else emit message(text("ui.refs.updated", {{"count", QString::number(*r)}}), false);
        });
    };
    if (const auto ids = selectedFeatureIds(); ids.size() > 1) {
        std::vector<bool> sup;
        for (const auto& fid : ids)
            if (const auto g = api::core(s).document().document->active().find(fid)) sup.push_back(g->suppressed());
        const MultiSuppressItems m = multiSuppressItems(sup);
        if (m.suppress) addCommandItem(menu, "tree_suppressSelected", [this] { setSelectedSuppressed(true); });
        if (m.unsuppress) addCommandItem(menu, "tree_unsuppressSelected", [this] { setSelectedSuppressed(false); });
        addSuppressWithDependents(menu, ids, m.suppress, m.unsuppress);
        addUpdateReferences(ids);
        menu.addSeparator();
        const auto held = api::core(s).document().document;
        if (std::any_of(ids.begin(), ids.end(), [&](const std::string& fid) {
                const auto g = held->active().find(fid);
                return !g || !api::ownedCutAlive(*held, *g);
            }))
            addCommandItem(menu, "tree_deleteSelected", [this] { deleteSelectedFeatures(); });
        addGrouping();
        menu.exec(e->globalPos());
        return;
    }
    const bool detached = f->type() == doc::FeatureType::ConnectionCut && f->pattern() && f->pattern()->def()["owner"].contains("detached");
    if (f->type() == doc::FeatureType::ConnectionCut && f->pattern()) {
        if (detached) goto ordinary;
        if (!api::ownedCutAlive(*api::core(s).document().document, *f))
            addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
        addCommandItem(menu, "tree_rollBack", [this, &s, id] {
        if (!rollbackKept({doc::Rollback::Kind::After, id})) api_features::of(s).setRollback({doc::Rollback::Kind::After, id});
    });
        addCommandItem(menu, "tree_detachOwned", [this, &s, id] {
              if (auto r = api_features::of(s).detachOwnedFeature(id); !r) emit commandFailed(r.error());
          });
        menu.exec(e->globalPos());
        return;
    }
ordinary:
    if (f->sketchData()) {
        addCommandItem(menu, "tree_editSketch", [this, id] { emit editSketch(QString::fromStdString(id)); });
        rule(addCommandItem(menu, "tree_extrude", [this, id] { emit extrudeSketch(QString::fromStdString(id)); }), "tree_extrude");
        rule(addCommandItem(menu, "tree_revolve", [this, id] { emit revolveSketch(QString::fromStdString(id)); }), "tree_revolve");
        rule(addCommandItem(menu, "tree_exportSketch", [this, &s, id] {
                 const QFileDialog::Options opt = testMode ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
                 QString filter;
                 QString path = QFileDialog::getSaveFileName(this, txt("ui.tree.exportSketch"), {}, txt("ui.tree.exportSketchFilter"), &filter, opt);
                 if (path.isEmpty()) return;
                 const QString ext = filter.contains("svg", Qt::CaseInsensitive) ? ".svg" : ".dxf";
                 if (!path.endsWith(".dxf", Qt::CaseInsensitive) && !path.endsWith(".svg", Qt::CaseInsensitive)) path += ext;
                 if (auto r = api_sketch::of(s).exportSketchVectors(id, path.toStdString()); !r) emit commandFailed(r.error());
             }),
             "tree_exportSketch");
    } else if (!detached) {
        rule(addCommandItem(menu, "tree_edit", [this, id] { emit editFeature(QString::fromStdString(id)); }), "tree_edit");
        const auto d = api::core(s).document().document;
        for (const std::string& sk : sketchesOf(*f))
            if (d->active().indexOf(sk) >= 0) {
                addCommandItem(menu, "tree_editSketch", [this, sk] { emit editSketch(QString::fromStdString(sk)); });
                break;
            }
    }
    if (f->type() == doc::FeatureType::Plane)
        addCommandItem(menu, "tree_normalTo", [this] { emit normalToRequested(); });
    if (f->type() == doc::FeatureType::SheetCut && !detached) {
        const auto d = api::core(s).document().document;
        const auto sks = sketchesOf(*f);
        const doc::FeaturePtr sk = sks.empty() ? nullptr : d->active().find(sks.front());
        if (sk && sk->sketchData()) {
            const bool flat = sk->sketchData()->plane.sheetFlat;
            const char* item = flat ? "tree_cutToFolded" : "tree_cutToFlat";
            rule(addCommandItem(menu, item, [this, &s, skId = sk->id(), flat] {
                     QMessageBox box(QMessageBox::Question, txt("ui.cutState.title"),
                                     txt(flat ? "ui.cutState.confirmFolded" : "ui.cutState.confirmFlat"), QMessageBox::NoButton, this);
                     box.setObjectName("cutStateBox");
                     QAbstractButton* yes = box.addButton(txt("ui.cutState.move"), QMessageBox::AcceptRole);
                     QAbstractButton* no = box.addButton(txt("ui.common.cancel"), QMessageBox::RejectRole);
                     box.setDefaultButton(qobject_cast<QPushButton*>(yes));
                     box.setEscapeButton(no);
                     box.exec();
                     if (box.clickedButton() != yes) return;
                     if (auto r = api_sheet::of(s).setSketchSheetState(skId, flat ? "folded" : "flat"); !r) emit commandFailed(r.error());
                 }),
                 item);
        }
    }
    if (f->type() == doc::FeatureType::Csys) {
        rule(addCommandItem(menu, "tree_exportStepCsys", [this, id] { emit exportInCsysRequested(QString::fromStdString(id), true); }), "tree_exportStepCsys");
        rule(addCommandItem(menu, "tree_exportStlCsys", [this, id] { emit exportInCsysRequested(QString::fromStdString(id), false); }), "tree_exportStlCsys");
    }
    if (f->type() == doc::FeatureType::ParamCurve) {
        QAction* a = rule(menu.addAction(txt("ui.tree.sketchFromCurve"), [this, id] { emit sketchFromCurveRequested(QString::fromStdString(id)); }),
                          "tree_sketchFromCurve");
        if (!api_sketch::of(s).curvePlane(id)) {
            a->setEnabled(false);
            a->setToolTip(txt("ui.tree.curveNotPlanar"));
            a->setStatusTip(txt("ui.tree.curveNotPlanar"));
        }
        a->setObjectName("tree_sketchFromCurve");
        menu.setToolTipsVisible(true);
    }
    if (f->type() == doc::FeatureType::Frame && api::core(s).document().document->active().isAssembly())
        rule(addCommandItem(menu, "tree_frameWelds", [this, id] { emit frameWeldsRequested(QString::fromStdString(id)); }), "tree_frameWelds");
    if (f->type() == doc::FeatureType::ParamSurface) {
        const auto g = api_geometry::of(s).referenceGeometry(api::StateRef::after(id));
        const bool closed = g && g->surfacesSolid.count(id);
        const auto pr = api::core(s).regenResult();
        const bool bodies = pr && pr->final && !pr->final->bodies.empty();
        for (const char* op : {"add", "cut", "intersect"}) {
            const std::string name = std::string("tree_solidFromSurface") + (op == std::string("add") ? "" : op == std::string("cut") ? "Cut" : "Intersect");
            const std::string key = std::string("ui.tree.solidFromSurface.") + op;
            QAction* a = rule(menu.addAction(txt(key.c_str()),
                                             [this, id, op] {
                                                 emit solidFromSurfaceOpRequested(QString::fromStdString(id), QString::fromLatin1(op));
                                                 if (op == std::string("add")) emit solidFromSurfaceRequested(QString::fromStdString(id));
                                             }),
                              name.c_str());
            const char* why = !closed ? "ui.tree.surfaceNotClosed" : op != std::string("add") && !bodies ? "ui.tree.surfaceNoBodies" : nullptr;
            if (why) {
                a->setEnabled(false);
                a->setToolTip(txt(why));
                a->setStatusTip(txt(why));
            }
        }
        menu.setToolTipsVisible(true);
    }
    menu.addSeparator();
    addCommandItem(menu, "tree_suppress", f->suppressed() ? 1 : 0, [this, &s, id, sup = !f->suppressed()] {
        if (!openSketchKept(id)) api_features::of(s).setSuppressed(id, sup);
    });
    addSuppressWithDependents(menu, {id}, !f->suppressed(), f->suppressed());
    addShowHide(menu, it);
    menu.addSeparator();
    if (const auto pr = api::core(s).regenResult(); pr && pr->featureStatus.count(id) && !api::lostReferenceIds(pr->featureStatus.at(id)).empty())
        addCommandItem(menu, "tree_repair", [this, id] { emit repairRequested(QString::fromStdString(id)); });
    addUpdateReferences({id});
    addCommandItem(menu, "tree_rename", [this, key = expandKey(it)] { renameNode(key); });
    addCommandItem(menu, "tree_delete", [this] { deleteSelectedFeatures(); });
    menu.addSeparator();
    addCommandItem(menu, "tree_rollBack", [this, &s, id] {
        if (!rollbackKept({doc::Rollback::Kind::After, id})) api_features::of(s).setRollback({doc::Rollback::Kind::After, id});
    });
    addGrouping();
    menu.exec(e->globalPos());
}

}
