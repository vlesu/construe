// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_library/library_api.h"
#include "app_library/solutions_api.h"

#include "app_library/library_panel.h"
#include "app_library/solution_recorder.h"
#include "app_library/solution_wizard.h"

namespace construe::app_library {

LibraryPanel::~LibraryPanel() = default;
LibrarySavePanel::~LibrarySavePanel() = default;
SolutionWizard::~SolutionWizard() = default;
SolutionRecorder::~SolutionRecorder() = default;

LibraryPanel* createLibraryPanel(api::Session& session, QWidget* parent) { return new app::LibraryPanel(session, parent); }
LibrarySavePanel* createLibrarySavePanel(api::Session& session, QWidget* parent) {
    return new app::LibrarySavePanel(session, parent);
}
SolutionWizard* createSolutionWizard(api::Session& session, QWidget* parent) { return new app::SolutionWizard(session, parent); }
bool hasAttachments(const LibraryPanel& panel) { return static_cast<const app::LibraryPanel&>(panel).hasAttachments(); }

const std::vector<std::array<double, 3>>& points(const SolutionWizard& wizard) {
    return static_cast<const app::SolutionWizard&>(wizard).points();
}
const std::string& pointsSketch(const SolutionWizard& wizard) { return static_cast<const app::SolutionWizard&>(wizard).pointsSketch(); }
const std::vector<Json>& positions(const SolutionWizard& wizard) { return static_cast<const app::SolutionWizard&>(wizard).positions(); }
bool axisPlaceCurrent(const SolutionWizard& wizard) { return static_cast<const app::SolutionWizard&>(wizard).axisPlaceCurrent(); }
app_features::SlotTree* places(const SolutionWizard& wizard) { return static_cast<const app::SolutionWizard&>(wizard).places(); }

SolutionRecorder* createSolutionRecorder(api::Session& session, QWidget* parent) {
    return new app::SolutionRecorder(session, parent);
}

}
