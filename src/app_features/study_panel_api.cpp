// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/study_panel_api.h"
#include "app_features/study_panel.h"

#include "api_analysis/analysis.h"
#include "app_widgets/messages.h"

namespace construe::app_features {

StudyPanel::~StudyPanel() = default;

StudyPanel* createStudyPanel(app::PanelModel& model, app::View* view) { return new app::StudyPanelImpl(model, view); }

}

namespace construe::app {

std::pair<QString, QString> studyStateMark(api::Session& s, const std::string& id) {
    auto st = api_analysis::of(s).studyState(id);
    if (!st) return {QString(), QString()};
    const std::string state = (*st)["state"].get<std::string>();
    if (st->value("suppressed", false)) return {QString(), txt("ui.study.state.suppressed")};
    QString tip = txt(("ui.study.state." + state).c_str());
    if (state == "error" && st->contains("error")) {
        const Json& e = (*st)["error"];
        Error err(e.value("code", std::string("INTERNAL")));
        if (e.contains("params") && e["params"].is_object())
            for (const auto& [k, v] : e["params"].items())
                if (v.is_string()) err.with(k, v.get<std::string>());
                else if (v.is_number()) err.with(k, v.get<double>());
        tip = errorText(err);
    }
    const char* mark = state == "ready" ? "✓" : state == "running" ? "⟳" : state == "outdated" ? "!" : state == "error" ? "ⓧ" : "○";
    return {QString::fromUtf8(mark), tip};
}

}
