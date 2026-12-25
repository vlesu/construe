// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/basic_settings_fields.h"

#include "app_service/initial_setup.h"
#include "app_library/library_api.h"
#include "app_widgets/messages.h"
#include "drawing_views/standards.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

using app_library::libraryAccuracyHtml;
using app_library::librarySystemMark;
using app_library::librarySystemsLines;
using app_library::librarySystemTip;

BasicSettingsFields::BasicSettingsFields(app_widgets::AppSettings& settings, const QString& prefix, QObject* parent)
    : QObject(parent), settings_(settings) {
    language_ = new QComboBox;
    language_->setObjectName(prefix + "Language");
    language_->addItem(txt("ui.settings.languageSystem"), "system");
    language_->addItem(QString::fromUtf8("Русский"), "ru");
    language_->addItem("English", "en");
    separator_ = new QComboBox;
    separator_->setObjectName(prefix + "DecimalSeparator");
    separator_->addItem(txt("ui.settings.separatorLanguage"), "language");
    separator_->addItem(txt("ui.settings.separatorComma"), "comma");
    separator_->addItem(txt("ui.settings.separatorPoint"), "point");
    standard_ = new QComboBox;
    standard_->setObjectName(prefix + "DrawingStandard");
    for (const char* key : drawing::DRAWING_STANDARD_KEYS) {
        const QString k(key);
        const QString label = k == "gost" ? txt("ui.common.gost") : k == "ansi" ? txt("ui.settings.stdAnsi") : k == "gb" ? txt("ui.settings.stdGb") : k.toUpper();
        standard_->addItem(label, k);
        standardLabels_.push_back(label);
    }
    projection_ = new QComboBox;
    projection_->setObjectName(prefix + "DrawingProjection");
    projection_->addItem(txt("ui.common.firstAngle"), QString("first"));
    projection_->addItem(txt("ui.common.thirdAngle"), QString("third"));
    units_ = new QComboBox;
    units_->setObjectName(prefix + "DocumentUnits");
    units_->addItem(txt("ui.settings.unitsMm"), QString("mm"));
    units_->addItem(txt("ui.settings.unitsInch"), QString("in"));
    auto* systemsRow = new QWidget;
    systemsRow->setObjectName(prefix + "LibStandards");
    auto* rowLayout = new QVBoxLayout(systemsRow);
    rowLayout->setContentsMargins(0, 0, 0, 0);
    auto* h = new QHBoxLayout;
    h->setContentsMargins(0, 0, 0, 0);
    rowLayout->addLayout(h);
    static const char* const names[] = {"Gost", "Iso", "Din", "Ansi", "Jis", "Gb", "Bs"};
    static const char* const labels[] = {"ui.settings.stdGost", "ui.settings.stdIso", "ui.settings.stdDin", "ui.settings.stdAnsi",
                                         "ui.settings.stdJis",  "ui.settings.stdGb",  "ui.settings.stdBs"};
    for (int i = 0; i < LIBRARY_STANDARD_KEYS.size(); ++i) {
        auto* box = new QCheckBox(txt(labels[i]));
        box->setObjectName(prefix + "LibStd" + names[i]);
        h->addWidget(box);
        systems_.push_back(box);
        systemLabels_.push_back(box->text());
    }
    h->addStretch(1);
    availability_ = new QLabel;
    availability_->setObjectName(prefix + "StdAvailability");
    availability_->setWordWrap(true);
    availability_->setTextFormat(Qt::RichText);
    availability_->setOpenExternalLinks(true);
    availability_->hide();
    rowLayout->addWidget(availability_);
    systemsRow->installEventFilter(this);

    fields_ = {{"language", txt("ui.settings.language"), language_, {"ui/language"}},
               {"decimalSeparator", txt("ui.settings.decimalSeparator"), separator_, {"ui/decimalSeparator"}},
               {"drawingStandard", txt("ui.settings.standardForNewDrawings"), standard_, {"drawing/standard"}},
               {"drawingProjection", txt("ui.settings.projectionMethod"), projection_, {"drawing/projection"}},
               {"documentUnits", txt("ui.settings.documentUnits"), units_, {"document/lengthUnit"}},
               {"libStandards", txt("ui.settings.librarySystems"), systemsRow, LIBRARY_STANDARD_KEYS}};

    connect(language_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        if (settings_.set("ui/language", language_->currentData().toString())) emit message(text("ui.settings.languageChanged"));
    });
    connect(separator_, &QComboBox::currentIndexChanged, this, [this] {
        if (!syncing_) settings_.set("ui/decimalSeparator", separator_->currentData().toString());
    });
    connect(standard_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        const QString st = standard_->currentData().toString();
        settings_.set("drawing/standard", st);
        settings_.set("drawing/projection", standardDefaultProjection(st));
        settings_.set("document/lengthUnit", standardDefaultLengthUnit(st));
    });
    connect(projection_, &QComboBox::currentIndexChanged, this, [this] {
        if (!syncing_) settings_.set("drawing/projection", projection_->currentData().toString());
    });
    connect(units_, &QComboBox::currentIndexChanged, this, [this] {
        if (!syncing_) settings_.set("document/lengthUnit", units_->currentData().toString());
    });
    for (int i = 0; i < LIBRARY_STANDARD_KEYS.size(); ++i) {
        const QString key = LIBRARY_STANDARD_KEYS[i];
        connect(systems_[size_t(i)], &QCheckBox::toggled, this, [this, key](bool on) {
            if (syncing_ || settings_.set(key, on)) return;
            emit message(text("ui.settings.lastStandard"));
            sync();
        });
    }
    settings_.onChanged(this, [this](const QString&) { sync(); });
    sync();
}

