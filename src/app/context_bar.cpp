// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/context_bar.h"
#include "app_widgets/command_registry.h"

#include "app_service/constraint_commands.h"
#include "app_widgets/icons.h"
#include "app_widgets/messages.h"
#include "app_widgets/popup_box.h"
#include "app_widgets/theme.h"

#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QToolButton>

#include <algorithm>
#include <cmath>

namespace construe::app {

std::optional<std::string> curvesSketch(const std::set<PickTarget>& selection) {
    std::optional<std::string> sketch;
    for (const auto& t : selection) {
        const bool ofSketch = t.kind == PickTarget::Kind::SketchEntity || t.kind == PickTarget::Kind::Region;
        if (!ofSketch || t.body.empty() || (sketch && *sketch != t.body)) return std::nullopt;
        sketch = t.body;
    }
    return sketch;
}

ContextSelection viewContextSelection(const std::set<PickTarget>& selection, const std::function<FaceShape(const PickTarget&)>& faceShape) {
    using K = PickTarget::Kind;
    ContextSelection s;
    if (selection.empty()) return s;
    if (curvesSketch(selection)) {
        s.kind = ContextSelection::Kind::Sketch;
        return s;
    }
    size_t planes = 0, body = 0;
    std::optional<FaceShape> single;
    for (const auto& t : selection) {
        const std::optional<FaceShape> shape = t.kind == K::Face ? std::optional<FaceShape>(faceShape(t)) : std::nullopt;
        if (t.kind == K::Plane || shape == FaceShape::Plane) ++planes;
        if (t.kind == K::Face || t.kind == K::Edge) ++body;
        if (selection.size() == 1) single = shape;
    }
    const size_t n = selection.size();
    const bool baseSet = planes == n && n > 1 && n <= api::SEL_MAX_PICKS;
    if (body == n) {
        s.kind = ContextSelection::Kind::BodyItems;
        s.planarFace = single == FaceShape::Plane;
        s.cylinderFace = single == FaceShape::Cylinder;
        s.baseSet = baseSet;
    } else if (planes == n && n == 1) {
        s.kind = ContextSelection::Kind::Plane;
    } else if (baseSet) {
        s.kind = ContextSelection::Kind::Planes;
    }
    return s;
}

std::vector<QString> contextCommands(const ContextSelection& s) {
    std::vector<QString> out;
    switch (s.kind) {
        case ContextSelection::Kind::None: break;
        case ContextSelection::Kind::Plane: out = {"sketch", "normalTo"}; break;
        case ContextSelection::Kind::Planes: out = {"sketch"}; break;
        case ContextSelection::Kind::RefPlane: out = {"sketch", "normalTo", "editFeature", "suppress", "rename", "delete"}; break;
        case ContextSelection::Kind::BodyItems:
            if (s.planarFace) out = {"sketch", "normalTo"};
            else if (s.baseSet) out = {"sketch"};
            if (s.cylinderFace) out.push_back("pmiFit");
            out.insert(out.end(), {"fillet", "chamfer"});
            break;
        case ContextSelection::Kind::Sketch: out = {"extrude", "revolve", "editSketch", "normalTo"}; break;
        case ContextSelection::Kind::Feature: out = {"editFeature", "suppress", "rename", "delete"}; break;
        case ContextSelection::Kind::SketchEntities: {
            const size_t room = size_t(CONTEXT_BAR_MAX_ICONS) - 3;
            for (size_t i = 0; i < s.constraints.size() && i < room; ++i) out.push_back("constraint_" + QString::fromStdString(s.constraints[i]));
            out.insert(out.end(), {"dimension", "construction", "delete"});
            break;
        }
        case ContextSelection::Kind::SketchConstraint: out = {"delete"}; break;
        case ContextSelection::Kind::SketchDimension:
            out = s.weak ? std::vector<QString>{"editValue"} : std::vector<QString>{"delete", "editValue", "toggleDriven"};
            if (s.diametral) out.push_back("toggleDiametral");
            break;
    }
    return out;
}

QString contextCommandLabel(const QString& c) {
    if (c.startsWith("constraint_")) {
        const QString t = c.mid(int(sizeof("constraint_")) - 1);
        for (const auto& cc : sketchConstraintCommands())
            if (cc.type == t) return cc.menuText();
    }
    static const std::map<QString, const char*> ribbon = {{"sketch", "ribbon_sketch"}, {"normalTo", "ribbon_normalTo"},
                                                          {"extrude", "ribbon_extrude"}, {"revolve", "ribbon_revolve"},
                                                          {"dimension", "ribbon_dimension"}, {"construction", "ribbon_construction"},
                                                          {"fillet", "ribbon_fillet"}, {"chamfer", "ribbon_chamfer"}};
    if (const auto r = ribbon.find(c); r != ribbon.end())
        if (const CommandSpec* spec = commandSpec(r->second)) return commandTooltip(*spec);
    const std::map<QString, QString> labels = {
        {"editSketch", txt("ui.common.editSketch")}, {"editFeature", txt("ui.common.edit")},
        {"suppress", txt("ui.contextBar.suppressUnsuppress")}, {"rename", txt("ui.contextBar.renameF2")}, {"delete", txt("ui.contextBar.deleteDel")},
        {"editValue", txt("ui.common.editValue")}, {"toggleDriven", txt("ui.contextBar.referenceDriving")},
        {"toggleDiametral", txt("ui.contextBar.diameterRadiusFromAxisShift")}, {"pmiFit", txt("ui.common.sizeTolerance")}};
    const auto it = labels.find(c);
    return it != labels.end() ? it->second : c;
}

namespace {
void decorate(QToolButton* b, const QString& c) {
    QString iconName = c;
    if (c == "editSketch") iconName = "sketch";
    const QIcon icon = commandIcon(iconName);
    if (!icon.isNull()) {
        b->setIcon(icon);
        b->setIconSize(QSize(CONTEXT_BAR_ICON_PX, CONTEXT_BAR_ICON_PX));
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        return;
    }
    static const std::map<QString, QString> sym = {{"editFeature", "✎"}, {"editValue", "✎"}, {"suppress", "◌"}, {"rename", "Aa"}, {"delete", "🗑"}, {"toggleDriven", "( )"}, {"toggleDiametral", "Ø"}};
    const auto it = sym.find(c);
    b->setText(it != sym.end() ? it->second : c);
}
}

ContextBar::ContextBar(QWidget* parent) : QFrame(parent) {
    setObjectName("contextBar");
    setFrameShape(QFrame::StyledPanel);
    setStyleSheet("QFrame#contextBar { background: palette(base); border: 1px solid palette(mid); }");
    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(2, 2, 2, 2);
    l->setSpacing(1);
    opacity_ = new QGraphicsOpacityEffect(this);
    opacity_->setOpacity(1.0);
    setGraphicsEffect(opacity_);
    hide();
}

void ContextBar::showAt(const std::vector<QString>& commands, QPoint at) {
    commands_ = commands;
    while (QLayoutItem* it = layout()->takeAt(0)) {
        delete it->widget();
        delete it;
    }
    if (commands.empty()) {
        hide();
        return;
    }
    for (const auto& c : commands) {
        auto* b = new QToolButton(this);
        b->setObjectName("ctx_" + c);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        decorate(b, c);
        b->setToolTip(contextCommandLabel(c));
        b->setMinimumSize(CONTEXT_BAR_ICON_PX + 6, CONTEXT_BAR_ICON_PX + 6);
        connect(b, &QToolButton::clicked, this, [this, c] {
            hide();
            emit hovered(QString());
            emit triggered(c);
        });
        b->installEventFilter(this);
        layout()->addWidget(b);
    }
    adjustSize();
    moveInside(this, at + QPoint(CONTEXT_BAR_OFFSET_X_PX, CONTEXT_BAR_OFFSET_Y_PX - height()));
    opacity_->setOpacity(1.0);
    show();
    raise();
}

bool ContextBar::eventFilter(QObject* o, QEvent* e) {
    if (auto* b = qobject_cast<QToolButton*>(o); b && b->objectName().startsWith("ctx_")) {
        if (e->type() == QEvent::Enter) emit hovered(b->objectName().mid(4));
        else if (e->type() == QEvent::Leave || e->type() == QEvent::Hide) emit hovered(QString());
    }
    return QFrame::eventFilter(o, e);
}

void ContextBar::updateFade(QPoint cursor) {
    if (!isVisible()) return;
    const QRect r = geometry();
    const int dx = std::max({r.left() - cursor.x(), 0, cursor.x() - r.right()});
    const int dy = std::max({r.top() - cursor.y(), 0, cursor.y() - r.bottom()});
    const double d = std::hypot(dx, dy);
    if (d >= CONTEXT_BAR_FADE_FAR_PX) {
        hide();
        return;
    }
    const double t = d <= CONTEXT_BAR_FADE_NEAR_PX ? 1.0 : 1.0 - (d - CONTEXT_BAR_FADE_NEAR_PX) / double(CONTEXT_BAR_FADE_FAR_PX - CONTEXT_BAR_FADE_NEAR_PX);
    opacity_->setOpacity(std::clamp(t, 0.0, 1.0));
}

}
