// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/elastic_table_api.h"

#include "api_assembly/assembly_state.h"
#include "app_widgets/messages.h"
#include "doc/model.h"
#include "regen/elastic_part.h"
#include "regen/part_model.h"

#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <cmath>

namespace construe::app_assembly {

namespace {

using app::text;
using app::txt;

std::string refInstance(const std::string& ref) { return ref.substr(0, ref.find('/')); }

QString num(const Json& j, const char* key) {
    return j.contains(key) && j[key].is_number() ? app::formatNumber(j[key].get<double>()) : QString::fromUtf8("—");
}

QString messageText(const Json& m) {
    std::map<std::string, QString> sub;
    if (m.contains("params"))
        for (auto it = m["params"].begin(); it != m["params"].end(); ++it)
            sub[it.key()] = it.value().is_number() ? app::formatNumber(it.value().get<double>())
                                                   : QString::fromStdString(it.value().is_string() ? it.value().get<std::string>() : it.value().dump());
    return text("error." + m.value("code", std::string()), sub);
}

class Table final : public QWidget, public ElasticTable {
    Q_OBJECT
public:
    Table(api::Session& s, QWidget* parent) : QWidget(parent, Qt::Tool), s_(s) {
        setObjectName("elasticTable");
        setWindowTitle(txt("ui.elasticTable.title"));
        auto* v = new QVBoxLayout(this);
        table_ = new QTableWidget(0, 6);
        table_->setObjectName("elasticTableRows");
        table_->setHorizontalHeaderLabels({txt("ui.elasticTable.instance"), txt("ui.elasticTable.kind"), txt("ui.elasticTable.value"),
                                           txt("ui.elasticTable.force"), txt("ui.elasticTable.margin"), txt("ui.elasticTable.message")});
        table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table_->setSelectionBehavior(QAbstractItemView::SelectRows);
        table_->horizontalHeader()->setStretchLastSection(true);
        v->addWidget(table_);
        empty_ = new QLabel(txt("ui.elasticTable.empty"));
        empty_->setObjectName("elasticTableEmpty");
        v->addWidget(empty_);
        connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            if (auto* it = table_->item(row, 0)) emit selectPath(it->data(Qt::UserRole).toString());
        });
        resize(640, 260);
    }
    QWidget* widget() override { return this; }
    void refresh() override {
        table_->setRowCount(0);
        auto rows = api_assembly::of(s_).elasticElements();
        if (!rows) return;
        for (const auto& r : *rows) {
            const int i = table_->rowCount();
            table_->insertRow(i);
            auto* name = new QTableWidgetItem(QString::fromStdString(r.value("name", std::string())));
            name->setData(Qt::UserRole, QString::fromStdString(r.value("path", std::string())));
            table_->setItem(i, 0, name);
            table_->setItem(i, 1, new QTableWidgetItem(txt(("ui.elastic.kind." + r.value("kind", std::string())).c_str())));
            table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(r.value("state", std::string())) + " = " + num(r, "value")));
            table_->setItem(i, 3, new QTableWidgetItem(num(r, "force")));
            table_->setItem(i, 4, new QTableWidgetItem(num(r, "margin")));
            QStringList ms;
            for (const auto& m : r.value("messages", Json::array())) ms << messageText(m);
            table_->setItem(i, 5, new QTableWidgetItem(ms.join("; ")));
        }
        empty_->setVisible(table_->rowCount() == 0);
    }
    QMetaObject::Connection onSelect(QObject* receiver, std::function<void(const QString&)> slot) override {
        return connect(this, &Table::selectPath, receiver, std::move(slot));
    }

signals:
    void selectPath(const QString& path);

private:
    api::Session& s_;
    QTableWidget* table_ = nullptr;
    QLabel* empty_ = nullptr;
};

}

ElasticTable::~ElasticTable() = default;

ElasticTable* createElasticTable(api::Session& session, QWidget* parent) { return new Table(session, parent); }

std::map<std::string, double> flexStretch(const doc::Element& asmEl, const regen::AssemblyState& a,
                                          const std::map<std::string, regen::Motion3>& moved) {
    std::map<std::string, double> out;
    auto shift = [&](const std::string& id) -> Vec3 {
        const auto* e = a.find(id);
        const auto m = moved.find(id);
        if (!e || m == moved.end()) return Vec3::Zero();
        return m->second.t - e->world.t;
    };
    for (const auto& in : asmEl.instances()) {
        if (!in.flex() || !in.flex()->is_object() || !in.flex()->contains("measure")) continue;
        const Json& m = (*in.flex())["measure"];
        if (m.value("kind", std::string("distance")) != "distance") continue;
        const auto* e = a.find(in.id());
        if (!e || !e->state || !e->state->elastic || !e->state->elastic->value) continue;
        const double value = *e->state->elastic->value;
        if (!(value > 0)) continue;
        const Vec3 axis = e->world.R * Vec3::UnitY();
        const double next = value + (shift(refInstance(m.value("b", std::string()))) - shift(refInstance(m.value("a", std::string())))).dot(axis);
        const double k = next / value;
        if (k > 0 && std::abs(k - 1) > 1e-9) out[in.id()] = k;
    }
    return out;
}

}

#include "elastic_table.moc"
