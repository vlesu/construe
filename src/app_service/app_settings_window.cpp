// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/app_settings_window.h"

#include "app_service/basic_settings_fields.h"
#include "app_view/selection_filter.h"
#include "app_service/key_bindings_editor.h"

#include <QKeySequenceEdit>

#include "api_drawing/presentation.h"
#include "api_local/local_session.h"
#include "app_widgets/display_style.h"
#include "app_widgets/theme.h"
#include "app_widgets/messages.h"
#include "font/font.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace construe::app {

namespace {

const std::pair<DisplayStyle, const char*> STYLE_LABELS[] = {{DisplayStyle::ShadedEdges, "ui.common.shadedWithEdges"},
                                                             {DisplayStyle::Shaded, "ui.common.shaded"},
                                                             {DisplayStyle::HiddenRemoved, "ui.common.hiddenLinesRemoved"},
                                                             {DisplayStyle::HiddenDashed, "ui.common.hiddenLinesDashed"},
                                                             {DisplayStyle::Wireframe, "ui.common.wireframe"},
                                                             {DisplayStyle::Textured, "ui.view.styleTextured"}};

}

AppSettingsWindow::AppSettingsWindow(app_widgets::AppSettings& settings, bool testMode, QWidget* parent)
    : QWidget(parent, Qt::Window), settings_(settings), testMode_(testMode) {
    setObjectName("appSettingsWindow");
    setWindowTitle(txt("ui.settings.programSettings"));
    auto* v = new QVBoxLayout(this);
    pages_ = new SettingsPages("appSettings");
    v->addWidget(pages_, 1);
    const int basic = pages_->addSection("basic", txt("ui.settings.sectionBasic"));
    const int general = pages_->addSection("general", txt("ui.settings.sectionGeneral"));
    const int files = pages_->addSection("files", txt("ui.settings.filesTab"));
    const int drawings = pages_->addSection("drawings", txt("ui.settings.sectionDrawings"));
    const int library = pages_->addSection("library", txt("ui.settings.library"));
    const int agents = pages_->addSection("agents", txt("ui.agent.settingsPage"));
    auto hint = [](const char* key, const char* name = nullptr) {
        auto* l = new QLabel(txt(key));
        if (name) l->setObjectName(name);
        l->setWordWrap(true);
        return l;
    };

    basic_ = new BasicSettingsFields(settings_, "set", this);
    auto basicRow = [this, basic](const char* id) {
        for (const auto& f : basic_->fields())
            if (f.id == QLatin1String(id)) basicRows_[f.id] = pages_->addRow(basic, f.id, f.label, f.widget, f.keys);
    };
    pages_->addGroup(basic, "language", txt("ui.settings.languageTab"));
    basicRow("language");
    pages_->addGroup(basic, "numbers", txt("ui.settings.numbers"));
    basicRow("decimalSeparator");
    pages_->addGroup(basic, "standard", txt("ui.settings.groupDrawingStandard"));
    basicRow("drawingStandard");
    basicRow("drawingProjection");
    basicRow("documentUnits");
    pages_->addGroup(basic, "libraryStandards", txt("ui.settings.groupLibraryStandards"));
    basicRow("libStandards");
    auto showBasicRows = [this] {
        for (const auto& [id, row] : basicRows_) row->setVisible(basic_->fieldVisible(id));
    };
    connect(basic_, &BasicSettingsFields::visibilityChanged, this, showBasicRows);
    connect(basic_, &BasicSettingsFields::message, this, [this](const QString& m) { message_->setText(m); });
    showBasicRows();

    pages_->addGroup(general, "mouse", txt("ui.settings.mouseAndWheel"));
    mouse_ = new QComboBox;
    mouse_->setObjectName("setMouseProfile");
    mouse_->addItem(txt("ui.settings.rotateWithMiddleButton"), "middleButton");
    mouse_->addItem(txt("ui.settings.rotateWithRightButtonFor"), "rightButton");
    pages_->addRow(general, "mouseProfile", txt("ui.settings.mouseProfile"), mouse_, {"view/mouseProfile"});
    invert_ = new QCheckBox(txt("ui.settings.invertWheelZoom"));
    invert_->setObjectName("setInvertWheel");
    pages_->addRow(general, "invertWheel", {}, invert_, {"view/invertWheel"});

    pages_->addGroup(general, "display", txt("ui.common.display"));
    style_ = new QComboBox;
    style_->setObjectName("setDisplayStyle");
    for (const auto& [st, label] : STYLE_LABELS) style_->addItem(QString::fromUtf8(txt(label)), QString(styleName(st)));
    pages_->addRow(general, "displayStyle", txt("ui.settings.displayStyle"), style_, {"view/displayStyle"});
    theme_ = new QComboBox;
    theme_->setObjectName("setTheme");
    theme_->addItem(txt("ui.settings.themeLight"), "light");
    theme_->addItem(txt("ui.settings.themeDark"), "dark");
    theme_->addItem(txt("ui.settings.themeSystem"), "system");
    pages_->addRow(general, "theme", txt("ui.settings.theme"), theme_, {"ui/theme"});
    autoPanels_ = new QCheckBox(txt("ui.settings.autoSwitchPanels"));
    autoPanels_->setObjectName("setAutoSwitchPanels");
    pages_->addRow(general, "autoSwitchPanels", {}, autoPanels_, {"view/autoSwitchPanels"});

    pages_->addGroup(general, "ribbon", txt("ui.settings.ribbon"));
    auto* tabsBox = new QVBoxLayout;
    for (const auto& t : app::RIBBON_TABS) {
        auto* c = new QCheckBox(txt(t.label));
        c->setObjectName(QString("setRibbonTab_") + t.id);
        const QString id = QLatin1String(t.id);
        connect(c, &QCheckBox::toggled, this, [this, id](bool on) {
            if (syncing_) return;
            settings_.set("view/hiddenRibbonTabs", app::ribbonTabsHidden(settings_.value("view/hiddenRibbonTabs").toStringList(), id, !on));
            sync();
        });
        tabsBox->addWidget(c);
    }
    pages_->addRow(general, "ribbonTabs", txt("ui.settings.ribbonTabs"), tabsBox, {"view/hiddenRibbonTabs"});

    pages_->addGroup(general, "keys", txt("ui.settings.keys"));
    keyEditor_ = new KeyBindingsEditor(settings_, testMode_);
    pages_->addRow(general, "keyCommands", {}, keyEditor_, {"keys/commands"});
    connect(keyEditor_, &KeyBindingsEditor::reverted, this, [this] { sync(); });
    pages_->addRow(general, "keyHint", {}, hint("ui.settings.keyHint"));
    for (SelectionFilter f : allSelectionFilters()) {
        auto* e = new PhysicalKeyEdit;
        e->setObjectName(QString("setKeySelFilter") + selectionFilterName(f));
        e->setClearButtonEnabled(true);
        e->setMaximumSequenceLength(1);
        const QString key = selectionFilterKeySetting(f);
        const QString row = QString("actionSelFilter") + selectionFilterName(f);
        connect(e, &QKeySequenceEdit::editingFinished, this, [this, e, row] {
            if (!syncing_ && !keyEditor_->requestAssign(row, e->keySequence().toString(QKeySequence::PortableText))) sync();
        });
        connect(e, &QKeySequenceEdit::keySequenceChanged, this, [this, e, key, row](const QKeySequence& k) {
            if (syncing_ || !k.isEmpty()) return;
            QTimer::singleShot(0, this, [this, e, key, row] {
                if (!syncing_ && e->keySequence().isEmpty() && !settings_.value(key).toString().isEmpty())
                    keyEditor_->requestAssign(row, QString());
            });
        });
        pages_->addRow(general, QString("keySelFilter") + selectionFilterName(f),
                       text("ui.selFilter.tip", {{"filter", QString::fromUtf8(txt(selectionFilterLabel(f)))}}), e, {key});
        keys_[key] = e;
    }

    pages_->addGroup(general, "layout", txt("ui.settings.groupLayout"));
    pages_->addRow(general, "resetLayoutHint", {}, hint("ui.settings.resetLayoutHint"));
    auto* resetLayout = new QPushButton(txt("ui.main.resetLayout"));
    resetLayout->setObjectName("resetLayout");
    connect(resetLayout, &QPushButton::clicked, this, &AppSettingsWindow::resetLayoutRequested);
    pages_->addRow(general, "resetLayout", {}, resetLayout);

    pages_->addGroup(general, "performance", txt("ui.settings.groupPerformance"));
    computeThreads_ = new QComboBox;
    computeThreads_->setObjectName("setComputeThreads");
    for (const auto& v : COMPUTE_THREAD_VALUES)
        computeThreads_->addItem(v == QLatin1String("auto") ? text("ui.settings.computeThreadsAuto", {{"n", QString::number(api_local::defaultComputeThreads())}}) : v, v);
    pages_->addRow(general, "computeThreads", txt("ui.settings.computeThreads"), computeThreads_, {"compute/threads"});
    pages_->addRow(general, "computeThreadsHint", {}, hint("ui.settings.computeThreadsHint"));

    pages_->addGroup(files, "autosave", txt("ui.settings.groupAutosave"));
    autosaveInterval_ = new QComboBox;
    autosaveInterval_->setObjectName("setAutosaveInterval");
    for (const auto& n : AUTOSAVE_INTERVALS) autosaveInterval_->addItem(n + txt("ui.common.min"), n);
    pages_->addRow(files, "autosaveInterval", txt("ui.settings.autosaveInterval"), autosaveInterval_, {"autosave/intervalMinutes"});
    autosaveVersions_ = new QComboBox;
    autosaveVersions_->setObjectName("setAutosaveVersions");
    for (const auto& n : AUTOSAVE_VERSION_COUNTS) autosaveVersions_->addItem(n, n);
    pages_->addRow(files, "autosaveVersions", txt("ui.settings.autosaveVersions"), autosaveVersions_, {"autosave/versions"});

    pages_->addGroup(files, "import", txt("ui.common.import"));
    auto fillTol = [](QComboBox* c, const QStringList& values) {
        for (const auto& v : values) c->addItem(v == "0" ? QString(txt("ui.common.off")) : v + txt("ui.common.mm"), v);
    };
    heal_ = new QComboBox;
    heal_->setObjectName("setHealTolerance");
    fillTol(heal_, HEAL_TOLERANCES);
    pages_->addRow(files, "healTolerance", txt("ui.settings.stepShapeHealingTolerance"), heal_, {"import/healTolerance"});
    round_ = new QComboBox;
    round_->setObjectName("setRoundTolerance");
    fillTol(round_, ROUND_TOLERANCES);
    pages_->addRow(files, "roundTolerance", txt("ui.settings.roundingOfReconstructedPartDimensions"), round_, {"import/roundTolerance"});
    auto fillMinutes = [](QComboBox* c) {
        for (const auto& v : RECOGNIZE_MINUTES) c->addItem(v == "0" ? QString(txt("ui.common.off")) : v + txt("ui.common.min"), v);
    };
    recBody_ = new QComboBox;
    recBody_->setObjectName("setRecognizeBodyMinutes");
    fillMinutes(recBody_);
    pages_->addRow(files, "recognizeBodyMinutes", txt("ui.settings.recognizeBodyTime"), recBody_, {"import/recognizeBodyMinutes"});
    recProduct_ = new QComboBox;
    recProduct_->setObjectName("setRecognizeProductMinutes");
    fillMinutes(recProduct_);
    pages_->addRow(files, "recognizeProductMinutes", txt("ui.settings.recognizeProductTime"), recProduct_, {"import/recognizeProductMinutes"});

    pages_->addGroup(files, "save", txt("ui.settings.groupSave"));
    embedGeometry_ = new QCheckBox(txt("ui.settings.embedGeometry"));
    embedGeometry_->setObjectName("setEmbedGeometry");
    pages_->addRow(files, "embedGeometry", {}, embedGeometry_, {"save/embedGeometry"});
    pages_->addGroup(files, "export", txt("ui.settings.groupExport"));
    pdfCompress_ = new QCheckBox(txt("ui.settings.pdfCompress"));
    pdfCompress_->setObjectName("setPdfCompress");
    pages_->addRow(files, "pdfCompress", {}, pdfCompress_, {"export/pdfCompress"});
    dxfBinary_ = new QCheckBox(txt("ui.settings.dxfBinary"));
    dxfBinary_->setObjectName("setDxfBinary");
    pages_->addRow(files, "dxfBinary", {}, dxfBinary_, {"export/dxfBinary"});
    dxfPaperSpace_ = new QCheckBox(txt("ui.settings.dxfPaperSpace"));
    dxfPaperSpace_->setObjectName("setDxfPaperSpace");
    pages_->addRow(files, "dxfPaperSpace", {}, dxfPaperSpace_, {"export/dxfPaperSpace"});
    textLayer_ = new QCheckBox(txt("ui.settings.textLayer"));
    textLayer_->setObjectName("setTextLayer");
    pages_->addRow(files, "textLayer", {}, textLayer_, {"export/textLayer"});

    pages_->addGroup(files, "print", txt("ui.settings.groupPrint"));
    printClearance_ = new QComboBox;
    printClearance_->setObjectName("setPrintClearance");
    for (const auto& v : PRINT_CLEARANCES) printClearance_->addItem(v + txt("ui.common.mm"), v);
    pages_->addRow(files, "printClearance", txt("ui.settings.printerClearance"), printClearance_, {"print/clearance"});

    pages_->addGroup(drawings, "drawingFonts", txt("ui.settings.groupDrawingFonts"));
    gost_ = new QComboBox;
    gost_->setObjectName("setDrawingFontGost");
    pages_->addRow(drawings, "drawingFontGost", txt("ui.settings.gostDrawingFont"), gost_, {"drawing/fontGost"});
    iso_ = new QComboBox;
    iso_->setObjectName("setDrawingFontIso");
    pages_->addRow(drawings, "drawingFontIso", txt("ui.settings.isoDrawingFont"), iso_, {"drawing/fontIso"});

    pages_->addGroup(drawings, "textFonts", txt("ui.settings.groupTextFonts"));
    textFont_ = new QComboBox;
    textFont_->setObjectName("setTextFont");
    pages_->addRow(drawings, "textFont", txt("ui.settings.defaultTextFont"), textFont_, {"fonts/textFont"});
    dirs_ = app_widgets::createPathListEdit(app_widgets::PathListEdit::Names{"setFontDirs", "setFontDirAdd", "setFontDirRemove"}, txt("ui.settings.addFolder"), txt("ui.settings.removeFolder"));
    dirs_->setFolderDialog("ui.settings.fontFolder", testMode_);
    pages_->addRow(drawings, "fontDirs", txt("ui.settings.customFontFolders"), dirs_->widget(), {"fonts/directories"});

    pages_->addGroup(drawings, "titleBlock", txt("ui.settings.groupTitleBlock"));
    pages_->addRow(drawings, "titleBlockHint", {}, hint("ui.settings.titleBlockHint", "setTitleBlockHint"));
    {
        const std::pair<const char*, const char*> rows[] = {
            {"organization", "ui.common.organization"}, {"developer", "ui.common.drawnBy"},        {"developerDate", "ui.settings.drawnByDate"},
            {"checker", "ui.common.checkedBy"},         {"checkerDate", "ui.settings.checkedByDate"}, {"techControl", "ui.drawing.techControl"},
            {"techControlDate", "ui.settings.techControlDate"}, {"extraRole", "ui.common.extraFieldRole"}, {"extraName", "ui.common.extraField"},
            {"extraDate", "ui.settings.extraFieldDate"}, {"normControl", "ui.common.stdControl"},  {"normControlDate", "ui.settings.stdControlDate"},
            {"approver", "ui.common.approvedBy"},       {"approverDate", "ui.settings.approvedByDate"}, {"department", "ui.drawing.department"},
            {"issueDate", "ui.drawing.issueDate"},      {"language", "ui.drawing.language"}};
        for (const auto& [key, label] : rows) {
            auto* e = new QLineEdit;
            e->setObjectName(QString("setTitleBlock_") + key);
            const QString settingKey = QString("titleBlock/") + key;
            connect(e, &QLineEdit::editingFinished, this, [this, e, settingKey] {
                if (!e->isModified()) return;
                e->setModified(false);
                settings_.set(settingKey, e->text().trimmed());
            });
            pages_->addRow(drawings, QString("titleBlock_") + key, txt(label), e, {settingKey});
            titleBlock_[settingKey] = e;
        }
    }

    pages_->addGroup(library, "folders", txt("ui.settings.groupFolders"));
    auto* userRow = new QHBoxLayout;
    libUser_ = new QLineEdit;
    libUser_->setObjectName("setLibUserDir");
    libUser_->setReadOnly(true);
    auto* userChange = new QPushButton(txt("ui.settings.change"));
    userChange->setObjectName("setLibUserDirChange");
    userRow->addWidget(libUser_, 1);
    userRow->addWidget(userChange);
    pages_->addRow(library, "libUserDir", txt("ui.settings.userFolder"), userRow, {"library/userDirectory"});
    libDirs_ = app_widgets::createPathListEdit(app_widgets::PathListEdit::Names{"setLibDirs", "setLibDirAdd", "setLibDirRemove"}, txt("ui.settings.addFolder"), txt("ui.settings.removeFolder"));
    libDirs_->setFolderDialog("ui.settings.libraryFolder", testMode_);
    pages_->addRow(library, "libDirs", txt("ui.settings.sharedFolders"), libDirs_->widget(), {"library/directories"});
    pages_->addGroup(library, "connections", txt("ui.settings.groupConnections"));
    connectionCut_ = new QComboBox;
    connectionCut_->setObjectName("setConnectionCut");
    connectionCut_->addItem(text("ui.solution.cutAssembly"), "assembly");
    connectionCut_->addItem(text("ui.solution.cutParts"), "parts");
    pages_->addRow(library, "connectionCut", txt("ui.settings.whereToCutConnections"), connectionCut_, {"solutions/cut"});
    pages_->addGroup(agents, "agentPermissions", txt("ui.agent.settingsPage"));
    agentsBox_ = new QVBoxLayout;
    pages_->addRow(agents, "agentPermissions", txt("ui.agent.settingsPage"), agentsBox_);
    pages_->finish();

    auto* bottom = new QHBoxLayout;
    auto* exp = new QPushButton(txt("ui.settings.exportSettings"));
    exp->setObjectName("setExport");
    auto* imp = new QPushButton(txt("ui.settings.importSettings"));
    imp->setObjectName("setImport");
    auto* close = new QPushButton(txt("ui.common.close"));
    close->setObjectName("setClose");
    bottom->addWidget(exp);
    bottom->addWidget(imp);
    bottom->addStretch(1);
    bottom->addWidget(close);
    v->addLayout(bottom);
    message_ = new QLabel;
    message_->setObjectName("setMessage");
    message_->setWordWrap(true);
    v->addWidget(message_);

    auto bindCombo = [this](QComboBox* c, const char* key) {
        connect(c, &QComboBox::currentIndexChanged, this, [this, c, key] {
            if (!syncing_) settings_.set(key, c->currentData().toString());
        });
    };
    bindCombo(mouse_, "view/mouseProfile");
    bindCombo(style_, "view/displayStyle");
    bindCombo(textFont_, "fonts/textFont");
    bindCombo(gost_, "drawing/fontGost");
    bindCombo(iso_, "drawing/fontIso");
    bindCombo(heal_, "import/healTolerance");
    bindCombo(round_, "import/roundTolerance");
    bindCombo(recBody_, "import/recognizeBodyMinutes");
    bindCombo(recProduct_, "import/recognizeProductMinutes");
    bindCombo(printClearance_, "print/clearance");
    bindCombo(connectionCut_, "solutions/cut");
    bindCombo(autosaveVersions_, "autosave/versions");
    bindCombo(autosaveInterval_, "autosave/intervalMinutes");
    bindCombo(theme_, "ui/theme");
    bindCombo(computeThreads_, "compute/threads");
    connect(invert_, &QCheckBox::toggled, this, [this](bool on) {
        if (!syncing_) settings_.set("view/invertWheel", on);
    });
    connect(autoPanels_, &QCheckBox::toggled, this, [this](bool on) {
        if (!syncing_) settings_.set("view/autoSwitchPanels", on);
    });
    connect(embedGeometry_, &QCheckBox::toggled, this, [this](bool on) {
        if (!syncing_) settings_.set("save/embedGeometry", on);
    });
    connect(pdfCompress_, &QCheckBox::toggled, this, [this](bool on) {
        if (!syncing_) settings_.set("export/pdfCompress", on);
    });
    connect(dxfBinary_, &QCheckBox::toggled, this, [this](bool on) {
        if (!syncing_) settings_.set("export/dxfBinary", on);
    });
    connect(dxfPaperSpace_, &QCheckBox::toggled, this, [this](bool on) {
        if (!syncing_) settings_.set("export/dxfPaperSpace", on);
    });
    connect(textLayer_, &QCheckBox::toggled, this, [this](bool on) {
        if (!syncing_) settings_.set("export/textLayer", on);
    });
    dirs_->onPathsEdited(this, [this](const QStringList& d) { settings_.set("fonts/directories", d); });
    dirs_->onRemoveRequested(this, [this](int row) {
        QStringList d = settings_.fontDirectories();
        if (row >= d.size()) return;
        d.removeAt(row);
        settings_.set("fonts/directories", d);
    });
    connect(userChange, &QPushButton::clicked, this, [this] { chooseUserLibraryDir(); });
    libDirs_->onPathsEdited(this, [this](const QStringList& d) { settings_.set("library/directories", d); });
    libDirs_->onRemoveRequested(this, [this](int row) {
        QStringList d = settings_.value("library/directories").toStringList();
        if (row >= d.size()) return;
        d.removeAt(row);
        settings_.set("library/directories", d);
    });
    connect(exp, &QPushButton::clicked, this, [this] { exportSettings(); });
    connect(imp, &QPushButton::clicked, this, [this] { importSettings(); });
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    settings_.onChanged(this, [this](const QString&) { sync(); });
    sync();
    resize(SETTINGS_WINDOW_W, SETTINGS_WINDOW_H);
}

