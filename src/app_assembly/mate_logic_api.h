// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/app_assembly_export.h"
#include "api_assembly/assembly_types.h"
#include "regen_assembly/assembly_solve.h"
#include "api/core.h"
#include "regen/assembly_model.h"

#include <QMetaObject>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QString>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

class QDialog;
class QTreeWidget;
class QWidget;

namespace construe::api {
class Session;
}

namespace construe::api {
enum class MateTurnKind;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class ViewportTool;

CONSTRUE_APP_ASSEMBLY_API std::vector<std::string> mateTypeFallbacks(const std::string& type, bool surfaces = false);

inline regen::Motion3 inverseMotion(const regen::Motion3& m) { return {m.R.transpose(), -(m.R.transpose() * m.t)}; }

using MatePrim = std::optional<regen::MatePrimitive>;

CONSTRUE_APP_ASSEMBLY_API bool mateIsSurface(const MatePrim& p);

CONSTRUE_APP_ASSEMBLY_API bool mateIsRevolution(const MatePrim& p);

CONSTRUE_APP_ASSEMBLY_API std::string suggestMateType(const MatePrim& a, const MatePrim& b);

CONSTRUE_APP_ASSEMBLY_API std::string suggestMateType3(const MatePrim& a, const MatePrim& b, const MatePrim& c);

CONSTRUE_APP_ASSEMBLY_API bool mateReadsSurface(const std::string& type, const MatePrim& p, const std::string& mode);

enum class RefModeLabels { None, Axis, Center, Circle, CircleCentre };

CONSTRUE_APP_ASSEMBLY_API RefModeLabels refModeLabelsOf(const std::string& type, const MatePrim& p);

CONSTRUE_APP_ASSEMBLY_API QString mateReadingText(const MatePrim& p, bool fromSurface, const QString& diameter);

CONSTRUE_APP_ASSEMBLY_API QString mateReadingTextOf(const std::string& type, const MatePrim& p, const std::string& mode, const QString& diameter);

CONSTRUE_APP_ASSEMBLY_API QString mateTurnLabel(api::MateTurnKind k);

CONSTRUE_APP_ASSEMBLY_API QString joinChoices(const std::vector<QString>& items);

CONSTRUE_APP_ASSEMBLY_API api::Json retypedMateDefinition(const api::Json& def, const std::string& to);

CONSTRUE_APP_ASSEMBLY_API std::pair<std::string, std::string> splitPartConstructionId(const std::string& id);

CONSTRUE_APP_ASSEMBLY_API std::string topInstanceOf(const std::string& path);

CONSTRUE_APP_ASSEMBLY_API std::string matedInstanceOf(const std::vector<std::string>& refs, const std::string& series, const std::vector<std::string>& order,
                            const std::function<bool(const std::string&)>& fixed,
                            const std::function<std::string(const std::string&)>& unitOf = {});

CONSTRUE_APP_ASSEMBLY_API bool movableEntry(const regen::InstanceEntry* e);

CONSTRUE_APP_ASSEMBLY_API std::string nestedManipUnit(const regen::AssemblyState& st, const std::string& path);

struct DragUnit {
    std::string path;
    bool copy = false;
};

CONSTRUE_APP_ASSEMBLY_API DragUnit dragUnitOf(const regen::AssemblyState& st, const std::string& body, bool subassemblySelected);

CONSTRUE_APP_ASSEMBLY_API std::string mateRefUnitOf(const regen::AssemblyState& st, const std::string& ref);

CONSTRUE_APP_ASSEMBLY_API bool mateRefIsCopy(const regen::AssemblyState& st, const std::string& ref);

struct ManipGrip {
    enum class Kind { Free, Arrow, Ring } kind = Kind::Free;
    QPointF axis;
};

CONSTRUE_APP_ASSEMBLY_API ManipGrip manipGripAt(const QPointF& off, double px);

CONSTRUE_APP_ASSEMBLY_API double screenTurnAngle(const QPointF& centre, const QPointF& press, const QPointF& cur);

CONSTRUE_APP_ASSEMBLY_API std::vector<std::string> instancesInBox(const QRectF& box, bool window, const std::map<std::string, std::vector<QPointF>>& projected);

CONSTRUE_APP_ASSEMBLY_API std::vector<std::string> manipGroupOf(const std::vector<std::string>& tops, const std::function<bool(const std::string&)>& movable);

CONSTRUE_APP_ASSEMBLY_API std::map<std::string, regen::Motion3> groupMoved(const std::map<std::string, regen::Motion3>& start, const regen::Motion3& delta);

CONSTRUE_APP_ASSEMBLY_API std::string moveUnitOf(const regen::AssemblyState& st, const std::string& path);

CONSTRUE_APP_ASSEMBLY_API bool movableUnit(const regen::AssemblyState& st, const std::string& id);

}

namespace construe::app_assembly {

class CONSTRUE_APP_ASSEMBLY_API ScreenTurn {
public:
    virtual ~ScreenTurn();
    virtual void start(const QPointF& centre, const QPointF& press) = 0;
    virtual double update(const QPointF& cur) = 0;
    virtual double angle() const = 0;
};

CONSTRUE_APP_ASSEMBLY_API std::unique_ptr<ScreenTurn> createScreenTurn();

}
