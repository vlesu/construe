// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_mesh/mesh.h"
#include "api_exchange_brep/brep.h"
#include "api_sheet/sheet_metal.h"
#include "api/core.h"
#include "api_geometry/geometry.h"
#include "api_variables/variables.h"
#include "app_widgets/busy_indicator_api.h"
#include "app_drawing/export_panel.h"
#include "app_widgets/panel_header_api.h"
#include "app_widgets/choice_box.h"

#include "app_widgets/messages.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/theme.h"
#include "kernel/tolerances.h"
#include "expr/quantity.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <functional>
#include <numbers>
#include <set>

namespace construe::app {

namespace {
QString lengthUnitLabel(const std::string& u) {
    if (u == "mm") return txt("ui.common.mm2");
    if (u == "cm") return txt("ui.common.cm");
    if (u == "m") return txt("ui.common.m");
    return QString::fromStdString(u);
}
}

ExportPanel::ExportPanel(api::Session& session, QWidget* parent) : QWidget(parent), session_(session) {
    setObjectName("exportPanel");
    auto* ev = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(txt("ui.common.export"), app_widgets::PanelHeader::CommandButtons{"exportOk", "exportCancel"});
    title_ = head->title();
    ok_ = head->okButton();
    okWhy_ = app_widgets::createConfirmWhy(ok_);
    ev->addWidget(head->widget());
    auto* form = new QFormLayout;
    form_ = form;
    auto* file = new ChoiceBox({{"stl", "STL", "exportFileStl"}, {"3mf", "3MF", "exportFile3mf"}, {"obj", "OBJ", "exportFileObj"},
                                {"gltf", "glTF", "exportFileGltf"}, {"iges", "IGES", "exportFileIges"},
                                {"dxf", txt("ui.export.flatPatternDxf"), "exportFileFlatDxf"}});
    file->setObjectName("exportFile");
    file_ = file;
    form->addRow(txt("ui.common.file"), file);
    object_ = new QComboBox;
    object_->setObjectName("exportObject");
    form->addRow(txt("ui.common.object"), object_);
    csys_ = new QComboBox;
    csys_->setObjectName("exportCsys");
    form->addRow(txt("ui.export.csys"), csys_);
    items_ = new CheckList("exportItems");
    items_->setProperty("retranslateItems", true);
    items_->setMaximumHeight(120);
    form->addRow(txt("ui.export.contents"), items_);
    perPart_ = new QCheckBox(txt("ui.export.filePerPart"));
    perPart_->setObjectName("exportPerPart");
    form->addRow("", perPart_);
    assembly_ = new QCheckBox(txt("ui.export.assemblyOneObject"));
    assembly_->setObjectName("exportAssembly");
    form->addRow("", assembly_);
    asShown_ = new QCheckBox(txt("ui.export.asShown"));
    asShown_->setObjectName("exportAsShown");
    form->addRow("", asShown_);
    bendLines_ = new QCheckBox(txt("ui.export.bendLines"));
    bendLines_->setObjectName("exportBendLines");
    bendLines_->setChecked(true);
    form->addRow("", bendLines_);
    segments_ = new QCheckBox(txt("ui.export.dxfSegments"));
    segments_->setObjectName("exportDxfSegments");
    form->addRow("", segments_);
    labels_ = new QCheckBox(txt("ui.export.dxfLabels"));
    labels_->setObjectName("exportDxfLabels");
    form->addRow("", labels_);
    facesOnly_ = new QCheckBox;
    facesOnly_->setObjectName("exportFacesOnly");
    form->addRow("", facesOnly_);
    connect(facesOnly_, &QCheckBox::toggled, this, [this] {
        update();
        runCheck();
    });
    print_ = new QCheckBox;
    print_->setObjectName("exportPrint");
    setPrinterClearance(clearance_);
    form->addRow("", print_);
    threadExternal_ = new QComboBox;
    threadExternal_->setObjectName("exportThreadExternal");
    threadExternal_->addItems({"4h", "6h", "6g", "6f", "6e", "8g", "8h"});
    form->addRow(txt("ui.export.threadExternal"), threadExternal_);
    threadInternal_ = new QComboBox;
    threadInternal_->setObjectName("exportThreadInternal");
    threadInternal_->addItems({"4H", "5H", "6H", "7H", "8H", "6G", "7G"});
    form->addRow(txt("ui.export.threadInternal"), threadInternal_);
    printDirection_ = new QComboBox;
    printDirection_->setObjectName("exportPrintDirection");
    printDirection_->addItem(txt("ui.export.printDirectionNone"), QString());
    printDirection_->addItem("Z", "z");
    printDirection_->addItem("Y", "y");
    printDirection_->addItem("X", "x");
    form->addRow(txt("ui.export.printDirection"), printDirection_);
    for (QComboBox* c : {threadExternal_, threadInternal_, printDirection_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] { runCheck(); });
    auto* fmtW = new ChoiceBox({{"binary", txt("ui.export.binary"), "exportBinary"}, {"ascii", "ASCII", "exportAscii"}});
    fmtW->setObjectName("exportStlFormat");
    stlFormat_ = fmtW;
    form->addRow(txt("ui.export.format"), fmtW);
    precision_ = new QComboBox;
    precision_->setObjectName("exportPrecision");
    precision_->addItems({txt("ui.export.coarse"), txt("ui.export.normal"), txt("ui.export.fine"), txt("ui.export.custom")});
    precision_->setCurrentIndex(1);
    form->addRow(txt("ui.export.accuracy"), precision_);
    chord_ = app_widgets::createExprField();
    chord_->widget()->setObjectName("exportChord");
    chordLabel_ = new QLabel;
    form->addRow(chordLabel_, chord_->widget());
    angle_ = app_widgets::createExprField();
    angle_->widget()->setObjectName("exportAngle");
    form->addRow(QString::fromUtf8(txt("ui.export.angle")), angle_->widget());
    connect(precision_, &QComboBox::currentIndexChanged, this, [this] {
        update();
        runCheck();
    });
    connect(chord_->widget(), &QLineEdit::textEdited, this, &ExportPanel::update);
    connect(angle_->widget(), &QLineEdit::textEdited, this, &ExportPanel::update);
    connect(perPart_, &QCheckBox::toggled, this, &ExportPanel::update);
    connect(print_, &QCheckBox::toggled, this, [this] {
        update();
        runCheck();
    });
    connect(file_, &QComboBox::currentIndexChanged, this, [this] {
        const QString was = shownFile_;
        shownFile_ = file_->current();
        if (was != shownFile_) fillItems();
        update();
        if (shownFile_ != "stl" || was == "dxf") runCheck();
    });
    connect(object_, &QComboBox::currentIndexChanged, this, [this] {
        fillCsys();
        fillItems();
        update();
        runCheck();
    });
    connect(items_, &CheckList::changed, this, [this] {
        update();
        runCheck();
    });
    ev->addLayout(form);
    check_ = new QLabel;
    check_->setObjectName("exportCheck");
    check_->setWordWrap(true);
    ev->addWidget(check_);
    printReport_ = new QLabel;
    printReport_->setObjectName("exportPrintReport");
    printReport_->setWordWrap(true);
    ev->addWidget(printReport_);
    ev->addStretch(1);
    head->onAccepted(this, [this] { emit accepted(); });
    head->onCancelled(this, [this] { emit cancelled(); });
    head->acceptOnEnter(this);
}

std::optional<std::pair<double, double>> ExportPanel::params(QString* err, QLineEdit** bad) const {
    const int i = precision_->currentIndex();
    if (i == 3) {
        const std::string unit = api::core(session_).document().document->lengthUnit();
        const auto c = api_variables::of(session_).checkExpression(chord_->expression(), expr::LENGTH);
        if (bad) *bad = chord_->widget();
        if (!c) {
            if (err) *err = errorText(c.error());
            return std::nullopt;
        }
        if (!(c->value >= kernel::KERNEL_MIN_CHORD && c->value <= kernel::KERNEL_MAX_CHORD)) {
            if (err) {
                auto toDoc = [&](double mm) {
                    auto q = api_variables::of(session_).checkExpression(QString::number(mm, 'g', 17).toStdString() + " mm", expr::LENGTH);
                    return q ? formatNumber(q->valueInDocUnits) + " " + lengthUnitLabel(unit) : QString();
                };
                *err = text("ui.export.chordRange", {{"min", toDoc(kernel::KERNEL_MIN_CHORD)}, {"max", toDoc(kernel::KERNEL_MAX_CHORD)}});
            }
            return std::nullopt;
        }
        if (bad) *bad = angle_->widget();
        std::string at = angle_->expression();
        if (QRegularExpression("^\\s*[+-]?(\\d+\\.?\\d*|\\.\\d+)([eE][+-]?\\d+)?\\s*$").match(QString::fromStdString(at)).hasMatch()) at += " deg";
        const auto a = api_variables::of(session_).checkExpression(at, expr::ANGLE);
        if (!a) {
            if (err) *err = errorText(a.error());
            return std::nullopt;
        }
        if (!(a->value >= kernel::KERNEL_MIN_ANGLE_TOL && a->value <= std::numbers::pi / 2 + 1e-12)) {
            if (err) *err = text("ui.export.angleRange", {{"min", formatNumber(qRadiansToDegrees(kernel::KERNEL_MIN_ANGLE_TOL)) + QString::fromUtf8("°")}});
            return std::nullopt;
        }
        if (bad) *bad = nullptr;
        return std::make_pair(c->value, std::min(a->value, std::numbers::pi / 2));
    }
    const auto normal = api_exchange_mesh::of(session_).stlDefaultTolerances();
    if (i == 1) return std::make_pair(normal.chordTol, normal.angleTol);
    const bool coarse = i == 0;
    return std::make_pair(std::clamp(normal.chordTol * (coarse ? STL_COARSE_FACTOR : STL_FINE_FACTOR), kernel::KERNEL_MIN_CHORD, kernel::KERNEL_MAX_CHORD),
                          qDegreesToRadians(coarse ? STL_COARSE_ANGLE_DEG : STL_FINE_ANGLE_DEG));
}

void ExportPanel::fillCsys() {
    const QSignalBlocker b(csys_);
    const QString was = csys_->currentData().toString();
    csys_->clear();
    csys_->addItem(txt("ui.csys.partOrigin"), QString());
    const auto d = api::core(session_).document().document;
    const int ei = d->elementIndex(object_->currentData().toString().toStdString());
    if (ei >= 0)
        for (const auto& f : d->elements()[size_t(ei)].features())
            if (f->type() == doc::FeatureType::Csys && !f->suppressed()) csys_->addItem(QString::fromStdString(f->name()), QString::fromStdString(f->id()));
    csys_->setCurrentIndex(std::max(0, csys_->findData(was)));
}

void ExportPanel::setCsys(const std::string& id) {
    fillCsys();
    csys_->setCurrentIndex(std::max(0, csys_->findData(QString::fromStdString(id))));
    update();
}

void ExportPanel::fillItems() { items_->setItems(contentRows()); }

std::vector<CheckList::Item> ExportPanel::contentRows() const {
    std::vector<CheckList::Item> rows;
    const auto d = api::core(session_).document().document;
    const int ei = d->elementIndex(object_->currentData().toString().toStdString());
    if (ei < 0) return rows;
    const auto& el = d->elements()[size_t(ei)];
    auto add = [&](const QString& text, const QString& id, bool enabled) { rows.push_back({id, text, true, enabled}); };
    if (flat()) {
        api_sheet::FlatExportOptions o;
        o.element = el.id();
        if (auto parts = busyRun("flatParts", [&] { return api_sheet::of(session_).flatParts(o); }))
            for (const auto& p : *parts) add(QString::fromStdString(p.name), QString::fromStdString(p.key), true);
        return rows;
    }
    if (el.isAssembly()) {
        for (const auto& in : el.instances())
            if (!in.suppressed()) rows.push_back({QString::fromStdString(in.id()), QString::fromStdString(in.name()), !in.hidden(), true});
        bool fasteners = false, frames = false;
        std::set<std::string> seen;
        std::function<void(const doc::Element&)> scan = [&](const doc::Element& e) {
            if (!seen.insert(e.id()).second) return;
            for (const auto& f : e.features())
                if (!f->suppressed()) {
                    fasteners = fasteners || f->type() == doc::FeatureType::Connection;
                    frames = frames || f->type() == doc::FeatureType::Frame;
                }
            for (const auto& in : e.instances())
                if (const int i = in.refFile().empty() ? d->elementIndex(in.refElement()) : -1; i >= 0 && !in.suppressed() && d->elements()[size_t(i)].isAssembly())
                    scan(d->elements()[size_t(i)]);
        };
        scan(el);
        if (fasteners) add(txt("ui.export.fasteners"), QString::fromLatin1(FASTENERS_ROW), true);
        if (frames) add(txt("ui.export.frames"), QString::fromLatin1(FRAMES_ROW), true);
    } else if (el.id() == d->active().id()) {
        if (auto bs = api_geometry::of(session_).bodies(api::StateRef::final()))
            for (size_t i = 0; i < bs->size(); ++i) add(QString(txt("ui.export.bodyN")).arg(i + 1), QString::fromStdString((*bs)[i].bodyId), true);
    } else {
        add(txt("ui.export.allBodies"), QString(), false);
    }
    return rows;
}

bool ExportPanel::hasRow(const char* id) const {
    for (int i = 0; i < items_->count(); ++i)
        if (items_->item(i)->data(Qt::UserRole).toString() == QLatin1String(id)) return true;
    return false;
}

std::optional<ExportPanel::Contents> ExportPanel::contents() const {
    if (items_->checkedCount() == 0) return std::nullopt;
    Contents c;
    std::vector<std::string> ids;
    int rows = 0;
    for (int i = 0; i < items_->count(); ++i) {
        const std::string id = items_->item(i)->data(Qt::UserRole).toString().toStdString();
        if (id != FASTENERS_ROW && id != FRAMES_ROW && !id.empty()) ++rows;
    }
    for (const auto& id : items_->checkedIds())
        if (id != FASTENERS_ROW && id != FRAMES_ROW && !id.empty()) ids.push_back(id);
    const auto checkedIds = items_->checkedIds();
    c.fasteners = !hasRow(FASTENERS_ROW) || std::find(checkedIds.begin(), checkedIds.end(), FASTENERS_ROW) != checkedIds.end();
    c.frames = !hasRow(FRAMES_ROW) || std::find(checkedIds.begin(), checkedIds.end(), FRAMES_ROW) != checkedIds.end();
    if (ids.empty() && rows > 0) c.instances = false;
    else if (int(ids.size()) < rows) c.items = ids;
    return c;
}

std::optional<api_exchange_mesh::MeshExportOptions> ExportPanel::meshOptions() const {
    const auto p = params();
    if (!p) return std::nullopt;
    api_exchange_mesh::MeshExportOptions o;
    o.fileFormat = threeMf()           ? exchange::MeshFileFormat::ThreeMf
                   : fileIs("obj")  ? exchange::MeshFileFormat::Obj
                   : fileIs("gltf") ? exchange::MeshFileFormat::Gltf
                                            : exchange::MeshFileFormat::Stl;
    o.stlFormat = stlFormat_->current() == "binary" ? exchange::StlFormat::Binary : exchange::StlFormat::Ascii;
    if (precision_->currentIndex() != 1) {
        o.chordalDeviation = p->first;
        o.angularDeviation = p->second;
    }
    o.element = object_->currentData().toString().toStdString();
    const auto c = contents();
    if (!c) return std::nullopt;
    o.items = c->items;
    o.instances = c->instances;
    o.fasteners = c->fasteners;
    o.frames = c->frames;
    o.perPart = fileIs("stl") && perPart_->isChecked();
    if (!o.perPart) o.csys = csys_->currentData().toString().toStdString();
    const bool facesOnly = facesOnlyAvailable() && facesOnly_->isChecked();
    if (print_->isChecked() && !facesOnly) {
        printprep::Options po;
        po.clearance = clearance_;
        po.externalThreadField = threadExternal_->currentText().toStdString();
        po.internalThreadField = threadInternal_->currentText().toStdString();
        po.printDirection = printDirection_->currentData().toString().toStdString();
        o.print = po;
    }
    if (facesOnly) o.faces = faces_;
    o.assembly = assemblyAvailable() && assembly_->isChecked();
    return o;
}

void ExportPanel::setSelectedFaces(const std::string& element, std::vector<std::string> faces) {
    facesElement_ = element;
    faces_ = std::move(faces);
}

bool ExportPanel::facesOnlyAvailable() const {
    return !faces_.empty() && object_->currentData().toString().toStdString() == facesElement_ && !flat() && !iges();
}

bool ExportPanel::asShownAvailable() const {
    if (flat()) return false;
    const auto d = api::core(session_).document().document;
    const int ei = d->elementIndex(object_->currentData().toString().toStdString());
    return ei >= 0 && d->elements()[size_t(ei)].isAssembly() && d->elements()[size_t(ei)].explodedView() != nullptr;
}

bool ExportPanel::assemblyAvailable() const {
    if (!threeMf()) return false;
    const auto d = api::core(session_).document().document;
    const int ei = d->elementIndex(object_->currentData().toString().toStdString());
    return ei >= 0 && d->elements()[size_t(ei)].isAssembly();
}

void ExportPanel::setPrinterClearance(double mm) {
    clearance_ = mm;
    print_->setText(text("ui.export.print", {{"clearance", formatNumber(mm)}}));
}

std::optional<api_exchange_brep::IgesExportOptions> ExportPanel::igesOptions() const {
    if (!iges()) return std::nullopt;
    api_exchange_brep::IgesExportOptions o;
    o.element = object_->currentData().toString().toStdString();
    const auto c = contents();
    if (!c) return std::nullopt;
    o.items = c->items;
    o.instances = c->instances;
    o.fasteners = c->fasteners;
    o.frames = c->frames;
    o.csys = csys_->currentData().toString().toStdString();
    return o;
}

void ExportPanel::runCheck() {
    if (iges()) {
        check_->clear();
        return;
    }
    if (flat()) {
        flatOk_ = false;
        api_sheet::FlatExportOptions o;
        o.element = object_->currentData().toString().toStdString();
        o.items = items_->checkedIds();
        const bool any = !o.items.empty();
        if (items_->count() > 0 && !any) {
            check_->clear();
            refreshOk();
            return;
        }
        auto r = busyRun("flatParts", [&] { return api_sheet::of(session_).flatParts(o); });
        if (!r) {
            check_->setText(errorText(r.error()));
            check_->setStyleSheet(QString("color: %1;").arg(COLOR_WARNING.color.name()));
            refreshOk();
            return;
        }
        QStringList lines;
        bool warned = false;
        for (const auto& p : *r) {
            lines << text("ui.export.flatOk", {{"name", QString::fromStdString(p.name)}, {"loops", QString::number(p.loops)}, {"area", formatNumber(p.area)}});
            if (p.warning) lines << errorText(*p.warning), warned = true;
        }
        check_->setText(lines.join("\n"));
        check_->setStyleSheet(warned ? QString("color: %1;").arg(COLOR_WARNING.color.name()) : QString());
        flatOk_ = true;
        update();
        return;
    }
    const auto o = meshOptions();
    if (!o) {
        check_->clear();
        return;
    }
    auto r = busyRun("meshReport", [&] { return api_exchange_mesh::of(session_).meshReport(*o); });
    if (!r) {
        check_->setText(errorText(r.error()));
        check_->setStyleSheet(QString("color: %1;").arg(COLOR_WARNING.color.name()));
        return;
    }
    QStringList bad;
    for (const auto& c : *r)
        if (!c.ok())
            bad << text("ui.export.checkBad", {{"name", QString::fromStdString(c.name)}, {"open", QString::number(c.openEdges)},
                                               {"flipped", QString::number(c.flippedEdges)}, {"nonManifold", QString::number(c.nonManifoldEdges)},
                                               {"degenerate", QString::number(c.degenerate)}});
    check_->setText(bad.isEmpty() ? text("ui.export.checkOk") : bad.join("\n"));
    check_->setStyleSheet(bad.isEmpty() ? QString() : QString("color: %1;").arg(COLOR_WARNING.color.name()));
    runPrintReport();
}

void ExportPanel::runPrintReport() {
    printReport_->clear();
    const auto o = meshOptions();
    if (!o || !o->print) return;
    auto r = busyRun("printReport", [&] { return api_exchange_mesh::of(session_).printReport(*o); });
    if (!r) {
        printReport_->setText(errorText(r.error()));
        printReport_->setStyleSheet(QString("color: %1;").arg(COLOR_WARNING.color.name()));
        return;
    }
    bool warned = false;
    for (const auto& b : *r) warned = warned || !b.warnings.empty();
    QStringList lines;
    for (const std::string& l : app_drawing::printReportLines(*r)) lines << QString::fromStdString(l);
    printReport_->setText(lines.join("\n"));
    printReport_->setStyleSheet(warned ? QString("color: %1;").arg(COLOR_WARNING.color.name()) : QString());
}

std::optional<api_sheet::FlatExportOptions> ExportPanel::flatOptions() const {
    if (!flat() || !flatOk_) return std::nullopt;
    api_sheet::FlatExportOptions o;
    o.element = object_->currentData().toString().toStdString();
    const std::vector<std::string> ids = items_->checkedIds();
    if (ids.empty()) return std::nullopt;
    if (int(ids.size()) < items_->count()) o.items = ids;
    o.bendLines = bendLines_->isChecked();
    o.segments = segments_->isChecked();
    o.labels = labels_->isChecked();
    o.perPart = perPart_->isChecked();
    return o;
}

std::optional<exchange::StlOptions> ExportPanel::options() const {
    const auto p = params();
    if (!p) return std::nullopt;
    exchange::StlOptions o;
    o.format = stlFormat_->current() == "binary" ? exchange::StlFormat::Binary : exchange::StlFormat::Ascii;
    if (precision_->currentIndex() != 1) {
        o.chordalDeviation = p->first;
        o.angularDeviation = p->second;
    }
    return o;
}

bool exportableElement(const doc::Element& e) { return !e.isDrawing() && !e.isSpecification(); }

void ExportPanel::reset(Kind kind) {
    okWhy_->untouch();
    const auto d = api::core(session_).document().document;
    const std::string unit = d->lengthUnit();
    chordLabel_->setText(text("ui.export.chord", {{"unit", lengthUnitLabel(unit)}}));
    {
        QSignalBlocker b(precision_), b2(object_), b5(perPart_), b7(bendLines_), b7a(segments_), b7b(labels_), b8(print_), b12(facesOnly_);
        file_->setCurrent(kind == Kind::ThreeMf ? "3mf"
                          : kind == Kind::FlatDxf ? "dxf"
                          : kind == Kind::Obj     ? "obj"
                          : kind == Kind::Gltf    ? "gltf"
                          : kind == Kind::Iges    ? "iges"
                                                  : "stl");
        shownFile_ = file_->current();
        perPart_->setChecked(false);
        assembly_->setChecked(false);
        asShown_->setChecked(false);
        bendLines_->setChecked(true);
        segments_->setChecked(false);
        labels_->setChecked(false);
        print_->setChecked(false);
        QSignalBlocker b9(threadExternal_), b10(threadInternal_), b11(printDirection_);
        threadExternal_->setCurrentText("6g");
        threadInternal_->setCurrentText("6H");
        printDirection_->setCurrentIndex(0);
        facesOnly_->setChecked(false);
        facesOnly_->setText(text("ui.export.facesOnly", {{"count", QString::number(faces_.size())}}));
        object_->clear();
        for (const auto& e : d->elements())
            if (exportableElement(e)) object_->addItem(QString::fromStdString(e.name()), QString::fromStdString(e.id()));
        object_->setCurrentIndex(std::max(0, object_->findData(QString::fromStdString(d->active().id()))));
        csys_->clear();
        fillCsys();
        fillItems();
        stlFormat_->setCurrent("binary");
        precision_->setCurrentIndex(1);
        if (const auto n = params()) {
            auto q = api_variables::of(session_).checkExpression(QString::number(n->first, 'g', 17).toStdString() + " mm", expr::LENGTH);
            chord_->widget()->setText(q ? plainNumber(q->valueInDocUnits) : QString());
            angle_->widget()->setText(plainNumber(qRadiansToDegrees(n->second)));
        }
    }
    update();
    runCheck();
}

void ExportPanel::update() {
    const bool custom = precision_->currentIndex() == 3;
    chord_->widget()->setEnabled(custom);
    angle_->widget()->setEnabled(custom);
    QString err;
    QLineEdit* bad = nullptr;
    const bool ok = params(&err, &bad).has_value();
    for (QLineEdit* f : {chord_->widget(), angle_->widget()}) {
        const bool isBad = !ok && f == bad;
        markFieldError(f, isBad);
        f->setToolTip(isBad ? err : QString());
    }
    const bool stl = fileIs("stl"), flatDxf = flat(), igs = iges();
    stlFormat_->setEnabled(stl);
    perPart_->setEnabled(stl || flatDxf);
    title_->setText(flatDxf                 ? txt("ui.common.exportFlatPatternDxf")
                    : stl                   ? txt("ui.common.exportStl")
                    : fileIs("obj")         ? txt("ui.export.titleObj")
                    : fileIs("gltf")        ? txt("ui.export.titleGltf")
                    : igs                   ? txt("ui.export.titleIges")
                                            : txt("ui.common.export3mf"));
    for (QWidget* f : {static_cast<QWidget*>(stlFormat_), static_cast<QWidget*>(precision_), static_cast<QWidget*>(chord_->widget()), static_cast<QWidget*>(angle_->widget())})
        form_->setRowVisible(f, !flatDxf && !igs);
    form_->setRowVisible(bendLines_, flatDxf);
    form_->setRowVisible(segments_, flatDxf);
    form_->setRowVisible(labels_, flatDxf);
    form_->setRowVisible(print_, !flatDxf && !igs);
    form_->setRowVisible(facesOnly_, facesOnlyAvailable());
    form_->setRowVisible(assembly_, assemblyAvailable());
    form_->setRowVisible(asShown_, asShownAvailable());
    print_->setEnabled(!(facesOnlyAvailable() && facesOnly_->isChecked()));
    const bool printing = print_->isEnabled() && print_->isChecked();
    for (QWidget* w : {static_cast<QWidget*>(threadExternal_), static_cast<QWidget*>(threadInternal_), static_cast<QWidget*>(printDirection_)})
        form_->setRowVisible(w, !flatDxf && !igs && print_->isChecked());
    printReport_->setVisible(!flatDxf && !igs && printing);
    form_->setRowVisible(csys_, !flatDxf && csys_->count() > 1);
    csys_->setEnabled(!(stl && perPart_->isChecked()));
    refreshOk();
}

void ExportPanel::refreshOk() {
    std::vector<ConfirmBlocker> b;
    if (items_->checkedCount() == 0) b.push_back({items_, checkOneReason(items_)});
    if (flat()) {
        if (!flatOk_ && items_->checkedCount() > 0) b.push_back({nullptr, check_->text().isEmpty() ? text("ui.export.flatNotChecked") : check_->text()});
    } else if (!iges()) {
        QString err;
        QLineEdit* bad = nullptr;
        if (!params(&err, &bad)) b.push_back({bad, err.isEmpty() ? invalidFieldReason(bad) : bad ? text("ui.why.invalid", {{"field", fieldCaption(bad)}, {"error", err}}) : err});
    }
    okWhy_->update(b, {}, text("ui.confirm.okTip"));
}

}

