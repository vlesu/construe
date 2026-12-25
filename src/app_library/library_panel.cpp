// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_library/library_panel.h"
#include "app_library/spring_wizard.h"

#include "api/core.h"
#include "api_library/catalogs.h"
#include "api_library/parts.h"
#include "api_variables/variables.h"
#include "app_features/slot_tree_api.h"
#include "app_features/tree_search_bar_api.h"
#include "app_view/part_picture_view.h"
#include "app_widgets/confirm_why_api.h"
#include "app_widgets/dialog_buttons_api.h"
#include "app_widgets/icons.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_header_api.h"
#include "app_widgets/panel_message_api.h"
#include "app_widgets/setting_links.h"
#include "app_widgets/theme.h"
#include "doc/model.h"
#include "drawing_views/standards.h"
#include "library/texts.h"

#include <QCryptographicHash>
#include <QHBoxLayout>
#include <QMenu>
#include <QPixmap>
#include <QStandardItemModel>
#include <QSignalBlocker>
#include <QToolButton>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>

namespace construe::app_library {

using namespace construe::app;

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

}

QString librarySectionText(const std::string& section, const api::Session* s) {
    if (section == library::LIB_SECTION_USER_PARTS) return QString::fromUtf8(txt("ui.library.myParts"));
    if (section == library::LIB_SECTION_USER_SOLUTIONS) return QString::fromUtf8(txt("ui.record.mySolutions"));
    return q(s ? api_library::of(*s).libraryText(section) : section);
}

std::vector<std::string> librarySectionPath(const QString& text, const char* defaultKey) {
    std::vector<std::string> out;
    for (const auto& part : text.split('/', Qt::SkipEmptyParts))
        if (!part.trimmed().isEmpty()) out.push_back(part.trimmed().toStdString());
    if (out.empty()) return {defaultKey};
    return api_library::Catalogs::librarySectionWithKey(std::move(out));
}

QString libraryTreeLabel(const library::Description& d, library::StandardFilter f, const api::Session* session) {
    QStringList st;
    for (const auto& s : library::shownStandards(d, f)) {
        const QString code = q(session ? api_library::of(*session).libraryStandardText(s.full()) : s.full());
        st << (s.degree == "IDT"   ? text("ui.library.degreeIdt", {{"code", code}})
               : s.degree.empty() ? code
                                  : text("ui.library.degreeDiffers", {{"code", code}}));
    }
    const QString title = q(session ? api_library::of(*session).libraryText(d.title) : d.title);
    return st.isEmpty() ? title : title + " - " + st.join(' ');
}

library::StandardFilter standardFilterOf(const std::vector<bool>& enabled) {
    library::StandardFilter f;
    for (size_t i = 0; i < library::STANDARD_SYSTEMS.size(); ++i) f.set(library::STANDARD_SYSTEMS[i], i < enabled.size() && enabled[i]);
    return f;
}

bool solutionVisibleUnder(const Json& definition, library::StandardFilter f) {
    if (f.all() || !definition.contains("standards") || !definition["standards"].is_array()) return true;
    bool any = false;
    for (const auto& c : definition["standards"]) {
        if (!c.is_string()) continue;
        const library::StandardFamily s = library::standardFamily(c.get<std::string>());
        if (s == library::StandardFamily::None) continue;
        if (f.enabled(s)) return true;
        any = true;
    }
    return !any;
}

QString librarySizeLabel(const library::Package& p, const library::SizeRow& r, const QString& name) {
    QStringList kv;
    for (const auto& k : p.description.keyVariables) {
        const int c = p.sizes.column(k);
        if (c < 0) continue;
        QString v = q(r.values[size_t(c)]).trimmed();
        if (v.endsWith(" mm")) v.chop(3);
        kv << q(k) + "=" + v;
    }
    return kv.isEmpty() ? name : name + " (" + kv.join(',') + ")";
}

QString libraryAccuracyHtml() {
    return text("ui.library.accuracy").toHtmlEscaped();
}

std::vector<library::SystemAvailability> librarySystemAvailability(const library::Catalog& catalog) {
    std::set<library::StandardFamily> drawing;
    for (const char* key : drawing::contract::DRAWING_STANDARD_KEYS)
        for (library::StandardFamily f : library::STANDARD_SYSTEMS)
            if (std::string(library::familyKey(f)) == key) drawing.insert(f);
    return library::systemAvailability(catalog, drawing);
}

QString librarySystemName(library::StandardFamily f) {
    switch (f) {
        case library::StandardFamily::Gost: return txt("ui.settings.stdGost");
        case library::StandardFamily::Iso: return txt("ui.settings.stdIso");
        case library::StandardFamily::Din: return txt("ui.settings.stdDin");
        case library::StandardFamily::Ansi: return txt("ui.settings.stdAnsi");
        case library::StandardFamily::Jis: return txt("ui.settings.stdJis");
        case library::StandardFamily::Gb: return txt("ui.settings.stdGb");
        case library::StandardFamily::Bs: return txt("ui.settings.stdBs");
        case library::StandardFamily::None: break;
    }
    return QString();
}

QString librarySystemMark(const library::SystemAvailability& a) {
    return a.status == library::SystemStatus::Full ? QString() : QString(" *");
}

QString librarySystemTip(const library::SystemAvailability& a) {
    return text(a.drawing ? "ui.library.systemTipDrawing" : "ui.library.systemTipNoDrawing",
                {{"name", librarySystemName(a.system)}, {"count", QString::number(a.parts)}});
}

QStringList librarySystemsLines(const std::vector<library::SystemAvailability>& av, const library::StandardFilter* enabled) {
    QStringList lines;
    const std::pair<library::SystemStatus, const char*> kinds[] = {{library::SystemStatus::Incomplete, "ui.library.systemsIncomplete"},
                                                                   {library::SystemStatus::DrawingOnly, "ui.library.systemsDrawingOnly"},
                                                                   {library::SystemStatus::Unavailable, "ui.library.systemsUnavailable"}};
    for (const auto& [status, key] : kinds) {
        QStringList list;
        for (const auto& a : av)
            if (a.status == status && (!enabled || enabled->enabled(a.system)))
                list << QString("%1 (%2)").arg(librarySystemName(a.system)).arg(a.parts);
        if (!list.isEmpty()) lines << text(key, {{"list", list.join(", ")}});
    }
    return lines;
}

