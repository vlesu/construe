// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_drawing/cut_nest_panel.h"
#include "api/core.h"
#include "api_drawing/drawings.h"

#include "app_widgets/decimal_input.h"
#include "app_widgets/expr_input.h"
#include "app_widgets/messages.h"
#include "drawing_cut/cut_nesting.h"
#include "drawing_cut/cutting.h"
#include "api_drawing/drawing_types.h"
#include "doc/model.h"

#include <QFormLayout>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <cmath>

namespace construe::app {

namespace {
QString numberText(double v) {
    QString s = QString::number(v, 'f', 3);
    while (s.contains('.') && (s.endsWith('0') || s.endsWith('.'))) s.chop(1);
    return s;
}
}

CutNestPanel::CutNestPanel(SheetHost host, std::function<void(const std::string&)> nested, QWidget* parent)
    : QWidget(parent), h_(std::move(host)), nested_(std::move(nested)) {
    setObjectName("cutNest");
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 6, 0, 0);
    auto* hdr = new QLabel(txt("ui.cutNest.title"));
    hdr->setObjectName("cutNestHeader");
    QFont f = hdr->font();
    f.setBold(true);
    hdr->setFont(f);
    v->addWidget(hdr);
    auto* form = new QFormLayout;
    form->setContentsMargins(0, 0, 0, 0);
    auto field = [&](QLineEdit*& e, const char* name, const char* label, double value) {
        e = new QLineEdit(numberText(value));
        e->setObjectName(name);
        installDecimalInput(e, DecimalMode::Number);
        form->addRow(txt(label), e);
    };
    field(width_, "cutNestWidth", "ui.cutNest.width", drawing::CUT_SHEET_W);
    field(height_, "cutNestHeight", "ui.cutNest.height", drawing::CUT_SHEET_H);
    field(gap_, "cutNestGap", "ui.cutNest.gap", drawing::CUT_NEST_GAP_MM);
    field(margin_, "cutNestMargin", "ui.cutNest.margin", drawing::CUT_NEST_MARGIN_MM);
    v->addLayout(form);
    parts_ = new QWidget;
    parts_->setObjectName("cutNestParts");
    partsLayout_ = new QFormLayout(parts_);
    partsLayout_->setContentsMargins(0, 0, 0, 0);
    v->addWidget(parts_);
    auto* btn = new QPushButton(txt("ui.cutNest.run"));
    btn->setObjectName("cutNestRun");
    v->addWidget(btn);
    result_ = new QLabel;
    result_->setObjectName("cutNestResult");
    result_->setWordWrap(true);
    result_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(result_);
    connect(btn, &QPushButton::clicked, this, [this] { run(); });
}

void CutNestPanel::refresh() {
    api::Session& s = h_.session();
    const auto info = api::core(s).document();
    const doc::Element& el = info.document->active();
    if (!el.isDrawing() || !drawing::isCutPlan(el)) return;
    const std::string sheet = h_.currentSheet ? h_.currentSheet() : std::string();
    if (el.id() != drawing_ || sheet != sheet_) {
        if (el.id() != drawing_) result_->clear();
        drawing_ = el.id();
        sheet_ = sheet;
        const int si = el.sheetIndex(sheet);
        const doc::Sheet* sh = si >= 0 ? &el.sheets()[size_t(si)] : nullptr;
        width_->setText(numberText(sh && sh->cutSize() ? (*sh->cutSize())[0] : drawing::CUT_SHEET_W));
        height_->setText(numberText(sh && sh->cutSize() ? (*sh->cutSize())[1] : drawing::CUT_SHEET_H));
    }
    const auto parts = api_drawing::drawingsOf(s).cutPlanParts();
    bool same = parts.size() == rows_.size();
    for (size_t i = 0; same && i < parts.size(); ++i) same = parts[i].file == rows_[i].file && parts[i].element == rows_[i].element;
    if (same) {
        for (size_t i = 0; i < parts.size(); ++i) {
            rows_[i].views = parts[i].views;
            if (!rows_[i].edited) {
                const QSignalBlocker b(rows_[i].count);
                rows_[i].count->setValue(int(parts[i].views));
            }
        }
        return;
    }
    while (partsLayout_->rowCount() > 0) partsLayout_->removeRow(0);
    rows_.clear();
    for (size_t i = 0; i < parts.size(); ++i) {
        auto* sb = new QSpinBox;
        sb->setObjectName(QString("cutNestCount_%1").arg(i + 1));
        sb->setRange(0, 9999);
        sb->setValue(int(parts[i].views));
        partsLayout_->addRow(QString::fromStdString(parts[i].name), sb);
        rows_.push_back({parts[i].file, parts[i].element, parts[i].views, sb, false});
        connect(sb, qOverload<int>(&QSpinBox::valueChanged), this, [this, i] {
            if (i < rows_.size()) rows_[i].edited = true;
        });
    }
}

void CutNestPanel::run() {
    const auto W = parseDecimal(width_->text()), H = parseDecimal(height_->text()), gap = parseDecimal(gap_->text()),
               margin = parseDecimal(margin_->text());
    if (!W || !H || !gap || !margin || !(*W > 0) || !(*H > 0) || !(*gap >= 0) || !(*margin >= 0)) {
        toast(h_, text("ui.cutNest.bad"), true);
        return;
    }
    api::Json q = api::Json::array();
    for (const auto& r : rows_) {
        api::Json e{{"element", r.element}, {"count", r.count->value()}};
        if (!r.file.empty()) e["file"] = r.file;
        q.push_back(std::move(e));
    }
    auto res = api_drawing::drawingsOf(h_.session()).nestCutPlan(api::Json{{"width", *W}, {"height", *H}, {"gap", *gap}, {"margin", *margin}, {"quantities", q}});
    if (!res) {
        failed(h_, res.error());
        return;
    }
    QStringList usage;
    for (const auto& sh : res->sheets) usage << QString("%1 %").arg(std::lround(sh.usage * 100));
    result_->setText(text("ui.cutNest.result", {{"sheets", QString::number(res->sheets.size())},
                                                {"instances", QString::number(res->instances)},
                                                {"usage", usage.join(", ")}}));
    for (auto& r : rows_) r.edited = false;
    const auto info = api::core(h_.session()).document();
    const doc::Element& el = info.document->active();
    sheet_.clear();
    if (nested_ && !el.sheets().empty()) nested_(el.sheets().front().id());
}

}
