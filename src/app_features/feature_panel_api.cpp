// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel_api.h"
#include "app_features/feature_panel.h"
#include "app_features/adapters.h"

#include <memory>
#include <utility>

namespace construe::app_features {

namespace {

class ExtrudePanelAdapter final : public detail::ExtrudePanelFwd<ExtrudePanel, app::ExtrudePanel> {
public:
    using detail::ExtrudePanelFwd<ExtrudePanel, app::ExtrudePanel>::ExtrudePanelFwd;
};

class RevolvePanelAdapter final : public detail::RevolvePanelFwd<RevolvePanel, app::RevolvePanel> {
public:
    using detail::RevolvePanelFwd<RevolvePanel, app::RevolvePanel>::RevolvePanelFwd;
};

class CoilPanelAdapter final : public detail::CoilPanelFwd<CoilPanel, app::CoilPanel> {
public:
    using detail::CoilPanelFwd<CoilPanel, app::CoilPanel>::CoilPanelFwd;
};

class EdgePanelAdapter final : public detail::EdgePanelFwd<EdgePanel, app::EdgePanel> {
public:
    using detail::EdgePanelFwd<EdgePanel, app::EdgePanel>::EdgePanelFwd;
};

class RefGeomPanelAdapter final : public detail::RefGeomPanelFwd<RefGeomPanel, app::RefGeomPanel> {
public:
    using detail::RefGeomPanelFwd<RefGeomPanel, app::RefGeomPanel>::RefGeomPanelFwd;
};

class CsysPanelAdapter final : public detail::CsysPanelFwd<CsysPanel, app::CsysPanel> {
public:
    using detail::CsysPanelFwd<CsysPanel, app::CsysPanel>::CsysPanelFwd;
};

class MoldPanelAdapter final : public detail::FeaturePanelFwd<MoldPanel, app::MoldPanel> {
public:
    using detail::FeaturePanelFwd<MoldPanel, app::MoldPanel>::FeaturePanelFwd;
};

class PointPanelAdapter final : public detail::PointPanelFwd<PointPanel, app::PointPanel> {
public:
    using detail::PointPanelFwd<PointPanel, app::PointPanel>::PointPanelFwd;
};

class ParamPanelAdapter final : public detail::ParamPanelFwd<ParamPanel, app::ParamPanel> {
public:
    using detail::ParamPanelFwd<ParamPanel, app::ParamPanel>::ParamPanelFwd;
};

class SweepPanelAdapter final : public detail::SweepPanelFwd<SweepPanel, app::SweepPanel> {
public:
    using detail::SweepPanelFwd<SweepPanel, app::SweepPanel>::SweepPanelFwd;
};

class ThreadPanelAdapter final : public detail::ThreadPanelFwd<ThreadPanel, app::ThreadPanel> {
public:
    using detail::ThreadPanelFwd<ThreadPanel, app::ThreadPanel>::ThreadPanelFwd;
};

class RibPanelAdapter final : public detail::RibPanelFwd<RibPanel, app::RibPanel> {
public:
    using detail::RibPanelFwd<RibPanel, app::RibPanel>::RibPanelFwd;
};

class TabSlotPanelAdapter final : public detail::TabSlotPanelFwd<TabSlotPanel, app::TabSlotPanel> {
public:
    using detail::TabSlotPanelFwd<TabSlotPanel, app::TabSlotPanel>::TabSlotPanelFwd;
};

class GearPanelAdapter final : public detail::GearPanelFwd<GearPanel, app::GearPanel> {
public:
    using detail::GearPanelFwd<GearPanel, app::GearPanel>::GearPanelFwd;
};

class HolePanelAdapter final : public detail::HolePanelFwd<HolePanel, app::HolePanel> {
public:
    using detail::HolePanelFwd<HolePanel, app::HolePanel>::HolePanelFwd;
};

class LoftPanelAdapter final : public detail::LoftPanelFwd<LoftPanel, app::LoftPanel> {
public:
    using detail::LoftPanelFwd<LoftPanel, app::LoftPanel>::LoftPanelFwd;
};

class ShellPanelAdapter final : public detail::ShellPanelFwd<ShellPanel, app::ShellPanel> {
public:
    using detail::ShellPanelFwd<ShellPanel, app::ShellPanel>::ShellPanelFwd;
};

class DraftPanelAdapter final : public detail::DraftPanelFwd<DraftPanel, app::DraftPanel> {
public:
    using detail::DraftPanelFwd<DraftPanel, app::DraftPanel>::DraftPanelFwd;
};

class PatternPanelAdapter final : public detail::PatternPanelFwd<PatternPanel, app::PatternPanel> {
public:
    using detail::PatternPanelFwd<PatternPanel, app::PatternPanel>::PatternPanelFwd;
};

}

FeaturePanel::~FeaturePanel() = default;
app::PanelPreselection panelPreselection(const std::vector<app::PickTarget>& pre, FeaturePanel& panel, bool partInContext) {
    return app::panelPreselection(pre, *static_cast<app::FeaturePanel*>(panel.commandPanel()), partInContext);
}

ExtrudePanel::~ExtrudePanel() = default;
ExtrudePanel* createExtrudePanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<ExtrudePanelAdapter>(new app::ExtrudePanel(model, parent)); }

RevolvePanel::~RevolvePanel() = default;
RevolvePanel* createRevolvePanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<RevolvePanelAdapter>(new app::RevolvePanel(model, parent)); }

CoilPanel::~CoilPanel() = default;
CoilPanel* createCoilPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<CoilPanelAdapter>(new app::CoilPanel(model, parent)); }