QString librarySizeLabel(const library::Package& p, const library::SizeRow& r) {
    return librarySizeLabel(p, r, QString::fromStdString(r.name));
}

}

namespace construe::app {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

}

LibraryPanel::LibraryPanel(api::Session& session, QWidget* parent) : CommandPanel(parent), s_(session) {
    setObjectName("libraryPanel");
    auto* v = new QVBoxLayout(this);
    auto* header = app_widgets::createPanelHeader(QString(), "libClose");
    title_ = header->title();
    retitle();
    auto* refresh = new QToolButton;
    refresh->setObjectName("libRefresh");
    refresh->setIcon(commandIcon("refresh"));
    refresh->setToolTip(txt("ui.library.refreshCatalog"));
    refresh->setAutoRaise(true);
    refresh->setFixedSize(PANEL_CLOSE_PX, PANEL_CLOSE_PX);
    header->addButton(refresh);
    v->addWidget(header->widget());
    search_ = new QLineEdit;
    search_->setObjectName("libSearch");
    search_->setPlaceholderText(txt("ui.library.searchNameStandardDesignation"));
    tree_ = new QTreeWidget;
    tree_->setObjectName("libTree");
    tree_->setHeaderHidden(true);
    collapse_ = createCollapseTreeButton("libCollapseAll");
    collapse_->setFixedWidth(tree_->indentation());
    auto* searchRow = new QHBoxLayout;
    searchRow->setContentsMargins(tree_->frameWidth(), 0, 0, 0);
    searchRow->setSpacing(0);
    searchRow->addWidget(collapse_);
    searchRow->addWidget(search_, 1);
    v->addLayout(searchRow);
    v->addWidget(tree_, 1);
    keysBox_ = new QWidget;
    keysForm_ = new QFormLayout(keysBox_);
    keysForm_->setContentsMargins(0, 0, 0, 0);
    v->addWidget(keysBox_);
    systems_ = new QLabel;
    systems_->setObjectName("libSystems");
    systems_->setWordWrap(true);
    systems_->setTextFormat(Qt::PlainText);
    v->addWidget(systems_);
    accuracy_ = new QLabel;
    accuracy_->setObjectName("libAccuracy");
    accuracy_->setWordWrap(true);
    accuracy_->setTextFormat(Qt::RichText);
    accuracy_->setOpenExternalLinks(true);
    accuracy_->setText(libraryAccuracyHtml());
    v->addWidget(accuracy_);
    size_ = new QComboBox;
    size_->setObjectName("libSize");
    keysForm_->addRow(txt("ui.library.size"), size_);
    iso_ = new QLabel;
    iso_->setObjectName("libIso");
    iso_->setTextFormat(Qt::PlainText);
    keysForm_->addRow(txt("ui.library.isoDesignation"), iso_);
    desStandard_ = new QComboBox;
    desStandard_->setObjectName("libDesStandard");
    keysForm_->addRow(txt("ui.library.designationStandard"), desStandard_);
    optionsHost_ = new QWidget;
    optionsHost_->setObjectName("libOptions");
    optionsForm_ = new QFormLayout(optionsHost_);
    optionsForm_->setContentsMargins(0, 0, 0, 0);
    keysForm_->addRow(optionsHost_);
    problems_ = new QLabel;
    problems_->setObjectName("libProblems");
    problems_->setWordWrap(true);
    enableSettingLinks(problems_);
    v->addWidget(problems_);
    auto* bottom = new QHBoxLayout;
    picture_ = createPartPictureView("libPicture");
    bottom->addWidget(picture_, 0, Qt::AlignTop);
    seatBox_ = new QWidget;
    seatBox_->setObjectName("libSeatBox");
    auto* sv = new QVBoxLayout(seatBox_);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->addWidget(new QLabel(txt("ui.library.bAttachmentsB")));
    seatSlots_ = app_features::createSlotTree("libSeat");
    sv->addWidget(seatSlots_->widget());
    seatSlots_->onChanged(this, [this] { slotsChanged(); });
    seatMessage_ = app_widgets::createPanelMessage("libSeatMessage");
    sv->addWidget(seatMessage_->widget());
    bottom->addWidget(seatBox_, 1);
    bottom->addStretch(0);
    v->addLayout(bottom);
    auto* buttons = new QHBoxLayout;
    seat_ = new QPushButton(txt("ui.library.attachInsert"));
    seat_->setObjectName("libSeat");
    seatMenu_ = new QToolButton;
    seatMenu_->setObjectName("libSeatMenu");
    seatMenu_->setArrowType(Qt::DownArrow);
    seatMenu_->setPopupMode(QToolButton::InstantPopup);
    seatMenu_->setToolTip(txt("ui.library.insertWithoutAttachments"));
    auto* seatMenu = new QMenu(seatMenu_);
    insertAction_ = seatMenu->addAction(txt("ui.library.insertWithoutAttachments"));
    insertAction_->setObjectName("libInsert");
    seatMenu_->setMenu(seatMenu);
    auto* split = new QHBoxLayout;
    split->setSpacing(0);
    split->addWidget(seat_);
    split->addWidget(seatMenu_);
    buttons->addLayout(split);
    insert_ = new QPushButton(txt("ui.common.insert"));
    insert_->setObjectName("libInsertButton");
    buttons->addWidget(insert_);
    replace_ = new QPushButton(txt("ui.library.replace"));
    replace_->setObjectName("libReplace");
    replace_->hide();
    buttons->addWidget(replace_);
    setAcceptButton(insert_, QString());
    replaceWhy_ = app_widgets::createConfirmWhy(replace_);
    buttons->addStretch(1);
    v->addLayout(buttons);
    springOpen_ = new QPushButton(txt("ui.springWizard.open"));
    springOpen_->setObjectName("libSpringWizard");
    v->addWidget(springOpen_);
    connect(springOpen_, &QPushButton::clicked, this, [this] {
        if (!springWizard_) {
            springWizard_ = new SpringWizard(s_, this);
            connect(springWizard_, &SpringWizard::failed, this, [this](const QString& t) { setSeatMessage(t); });
        }
        springWizard_->show();
        springWizard_->raise();
    });

    connect(seat_, &QPushButton::clicked, this, [this] {
        if (canSeat()) emit seatRequested();
    });
    connect(insertAction_, &QAction::triggered, this, [this] {
        if (canInsert()) emit insertRequested();
    });
    connect(search_, &QLineEdit::textChanged, this, [this] { fillTree(); });
    connect(collapse_, &QToolButton::clicked, this, [this] { collapseTreeToTopLevel(tree_); });
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this] { selectItem(); });
    connect(size_, &QComboBox::currentIndexChanged, this, [this] { sizeChanged(); });
    connect(desStandard_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        syncing_ = true;
        const QString kept = size_->currentData().toString();
        fillSizes();
        if (const int i = size_->findData(kept); i >= 0) size_->setCurrentIndex(i);
        syncing_ = false;
        sizeChanged();
    });
    connect(insert_, &QPushButton::clicked, this, [this] {
        if (canInsert()) emit insertRequested();
    });
    connect(replace_, &QPushButton::clicked, this, [this] {
        if (canInsert() && !replacing_.empty()) emit replaceRequested();
    });
    connect(refresh, &QToolButton::clicked, this, [this] { emit refreshRequested(); });
    header->onCloseRequested(this, [this] { emit cancelled(); });
}

