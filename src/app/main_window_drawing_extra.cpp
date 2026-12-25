// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/busy_indicator_api.h"
#include "app/main_window.h"
#include "app_widgets/check_list.h"
#include "app_widgets/choice_box.h"
#include "app_widgets/confirm_why_api.h"

#include "app_widgets/captions.h"
#include "app_widgets/dialog_buttons_api.h"
#include "app_widgets/icons.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_header_api.h"
#include "app_drawing/sheet_output.h"
#include "drawing_cut/cutting.h"
#include "api/core.h"
#include "api_drawing/drawings.h"
#include "api_elements/elements.h"
#include "api_exchange_mesh/mesh.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QLocale>
#include <QPrintDialog>
#include <QPrinter>
#include <QPrinterInfo>
#include <QSignalBlocker>
#include <QToolButton>
#include <QStandardItemModel>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

namespace {

void syncDrawingPickOk(QPushButton* ok, CheckList* list, bool fresh = false) {
    static constexpr char WHY_PROPERTY[] = "construeConfirmWhy";
    auto* why = static_cast<app_widgets::ConfirmWhy*>(ok->property(WHY_PROPERTY).value<void*>());
    if (!why) {
        why = app_widgets::createConfirmWhy(ok);
        ok->setProperty(WHY_PROPERTY, QVariant::fromValue<void*>(why));
    }
    if (fresh) why->untouch();
    std::vector<ConfirmBlocker> b;
    if (list->checkedIds().empty()) b.push_back({list, text("ui.drawing.pickNone")});
    why->update(b);
}
bool hasSheetMetal(const doc::Element& el) {
    for (const auto& f : el.features())
        if (f->type() == doc::FeatureType::SheetMetal) return true;
    return false;
}
}

