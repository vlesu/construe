// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "api_sketch/sketch_types.h"
#include "app_view/camera.h"
#include "app_widgets/in_place_value_edit_api.h"
#include "app_widgets/theme.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QMetaObject>
#include <QObject>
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

namespace construe::app_widgets {
class InPlaceValueEdit;
}

namespace construe::api {
class Session;
}

namespace construe::api {
class Session;
}

namespace construe::app {

class PanelModel;
class CommandPanel;
class DeleteSource;
class Session;
class ViewportTool;

struct FeatureDimPlacement {
    double offsetPx = FEATURE_DIM_OFFSET_PX;
    double along = 0.5;
    bool operator==(const FeatureDimPlacement&) const = default;
};

struct FeatureLengthDim {
    enum class Kind { Linear, Angular };
    Kind kind = Kind::Linear;
    std::string feature;
    std::string param;
    std::string undoGroup;
    std::string expression;
    double value = 0;
    std::vector<Point3> profile;
    Plane frame;
    Vec3 dir = Vec3::UnitZ();
    double s0 = 0, s1 = 0;
    Point3 axisPoint = Point3::Zero();
    Vec3 axisDir = Vec3::UnitZ();
    double a0 = 0, a1 = 0;
    FeatureDimPlacement place;
};

struct FeatureDimParam {
    struct Source {
        std::string sketch;
        std::optional<doc::Profiles> profiles;
        std::string expression;
    };
    doc::FeatureType type = doc::FeatureType::Extrude;
    FeatureLengthDim::Kind kind = FeatureLengthDim::Kind::Linear;
    std::string param;
    std::string undoGroup;
    std::optional<Source> (*source)(const doc::Feature& f) = nullptr;
    bool (*geometry)(FeatureLengthDim& d, const doc::Feature& f, const doc::Element& el, const api::SketchState* st,
                     const api::Session& session) = nullptr;
    bool plainOnly = false;
};

CONSTRUE_APP_FEATURES_API const std::vector<FeatureDimParam>& featureDimParams();

CONSTRUE_APP_FEATURES_API std::vector<FeatureLengthDim> featureLengthDims(const api::Session& session, const std::vector<std::string>& shownSketches,
                                                const std::string& panelFeature = {});

CONSTRUE_APP_FEATURES_API std::optional<FeatureLengthDim> featureDimOf(const api::Session& session, const Json& definition, const std::string& editing,
                                             const std::string& param);

struct FeatureDimArrow {
    Point3 base;
    Vec3 dir;
    double scale = 1;
};

CONSTRUE_APP_FEATURES_API std::optional<FeatureDimArrow> featureDimArrow(const FeatureLengthDim& d);

struct FeatureDimScreen {
    std::vector<QLineF> extension, dimension;
    std::vector<std::pair<QPointF, QPointF>> arrows;
    QString text;
    QRectF label;
};

CONSTRUE_APP_FEATURES_API std::optional<FeatureDimScreen> layoutFeatureDim(const FeatureLengthDim& d, const Camera& cam, const expr::DocumentUnits& units);

CONSTRUE_APP_FEATURES_API QString featureDimText(const FeatureLengthDim& d, const expr::DocumentUnits& units);

CONSTRUE_APP_FEATURES_API bool featureDimPlainNumber(const FeatureLengthDim& d);

struct FeatureDimDrag {
    QPointF axis;
    double perPx = 1;
    double value0 = 0;
    bool angular = false;
};

CONSTRUE_APP_FEATURES_API std::optional<FeatureDimDrag> featureDimDrag(const FeatureLengthDim& d, const Camera& cam);

CONSTRUE_APP_FEATURES_API double featureDimDragValue(const FeatureDimDrag& g, double alongPx, bool free);

CONSTRUE_APP_FEATURES_API QString featureDimDragText(const FeatureDimDrag& g, double value, const expr::DocumentUnits& units);

struct FeatureDimPlaceDrag {
    QPointF alongDir, offsetDir;
    double alongPerPx = 0, offsetPerPx = 0;
    FeatureDimPlacement place0;
};

CONSTRUE_APP_FEATURES_API std::optional<FeatureDimPlaceDrag> featureDimPlaceDrag(const FeatureLengthDim& d, const Camera& cam);

CONSTRUE_APP_FEATURES_API FeatureDimPlacement featureDimPlaceValue(const FeatureDimPlaceDrag& g, const QPointF& delta);

CONSTRUE_APP_FEATURES_API bool featureDimLineHit(const FeatureDimScreen& s, const QPointF& p);

CONSTRUE_APP_FEATURES_API void paintFeatureDim(QPainter& p, const FeatureDimScreen& s, const QColor& col);

}

namespace construe::app_features {

class CONSTRUE_APP_FEATURES_API FeatureDimensionEdit {
public:
    virtual ~FeatureDimensionEdit();
    virtual app_widgets::InPlaceValueEdit* edit() = 0;
    virtual void open(const app::FeatureLengthDim& d, const QRectF& under) = 0;
    virtual const std::string& feature() const = 0;
    QMetaObject::Connection onCommandFailed(QObject* receiver, std::function<void(const construe::Error&, const QString&)> slot);
};

CONSTRUE_APP_FEATURES_API FeatureDimensionEdit* createFeatureDimensionEdit(api::Session& session, QWidget& host, QObject* parent = nullptr);

}