LibraryPanel::~LibraryPanel() = default;

void LibraryPanel::setSeatMessage(const QString& m) { seatMessage_->setMessage(m); }

QMetaObject::Connection LibraryPanel::onAccepted(QObject* r, std::function<void()> f) {
    return connect(this, &LibraryPanel::accepted, r, std::move(f));
}
QMetaObject::Connection LibraryPanel::onInsertRequested(QObject* r, std::function<void()> f) {
    return connect(this, &LibraryPanel::insertRequested, r, std::move(f));
}
QMetaObject::Connection LibraryPanel::onCancelled(QObject* r, std::function<void()> f) {
    return connect(this, &LibraryPanel::cancelled, r, std::move(f));
}
QMetaObject::Connection LibraryPanel::onRefreshRequested(QObject* r, std::function<void()> f) {
    return connect(this, &LibraryPanel::refreshRequested, r, std::move(f));
}
QMetaObject::Connection LibraryPanel::onSelectionChanged(QObject* r, std::function<void()> f) {
    return connect(this, &LibraryPanel::selectionChanged, r, std::move(f));
}
QMetaObject::Connection LibraryPanel::onSeatRequested(QObject* r, std::function<void()> f) {
    return connect(this, &LibraryPanel::seatRequested, r, std::move(f));
}
QMetaObject::Connection LibraryPanel::onReplaceRequested(QObject* r, std::function<void()> f) {
    return connect(this, &LibraryPanel::replaceRequested, r, std::move(f));
}
QMetaObject::Connection LibraryPanel::onSeatFacesChanged(QObject* r, std::function<void()> f) {
    return connect(this, &LibraryPanel::seatFacesChanged, r, std::move(f));
}

void LibraryPanel::setStandards(library::StandardFilter f) {
    if (f == filter_) return;
    filter_ = f;
    if (catalog_) fillTree();
}

void LibraryPanel::reset(bool canInsert) {
    retitle();
    insertAllowed_ = canInsert;
    replacing_.clear();
    forcedPackage_.clear();
    forcedSize_.clear();
    shownPackage_.clear();
    shownSize_.clear();
    replace_->hide();
    targets_.clear();
    seatSlots_->places().clear();
    seatSlots_->refresh();
    seatMessage_->clearMessage();
    reload();
    fillAttachments();
    fillSeat();
}

void LibraryPanel::startReplace(const std::string& instance, const std::string& packageId, const std::string& size,
                                const std::map<std::string, std::string>& places) {
    reset(true);
    search_->clear();
    replacing_ = instance;
    forcedPackage_ = packageId;
    forcedSize_ = size;
    fillTree();
    replace_->show();
    for (QTreeWidgetItemIterator it(tree_); *it; ++it)
        if ((*it)->data(0, Qt::UserRole + 1).toBool() && catalog_ &&
            catalog_->items[size_t((*it)->data(0, Qt::UserRole).toULongLong())].package.description.id == packageId &&
            catalog_->items[size_t((*it)->data(0, Qt::UserRole).toULongLong())].shadowedBy.empty()) {
            tree_->setCurrentItem(*it);
            break;
        }
    size_->setCurrentIndex(std::max(0, size_->findData(q(size))));
    if (const auto* c = current())
        for (const auto& a : c->package.description.attachments) {
            const auto it = places.find(a.name);
            const int slot = seatSlots_->places().indexOf(a.name);
            if (it == places.end() || slot < 0) continue;
            const std::string type = a.kind == "axis" ? "face.cylinder" : a.kind == "plane" ? "face.plane" : "vertex";
            seatSlots_->setCurrent(slot);
            seatSlots_->click(SlotObject{it->second, {a.kind == "point" ? "vertex" : "face", type},
                                         {labeler_ ? labeler_(it->second) : q(it->second), {}, it->second}});
        }
    updateInsert();
}

bool LibraryPanel::hasAttachments() const {
    const auto* c = current();
    return c && !c->package.description.attachments.empty();
}

bool LibraryPanel::canSeat() const {
    const auto* c = current();
    if (!canInsert() || !c || c->package.description.attachments.empty()) return false;
    bool any = false;
    for (const auto& a : c->package.description.attachments) {
        const bool set = targets_.count(a.name) > 0;
        if (!set && !a.optional && a.autoRule.empty()) return false;
        any = any || (set && !a.cutOnly());
    }
    return any;
}