void MainWindow::refreshViewExtras(const doc::Document& d, const doc::DrawingView& v) {
    const QSignalBlocker b1(viewSource_), b2(viewPlane_), b3(viewDisplay_), b4(viewFlat_), b5(viewExploded_), b6(viewExplodedView_);
    const bool base = v.kind() == "base";
    const doc::Element* model = nullptr;
    if (base && v.refFile().empty())
        if (const int ei = d.elementIndex(v.refElement()); ei >= 0) model = &d.elements()[size_t(ei)];
    viewSource_->clear();
    if (base && !v.refFile().empty()) {
        viewSource_->addItem(QString::fromStdString(v.refFile()), QString::fromStdString(v.refElement()));
    } else {
        for (const auto& e : d.elements())
            if (!e.isDrawing() && !e.isSpecification())
                viewSource_->addItem(commandIcon(e.isAssembly() ? "assembly" : e.isBody() ? "body" : "part"),
                                     QString::fromStdString(e.name()), QString::fromStdString(e.id()));
    }
    viewSource_->setCurrentIndex(std::max(0, viewSource_->findData(QString::fromStdString(v.refElement()))));
    viewSource_->setEnabled(base && v.refFile().empty());
    viewPlane_->clear();
    viewPlane_->addItem("—", QString());
    for (const auto& dp : DATUM_PLANES)
        viewPlane_->addItem(QString::fromUtf8(txt(dp.label)), QString::fromStdString(api::Json{{"datum", std::string(dp.id)}}.dump()));
    if (model)
        for (const auto& f : model->features())
            if (f->type() == doc::FeatureType::Plane)
                viewPlane_->addItem(QString::fromStdString(f->name()), QString::fromStdString(api::Json{{"feature", f->id()}}.dump()));
    int planeIndex = 0;
    if (v.orientation() == "plane" && v.plane()) {
        planeIndex = viewPlane_->findData(QString::fromStdString(v.plane()->dump()));
        if (planeIndex < 0) {
            viewPlane_->addItem(QString::fromStdString(v.plane()->dump()), QString::fromStdString(v.plane()->dump()));
            planeIndex = viewPlane_->count() - 1;
        }
    } else if (v.orientation() == "plane") {
        viewPlane_->addItem(txt("ui.drawing.viewPlanePicked"), QString("picked"));
        planeIndex = viewPlane_->count() - 1;
    }
    if (model) viewPlane_->addItem(txt("ui.drawing.viewPlanePick"), QString("pick"));
    viewPlane_->setCurrentIndex(planeIndex);
    viewPlane_->setEnabled(base);
    viewDisplay_->setCurrentIndex(v.display() == "render" ? (v.textures() ? 2 : 1) : 0);
    viewDisplay_->setEnabled(base || v.kind() == "projected" || v.kind() == "section" || v.kind() == "detail");
    viewFlat_->setCurrentIndex(v.flat() ? 1 : 0);
    viewFlat_->setEnabled(base && (v.flat() || (model && hasSheetMetal(*model))));
    viewExploded_->setCurrentIndex(v.exploded() ? 1 : 0);
    viewExploded_->setEnabled(base && (v.exploded() || (model ? model->isAssembly() : !v.refFile().empty())));
    viewExplodedView_->clear();
    if (base && v.exploded() && model && model->isAssembly())
        for (const auto& x : model->explodedViews()) viewExplodedView_->addItem(QString::fromStdString(x.name()), QString::fromStdString(x.id()));
    viewExplodedView_->setCurrentIndex(std::max(0, viewExplodedView_->findData(QString::fromStdString(v.explodedView()))));
    viewExplodedView_->setEnabled(viewExplodedView_->count() > 1);
    {
        const QSignalBlocker b(viewFrameScheme_);
        viewFrameScheme_->setChecked(v.frameScheme());
    }
    viewFrameScheme_->setEnabled(base && (v.frameScheme() || (model && model->isAssembly() && v.refFile().empty())));
    {
        const QSignalBlocker b(viewKinematicScheme_);
        viewKinematicScheme_->setChecked(v.kinematicScheme());
    }
    viewKinematicScheme_->setEnabled(base && (v.kinematicScheme() || (model && model->isAssembly() && v.refFile().empty())));
    const bool assemblyBase = base && model && model->isAssembly() && v.refFile().empty();
    {
        const QSignalBlocker b(viewSimplified_);
        viewSimplified_->setChecked(v.simplified());
    }
    viewSimplified_->setEnabled(assemblyBase || v.simplified());
    std::vector<std::string> ids;
    if (assemblyBase)
        for (const auto& in : model->instances()) ids.push_back(in.id());
    std::vector<QComboBox*> shown;
    for (auto* b : viewInstances_->findChildren<QComboBox*>())
        if (!b->objectName().isEmpty()) shown.push_back(b);
    bool same = shown.size() == ids.size();
    for (size_t i = 0; same && i < ids.size(); ++i) same = shown[i]->objectName() == QString::fromStdString("viewInstance_" + ids[i]);
    const auto choiceOf = [&](const std::string& id) {
        const auto has = [&](const std::vector<std::string>& l) { return std::find(l.begin(), l.end(), id) != l.end(); };
        return has(v.omit()) ? 1 : has(v.environment()) ? 2 : 0;
    };
    if (same) {
        for (size_t i = 0; i < ids.size(); ++i) {
            const QSignalBlocker b(shown[i]);
            shown[i]->setCurrentIndex(choiceOf(ids[i]));
        }
    } else {
        for (auto* old : shown) {
            old->setObjectName(QString());
            old->hide();
            old->deleteLater();
        }
        if (assemblyBase)
            for (const auto& in : model->instances()) {
                auto* box = new QComboBox;
                box->setObjectName(QString::fromStdString("viewInstance_" + in.id()));
                box->addItem(QString::fromStdString(in.name()) + " — " + txt("ui.drawing.instanceShown"), QString("shown"));
                box->addItem(QString::fromStdString(in.name()) + " — " + txt("ui.drawing.instanceOmit"), QString("omit"));
                box->addItem(QString::fromStdString(in.name()) + " — " + txt("ui.drawing.instanceEnvironment"), QString("environment"));
                box->setCurrentIndex(choiceOf(in.id()));
                viewInstances_->layout()->addWidget(box);
                connect(box, &QComboBox::activated, this, [this] {
                    api::Json omit = api::Json::array(), env = api::Json::array();
                    for (auto* b : viewInstances_->findChildren<QComboBox*>()) {
                        if (b->objectName().isEmpty()) continue;
                        const std::string id = b->objectName().mid(13).toStdString();
                        if (b->currentData().toString() == "omit") omit.push_back(id);
                        if (b->currentData().toString() == "environment") env.push_back(id);
                    }
                    applyViewFields(drawingView_->selectedViews(),
                                    api::Json{{"omit", omit.empty() ? api::Json() : omit}, {"environment", env.empty() ? api::Json() : env}});
                });
            }
    }
    {
        const QSignalBlocker b1(viewExtremeMate_), b2(viewExtremeValue_);
        viewExtremeMate_->clear();
        viewExtremeMate_->addItem("—", QString());
        if (assemblyBase)
            for (const auto& mt : model->mates()) viewExtremeMate_->addItem(QString::fromStdString(mt.name()), QString::fromStdString(mt.id()));
        viewExtremeMate_->setCurrentIndex(v.extreme() ? std::max(0, viewExtremeMate_->findData(QString::fromStdString(v.extreme()->mate))) : 0);
        if (!viewExtremeValue_->hasFocus()) viewExtremeValue_->setText(v.extreme() ? QString::fromStdString(v.extreme()->value) : QString());
    }
    if (auto* form = qobject_cast<QFormLayout*>(viewBar_->layout())) {
        form->setRowVisible(viewSimplified_, assemblyBase || v.simplified());
        form->setRowVisible(viewInstances_, assemblyBase && !model->instances().empty());
        form->setRowVisible(viewExtremeMate_, assemblyBase && !model->mates().empty());
        form->setRowVisible(viewExtremeValue_, assemblyBase && !model->mates().empty());
    }
    for (auto* old : viewSections_->findChildren<QCheckBox*>()) {
        old->hide();
        old->deleteLater();
    }
    std::optional<std::vector<std::string>> list = v.sections();
    std::vector<doc::Section> sections;
    if (base || v.kind() == "projected")
        if (const auto vs = api_drawing::drawingsOf(model_->session()).viewSections(v.id()); vs.found) {
            if (v.kind() == "projected") list = vs.list;
            if (!vs.baseFlat) sections = vs.modelSections;
        }
    std::vector<std::string> effective;
    for (const auto& s : sections)
        if (list ? std::find(list->begin(), list->end(), s.id) != list->end() : !s.hidden) effective.push_back(s.id);
    for (const auto& s : sections) {
        auto* box = new QCheckBox(QString::fromStdString(s.name));
        box->setObjectName(QString::fromStdString("viewSection_" + s.id));
        box->setChecked(std::find(effective.begin(), effective.end(), s.id) != effective.end());
        viewSections_->layout()->addWidget(box);
        connect(box, &QCheckBox::clicked, this, [this, viewId = v.id()] {
            api::Json ids = api::Json::array();
            for (auto* b : viewSections_->findChildren<QCheckBox*>())
                if (!b->isHidden() && b->isChecked()) ids.push_back(b->objectName().mid(12).toStdString());
            QTimer::singleShot(0, this, [this, viewId, ids] { applyViewField(viewId, api::Json{{"sections", ids}}); });
        });
    }
    if (auto* form = qobject_cast<QFormLayout*>(viewBar_->layout())) form->setRowVisible(viewSections_, !sections.empty());
    if (auto* form = qobject_cast<QFormLayout*>(viewBar_->layout())) {
        form->setRowVisible(viewLocalDepth_, !v.localSections().empty());
        form->setRowVisible(viewLetter_, v.kind() == "section" || v.kind() == "detail" || v.kind() == "auxiliary");
    }
    if (!viewLetter_->hasFocus()) {
        const QSignalBlocker bl(viewLetter_);
        viewLetter_->setText(QString::fromStdString(v.letter()));
    }
    if (!v.localSections().empty() && !viewLocalDepth_->hasFocus()) {
        const QSignalBlocker bl(viewLocalDepth_);
        viewLocalDepth_->setText(QString::number(v.localSections().back().offset(), 'g', 10).replace('.', QLocale().decimalPoint()));
    }

}

