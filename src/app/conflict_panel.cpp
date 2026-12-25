// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/conflict_panel.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_sketch/sketch.h"
#include "api/core.h"
#include "doc/model.h"
#include "sketch/data.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

ConflictPanel::ConflictPanel(api::Session& session, QWidget* view) : QFrame(view), session_(session) {
    setObjectName("conflictPanel");
    setFrameShape(QFrame::Box);
    setStyleSheet("QFrame#conflictPanel { background: palette(base); }");
    new QVBoxLayout(this);
    hide();
}

void ConflictPanel::openFromIndicator(const std::optional<api::SketchState>& st, const std::string& feature) {
    redundantShown_ = true;
    collapsed_ = false;
    refresh(st, feature);
}

void ConflictPanel::refresh(const std::optional<api::SketchState>& st, const std::string& feature) {
    state_ = st;
    feature_ = feature;
    const bool conflict = st && st->result.status == sketch::SketchStatus::Conflict;
    const bool redundant = st && st->result.status == sketch::SketchStatus::OverConstrainedRedundant;
    if (!redundant) redundantShown_ = false;
    if (!conflict && !(redundant && redundantShown_)) {
        setHovered({});
        hide();
        signature_.clear();
        collapsed_ = false;
        return;
    }
    std::vector<sketch::ConflictGroup> groups;
    if (conflict) groups = st->result.conflicts;
    else if (!st->result.redundantGroups.empty()) groups = st->result.redundantGroups;
    else groups.push_back(sketch::ConflictGroup{st->result.redundant, {}, false});
    std::string sig = feature + (conflict ? "#c" : "#r") + (collapsed_ ? "-" : "+");
    for (const auto& g : groups) {
        sig += "|" + g.suggested + (g.undetermined ? "?" : "");
        for (const auto& id : g.ids) sig += "," + id;
    }
    if (sig == signature_ && isVisible()) return;
    signature_ = sig;
    setHovered({});
    QLayout* l = layout();
    while (QLayoutItem* it = l->takeAt(0)) {
        if (QWidget* wdg = it->widget()) {
            wdg->hide();
            wdg->deleteLater();
        }
        delete it;
    }
    const auto d = api::core(session_).document().document;
    const auto f = d->active().find(feature);
    auto* head = new QWidget;
    auto* hh = new QHBoxLayout(head);
    hh->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(text(conflict ? "ui.sketch.conflict.title" : "ui.sketch.redundant.title",
                                  {{"sketch", QString::fromStdString(f ? f->name() : "")}}));
    title->setObjectName("conflictTitle");
    title->setStyleSheet(QString("font-weight: bold; color: %1;").arg((conflict ? COLOR_SK_CONFLICT : COLOR_WARNING).color.name()));
    title->setWordWrap(true);
    hh->addWidget(title, 1);
    auto* collapse = new QToolButton;
    collapse->setObjectName("conflictCollapse");
    collapse->setArrowType(collapsed_ ? Qt::DownArrow : Qt::UpArrow);
    connect(collapse, &QToolButton::clicked, this, [this] {
        collapsed_ = !collapsed_;
        refresh(state_, feature_);
    });
    hh->addWidget(collapse);
    l->addWidget(head);
    bool anySuggested = false;
    for (const auto& g : collapsed_ ? std::vector<sketch::ConflictGroup>{} : groups) {
        std::vector<std::string> ids = g.ids;
        if (!g.suggested.empty()) {
            anySuggested = true;
            std::stable_partition(ids.begin(), ids.end(), [&](const std::string& x) { return x == g.suggested; });
        }
        for (const auto& id : ids) {
            auto* row = new QWidget;
            row->setObjectName("conflictRow_" + QString::fromStdString(id));
            row->setProperty("constraintId", QString::fromStdString(id));
            row->installEventFilter(this);
            auto* h = new QHBoxLayout(row);
            h->setContentsMargins(0, 0, 0, 0);
            QString t = app::objectName(d.get(), id);
            if (id == g.suggested) t += " — " + text("ui.sketch.suggested");
            h->addWidget(new QLabel(t), 1);
            auto* del = new QToolButton;
            del->setText(QString::fromUtf8("🗑"));
            del->setObjectName("conflictDelete_" + QString::fromStdString(id));
            connect(del, &QToolButton::clicked, this, [this, id] {
                auto r = api_sketch::of(session_).sketchDelete({id});
                if (!r) emit commandFailed(r.error());
            });
            h->addWidget(del);
            l->addWidget(row);
        }
        if (g.undetermined) l->addWidget(new QLabel(text("ui.sketch.undetermined")));
    }
    auto* delSuggested = new QPushButton(text("action.deleteSuggested"));
    delSuggested->setObjectName("deleteSuggested");
    delSuggested->setEnabled(anySuggested);
    connect(delSuggested, &QPushButton::clicked, this, [this] {
        if (!state_) return;
        const auto& res = state_->result;
        const bool conflict = res.status == sketch::SketchStatus::Conflict;
        if (!conflict && res.status != sketch::SketchStatus::OverConstrainedRedundant) return;
        const auto doc = api::core(session_).document().document;
        const auto f = doc->active().find(feature_);
        const sketch::SketchData* sk = f ? f->sketchData() : nullptr;
        std::vector<std::string> ids;
        for (const auto& g : conflict ? res.conflicts : res.redundantGroups)
            if (!g.suggested.empty() && std::find(ids.begin(), ids.end(), g.suggested) == ids.end() &&
                !(sk && sk->groupOfMember(g.suggested)))
                ids.push_back(g.suggested);
        if (ids.empty()) return;
        api::core(session_).beginGroup("undo.group.deleteSuggested");
        auto r = api_sketch::of(session_).sketchDelete(ids);
        api::core(session_).endGroup();
        if (!r) emit commandFailed(r.error());
    });
    auto* undoLast = new QPushButton(text("action.undoLast"));
    undoLast->setObjectName("undoLast");
    connect(undoLast, &QPushButton::clicked, this, &ConflictPanel::undoRequested);
    l->addWidget(delSuggested);
    l->addWidget(undoLast);
    delSuggested->setVisible(!collapsed_);
    undoLast->setVisible(!collapsed_);
    for (int i = 0; i < l->count(); ++i)
        if (QWidget* wdg = l->itemAt(i)->widget(); wdg && wdg->isHidden() && !wdg->testAttribute(Qt::WA_WState_ExplicitShowHide))
            wdg->show();
    setFixedWidth(CONFLICT_PANEL_W_PX);
    adjustSize();
    move(CONFIRM_CORNER_MARGIN_PX, CONFIRM_CORNER_MARGIN_PX);
    show();
    raise();
}

bool ConflictPanel::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::Enter) setHovered(watched->property("constraintId").toString().toStdString());
    else if (event->type() == QEvent::Leave && hovered_ == watched->property("constraintId").toString().toStdString()) setHovered({});
    return QFrame::eventFilter(watched, event);
}

void ConflictPanel::setHovered(const std::string& id) {
    if (id == hovered_) return;
    hovered_ = id;
    emit constraintHovered(id);
}

}