void LibraryPanel::fillAttachments() {
    std::vector<SlotSpec> specs;
    if (const auto* c = current())
        for (const auto& a : c->package.description.attachments) {
            const std::string type = a.kind == "axis" ? "face.cylinder" : a.kind == "plane" ? "face.plane" : "vertex";
            specs.push_back({a.name, q(api_library::of(s_).libraryText(a.label)), type, a.optional || !a.autoRule.empty() ? 0 : 1, 1,
                             a.autoRule == "shoulder" ? text("ui.library.seatAuto") : QString()});
        }
    seatBox_->setVisible(insertAllowed_ && !specs.empty());
    showInsertButton();
    if (specs == seatSlots_->places().specs()) return;
    const auto& have = seatSlots_->places().specs();
    if (have.size() == specs.size() &&
        std::equal(have.begin(), have.end(), specs.begin(), [](const SlotSpec& a, const SlotSpec& b) { return a.samePlace(b); })) {
        seatSlots_->retitle(specs);
        return;
    }
    seatSlots_->setSpecs(specs);
    targets_.clear();
    emit seatFacesChanged();
}

void LibraryPanel::clearSearch() {
    search_->clear();
    tree_->setCurrentItem(nullptr);
    selectItem();
}

void LibraryPanel::retitle() {
    QString t = text("ui.library.bStandardPartsLibraryB");
    title_->setText(t.remove("<b>").remove("</b>"));
}

void LibraryPanel::retranslate() {
    retitle();
    if (!catalog_) return;
    fillTree();
    reloadProblems();
}

void LibraryPanel::picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind, double diameter, bool vertex) {
    seatMessage_->clearMessage();
    SlotObject obj{ref, slotObjectTypes(kind, vertex), {labeler_ ? labeler_(ref) : q(ref), {}, ref}};
    pickedDiameter_ = diameter;
    if (seatSlots_->click(obj) == SlotOutcome::Rejected) seatMessage_->setMessage(text("ui.library.seatPick"));
}

void LibraryPanel::slotsChanged() {
    const app_features::SlotSet& set = seatSlots_->places();
    std::map<std::string, std::string> now;
    for (int i = 0; i < set.count(); ++i)
        if (!set.objects(i).empty()) now[set.specs()[size_t(i)].id] = set.objects(i).front().ref;
    const library::CatalogItem* c = current();
    for (const auto& [name, ref] : now) {
        if (targets_.count(name) && targets_.at(name) == ref) continue;
        if (!c) break;
        for (const auto& a : c->package.description.attachments) {
            if (a.name != name || a.diameterKey.empty()) continue;
            const int col = c->package.sizes.column(a.diameterKey);
            if (col < 0) {
                const auto box = std::find_if(options_.begin(), options_.end(), [&](const auto& x) { return x.first == a.diameterKey; });
                const std::string row = library::copyRowOf(c->package, size(), designationStandard()).value_or(size());
                const auto o = library::optionForDiameter(c->package, row, a.diameterKey, pickedDiameter_, 1e-6);
                if (box == options_.end() || !o) continue;
                box->second->setCurrentIndex(box->second->findData(q(o->value)));
                if (o->nearest)
                    seatMessage_->setMessage(text("ui.library.seatDiameterNearest", {{"journal", QString::number(pickedDiameter_, 'g', 10)},
                                                                                     {"diameter", QString::number(o->diameter, 'g', 10)}}));
                continue;
            }
            auto fits = [&](const library::SizeRow& r) {
                if (col < 0 || size_t(col) >= r.values.size()) return false;
                bool ok = false;
                const double v = q(r.values[size_t(col)]).trimmed().section(' ', 0, 0).toDouble(&ok);
                return ok && std::abs(v - pickedDiameter_) <= 1e-6 * std::max(1.0, pickedDiameter_);
            };
            const auto& rows = c->package.sizes.rows;
            const auto cur = std::find_if(rows.begin(), rows.end(), [&](const library::SizeRow& r) { return r.name == size(); });
            if (cur != rows.end() && fits(*cur)) continue;
            for (const auto& r : rows)
                if (fits(r)) {
                    size_->setCurrentIndex(size_->findData(q(r.name)));
                    break;
                }
        }
    }
    targets_ = now;
    fillSeat();
    emit seatFacesChanged();
}

QString LibraryPanel::seatHint() const { return seatSlots_->places().hint(); }

QString LibraryPanel::prompt() const {
    const QString h = seatHint();
    return h.isEmpty() ? text("ui.wait.library") : h;
}

std::vector<std::string> LibraryPanel::chosenFaces() const {
    std::vector<std::string> out;
    for (const auto& [name, ref] : targets_) out.push_back(ref);
    return out;
}

void LibraryPanel::fillSeat() {
    seat_->setEnabled(canSeat());
    seatMenu_->setEnabled(canInsert());
    refreshAccept();
}

void LibraryPanel::reload() {
    catalog_ = api_library::of(s_).libraryCatalog();
    fillTree();
    reloadProblems();
}

void LibraryPanel::reloadProblems() {
    QStringList lines;
    for (const auto& e : catalog_->problems) lines << errorText(e);
    problems_->setText(catalog_->items.empty() && lines.isEmpty() ? settingMessage("ui.library.empty")
                       : lines.isEmpty()                         ? QString()
                                                                 : text("ui.library.problems", {{"count", QString::number(lines.size())}}));
    problems_->setToolTip(lines.join("\n"));
}