void AppSettingsWindow::setAgentsPage(QWidget* page, std::function<void()> refresh) {
    while (QLayoutItem* item = agentsBox_->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
    if (page) agentsBox_->addWidget(page);
    agentsRefresh_ = std::move(refresh);
}

void AppSettingsWindow::showSection(int section) {
    if (section >= 0) pages_->setCurrentSection(section);
    sync();
    if (agentsRefresh_) agentsRefresh_();
    show();
    raise();
    activateWindow();
}

void AppSettingsWindow::resetView() {
    pages_->setFilter({});
    keyEditor_->resetView();
    pages_->setCurrentSection(SectionBasic);
    for (int i = 0; i < pages_->sectionCount(); ++i) pages_->page(i)->verticalScrollBar()->setValue(0);
}

bool AppSettingsWindow::showSetting(const QString& key) {
    sync();
    show();
    raise();
    activateWindow();
    return pages_->showKey(key);
}

void AppSettingsWindow::fillFontCombo(QComboBox* c, const QString& autoFont, const QString& current) {
    c->clear();
    c->addItem(text("ui.settings.auto", {{"font", autoFont}}), QString());
    for (const auto& n : api_drawing::Presentation::fonts()) c->addItem(QString::fromStdString(n), QString::fromStdString(n));
    int i = current.isEmpty() ? 0 : c->findData(current, Qt::UserRole, Qt::MatchFixedString);
    if (i < 0) {
        c->addItem(current, current);
        i = c->count() - 1;
    }
    c->setCurrentIndex(i);
}

void AppSettingsWindow::sync() {
    syncing_ = true;
    mouse_->setCurrentIndex(std::max(0, mouse_->findData(settings_.mouseProfile())));
    invert_->setChecked(settings_.invertWheel());
    autoPanels_->setChecked(settings_.autoSwitchPanels());
    const QStringList hiddenTabs = settings_.value("view/hiddenRibbonTabs").toStringList();
    for (const auto& t : app::RIBBON_TABS)
        if (auto* c = findChild<QCheckBox*>(QString("setRibbonTab_") + t.id)) {
            const QString id = QLatin1String(t.id);
            c->setChecked(!hiddenTabs.contains(id));
            c->setEnabled(!app::ribbonTabLastShown(hiddenTabs, id));
        }
    pdfCompress_->setChecked(settings_.value("export/pdfCompress").toBool());
    embedGeometry_->setChecked(settings_.value("save/embedGeometry").toBool());
    dxfBinary_->setChecked(settings_.value("export/dxfBinary").toBool());
    textLayer_->setChecked(settings_.value("export/textLayer").toBool());
    dxfPaperSpace_->setChecked(settings_.value("export/dxfPaperSpace").toBool());
    for (const auto& [key, e] : keys_) e->setKeySequence(QKeySequence(settings_.value(key).toString()));
    keyEditor_->sync();
    style_->setCurrentIndex(std::max(0, style_->findData(settings_.displayStyle())));
    fillFontCombo(textFont_, QString::fromStdString(api_drawing::Presentation::builtinDefaultFont()), settings_.textFont());
    fillFontCombo(gost_, QString::fromStdString(api_drawing::Presentation::defaultDrawingFont(font::DrawingStandard::Gost)), settings_.value("drawing/fontGost").toString());
    fillFontCombo(iso_, QString::fromStdString(api_drawing::Presentation::defaultDrawingFont(font::DrawingStandard::Iso)), settings_.value("drawing/fontIso").toString());
    basic_->sync();
    heal_->setCurrentIndex(std::max(0, heal_->findData(settings_.value("import/healTolerance").toString())));
    round_->setCurrentIndex(std::max(0, round_->findData(settings_.value("import/roundTolerance").toString())));
    recBody_->setCurrentIndex(std::max(0, recBody_->findData(settings_.value("import/recognizeBodyMinutes").toString())));
    recProduct_->setCurrentIndex(std::max(0, recProduct_->findData(settings_.value("import/recognizeProductMinutes").toString())));
    printClearance_->setCurrentIndex(std::max(0, printClearance_->findData(settings_.value("print/clearance").toString())));
    connectionCut_->setCurrentIndex(std::max(0, connectionCut_->findData(settings_.value("solutions/cut").toString())));
    theme_->setCurrentIndex(std::max(0, theme_->findData(settings_.value("ui/theme").toString())));
    computeThreads_->setCurrentIndex(std::max(0, computeThreads_->findData(settings_.value("compute/threads").toString())));
    autosaveVersions_->setCurrentIndex(std::max(0, autosaveVersions_->findData(settings_.value("autosave/versions").toString())));
    autosaveInterval_->setCurrentIndex(std::max(0, autosaveInterval_->findData(settings_.value("autosave/intervalMinutes").toString())));
    dirs_->setPaths(settings_.fontDirectories());
    libUser_->setText(settings_.value("library/userDirectory").toString());
    libUser_->setPlaceholderText(txt("ui.settings.defaultProgramDataFolder"));
    libDirs_->setPaths(settings_.value("library/directories").toStringList());
    for (auto& [key, e] : titleBlock_) {
        const QString v = settings_.value(key).toString();
        if (!(e->hasFocus() && e->isModified()) && e->text() != v) e->setText(v);
    }
    syncing_ = false;
}

void AppSettingsWindow::chooseUserLibraryDir() {
    QFileDialog::Options opt = QFileDialog::ShowDirsOnly;
    if (testMode_) opt |= QFileDialog::DontUseNativeDialog;
    const QString dir = QFileDialog::getExistingDirectory(this, txt("ui.settings.userLibraryFolder"), {}, opt);
    if (dir.isEmpty()) return;
    settings_.set("library/userDirectory", QDir::toNativeSeparators(QDir::cleanPath(dir)));
}

void AppSettingsWindow::exportSettings() {
    QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    QString path = QFileDialog::getSaveFileName(this, txt("ui.settings.exportSettings2"), "construe-settings.json", txt("ui.settings.construeSettingsJson"), nullptr, opt);
    if (path.isEmpty()) return;
    if (QFileInfo(path).suffix().isEmpty()) path += ".json";
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(settings_.exportJson()) < 0 || !f.commit()) {
        message_->setText(text("error.IO_WRITE", {{"file", QFileInfo(path).fileName()}, {"detail", f.errorString()}}));
        return;
    }
    message_->setText(text("ui.settings.exported", {{"file", QFileInfo(path).fileName()}}));
}

void AppSettingsWindow::importSettings() {
    QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
    const QString path = QFileDialog::getOpenFileName(this, txt("ui.settings.importSettings2"), {}, txt("ui.settings.construeSettingsJson"), nullptr, opt);
    if (path.isEmpty()) return;
    QFile f(path);
    const QByteArray data = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    const auto r = settings_.importJson(data);
    const QString file = QFileInfo(path).fileName();
    if (!r.isSettings) {
        message_->setText(text("ui.settings.notSettings", {{"file", file}}));
        return;
    }
    QStringList lines{text("ui.settings.imported", {{"file", file}})};
    for (const auto& sk : r.skipped) lines << text(sk.unknown ? "ui.settings.unknownKey" : "ui.settings.badValue", {{"key", sk.key}});
    message_->setText(lines.join("\n"));
}

}