namespace construe::app_drawing {

using app::formatNumber;
using app::text;
using app::txt;
using app::errorText;

std::vector<std::string> printReportLines(const std::vector<api_exchange_mesh::PrintReport>& reports) {
    QStringList lines;
    for (const auto& b : reports) {
        const QString prefix = reports.size() > 1 ? QString::fromStdString(b.name) + ": " : QString();
        for (const auto& c : b.changes) {
            const QString id = QString::fromStdString(c.id), n = formatNumber(c.nominal);
            const QString v = c.diameters.empty() ? QString() : formatNumber(c.diameters[0]);
            switch (c.kind) {
            case printprep::Change::Kind::Fit: lines << prefix + text("ui.export.printFit", {{"id", id}, {"nominal", n}, {"target", v}}); break;
            case printprep::Change::Kind::Flat: lines << prefix + text("ui.export.printFlat", {{"id", id}, {"nominal", n}, {"target", v}}); break;
            case printprep::Change::Kind::Hole: lines << prefix + text("ui.export.printHole", {{"id", id}, {"nominal", n}, {"target", v}}); break;
            case printprep::Change::Kind::Gear: lines << prefix + text("ui.export.printGear", {{"id", id}, {"offset", v}}); break;
            case printprep::Change::Kind::Thread:
                lines << prefix + text("ui.export.printThread", {{"id", id}, {"nominal", n}, {"major", v},
                                                                 {"pitch", c.diameters.size() > 1 ? formatNumber(c.diameters[1]) : QString()},
                                                                 {"minor", c.diameters.size() > 2 ? formatNumber(c.diameters[2]) : QString()}});
                break;
            }
        }
        for (const auto& w : b.warnings) lines << prefix + "⚠ " + errorText(w);
    }
    if (lines.isEmpty()) lines << txt("ui.export.printNone");
    std::vector<std::string> out;
    for (const QString& l : lines) out.push_back(l.toStdString());
    return out;
}

}