void LibraryPanel::fillTree() {
    const std::string keep = packageId();
    catalog_ = api_library::of(s_).libraryCatalog();
    syncing_ = true;
    tree_->clear();
    std::map<QString, QTreeWidgetItem*> sections;
    QTreeWidgetItem* select = nullptr;
    for (size_t i : api_library::partsOf(s_).librarySearch(search_->text().toStdString())) {
        const library::CatalogItem& it = catalog_->items[i];
        const auto& d = it.package.description;
        const auto byNumber = library::searchEquivalent(it, search_->text().toStdString());
        if (!library::visibleUnder(it.package, filter_) && !byNumber && !(d.id == forcedPackage_ && it.shadowedBy.empty())) continue;
        QTreeWidgetItem* parent = nullptr;
        QString path;
        for (const auto& sec : d.section) {
            path += "/" + q(sec);
            auto& node = sections[path];
            if (!node) {
                node = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
                node->setText(0, librarySectionText(sec, &s_));
                node->setExpanded(true);
            }
            parent = node;
        }
        auto* leaf = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(tree_);
        QString label = libraryTreeLabel(d, filter_, &s_);
        if (byNumber && !byNumber->degree.empty()) {
            const QString code = q(api_library::of(s_).libraryStandardText(byNumber->full()));
            const QString main = q(api_library::of(s_).libraryStandardText(d.standards.front().full()));
            label += "; " + text(byNumber->degree == "IDT" ? "ui.library.foundIdentical" : "ui.library.foundReplaced",
                                 {{"code", code}, {"standard", main}});
        }
        if (!it.shadowedBy.empty()) {
            label += " (" + text("ui.library.shadowed", {{"dir", q(it.shadowedBy)}}) + ")";
            leaf->setForeground(0, COLOR_DISABLED_TEXT.color);
        }
        leaf->setText(0, label);
        leaf->setData(0, Qt::UserRole, qulonglong(i));
        leaf->setData(0, Qt::UserRole + 1, true);
        if (!it.package.iconPath.empty()) leaf->setIcon(0, QIcon(q(it.package.iconPath)));
        if (it.shadowedBy.empty() && d.id == keep) select = leaf;
    }
    tree_->expandAll();
    syncing_ = false;
    if (select) tree_->setCurrentItem(select);
    else selectItem();
}

const library::CatalogItem* LibraryPanel::current() const {
    const QTreeWidgetItem* it = tree_->currentItem();
    if (!it || !it->data(0, Qt::UserRole + 1).toBool() || !catalog_) return nullptr;
    const size_t i = size_t(it->data(0, Qt::UserRole).toULongLong());
    return i < catalog_->items.size() ? &catalog_->items[i] : nullptr;
}

std::string LibraryPanel::packageId() const {
    const auto* c = current();
    return c && c->shadowedBy.empty() ? c->package.description.id : std::string();
}

std::string LibraryPanel::designationStandard() const {
    return desStandard_->isVisibleTo(this) && desStandard_->currentIndex() > 0 ? desStandard_->currentData().toString().toStdString()
                                                                                : std::string();
}

std::string LibraryPanel::size() const { return size_->currentIndex() >= 0 ? size_->currentData().toString().toStdString() : std::string(); }

namespace {

bool hasDesignationStandards(const library::Description& d) {
    for (size_t i = 1; i < d.standards.size(); ++i)
        if (!d.standards[i].designation.empty()) return true;
    return false;
}

void fillDesignationStandards(QComboBox* box, api::Session& s, const library::Package& p, const std::string& row, bool preferIso) {
    const QString kept = box->currentIndex() > 0 ? box->currentData().toString() : QString();
    const auto& d = p.description;
    box->clear();
    box->addItem(q(api_library::of(s).libraryStandardText(d.standards.front().full())), QString());
    const bool hasIso = !library::rowIso(p, row).empty();
    int iso = -1;
    for (size_t i = 1; i < d.standards.size(); ++i) {
        const auto& st = d.standards[i];
        if (st.designation.empty()) continue;
        const bool needsIso = st.designation.find("{iso}") != std::string::npos;
        if (needsIso && !hasIso) continue;
        box->addItem(q(api_library::of(s).libraryStandardText(st.full())), q(st.full()));
        if (needsIso && iso < 0) iso = box->count() - 1;
    }
    const int k = kept.isEmpty() ? -1 : box->findData(kept);
    box->setCurrentIndex(preferIso && iso >= 0 ? iso : k >= 0 ? k : 0);
}

}

void LibraryPanel::selectItem() {
    if (syncing_) return;
    syncing_ = true;
    size_->clear();
    const library::CatalogItem* c = current();
    if (!c) {
        desStandard_->clear();
        keysBox_->setVisible(false);
        accuracy_->setText(libraryAccuracyHtml());
        accuracy_->setVisible(true);
        const QStringList lines = catalog_ ? librarySystemsLines(librarySystemAvailability(*catalog_), &filter_) : QStringList();
        systems_->setText(lines.join('\n'));
        systems_->setVisible(!lines.isEmpty());
        syncing_ = false;
        fillAttachments();
        updateInsert();
        return;
    }
    const library::Package& p = c->package;
    const auto& d = p.description;
    keysBox_->setVisible(true);
    accuracy_->clear();
    accuracy_->setVisible(false);
    systems_->clear();
    systems_->setVisible(false);
    fillDesignationStandards(desStandard_, s_, p, p.description.defaultSize.empty() && !p.sizes.rows.empty() ? p.sizes.rows.front().name
                                                                                                              : p.description.defaultSize,
                             filter_.isoNames());
    keysForm_->setRowVisible(desStandard_, desStandard_->count() > 1);
    fillSizes();
    fillOptions();
    if (hasDesignationStandards(d)) {
        const QSignalBlocker block(desStandard_);
        fillDesignationStandards(desStandard_, s_, p, library::copyRowOf(p, size(), designationStandard()).value_or(size()), filter_.isoNames());
        keysForm_->setRowVisible(desStandard_, desStandard_->count() > 1);
    }
    syncing_ = false;
    fillAttachments();
    sizeChanged();
    updateInsert();
}

