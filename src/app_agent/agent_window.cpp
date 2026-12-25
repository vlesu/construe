// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_agent/agent_window.h"

#include "api/core.h"
#include "api_net/queries.h"
#include "app_view/view.h"

#include <QFileInfo>
#include <QTimer>
#include <QWidget>

namespace construe::app {

HumanLog::Target agentTarget(int kind, const std::string& body, const std::string& name) { return {agentKindName(kind), body, name}; }

namespace {

HumanLog::Target targetOf(const PickTarget& t) { return agentTarget(int(t.kind), t.body, t.name); }

std::array<double, 3> arr(const QVector3D& v) { return {double(v.x()), double(v.y()), double(v.z())}; }

}

WindowAgentDocument::WindowAgentDocument(QWidget* window, View* view, std::function<api::Session&()> session)
    : QObject(window), window_(window), view_(view), session_(std::move(session)), id_(nextAgentDocumentId()) {
    settle_ = new QTimer(this);
    settle_->setSingleShot(true);
    settle_->setInterval(HUMAN_CAMERA_SETTLE_MS);
    connect(settle_, &QTimer::timeout, this, &WindowAgentDocument::cameraSettled);
    connect(view_, &View::clicked, this, &WindowAgentDocument::clicked);
    connect(view_, &View::selectionChanged, this, &WindowAgentDocument::selectionChanged);
    connect(view_, &View::cameraChanged, settle_, qOverload<>(&QTimer::start));
    AgentAccess::shared().add(this);
}

WindowAgentDocument::~WindowAgentDocument() { AgentAccess::shared().remove(this); }

void WindowAgentDocument::agentClose() {
    AgentAccess::shared().remove(this);
    if (onClose) onClose();
    else window_->close();
}

void WindowAgentDocument::newDocument() {
    ++generation_;
    log_ = HumanLog();
}

Json WindowAgentDocument::agentHumanLog(std::optional<double> seconds, size_t limit) const {
    return log_.query(api_net::nowMs(), seconds, limit);
}

std::string WindowAgentDocument::agentTitle() const {
    const auto path = api::core(session_()).path();
    return path ? QFileInfo(QString::fromStdString(*path)).fileName().toStdString() : std::string("untitled");
}

Json WindowAgentDocument::agentSelection() const {
    Json out = Json::array();
    for (const auto& t : view_->selectionOrder()) {
        const auto a = targetOf(t);
        out.push_back({{"kind", a.kind}, {"body", a.body}, {"name", a.name}});
    }
    return out;
}

void WindowAgentDocument::clicked(const QPoint& pos, Qt::MouseButton button) {
    const PickTarget t = view_->pickAt(pos);
    std::optional<std::array<double, 3>> point;
    if (const auto p = view_->pointUnder(pos)) point = arr(*p);
    log_.click(api_net::nowMs(), targetOf(t), point, button == Qt::RightButton ? "right" : button == Qt::MiddleButton ? "middle" : "left");
}

void WindowAgentDocument::selectionChanged() {
    std::vector<HumanLog::Target> items;
    for (const auto& t : view_->selectionOrder()) items.push_back(targetOf(t));
    log_.selection(api_net::nowMs(), items);
}

void WindowAgentDocument::cameraSettled() {
    const Camera& c = view_->camera();
    log_.camera(api_net::nowMs(), arr(c.direction), arr(c.up), arr(c.center), c.scale, c.perspective);
}

}