EdgePanel::~EdgePanel() = default;
EdgePanel* createEdgePanel(app::PanelModel& model, bool fillet, QWidget* parent) { return detail::adapt<EdgePanelAdapter>(new app::EdgePanel(model, fillet, parent)); }

RefGeomPanel::~RefGeomPanel() = default;
RefGeomPanel* createRefGeomPanel(app::PanelModel& model, bool plane, QWidget* parent) { return detail::adapt<RefGeomPanelAdapter>(new app::RefGeomPanel(model, plane, parent)); }

CsysPanel::~CsysPanel() = default;
CsysPanel* createCsysPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<CsysPanelAdapter>(new app::CsysPanel(model, parent)); }

MoldPanel::~MoldPanel() = default;
MoldPanel* createMoldPanel(app::PanelModel& model, doc::FeatureType kind, QWidget* parent) {
    return detail::adapt<MoldPanelAdapter>(new app::MoldPanel(model, kind, parent));
}

PointPanel::~PointPanel() = default;
PointPanel* createPointPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<PointPanelAdapter>(new app::PointPanel(model, parent)); }

ParamPanel::~ParamPanel() = default;
ParamPanel* createParamPanel(app::PanelModel& model, bool surface, QWidget* parent) { return detail::adapt<ParamPanelAdapter>(new app::ParamPanel(model, surface, parent)); }

SweepPanel::~SweepPanel() = default;
SweepPanel* createSweepPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<SweepPanelAdapter>(new app::SweepPanel(model, parent)); }

ThreadPanel::~ThreadPanel() = default;
ThreadPanel* createThreadPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<ThreadPanelAdapter>(new app::ThreadPanel(model, parent)); }

RibPanel::~RibPanel() = default;
RibPanel* createRibPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<RibPanelAdapter>(new app::RibPanel(model, parent)); }

TabSlotPanel::~TabSlotPanel() = default;
TabSlotPanel* createTabSlotPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<TabSlotPanelAdapter>(new app::TabSlotPanel(model, parent)); }

GearPanel::~GearPanel() = default;
long GearPanel::suggestedTeeth(double D, double m, double x, bool internal, bool add, double ha, double c) {
    return app::GearPanel::suggestedTeeth(D, m, x, internal, add, ha, c);
}
GearPanel* createGearPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<GearPanelAdapter>(new app::GearPanel(model, parent)); }
GearPanel* createPulleyGroovePanel(app::PanelModel& model, QWidget* parent) {
    return detail::adapt<GearPanelAdapter>(new app::GearPanel(model, parent, true));
}

HolePanel::~HolePanel() = default;
HolePanel* createHolePanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<HolePanelAdapter>(new app::HolePanel(model, parent)); }

LoftPanel::~LoftPanel() = default;
LoftPanel* createLoftPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<LoftPanelAdapter>(new app::LoftPanel(model, parent)); }

ShellPanel::~ShellPanel() = default;
ShellPanel* createShellPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<ShellPanelAdapter>(new app::ShellPanel(model, parent)); }

DraftPanel::~DraftPanel() = default;
DraftPanel* createDraftPanel(app::PanelModel& model, QWidget* parent) { return detail::adapt<DraftPanelAdapter>(new app::DraftPanel(model, parent)); }

PatternPanel::~PatternPanel() = default;
PatternPanel* createPatternPanel(app::PanelModel& model, bool mirror, QWidget* parent) { return detail::adapt<PatternPanelAdapter>(new app::PatternPanel(model, mirror, parent)); }

void setParamPanelTestMode(ParamPanel& p, bool on) { static_cast<app::ParamPanel*>(p.commandPanel())->testMode = on; }

bool extrudeUpToMode(ExtrudePanel& p) { return static_cast<app::ExtrudePanel*>(p.commandPanel())->upToMode(); }

std::optional<std::pair<Point3, Vec3>> revolveAxisWorld(RevolvePanel& p) { return static_cast<app::RevolvePanel*>(p.commandPanel())->axisWorld(); }

app::ChoiceBox* revolveAngleTypeBox(RevolvePanel& p) { return static_cast<app::RevolvePanel*>(p.commandPanel())->angleTypeBox(); }

void setRevolveAxisDatum(RevolvePanel& p, const std::string& axis) { static_cast<app::RevolvePanel*>(p.commandPanel())->setAxisDatum(axis); }

std::optional<std::string> edgeManipulatorEdge(EdgePanel& p) { return static_cast<app::EdgePanel*>(p.commandPanel())->manipulatorEdge(); }

QToolButton* threadReverseButton(ThreadPanel& p) { return static_cast<app::ThreadPanel*>(p.commandPanel())->reverseButton(); }

bool threadReverseMatters(ThreadPanel& p) { return static_cast<app::ThreadPanel*>(p.commandPanel())->reverseMatters(); }

QToolButton* gearReverseButton(GearPanel& p) { return static_cast<app::GearPanel*>(p.commandPanel())->reverseButton(); }

bool gearReverseMatters(GearPanel& p) { return static_cast<app::GearPanel*>(p.commandPanel())->reverseMatters(); }

std::vector<app_widgets::DimensionField*> featurePanelDimensionFields(const app::CommandPanel& p) {
    std::vector<app_widgets::DimensionField*> out;
    if (const auto* f = dynamic_cast<const app::FeaturePanel*>(&p))
        for (auto* d : f->dimensionFields()) out.push_back(d);
    return out;
}

std::vector<std::pair<std::string, QWidget*>> featurePanelParamFields(const app::CommandPanel& p) {
    if (const auto* f = dynamic_cast<const app::FeaturePanel*>(&p)) return f->paramFields();
    return {};
}

}
