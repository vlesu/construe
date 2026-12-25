// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/shell_test.h"

#include "app/app_model.h"
#include "app/command_search.h"
#include "app/conflict_panel.h"
#include "app/context_bar.h"
#include "app/long_operation.h"
#include "app/main_window.h"
#include "app/part_tool.h"
#include "app/toast_host.h"

namespace construe::app_shell {

namespace {
app::MainWindowAccess* access(QMainWindow& w) { return dynamic_cast<app::MainWindowAccess*>(&w); }
}

api::Session* sessionOf(QMainWindow& w) {
    auto* a = access(w);
    return a ? &a->model().session() : nullptr;
}
api::PartResultPtr shownResult(QMainWindow& w) {
    auto* a = access(w);
    return a ? a->model().result() : nullptr;
}
std::shared_ptr<const doc::Document> shownDocument(QMainWindow& w) {
    auto* a = access(w);
    return a ? a->model().doc() : nullptr;
}
bool regenPending(QMainWindow& w) {
    auto* a = access(w);
    return a && a->model().regenPending();
}
void setResultDelayForTest(QMainWindow& w, int ms) {
    if (auto* a = access(w)) a->model().setResultDelayForTest(ms);
}
void setResultHoldForTest(QMainWindow& w, bool on) {
    if (auto* a = access(w)) a->model().setResultHoldForTest(on);
}
QWidget* contextBarWidget(QMainWindow& w) {
    auto* a = access(w);
    return a ? a->contextBar() : nullptr;
}
QWidget* conflictPanelWidget(QMainWindow& w) {
    auto* a = access(w);
    return a ? a->conflictPanel() : nullptr;
}
void clearToasts(QMainWindow& w) {
    if (auto* a = access(w); a && a->toastHost()) a->toastHost()->clear();
}
QLineEdit* commandSearchField(QMainWindow& w) {
    auto* a = access(w);
    return a && a->commandSearch() ? a->commandSearch()->field() : nullptr;
}
QListWidget* commandSearchList(QMainWindow& w) {
    auto* a = access(w);
    return a && a->commandSearch() ? a->commandSearch()->list() : nullptr;
}
QStringList commandSearchShownObjects(QMainWindow& w) {
    auto* a = access(w);
    return a && a->commandSearch() ? a->commandSearch()->shownObjects() : QStringList();
}
std::vector<ShownFeatureDim> shownFeatureDims(QMainWindow& w) {
    std::vector<ShownFeatureDim> out;
    auto* a = access(w);
    if (!a || !a->partTool()) return out;
    for (const auto& d : a->partTool()->featureDims()) out.push_back({d.dim, d.screen});
    return out;
}
std::optional<app::FeatureDimPlacement> featureDimPlacement(QMainWindow& w, const std::string& feature,
                                                            const std::string& param) {
    auto* a = access(w);
    return a && a->partTool() ? a->partTool()->featureDimPlacement(feature, param) : std::nullopt;
}
QMainWindow* createTestMainWindow() { return new app::MainWindow(true); }
void releaseLongOperationForTest() { app::LongOperation::releaseForTest(); }

}