void MainWindow::startViewPlanePick() {
    if (!drawingActive() || currentSheet_.empty()) return;
    const auto d = api::core(model_->session()).document().document;
    const std::string view = selectedView();
    const int si = d->active().sheetIndex(currentSheet_);
    if (si < 0) return;
    const doc::Sheet& sh = d->active().sheets()[size_t(si)];
    const int vi = sh.viewIndex(view);
    if (vi < 0 || sh.views()[size_t(vi)].kind() != "base" || !sh.views()[size_t(vi)].refFile().empty()) return;
    const std::string modelId = sh.views()[size_t(vi)].refElement();
    if (d->elementIndex(modelId) < 0) return;
    const std::string drawing = d->active().id();
    if (auto r = api_elements::of(model_->session()).setActiveElement(modelId); !r) {
        feedback_->fail(r.error());
        return;
    }
    viewPlanePick_ = ViewPlanePick{drawing, currentSheet_, view};
    setMode(Mode::PickPlane);
    setPrompt(text("ui.status.pickViewPlane"));
}

void MainWindow::finishViewPlanePick(const std::optional<api::Json>& def) {
    if (!viewPlanePick_) return;
    const ViewPlanePick p = *viewPlanePick_;
    viewPlanePick_.reset();
    if (mode_ == Mode::PickPlane) setMode(Mode::Part);
    auto& s = model_->session();
    if (api::core(s).document().document->active().id() != p.drawing)
        if (auto r = api_elements::of(s).setActiveElement(p.drawing); !r) {
            feedback_->fail(r.error());
            return;
        }
    if (!p.sheet.empty() && currentSheet_ != p.sheet) selectSheet(p.sheet);
    if (def)
        if (auto r = api_drawing::drawingsOf(s).updateView(p.view, *def); !r) feedback_->fail(r.error());
    selectView(p.view);
}

