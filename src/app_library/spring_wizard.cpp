// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_library/spring_wizard.h"

#include "api_library/parts.h"
#include "app_widgets/messages.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <optional>

namespace construe::app {

namespace {

std::optional<double> number(const QLineEdit* e) {
    QString t = e->text().trimmed();
    t.replace(',', '.');
    bool ok = false;
    const double v = t.toDouble(&ok);
    return ok ? std::optional<double>(v) : std::nullopt;
}

QString num(const Json& j, const char* key) {
    return j.contains(key) && j[key].is_number() ? formatNumber(j[key].get<double>()) : QString::fromUtf8("—");
}

}

SpringWizard::SpringWizard(api::Session& session, QWidget* parent) : QWidget(parent, Qt::Tool), s_(session) {
    setObjectName("springWizard");
    setWindowTitle(txt("ui.springWizard.title"));
    auto* v = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    kind_ = new QComboBox;
    kind_->setObjectName("springKind");
    for (const char* k : {"compression", "disc", "torsion", "cantilever", "twoSupport", "spiral"})
        kind_->addItem(txt((std::string("ui.elastic.kind.") + k).c_str()), QString(k));
    form->addRow(txt("ui.springWizard.kind"), kind_);
    auto field = [&](const char* name, const char* label) {
        auto* e = new QLineEdit;
        e->setObjectName(name);
        form->addRow(txt(label), e);
        return e;
    };
    F1_ = field("springF1", "ui.springWizard.F1");
    F2_ = field("springF2", "ui.springWizard.F2");
    stroke_ = field("springStroke", "ui.springWizard.stroke");
    maxOuter_ = field("springMaxOuter", "ui.springWizard.maxOuter");
    minInner_ = field("springMinInner", "ui.springWizard.minInner");
    maxFree_ = field("springMaxFree", "ui.springWizard.maxFree");
    length_ = field("springLength", "ui.springWizard.length");
    cycles_ = field("springCycles", "ui.springWizard.cycles");
    cycles_->setText("100000");
    v->addLayout(form);
    select_ = new QPushButton(txt("ui.springWizard.select"));
    select_->setObjectName("springSelect");
    v->addWidget(select_);
    table_ = new QTableWidget(0, 7);
    table_->setObjectName("springVariants");
    table_->setHorizontalHeaderLabels({txt("ui.springWizard.package"), txt("ui.springWizard.row"), "d", "D", "n",
                                       txt("ui.springWizard.free"), txt("ui.springWizard.mass")});
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->horizontalHeader()->setStretchLastSection(true);
    v->addWidget(table_);
    reason_ = new QLabel;
    reason_->setObjectName("springReason");
    reason_->setWordWrap(true);
    v->addWidget(reason_);
    insert_ = new QPushButton(txt("ui.springWizard.insert"));
    insert_->setObjectName("springInsert");
    insert_->setEnabled(false);
    v->addWidget(insert_);
    connect(select_, &QPushButton::clicked, this, [this] { select(); });
    connect(insert_, &QPushButton::clicked, this, [this] { insert(); });
    connect(table_, &QTableWidget::itemSelectionChanged, this, [this] { insert_->setEnabled(!table_->selectedItems().isEmpty()); });
    resize(560, 560);
}

Json SpringWizard::requirement() const {
    Json r = {{"kind", kind_->currentData().toString().toStdString()}};
    const std::pair<const char*, QLineEdit*> fields[] = {{"F1", F1_},          {"F2", F2_},           {"stroke", stroke_},
                                                         {"maxOuter", maxOuter_}, {"minInner", minInner_}, {"maxFree", maxFree_},
                                                         {"length", length_},  {"cycles", cycles_}};
    for (const auto& [name, e] : fields)
        if (auto x = number(e)) r[name] = *x;
    return r;
}

void SpringWizard::select() {
    table_->setRowCount(0);
    reason_->clear();
    variants_ = Json::array();
    auto r = api_library::partsOf(s_).selectSpring(requirement());
    if (!r) {
        emit failed(errorText(r.error()));
        return;
    }
    variants_ = (*r)["variants"];
    for (const auto& v : variants_) {
        const int i = table_->rowCount();
        table_->insertRow(i);
        const Json& p = v["params"];
        const std::string package = v.value("package", std::string());
        table_->setItem(i, 0, new QTableWidgetItem(package.empty() ? txt("ui.springWizard.own") : QString::fromStdString(package)));
        table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(v.value("row", std::string()))));
        table_->setItem(i, 2, new QTableWidgetItem(num(p, p.contains("d") ? "d" : "thickness")));
        table_->setItem(i, 3, new QTableWidgetItem(num(p, p.contains("D") ? "D" : p.contains("De") ? "De" : "width")));
        table_->setItem(i, 4, new QTableWidgetItem(num(p, "n")));
        table_->setItem(i, 5, new QTableWidgetItem(num(v["spring"], "free")));
        table_->setItem(i, 6, new QTableWidgetItem(num(v["spring"], "mass")));
    }
    if (variants_.empty())
        reason_->setText(text("ui.springWizard.none", {{"reason", txt(("ui.springWizard.reason." + (*r)["reason"].get<std::string>()).c_str())}}));
    else table_->selectRow(0);
}

void SpringWizard::insert() {
    const int row = table_->currentRow();
    if (row < 0 || row >= int(variants_.size())) return;
    auto r = api_library::partsOf(s_).insertSpring(variants_[size_t(row)]);
    if (!r) {
        emit failed(errorText(r.error()));
        return;
    }
    emit inserted(*r);
    hide();
}

}
