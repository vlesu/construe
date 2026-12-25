// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/fcstd_report.h"

#include "app_widgets/messages.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QVBoxLayout>

namespace construe::app {

namespace {

const exchange::ReportKind KINDS[] = {exchange::ReportKind::Transferred, exchange::ReportKind::Approximate, exchange::ReportKind::BaseBody,
                                   exchange::ReportKind::Skipped};

const char* groupKey(exchange::ReportKind k) {
    switch (k) {
        case exchange::ReportKind::Transferred: return "ui.fcstdReport.transferred";
        case exchange::ReportKind::Approximate: return "ui.fcstdReport.approximate";
        case exchange::ReportKind::BaseBody: return "ui.fcstdReport.baseBody";
        case exchange::ReportKind::Skipped: return "ui.fcstdReport.skipped";
        default: return "ui.fcstdReport.skipped";
    }
}

QString reasons(const exchange::ReportEntry& e) {
    QStringList out;
    for (const auto& r : e.reasons) out << fcstdReasonText(r);
    return out.join("; ");
}

QString line(const exchange::ReportEntry& e) {
    QString s = QString::fromStdString(e.label.empty() ? e.object : e.label) + " (" + QString::fromStdString(e.type) + ")";
    if (!e.reasons.empty()) s += " — " + reasons(e);
    return s;
}

}

QString fcstdReasonText(const std::string& reason) {
    const size_t c = reason.find(':');
    const std::string code = c == std::string::npos ? reason : reason.substr(0, c);
    const std::string detail = c == std::string::npos ? std::string() : reason.substr(c + 1);
    const std::string key = "ui.fcstdReport.reason." + code;
    const QString t = text(key, {{"detail", QString::fromStdString(detail)}});
    return t == QString::fromStdString(key) ? QString::fromStdString(reason) : t;
}

QString fcstdGroupTitle(exchange::ReportKind kind, int count) { return text(groupKey(kind), {{"count", QString::number(count)}}); }

QString fcstdReportText(const QString& title, const std::vector<exchange::ReportEntry>& entries) {
    QString out = title + "\n";
    for (auto k : KINDS) {
        int n = 0;
        for (const auto& e : entries) n += e.kind == k;
        if (n == 0) continue;
        out += "\n" + fcstdGroupTitle(k, n) + "\n";
        for (const auto& e : entries)
            if (e.kind == k) out += "  " + line(e) + "\n";
    }
    return out;
}

FcstdReportWindow::FcstdReportWindow(QWidget* parent) : QWidget(parent, Qt::Window) {
    setObjectName("fcstdReport");
    resize(720, 520);
    auto* col = new QVBoxLayout(this);
    header_ = new QLabel;
    header_->setObjectName("fcstdReportHeader");
    header_->setWordWrap(true);
    col->addWidget(header_);
    tree_ = new QTreeWidget;
    tree_->setObjectName("fcstdReportTree");
    tree_->setColumnCount(2);
    tree_->setHeaderLabels({text("ui.fcstdReport.object"), text("ui.fcstdReport.reasons")});
    tree_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    col->addWidget(tree_, 1);
    auto* row = new QHBoxLayout;
    row->addStretch(1);
    copy_ = new QPushButton(text("ui.fcstdReport.copy"));
    copy_->setObjectName("fcstdReportCopy");
    close_ = new QPushButton(text("ui.fcstdReport.close"));
    close_->setObjectName("fcstdReportClose");
    row->addWidget(copy_);
    row->addWidget(close_);
    col->addLayout(row);
    connect(copy_, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(text_); });
    connect(close_, &QPushButton::clicked, this, &QWidget::close);
}

void FcstdReportWindow::open(const QString& title, const std::vector<exchange::ReportEntry>& entries) {
    setWindowTitle(title);
    header_->setText(title);
    text_ = fcstdReportText(title, entries);
    tree_->clear();
    for (auto k : KINDS) {
        int n = 0;
        for (const auto& e : entries) n += e.kind == k;
        if (n == 0) continue;
        auto* g = new QTreeWidgetItem(tree_, {fcstdGroupTitle(k, n)});
        g->setData(0, Qt::UserRole, QString(exchange::reportKindName(k)));
        for (const auto& e : entries) {
            if (e.kind != k) continue;
            auto* it = new QTreeWidgetItem(g, {QString::fromStdString(e.label.empty() ? e.object : e.label) + " (" +
                                                   QString::fromStdString(e.type) + ")",
                                               reasons(e)});
            it->setData(0, Qt::UserRole, QString::fromStdString(e.object));
            it->setToolTip(1, reasons(e));
        }
        g->setExpanded(k != exchange::ReportKind::Transferred);
    }
    show();
    raise();
    activateWindow();
}

}
