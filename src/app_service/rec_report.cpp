// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/rec_report.h"

#include "app_widgets/messages.h"
#include "api_reconstruct/reconstruct_types.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

namespace {

QString keyText(const std::string& key, const QString& fallback, const std::map<std::string, QString>& subst = {}) {
    const QString t = text(key, subst);
    return t == QString::fromStdString(key) ? fallback : t;
}

QString mm(double v) { return QString::number(v, 'g', 3); }

void partRows(std::vector<RecReportRow>& out, const api::ReconstructReport& r, int depth, const std::string& part,
              const std::function<QString(const std::string&, const std::string&)>& featureName) {
    if (r.level == "importOnly")
        out.push_back({depth, text("ui.recReport.reason", {{"reason", recImportOnlyReason(r)}}), {}, "reason", part, {}});
    std::vector<std::pair<std::string, std::string>> feats;
    for (const auto& f : r.features)
        if (f.second != "import") feats.push_back(f);
    if (!feats.empty()) {
        out.push_back({depth, text("ui.recReport.features", {{"count", QString::number(feats.size())}}), {}, "features", part, {}});
        for (const auto& [id, type] : feats) {
            QString name = featureName ? featureName(part, id) : QString();
            if (name.isEmpty()) name = QString::fromStdString(type);
            out.push_back({depth + 1, name, {}, "feature", part, {}});
        }
    }
    if (r.level == "full" || r.notes.empty()) return;
    out.push_back({depth, text("ui.recReport.notes", {{"count", QString::number(r.notes.size())}}), {}, "notes", part, {}});
    for (size_t i = 0; i < r.notes.size(); ++i) {
        RecReportRow row{depth + 1, recNoteText(r.notes[i].first), QString::fromStdString(r.notes[i].second), "note", part, {}};
        if (i < r.noteFaces.size()) row.faces = r.noteFaces[i];
        out.push_back(std::move(row));
    }
}

}

QString recNoteText(const std::string& kind) { return keyText("ui.recReport.note." + kind, QString::fromStdString(kind)); }

QString recLevelText(const std::string& level) { return keyText("ui.recReport.level." + level, QString::fromStdString(level)); }

QString recImportOnlyReason(const api::ReconstructReport& r) {
    if (r.heal && !r.heal->healed) return text("ui.recReport.reason.heal");
    const bool limit = std::any_of(r.notes.begin(), r.notes.end(), [](const auto& n) { return n.first == "limit"; });
    return text(limit ? "ui.recReport.reason.limit" : "ui.recReport.reason.nothing");
}

std::vector<RecReportRow> recReportRows(const api::ReconstructReport& r,
                                        const std::function<QString(const std::string&, const std::string&)>& featureName,
                                        const std::function<QString(const std::string&)>& elementName) {
    std::vector<RecReportRow> out;
    out.push_back({0, recLevelText(r.level), {}, "header", {}, {}});
    if (r.heal)
        out.push_back({0,
                       r.heal->healed ? text("ui.recReport.healed", {{"before", mm(r.heal->toleranceBefore)}, {"after", mm(r.heal->toleranceAfter)}})
                                      : text("ui.recReport.healFailed", {{"tol", mm(r.heal->toleranceBefore)}}),
                       {}, "heal", {}, {}});
    if (r.assembly.empty() && r.parts.size() <= 1) {
        partRows(out, r, 0, r.element, featureName);
        return out;
    }
    for (const auto& p : r.parts) {
        QString name = elementName ? elementName(p.element) : QString();
        if (name.isEmpty()) name = QString::fromStdString(p.element);
        QString line = text("ui.recReport.part", {{"name", name}, {"level", keyText("ui.recReport.levelShort." + p.level, QString::fromStdString(p.level))}});
        if (p.instances > 1) line += " " + text("ui.recReport.instances", {{"count", QString::number(p.instances)}});
        out.push_back({0, line, {}, "part", p.element, {}});
        partRows(out, p, 1, p.element, featureName);
    }
    return out;
}

QString recReportText(const QString& title, const std::vector<RecReportRow>& rows) {
    QString out = title + "\n";
    for (const auto& row : rows) {
        out += "\n" + QString(row.depth * 2, ' ') + row.text;
        if (!row.tip.isEmpty()) out += " (" + row.tip + ")";
    }
    return out + "\n";
}

RecReportWindow::RecReportWindow(QWidget* parent) : QWidget(parent, Qt::Window) {
    setObjectName("recReport");
    resize(640, 480);
    auto* col = new QVBoxLayout(this);
    header_ = new QLabel;
    header_->setObjectName("recReportHeader");
    header_->setWordWrap(true);
    col->addWidget(header_);
    tree_ = new QTreeWidget;
    tree_->setObjectName("recReportTree");
    tree_->setColumnCount(1);
    tree_->setHeaderHidden(true);
    col->addWidget(tree_, 1);
    auto* hint = new QLabel(text("ui.recReport.hint"));
    hint->setObjectName("recReportHint");
    hint->setWordWrap(true);
    col->addWidget(hint);
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    copy_ = new QPushButton(text("ui.recReport.copy"));
    copy_->setObjectName("recReportCopy");
    close_ = new QPushButton(text("ui.recReport.close"));
    close_->setObjectName("recReportClose");
    row->addWidget(copy_);
    row->addWidget(close_);
    col->addLayout(row);
    connect(copy_, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(text_); });
    connect(close_, &QPushButton::clicked, this, &QWidget::close);
    connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it, int) {
        const int i = it ? it->data(0, Qt::UserRole).toInt() : -1;
        if (i < 0 || i >= int(rows_.size())) return;
        const auto& r = rows_[size_t(i)];
        if (r.role == "part") emit partRequested(QString::fromStdString(r.part));
        else if (r.role == "note" && !r.faces.empty()) emit facesRequested(QString::fromStdString(r.part), r.faces);
    });
}

void RecReportWindow::open(const QString& title, const std::vector<RecReportRow>& rows) {
    setWindowTitle(title);
    header_->setText(title);
    rows_ = rows;
    text_ = recReportText(title, rows);
    tree_->clear();
    std::vector<QTreeWidgetItem*> parents;
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& r = rows[i];
        auto* it = r.depth == 0 || parents.size() < size_t(r.depth) ? new QTreeWidgetItem(tree_) : new QTreeWidgetItem(parents[size_t(r.depth - 1)]);
        it->setText(0, r.text);
        it->setData(0, Qt::UserRole, int(i));
        QString tip = r.tip;
        if (r.role == "note" && !r.faces.empty()) tip += (tip.isEmpty() ? QString() : "\n") + text("ui.recReport.noteFaces", {{"count", QString::number(r.faces.size())}});
        if (!tip.isEmpty()) it->setToolTip(0, tip);
        parents.resize(size_t(r.depth));
        parents.push_back(it);
    }
    tree_->expandAll();
    show();
    raise();
    activateWindow();
}

}