void LibraryPanel::fillSizes() {
    size_->clear();
    const library::CatalogItem* c = current();
    if (!c) return;
    const library::Package& p = c->package;
    const auto& d = p.description;
    if (const auto* t = library::standardTable(p, designationStandard())) {
        for (const auto& r : t->sizes.rows) size_->addItem(librarySizeLabel(p, r, q(r.name)), q(r.name));
        size_->setCurrentIndex(0);
        return;
    }
    std::vector<size_t> rows = library::shownRows(p, filter_);
    if (d.id == forcedPackage_)
        for (size_t i = 0; i < p.sizes.rows.size(); ++i)
            if (p.sizes.rows[i].name == forcedSize_ && std::find(rows.begin(), rows.end(), i) == rows.end()) rows.push_back(i);
    const bool isoNames = filter_.isoNames() && p.sizes.column(library::LIB_ISO_COLUMN) >= 0;
    for (size_t i : rows) {
        const auto& r = p.sizes.rows[i];
        QString name = q(library::shownRowName(p, i, filter_));
        if (isoNames && d.isoAnalog && name != q(r.name)) name = text("ui.library.isoAnalog", {{"iso", name}});
        size_->addItem(librarySizeLabel(p, r, name), q(r.name));
        if (isoNames && d.isoAnalog) size_->setItemData(size_->count() - 1, text("ui.library.isoAnalogHint"), Qt::ToolTipRole);
    }
    const auto found = api_library::partsOf(s_).librarySearchRow(size_t(tree_->currentItem()->data(0, Qt::UserRole).toULongLong()),
                                           search_->text().toStdString());
    std::optional<std::string> kept;
    if (!replacing_.empty() && !shownPackage_.empty() && shownPackage_ != d.id)
        kept = api_library::partsOf(s_).libraryKeptSize(shownPackage_, shownSize_, d.id, rows);
    const std::string def = found && size_->findData(q(*found)) >= 0 ? *found
                            : kept                                     ? *kept
                            : d.defaultSize.empty()                    ? p.sizes.rows.front().name
                                                                       : d.defaultSize;
    size_->setCurrentIndex(std::max(0, size_->findData(q(def))));
}

void LibraryPanel::fillOptions() {
    while (optionsForm_->rowCount() > 0) optionsForm_->removeRow(0);
    options_.clear();
    const library::CatalogItem* c = current();
    const bool shown = c && replacing_.empty() && !c->package.description.options.empty();
    keysForm_->setRowVisible(optionsHost_, shown);
    if (!shown) return;
    for (const auto& o : c->package.description.options) {
        auto* box = new QComboBox;
        box->setObjectName(q("libOption_" + o.variable));
        for (const auto& v : o.values) box->addItem(q(api_library::of(s_).libraryText(v.label)), q(v.value));
        optionsForm_->addRow(q(api_library::of(s_).libraryText(o.title)), box);
        options_.emplace_back(o.variable, box);
    }
    updateOptions();
}

void LibraryPanel::updateOptions() {
    const library::CatalogItem* c = current();
    if (!c || options_.empty()) return;
    const auto avail = api_library::partsOf(s_).libraryOptionAvailability(c->package.description.id, size(), designationStandard());
    for (const auto& [variable, box] : options_) {
        const auto it = avail.find(variable);
        auto* model = qobject_cast<QStandardItemModel*>(box->model());
        for (int i = 0; i < box->count(); ++i) {
            const bool on = it != avail.end() && i < int(it->second.size()) && it->second[size_t(i)];
            if (QStandardItem* it = model ? model->item(i) : nullptr) {
                it->setEnabled(on);
                it->setToolTip(on ? QString() : text("ui.library.optionUnavailable"));
            }
            if (!on && box->currentIndex() == i) box->setCurrentIndex(0);
        }
    }
}

std::map<std::string, std::string> LibraryPanel::options() const {
    std::map<std::string, std::string> out;
    if (!replacing_.empty()) return out;
    for (const auto& [variable, box] : options_)
        if (box->currentIndex() >= 0) out[variable] = box->currentData().toString().toStdString();
    return out;
}

void LibraryPanel::sizeChanged() {
    if (syncing_) return;
    updateOptions();
    if (const library::CatalogItem* c = current(); c && hasDesignationStandards(c->package.description)) {
        const QSignalBlocker block(desStandard_);
        const std::string row = library::copyRowOf(c->package, size(), designationStandard()).value_or(size());
        fillDesignationStandards(desStandard_, s_, c->package, row, false);
        keysForm_->setRowVisible(desStandard_, desStandard_->count() > 1);
    }
    if (const std::string id = packageId(), sz = size(); !id.empty() && !sz.empty()) {
        shownPackage_ = id;
        shownSize_ = sz;
    }
    updateInsert();
}

void LibraryPanel::fillIso() {
    const library::CatalogItem* c = current();
    const bool shown = c && c->package.sizes.column(library::LIB_ISO_COLUMN) >= 0 && filter_.gost && filter_.iso;
    keysForm_->setRowVisible(iso_, shown);
    if (!shown) return;
    const std::string iso = library::rowIso(c->package, library::copyRowOf(c->package, size(), designationStandard()).value_or(size()));
    const bool analog = !iso.empty() && c->package.description.isoAnalog;
    iso_->setText(iso.empty() ? text("ui.library.isoNone") : analog ? text("ui.library.isoAnalog", {{"iso", q(iso)}}) : q(iso));
    iso_->setToolTip(analog ? text("ui.library.isoAnalogHint") : QString());
}

void LibraryPanel::updateInsert() {
    fillIso();
    refreshAccept();
    replaceWhy_->update(acceptBlockers(), {}, {}, canInsert());
    seat_->setEnabled(canSeat());
    seatMenu_->setEnabled(canInsert());
    insertAction_->setEnabled(canInsert());
    showInsertButton();
    picture_->showPart(s_, packageId(), size());
    emit selectionChanged();
}

void LibraryPanel::showInsertButton() {
    const bool replacing = !replacing_.empty();
    const bool seatShown = !replacing && seatBox_->isVisibleTo(this);
    seat_->setVisible(seatShown);
    seatMenu_->setVisible(seatShown);
    insert_->setVisible(!replacing && !seatShown);
}

bool LibraryPanel::seatIsMain() const { return replacing_.empty() && seatBox_->isVisibleTo(this); }