void BasicSettingsFields::setAvailabilitySource(AvailabilitySource source) {
    source_ = std::move(source);
    refreshAvailability();
}

bool BasicSettingsFields::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::Show) refreshAvailability();
    return QObject::eventFilter(o, e);
}

void BasicSettingsFields::refreshAvailability() {
    const std::vector<library::SystemAvailability> av = source_ ? source_() : std::vector<library::SystemAvailability>{};
    auto of = [&](const std::string& key) -> const library::SystemAvailability* {
        for (const auto& a : av)
            if (key == library::familyKey(a.system)) return &a;
        return nullptr;
    };
    for (size_t i = 0; i < systems_.size() && i < library::STANDARD_SYSTEMS.size(); ++i) {
        const auto* a = of(library::familyKey(library::STANDARD_SYSTEMS[i]));
        systems_[i]->setText(systemLabels_[i] + (a ? librarySystemMark(*a) : QString()));
        systems_[i]->setToolTip(a ? librarySystemTip(*a) : QString());
    }
    for (int i = 0; i < standard_->count() && size_t(i) < standardLabels_.size(); ++i) {
        const auto* a = of(standard_->itemData(i).toString().toStdString());
        standard_->setItemText(i, standardLabels_[size_t(i)] + (a ? librarySystemMark(*a) : QString()));
        standard_->setItemData(i, a ? librarySystemTip(*a) : QString(), Qt::ToolTipRole);
    }
    const QStringList lines = librarySystemsLines(av);
    QStringList html;
    for (const auto& l : lines) html << l.toHtmlEscaped();
    if (!html.isEmpty()) html << libraryAccuracyHtml();
    availability_->setText(html.join("<br>"));
    availability_->setVisible(!lines.isEmpty());
}

bool BasicSettingsFields::fieldVisible(const QString& id) const {
    const QString st = settings_.value("drawing/standard").toString();
    if (id == "drawingProjection") return standardAllowsProjectionChoice(st);
    if (id == "documentUnits") return standardAllowsUnitChoice(st);
    return true;
}

void BasicSettingsFields::sync() {
    syncing_ = true;
    auto select = [this](QComboBox* c, const char* key) { c->setCurrentIndex(std::max(0, c->findData(settings_.value(key).toString()))); };
    select(language_, "ui/language");
    select(separator_, "ui/decimalSeparator");
    select(standard_, "drawing/standard");
    select(projection_, "drawing/projection");
    select(units_, "document/lengthUnit");
    for (int i = 0; i < LIBRARY_STANDARD_KEYS.size(); ++i) systems_[size_t(i)]->setChecked(settings_.value(LIBRARY_STANDARD_KEYS[i]).toBool());
    syncing_ = false;
    const QString st = settings_.value("drawing/standard").toString();
    if (st != shownStandard_) {
        shownStandard_ = st;
        emit visibilityChanged();
    }
}

}
