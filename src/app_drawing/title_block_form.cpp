// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/title_block_form.h"

#include "app_widgets/messages.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>

#include <algorithm>

namespace construe::app {

namespace {
constexpr int DATE_FIELD_MAX_WIDTH = 80;
}

TitleBlockForm::TitleBlockForm(Kind kind, const QString& fieldPrefix, const QString& labelPrefix, QWidget* parent) : QScrollArea(parent) {
    const bool drawing = kind == Kind::Drawing;
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    auto* body = new QWidget;
    auto* g = new QGridLayout(body);
    g->setContentsMargins(0, 0, 0, 0);
    g->setVerticalSpacing(3);
    int r = 0;
    auto field = [&](const char* key) {
        auto* e = new QLineEdit;
        e->setObjectName(fieldPrefix + key);
        const std::string k = key;
        connect(e, &QLineEdit::editingFinished, this, [this, e, k] {
            if (!e->isModified()) return;
            e->setModified(false);
            emit fieldEdited(k, e->text());
        });
        fields_[k] = e;
        return e;
    };
    auto row = [&](QWidget* w, std::vector<std::string> keys) {
        rows_.push_back({w, std::move(keys)});
        return w;
    };
    auto single = [&](const char* label, const char* key) {
        auto* l = new QLabel(QString::fromUtf8(label));
        l->setObjectName(labelPrefix + key);
        if (std::string(key) == "organization") organization_ = l;
        g->addWidget(row(l, {key}), r, 0);
        g->addWidget(row(field(key), {key}), r++, 1, 1, 2);
    };
    single(txt("ui.common.designation"), "designation");
    single(txt("ui.common.name2"), "name");
    if (drawing) {
        single(txt("ui.common.material"), "material");
        single(txt("ui.drawing.mass"), "mass");
    }
    {
        std::vector<std::string> keys{"letter1", "letter2", "letter3"};
        if (drawing) keys.push_back("letter4");
        g->addWidget(row(new QLabel(txt("ui.common.letter")), keys), r, 0);
        auto* lit = new QHBoxLayout;
        for (const auto& k : keys) lit->addWidget(row(field(k.c_str()), {k}));
        g->addLayout(lit, r++, 1, 1, 2);
    }
    single(txt("ui.common.organization"), "organization");
    struct Role {
        const char* label;
        const char* key;
        const char* dateKey;
        bool drawingOnly;
    };
    const Role roles[] = {{txt("ui.common.drawnBy"), "developer", "developerDate", false},
                          {txt("ui.common.checkedBy"), "checker", "checkerDate", false},
                          {txt("ui.drawing.engineer"), "engineer", "engineerDate", true},
                          {txt("ui.drawing.techControl"), "techControl", "techControlDate", true},
                          {txt("ui.common.extraField"), "extraName", "extraDate", false},
                          {txt("ui.common.stdControl"), "normControl", "normControlDate", false},
                          {txt("ui.drawing.process"), "process", "processDate", true},
                          {txt("ui.common.approvedBy"), "approver", "approverDate", false}};
    std::vector<std::string> nameKeys, dateKeys;
    for (const auto& rl : roles)
        if (drawing || !rl.drawingOnly) nameKeys.emplace_back(rl.key), dateKeys.emplace_back(rl.dateKey);
    g->addWidget(row(new QLabel(txt("ui.common.surname")), dateKeys), r, 1);
    g->addWidget(row(new QLabel(txt("ui.common.date")), dateKeys), r++, 2);
    for (const auto& rl : roles) {
        if (!drawing && rl.drawingOnly) continue;
        g->addWidget(row(new QLabel(QString::fromUtf8(rl.label)), {rl.key, rl.dateKey}), r, 0);
        g->addWidget(row(field(rl.key), {rl.key}), r, 1);
        auto* date = field(rl.dateKey);
        date->setMaximumWidth(DATE_FIELD_MAX_WIDTH);
        g->addWidget(row(date, {rl.dateKey}), r++, 2);
    }
    single(txt("ui.common.extraFieldRole"), "extraRole");
    single(txt("ui.common.origInvNo"), "inventoryOriginal");
    single(txt("ui.common.replInvNo"), "replacedInventory");
    single(txt("ui.common.duplInvNo"), "duplicateInventory");
    single(txt("ui.common.firstUsedIn"), "firstUse");
    single(txt("ui.common.refNo"), "referenceNumber");
    {
        single(txt("ui.drawing.tbCustomerSign"), "customerSign");
        single(txt("ui.drawing.tbLetterDecision"), "letterDecision");
        single(txt("ui.drawing.tbCustomerDecision"), "customerDecision");
        single(txt("ui.drawing.tbCustomerIndex"), "customerIndex");
        if (drawing) single(txt("ui.drawing.tbPatents"), "patents");
        single(txt("ui.drawing.tbVersion"), "version");
    }
    for (const auto& [w, keys] : rows_)
        for (const auto& k : keys)
            if (k != "engineer" && k != "engineerDate" && k != "process" && k != "processDate" && k != "letter4") gostKeys_.push_back(k);
    if (drawing) {
        single(txt("ui.drawing.department"), "department");
        single(txt("ui.drawing.techReference"), "technicalReference");
        single(txt("ui.drawing.documentType"), "documentType");
        single(txt("ui.drawing.status"), "documentStatus");
        single(txt("ui.drawing.revision"), "revision");
        single(txt("ui.drawing.issueDate"), "issueDate");
        single(txt("ui.drawing.language"), "language");
        single(txt("ui.drawing.dimensionUnits"), "dimensionUnits");
        single(txt("ui.drawing.tolerances"), "tolerances");
        single(txt("ui.drawing.finish"), "finish");
        single(txt("ui.drawing.contract"), "contract");
        single(txt("ui.drawing.sizeLetter"), "size");
        single(txt("ui.drawing.cageCode"), "cageCode");
        single(txt("ui.drawing.nextAssy"), "nextAssy");
        single(txt("ui.drawing.usedOn"), "usedOn");
    }
    g->setRowStretch(r, 1);
    grid_ = g;
    nextRow_ = r;
    setWidget(body);
    setShownKeys(gostKeys_, false);
}

void TitleBlockForm::setIso(bool iso) {
    static const std::vector<std::string> isoKeys = {"department", "technicalReference", "documentType", "documentStatus", "organization",
                                                     "developer", "approver", "name", "designation", "revision", "scale", "material",
                                                     "mass", "issueDate", "language", "sheet"};
    setShownKeys(iso ? isoKeys : gostKeys_, iso);
}

void TitleBlockForm::setShownKeys(const std::vector<std::string>& shown, bool ownerLabel) {
    auto has = [&](const std::string& k) { return std::find(shown.begin(), shown.end(), k) != shown.end(); };
    for (const auto& [w, keys] : rows_) w->setVisible(std::any_of(keys.begin(), keys.end(), has));
    if (organization_) organization_->setText(ownerLabel ? txt("ui.drawing.owner") : txt("ui.common.organization"));
}

void TitleBlockForm::setValues(const std::map<std::string, std::string>& values, const std::map<std::string, std::string>& defaults) {
    for (auto& [key, edit] : fields_) {
        const auto it = values.find(key);
        const QString value = it != values.end() ? QString::fromStdString(it->second) : QString();
        if (!(edit->hasFocus() && edit->isModified()) && edit->text() != value) edit->setText(value);
        const auto dt = defaults.find(key);
        edit->setPlaceholderText(dt != defaults.end() ? QString::fromStdString(dt->second) : QString());
    }
}

QLineEdit* TitleBlockForm::field(const std::string& key) const {
    const auto it = fields_.find(key);
    return it != fields_.end() ? it->second : nullptr;
}

std::optional<Json> TitleBlockForm::patch(const std::map<std::string, std::string>& titleBlock, const std::string& key, const QString& text) {
    const std::string value = text.trimmed().toStdString();
    auto tb = titleBlock;
    const auto it = tb.find(key);
    if (value.empty() ? it == tb.end() : it != tb.end() && it->second == value) return std::nullopt;
    if (value.empty()) tb.erase(key);
    else tb[key] = value;
    if (tb.empty()) return Json(nullptr);
    Json j = Json::object();
    for (const auto& [k, v] : tb) j[k] = v;
    return j;
}

void TitleBlockForm::addBelow(QWidget* w) {
    grid_->setRowStretch(nextRow_, 0);
    grid_->addWidget(w, nextRow_++, 0, 1, 3);
    grid_->setRowStretch(nextRow_, 1);
}

}