namespace {

QStringList fieldsOf(const QString& line, QChar sep) {
    QStringList out;
    for (const auto& f : line.split(sep)) out << f.trimmed();
    return out;
}

std::optional<library::Cut::Range> rangeOf(const QString& text) {
    const QStringList f = fieldsOf(text, ',');
    if (f.size() != 2 || f[0].isEmpty() || f[1].isEmpty()) return std::nullopt;
    return library::Cut::Range{f[0].toStdString(), f[1].toStdString()};
}

std::optional<library::Attachment> attachmentOf(const QString& line) {
    const QStringList f = fieldsOf(line, ';');
    if (f.size() < 4 || f[0].isEmpty() || f[1].isEmpty() || f[2].isEmpty() || f[3].isEmpty()) return std::nullopt;
    library::Attachment a;
    a.name = f[0].toStdString(), a.kind = f[1].toStdString(), a.ref = f[2].toStdString(), a.label = f[3].toStdString();
    for (int i = 4; i < f.size(); ++i) {
        const QString key = f[i].section('=', 0, 0).trimmed(), value = f[i].section('=', 1).trimmed();
        const std::string v = value.toStdString();
        if (key == "flip" && value.isEmpty()) a.flip = true;
        else if (key == "optional" && value.isEmpty()) a.optional = true;
        else if (key == "matchDiameter" && value.isEmpty()) a.matchDiameter = true;
        else if (key == "mate" && !v.empty()) a.mate = v;
        else if (key == "auto" && !v.empty()) a.autoRule = v;
        else if (key == "diameterKey" && !v.empty()) a.diameterKey = v;
        else if (key == "diameter" && !v.empty()) a.diameter = v;
        else if (key == "offset" && !v.empty()) a.offset = v;
        else if (key == "range") {
            const auto r = rangeOf(value);
            if (!r) return std::nullopt;
            a.rangeMin = r->first, a.rangeMax = r->second;
        } else {
            return std::nullopt;
        }
    }
    return a;
}

std::optional<library::Cut> cutOf(const QString& line) {
    const QStringList f = fieldsOf(line, '|');
    if (f.size() < 4 || f[0].isEmpty() || f[1].isEmpty() || f[2].isEmpty()) return std::nullopt;
    library::Cut c;
    c.name = f[0].toStdString(), c.title = f[1].toStdString(), c.attachment = f[2].toStdString();
    const QString tool = f[3].section(':', 0, 0).trimmed();
    QStringList items;
    for (const auto& x : fieldsOf(f[3].section(':', 1), ';'))
        if (!x.isEmpty()) items << x;
    if (tool == "revolve" || tool == "prism") {
        std::vector<library::Cut::Range> pts;
        std::vector<std::optional<library::Cut::Range>> through;
        bool arcs = false;
        for (const auto& it : items) {
            const QStringList p = fieldsOf(it, ',');
            if ((p.size() != 2 && p.size() != 4) || p.contains(QString())) return std::nullopt;
            pts.push_back({p[0].toStdString(), p[1].toStdString()});
            through.push_back(p.size() == 4 ? std::optional(library::Cut::Range{p[2].toStdString(), p[3].toStdString()}) : std::nullopt);
            arcs = arcs || p.size() == 4;
        }
        if (pts.size() < 3) return std::nullopt;
        if (tool == "revolve") {
            c.revolve = pts;
            if (arcs) c.through = through;
        } else {
            if (arcs) return std::nullopt;
            c.prism = library::Cut::Prism{pts, {}};
        }
    } else if (tool == "box") {
        if (items.size() != 3) return std::nullopt;
        std::array<library::Cut::Range, 3> box;
        for (int k = 0; k < 3; ++k) {
            const auto r = rangeOf(items[k]);
            if (!r) return std::nullopt;
            box[size_t(k)] = *r;
        }
        c.box = box;
    } else if (tool == "disc") {
        if (items.size() != 2) return std::nullopt;
        const QStringList ctr = fieldsOf(items[0], ',');
        const auto rw = rangeOf(items[1]);
        if (ctr.size() != 3 || ctr.contains(QString()) || !rw) return std::nullopt;
        library::Cut::Disc d;
        d.center = {ctr[0].toStdString(), ctr[1].toStdString(), ctr[2].toStdString()};
        d.radius = rw->first, d.width = rw->second;
        c.disc = d;
    } else {
        return std::nullopt;
    }
    for (int i = 4; i < f.size(); ++i) {
        const QString key = f[i].section('=', 0, 0).trimmed(), value = f[i].section('=', 1).trimmed();
        if (key == "atPlace" && value.isEmpty()) {
            c.atPlace = true;
        } else if (key == "pattern") {
            const QStringList p = fieldsOf(value, ',');
            if (p.isEmpty() || p.size() > 2 || p[0].isEmpty()) return std::nullopt;
            c.patternCount = p[0].toStdString();
            if (p.size() == 2) c.patternAngle = p[1].toStdString();
        } else if (key == "z" && c.prism) {
            const auto r = rangeOf(value);
            if (!r) return std::nullopt;
            c.prism->z = *r;
        } else if (key == "axis" && c.disc && !value.isEmpty()) {
            c.disc->axis = value.toStdString();
        } else {
            return std::nullopt;
        }
    }
    if (c.prism && (c.prism->z.first.empty() || c.prism->z.second.empty())) return std::nullopt;
    return c;
}

std::vector<std::pair<int, QString>> textLines(const QString& text) {
    std::vector<std::pair<int, QString>> out;
    const QStringList lines = text.split('\n');
    for (int i = 0; i < lines.size(); ++i)
        if (!lines[i].trimmed().isEmpty()) out.emplace_back(i + 1, lines[i].trimmed());
    return out;
}

}