QWidget* MainWindow::buildDrawingPickPanel() {
    drawingPickPanel_ = new QFrame;
    drawingPickPanel_->setObjectName("drawingPickPanel");
    drawingPickPanel_->setFrameShape(QFrame::StyledPanel);
    drawingPickPanel_->setFixedWidth(260);
    auto* v = new QVBoxLayout(drawingPickPanel_);
    v->setContentsMargins(6, 6, 6, 6);
    auto* head = app_widgets::createPanelHeader(QString(), "drawingPickClose");
    drawingPickTitle_ = head->title();
    drawingPickTitle_->setObjectName("drawingPickTitle");
    head->onCloseRequested(this, [this] { closeDrawingPick(); });
    v->addWidget(head->widget());
    v->addWidget(new QLabel(txt("ui.drawing.drawingsAndBillsOfMaterials")));
    drawingPickList_ = new CheckList("drawingPickList");
    v->addWidget(drawingPickList_, 1);
    auto* all = new QHBoxLayout;
    auto* selAll = new QPushButton(txt("ui.drawing.selectAll"));
    selAll->setObjectName("drawingPickAll");
    auto* selNone = new QPushButton(txt("ui.drawing.clearAll"));
    selNone->setObjectName("drawingPickNone");
    all->addWidget(selAll);
    all->addWidget(selNone);
    v->addLayout(all);
    auto* btns = app_widgets::createDialogButtons("drawingPickOk", "drawingPickCancel");
    drawingPickOk_ = btns->ok();
    v->addWidget(btns->widget());
    connect(selAll, &QPushButton::clicked, this, [this] { drawingPickList_->setAllChecked(true); });
    connect(selNone, &QPushButton::clicked, this, [this] { drawingPickList_->setAllChecked(false); });
    connect(drawingPickList_, &CheckList::changed, this, [this] { syncDrawingPickOk(drawingPickOk_, drawingPickList_); });
    btns->onAccepted(this, [this] { acceptDrawingPick(); });
    btns->onCancelled(this, [this] { closeDrawingPick(); });
    drawingPickPanel_->hide();
    return drawingPickPanel_;
}

void MainWindow::showDrawingPick(PickPurpose purpose) {
    if (!(drawingActive() || specificationActive()) || exportPending_) return;
    pickPurpose_ = purpose;
    auto* host = specificationActive() ? qobject_cast<QHBoxLayout*>(specPage_->layout()) : drawingRow_;
    if (host && host->indexOf(drawingPickPanel_) < 0) host->insertWidget(1, drawingPickPanel_);
    drawingPickTitle_->setText(purpose == PickPurpose::Pdf   ? txt("ui.drawing.exportPdf")
                               : purpose == PickPurpose::Dxf ? txt("ui.drawing.exportDxf")
                               : purpose == PickPurpose::Svg ? txt("ui.drawing.exportSvg")
                                                             : txt("ui.common.print"));
    if (!drawingPickPanel_->isVisible()) titleBlockBeforePick_ = titleBlockPanel_ && titleBlockPanel_->isVisible();
    if (titleBlockPanel_ && titleBlockPanel_->isVisible()) showDrawingPanel(false);
    fillDrawingPick(nullptr);
    syncDrawingPickOk(drawingPickOk_, drawingPickList_, true);
    drawingPickPanel_->show();
}

void MainWindow::fillDrawingPick(const std::set<std::string>* keepChecked) {
    const auto d = api::core(model_->session()).document().document;
    std::vector<CheckList::Item> items;
    for (const auto& e : d->elements())
        if (e.isDrawing() || e.isSpecification()) {
            const bool cut = e.isDrawing() && drawing::isCutPlan(e);
            const bool checked = keepChecked ? keepChecked->count(e.id()) > 0
                                             : app_drawing::drawingPickChecked(cut, e.id() == d->activeElement(), pickPurpose_ == PickPurpose::Dxf);
            items.push_back({QString::fromStdString(e.id()), QString::fromStdString(e.name()), checked, true,
                             commandIcon(e.isDrawing() ? "newDrawing" : "specification")});
        }
    drawingPickList_->setItems(items);
}

