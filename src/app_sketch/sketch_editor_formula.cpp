// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/sketch_editor.h"
#include "api_sketch/sketch.h"
#include "api/core.h"

#include "app_widgets/command_menu.h"
#include "app_sketch/formula_curve_dialog.h"
#include "app_widgets/messages.h"
#include "sketch/data.h"

#include <QMenu>
#include <QWidget>

namespace construe::app {

namespace {
Json formulaJson(const sketch::FormulaDef& f) {
    Json j = Json::object();
    if (!f.curve.empty()) return Json{{"curve", f.curve}};
    j["param"] = f.param;
    j["from"] = f.from, j["to"] = f.to, j["x"] = f.x, j["y"] = f.y;
    if (f.tolerance) j["tolerance"] = *f.tolerance;
    return j;
}
}

QString SketchEditor::formulaCheck(const Json& formula) const {
    auto r = api_sketch::of(session_).sketchFormulaCheck(formula);
    if (r) return {};
    const auto d = api::core(session_).document().document;
    return errorText(r.error(), d.get());
}

void SketchEditor::startFormulaCurve() {
    if (!formulaDialog_) formulaDialog_ = new FormulaCurveDialog(view_.window());
    setTool(Tool::Select);
    formulaDialog_->openWith(Json::object(), [this](const Json& f) { return formulaCheck(f); },
                         [this](const Json& f) {
                             const Json items = Json::array(
                                 {Json{{"id", "t1"}, {"type", "point"}, {"x", 0.0}, {"y", 0.0}},
                                  Json{{"id", "t2"}, {"type", "point"}, {"x", 0.0}, {"y", 0.0}},
                                  Json{{"id", "t3"}, {"type", "bspline"}, {"poles", Json::array({"t1", "t2"})}, {"degree", 1},
                                            {"knots", Json::array({0.0, 1.0})}, {"mults", Json::array({2, 2})},
                                            {"formula", f}}});
                             if (auto r = api_sketch::of(session_).sketchAdd(items); !r) emit commandFailed(r.error());
                             refresh();
                         });
}

void SketchEditor::editFormulaCurve(const std::string& id) {
    const auto* e = data() ? data()->findEntity(id) : nullptr;
    if (!e || !sketch::isFormulaCurve(*e) || !e->formula->curve.empty()) return;
    if (!formulaDialog_) formulaDialog_ = new FormulaCurveDialog(view_.window());
    formulaDialog_->openWith(formulaJson(*e->formula), [this](const Json& f) { return formulaCheck(f); },
                         [this, id](const Json& f) {
                             if (auto r = api_sketch::of(session_).sketchSetFormula(id, f); !r) emit commandFailed(r.error());
                             refresh();
                         });
}

void SketchEditor::formulaToSpline(const std::string& id) {
    if (auto r = api_sketch::of(session_).sketchToSpline({id}); !r) emit commandFailed(r.error());
    refresh();
}

void SketchEditor::formulaCurveMenu(const std::string& id, const QPoint& globalPos) {
    selection_ = {id};
    view_.update();
    const auto* e = data() ? data()->findEntity(id) : nullptr;
    QMenu menu(&view_);
    menu.setObjectName("formulaCurveMenu");
    if (e && e->formula && e->formula->curve.empty()) addCommandItem(menu, "formulaEdit", [this, id] { editFormulaCurve(id); });
    addCommandItem(menu, "formulaToSpline", [this, id] { formulaToSpline(id); });
    menu.addSeparator();
    addCommandItem(menu, "sketchDelete", [this] { deleteSelection(); });
    menu.exec(globalPos);
}

}