LibrarySavePanel::LibrarySavePanel(api::Session& session, QWidget* parent) : QWidget(parent), s_(session) {
    setObjectName("librarySavePanel");
    auto* v = new QVBoxLayout(this);
    v->addWidget(new QLabel(txt("ui.library.bSaveAsLibraryItem")));
    auto* f = new QFormLayout;
    title_ = new QLineEdit;
    title_->setObjectName("libSaveTitle");
    f->addRow(txt("ui.common.name"), title_);
    standard_ = new QLineEdit;
    standard_->setObjectName("libSaveStandard");
    standard_->setPlaceholderText(txt("ui.library.eGIso40172014"));
    f->addRow(txt("ui.common.standard"), standard_);
    section_ = new QLineEdit;
    section_->setObjectName("libSaveSection");
    section_->setToolTip(txt("ui.library.sectionsSeparatedByFastenersBolts"));
    f->addRow(txt("ui.library.catalogSection"), section_);
    designation_ = new QLineEdit;
    designation_->setObjectName("libSaveDesignation");
    designation_->setToolTip(txt("ui.library.designationForTheBillOf"));
    f->addRow(txt("ui.common.designation"), designation_);
    v->addLayout(f);
    v->addWidget(new QLabel(txt("ui.library.sizeTablePasteFromExcel")));
    sizes_ = new QPlainTextEdit;
    sizes_->setObjectName("libSaveSizes");
    v->addWidget(sizes_, 1);
    v->addWidget(new QLabel(txt("ui.library.keyParametersChosenByThe")));
    keys_ = new CheckList("libSaveKeys");
    keys_->setMaximumHeight(90);
    v->addWidget(keys_);
    v->addWidget(new QLabel(txt("ui.library.saveAttachments")));
    attachments_ = new QPlainTextEdit;
    attachments_->setObjectName("libSaveAttachments");
    attachments_->setPlaceholderText(txt("ui.library.saveAttachmentsHint"));
    attachments_->setMaximumHeight(70);
    v->addWidget(attachments_);
    v->addWidget(new QLabel(txt("ui.library.saveCuts")));
    cuts_ = new QPlainTextEdit;
    cuts_->setObjectName("libSaveCuts");
    cuts_->setPlaceholderText(txt("ui.library.saveCutsHint"));
    cuts_->setMaximumHeight(70);
    v->addWidget(cuts_);
    message_ = app_widgets::createPanelMessage("libSaveMessage");
    v->addWidget(message_->widget());
    auto* buttons = app_widgets::createDialogButtons("libSaveOk", "libSaveCancel");
    buttons->ok()->setText(txt("ui.common.save"));
    v->addWidget(buttons->widget());
    connect(sizes_, &QPlainTextEdit::textChanged, this, [this] { syncKeys(); });
    buttons->onAccepted(this, [this] {
        if (const QString bad = fieldsError(); !bad.isEmpty()) return setMessage(bad);
        emit accepted();
    });
    buttons->onCancelled(this, [this] { emit cancelled(); });
}

LibrarySavePanel::~LibrarySavePanel() = default;

void LibrarySavePanel::setMessage(const QString& m) { message_->setMessage(m); }

QMetaObject::Connection LibrarySavePanel::onAccepted(QObject* r, std::function<void()> f) {
    return connect(this, &LibrarySavePanel::accepted, r, std::move(f));
}

QMetaObject::Connection LibrarySavePanel::onCancelled(QObject* r, std::function<void()> f) {
    return connect(this, &LibrarySavePanel::cancelled, r, std::move(f));
}

void LibrarySavePanel::reset() {
    const auto d = api::core(s_).document().document;
    const doc::Element& el = d->active();
    title_->setText(q(el.name()));
    standard_->clear();
    section_->setText(txt("ui.library.myParts"));
    message_->clearMessage();
    keys_->clear();
    attachments_->clear();
    cuts_->clear();
    QString text;
    if (!d->variantTables().empty()) {
        if (auto t = api_variables::of(s_).variantTableText(d->variantTables().front().id, '\t')) text = q(*t);
    }
    if (text.isEmpty()) {
        QStringList head{"name"}, row{"1"};
        for (const auto& v : d->variables())
            if (v.type != "string") head << q(v.name), row << q(v.expr);
        text = head.join('\t') + "\n" + row.join('\t') + "\n";
    }
    sizes_->setPlainText(text);
    syncKeys();
    QStringList rule;
    for (const auto& k : keys_->checkedIds()) rule << "{" + QString::fromStdString(k) + "}";
    designation_->setText(q(el.name()) + (rule.isEmpty() ? QString() : " " + rule.join(QString::fromUtf8("×"))));
}

void LibrarySavePanel::syncKeys() {
    const QString first = sizes_->toPlainText().section('\n', 0, 0);
    const QChar delim = first.contains('\t') ? QChar('\t') : first.contains(';') ? QChar(';') : QChar(',');
    QStringList names = first.split(delim);
    if (!names.isEmpty()) names.removeFirst();
    std::set<QString> checked;
    for (const auto& k : keys_->checkedIds()) checked.insert(QString::fromStdString(k));
    const bool none = keys_->count() == 0;
    std::vector<CheckList::Item> items;
    for (int i = 0; i < names.size(); ++i) {
        const QString n = names[i].trimmed();
        if (n.isEmpty()) continue;
        items.push_back({n, n, checked.count(n) || (none && i == 0)});
    }
    keys_->setItems(items);
}

QString LibrarySavePanel::fieldsError() const {
    for (const auto& [n, line] : textLines(attachments_->toPlainText()))
        if (!attachmentOf(line)) return text("ui.library.badAttachmentLine", {{"line", QString::number(n)}});
    for (const auto& [n, line] : textLines(cuts_->toPlainText()))
        if (!cutOf(line)) return text("ui.library.badCutLine", {{"line", QString::number(n)}});
    return {};
}

api::LibrarySaveDef LibrarySavePanel::definition() const {
    api::LibrarySaveDef def;
    library::Description& d = def.description;
    d.title = title_->text().trimmed().toStdString();
    d.id = "user-" + QCryptographicHash::hash(title_->text().trimmed().toUtf8(), QCryptographicHash::Sha1).toHex().left(16).toStdString();
    const QString st = standard_->text().trimmed();
    d.standards = {{st.isEmpty() ? std::string("—") : st.toStdString(), std::nullopt, ""}};
    d.section = librarySectionPath(section_->text(), library::LIB_SECTION_USER_PARTS);
    d.keyVariables = keys_->checkedIds();
    d.designation = designation_->text().toStdString();
    for (const auto& [n, line] : textLines(attachments_->toPlainText()))
        if (auto a = attachmentOf(line)) d.attachments.push_back(*a);
    for (const auto& [n, line] : textLines(cuts_->toPlainText()))
        if (auto c = cutOf(line)) d.cuts.push_back(*c);
    def.sizesText = sizes_->toPlainText().toStdString();
    QString folder = title_->text().trimmed();
    for (const QChar c : QString("/\\:*?\"<>|")) folder.replace(c, '_');
    def.folder = folder.isEmpty() ? d.id : folder.toStdString();
    return def;
}

}