void MainWindow::refreshDrawingPick() {
    if (!drawingPickPanel_ || !drawingPickPanel_->isVisible()) return;
    if (!(drawingActive() || specificationActive())) {
        closeDrawingPick();
        return;
    }
    const auto was = drawingPickList_->checkedIds();
    const std::set<std::string> keep(was.begin(), was.end());
    fillDrawingPick(&keep);
    syncDrawingPickOk(drawingPickOk_, drawingPickList_);
}

std::vector<std::string> MainWindow::pickedDrawings() const { return drawingPickList_->checkedIds(); }

void MainWindow::closeDrawingPick() {
    drawingPickPanel_->hide();
    if (titleBlockBeforePick_ && drawingActive()) showDrawingPanel(true);
    titleBlockBeforePick_ = false;
}

void MainWindow::acceptDrawingPick() {
    auto drawings = pickedDrawings();
    {
        const auto d = api::core(model_->session()).document().document;
        std::erase_if(drawings, [&](const std::string& id) { return d->elementIndex(id) < 0; });
    }
    if (drawings.empty()) return;
    closeDrawingPick();
    if (pickPurpose_ == PickPurpose::Print) {
        printDrawings(drawings);
        return;
    }
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const std::string active = api::core(model_->session()).document().document->active().id();
    QString suggested;
    if (drawings.size() == 1 && drawings.front() == active && !currentSheet_.empty()) {
        suggested = QString::fromStdString(api_exchange_mesh::of(model_->session()).exportFileName(active, currentSheet_));
    } else if (const auto p = api::core(model_->session()).path()) {
        suggested = QFileInfo(QString::fromStdString(*p)).completeBaseName();
    } else {
        suggested = txt("ui.drawing.drawings");
    }
    const bool dxf = pickPurpose_ == PickPurpose::Dxf, svg = pickPurpose_ == PickPurpose::Svg;
    const QString ext = dxf ? ".dxf" : svg ? ".svg" : ".pdf";
    QString path = QFileDialog::getSaveFileName(this, txt(dxf ? "ui.drawing.exportDxf" : svg ? "ui.drawing.exportSvg" : "ui.drawing.exportPdf"),
                                                suggested + ext, dxf ? "DXF (*.dxf)" : svg ? "SVG (*.svg)" : "PDF (*.pdf)", nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(ext, Qt::CaseInsensitive)) path += ext;
    auto r = dxf   ? api_drawing::drawingsOf(model_->session()).exportDrawingsDxf(drawings, path.toStdString())
             : svg ? api_drawing::drawingsOf(model_->session()).exportDrawingsSvg(drawings, path.toStdString())
                   : api_drawing::drawingsOf(model_->session()).exportDrawingsPdf(drawings, path.toStdString());
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setProperty("exportPath", path);
    exportPending_ = true;
    model_->noteExportStarted();
    statusRegen_->setText(text("ui.export.running"));
    showExportCancel(QString::fromStdString(*r));
    updateExportActions();
}

void MainWindow::cmdPrint() {
    if (mode_ != Mode::Part || exportPending_) return;
    if (drawingActive() || specificationActive()) {
        showDrawingPick(PickPurpose::Print);
        return;
    }
    if (!specificationActive() || currentSheet_.empty()) return;
    auto g = busyRun("sheetGraphics", [&] { return api_drawing::drawingsOf(model_->session()).sheetGraphics(currentSheet_); });
    if (!g) {
        feedback_->fail(g.error());
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    if (!testPrintTarget_.isEmpty()) {
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(testPrintTarget_);
    } else {
        QPrintDialog dlg(&printer, this);
        if (dlg.exec() != QDialog::Accepted) return;
    }
    if (!app_drawing::printSheets(printer, {*g})) showToast(text("ui.print.failed"), true);
    else showToast(text("ui.print.done", {{"count", "1"}}));
}

void MainWindow::printDrawings(const std::vector<std::string>& drawings) {
    auto sheets = busyRun("drawingSheets", [&] { return api_drawing::drawingsOf(model_->session()).drawingSheets(drawings); });
    if (!sheets) {
        feedback_->fail(sheets.error());
        return;
    }
    QPrinter printer(QPrinter::HighResolution);
    if (!testPrintTarget_.isEmpty()) {
        printer.setOutputFormat(QPrinter::PdfFormat);
        printer.setOutputFileName(testPrintTarget_);
    } else {
        QPrintDialog dlg(&printer, this);
        dlg.setObjectName("printDialog");
        if (dlg.exec() != QDialog::Accepted) return;
    }
    if (!app_drawing::printSheets(printer, *sheets)) {
        showToast(text("ui.print.failed"), true);
        return;
    }
    showToast(text("ui.print.done", {{"count", QString::number(sheets->size())}}));
}

}
