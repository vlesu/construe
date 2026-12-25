// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/pick_target.h"
#include "api/assembly_state_types.h"
#include "kernel/queries.h"

#include <QString>

#include <optional>
#include <string>

namespace construe::api {
class Session;
}

namespace construe::sketch {
struct Entity;
}

namespace construe::app {

struct DatumPlaneDef {
    const char* id;
    const char* label;
};
inline constexpr DatumPlaneDef DATUM_PLANES[] = {{"plane:front", "ui.common.front"}, {"plane:top", "ui.common.top"}, {"plane:right", "ui.common.right"}};
inline constexpr DatumPlaneDef DATUM_AXES[] = {{"axis:x", "ui.common.xAxis"}, {"axis:y", "ui.common.yAxis"}, {"axis:z", "ui.common.zAxis"}};

CONSTRUE_APP_WIDGETS_API QString datumCaption(const std::string& id);
CONSTRUE_APP_WIDGETS_API QString axisCaption(const std::string& id, bool capital = true);

enum class ObjectKind {
    Object, Origin, Vertex, Edge, CircularEdge, Face, PlanarFace, CylindricalFace, ConicalFace, SphericalFace,
    Element, Point, Line, Centerline, Arc, Circle
};
CONSTRUE_APP_WIDGETS_API QString objectKindCaption(ObjectKind k);
CONSTRUE_APP_WIDGETS_API ObjectKind faceKind(std::optional<kernel::SurfaceInfo::Kind> surface);
CONSTRUE_APP_WIDGETS_API ObjectKind edgeKind(const std::optional<kernel::CurveInfo>& curve);
CONSTRUE_APP_WIDGETS_API ObjectKind sketchEntityKind(const sketch::Entity* e);

enum class CaptionStyle { List, Candidate, Assembly };

CONSTRUE_APP_WIDGETS_API QString objectCaption(const api::Session& s, const std::string& ref, CaptionStyle style,
                      const api::StateRef& state = api::StateRef::final(), std::optional<PickTarget::Kind> kind = std::nullopt);
CONSTRUE_APP_WIDGETS_API QString topoCaption(const api::Session& s, const std::string& name, bool edge, const api::StateRef& state = api::StateRef::final());
CONSTRUE_APP_WIDGETS_API QString faceAxisCaption(const api::Session& s, const api::FaceAxis& fa);

}
