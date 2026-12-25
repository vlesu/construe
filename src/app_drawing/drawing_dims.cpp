// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/busy_indicator_api.h"
#include "api/core.h"
#include "api_drawing/drawings.h"
#include "app_drawing/drawing_dims.h"
#include "app_widgets/command_menu.h"

#include <QTimer>

#include "app_widgets/captions.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "app_drawing/sheet_print.h"
#include "app_widgets/symbol_field_api.h"

#include "drawing_views/render.h"
#include "base_geom/geom2.h"
#include "api_drawing/drawing_types.h"
#include "doc/model.h"

#include <QFormLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <numbers>

namespace construe::app {

namespace {

bool inArc(double a0, double a1, double x) {
    return geom2::ccwSweep(a0, x) <= geom2::ccwSweepPositive(a0, a1);
}

double primDist(const drawing::Primitive& pr, const Point2& p) {
    using K = drawing::PrimitiveKind;
    switch (pr.kind) {
        case K::Line: return pr.points.size() == 2 ? geom2::distToSegment(p, pr.points[0], pr.points[1]) : 1e300;
        case K::Polyline: {
            double d = 1e300;
            const size_t n = pr.points.size();
            for (size_t i = 0; i + 1 < n + (pr.closed ? 1 : 0); ++i) d = std::min(d, geom2::distToSegment(p, pr.points[i], pr.points[(i + 1) % n]));
            return d;
        }
        case K::Circle: return std::abs((p - pr.center).norm() - pr.radius);
        case K::Arc: {
            const Point2 v = p - pr.center;
            if (inArc(pr.start, pr.end, std::atan2(v.y(), v.x()))) return std::abs(v.norm() - pr.radius);
            const Point2 e0 = pr.center + pr.radius * Point2(std::cos(pr.start), std::sin(pr.start));
            const Point2 e1 = pr.center + pr.radius * Point2(std::cos(pr.end), std::sin(pr.end));
            return std::min((p - e0).norm(), (p - e1).norm());
        }
        case K::Text: {
            const auto [x0, x1] = textExtentAlong(pr).value_or(std::pair(0.0, 0.0));
            const Point2 q = textLocal(pr, p);
            const double dx = q.x() < x0 ? x0 - q.x() : std::max(0.0, q.x() - x1);
            const double dy = q.y() < 0 ? -q.y() : std::max(0.0, q.y() - pr.height);
            return std::hypot(dx, dy);
        }
    }
    return 1e300;
}

void drawPrims(QPainter& p, const DrawingView& v, const std::vector<drawing::Primitive>& prims, const QColor& color) {
    const double z = v.zoom();
    for (const auto& pr : prims) {
        QPen pen(color);
        pen.setWidthF(std::max(1.5, drawing::LINE_THIN_MM * z));
        p.setPen(pen);
        p.setBrush(pr.filled ? QBrush(color) : QBrush(Qt::NoBrush));
        if (drawSheetGeometry(p, pr, z, [&](const Point2& q) { return v.sheetToWidget(q); })) continue;
        if (pr.kind == drawing::PrimitiveKind::Text) p.fillPath(v.sheetTransform().map(sheetTextPath(pr)), color);
    }
}

std::vector<drawing::Primitive> entityPrims(const drawing::ViewEntity& e) {
    drawing::Primitive p;
    switch (e.kind) {
        case drawing::ViewEntity::Kind::Curve: {
            std::vector<drawing::Primitive> out;
            for (const auto& pl : e.polylines) {
                p.kind = drawing::PrimitiveKind::Polyline;
                p.points = pl;
                out.push_back(p);
            }
            return out;
        }
        case drawing::ViewEntity::Kind::Point:
            p.kind = drawing::PrimitiveKind::Circle;
            p.center = e.a;
            p.radius = 0.8;
            break;
        case drawing::ViewEntity::Kind::Line:
            p.kind = drawing::PrimitiveKind::Line;
            p.points = {e.a, e.b};
            break;
        case drawing::ViewEntity::Kind::Circle:
            p.kind = drawing::PrimitiveKind::Circle;
            p.center = e.center;
            p.radius = e.radius;
            break;
        case drawing::ViewEntity::Kind::Arc:
            p.kind = drawing::PrimitiveKind::Arc;
            p.center = e.center;
            p.radius = e.radius;
            p.start = e.start;
            p.end = e.end;
            break;
    }
    return {p};
}

double entityDist(const drawing::ViewEntity& e, const Point2& p) {
    const auto prims = entityPrims(e);
    if (e.kind == drawing::ViewEntity::Kind::Point) return (p - e.a).norm();
    if (e.clip) {
        const auto& [K, R] = *e.clip;
        if ((p - K).norm() > R + drawing::DIM_EPS) return std::numeric_limits<double>::infinity();
        double d = std::numeric_limits<double>::infinity();
        auto seg = [&](const Point2& a, const Point2& b) {
            const Point2 ab = b - a;
            const double t = ab.squaredNorm() > 0 ? std::clamp((p - a).dot(ab) / ab.squaredNorm(), 0.0, 1.0) : 0.0;
            d = std::min(d, (a + t * ab - p).norm());
        };
        auto inside = [&](const Point2& q) { return (q - K).norm() <= R + drawing::DIM_EPS; };
        constexpr int N = 256;
        for (const auto& pr : prims) {
            std::vector<Point2> pts;
            if (pr.kind == drawing::PrimitiveKind::Circle || pr.kind == drawing::PrimitiveKind::Arc) {
                const double a0 = pr.kind == drawing::PrimitiveKind::Circle ? 0.0 : pr.start;
                const double sw = pr.kind == drawing::PrimitiveKind::Circle ? 2 * std::numbers::pi : geom2::ccwSweepPositive(pr.start, pr.end);
                for (int i = 0; i <= N; ++i) pts.push_back(pr.center + pr.radius * Point2(std::cos(a0 + sw * i / N), std::sin(a0 + sw * i / N)));
            } else {
                for (size_t i = 0; i + 1 < pr.points.size(); ++i)
                    for (int j = 0; j < N / 8; ++j) pts.push_back(pr.points[i] + (pr.points[i + 1] - pr.points[i]) * (double(j) / (N / 8)));
                if (!pr.points.empty()) pts.push_back(pr.points.back());
            }
            for (size_t i = 0; i + 1 < pts.size(); ++i)
                if (inside(pts[i]) && inside(pts[i + 1])) seg(pts[i], pts[i + 1]);
        }
        return d;
    }
    double d = std::numeric_limits<double>::infinity();
    for (const auto& pr : prims) d = std::min(d, primDist(pr, p));
    return d;
}

bool rimRef(const drawing::ViewEntity& e) {
    using K = drawing::ViewEntity::Kind;
    return (e.kind == K::Circle || e.kind == K::Arc) && (e.ref == "edge" || e.ref == "silhouette" || e.ref == "cut" || e.ref == "construction");
}
const char* const ARC_POINTS[][2] = {{"center", "ui.drawingDim.arcCenter"}, {"near", "ui.drawingDim.arcNear"}, {"far", "ui.drawingDim.arcFar"}};
const char* const LINEAR_TYPES[][2] = {{"horizontal", "ui.drawingDim.horizontal"}, {"vertical", "ui.drawingDim.vertical"}, {"aligned", "ui.drawingDim.aligned"}};
const char* const CIRCLE_TYPES[][2] = {{"diameter", "ui.common.diameter"}, {"radius", "ui.common.radius"}};
const char* const ARC_TYPES[][2] = {{"radius", "ui.common.radius"}, {"diameter", "ui.common.diameter"}, {"arcLength", "ui.common.arcLength"},
                                    {"angle", "ui.sketch.centralAngle"}};
const char* const GROUP_TYPES[][2] = {{"baseline", "ui.drawingDim.baseline"}, {"chain", "ui.drawingDim.chain"}, {"ordinate", "ui.drawingDim.ordinate"}};
bool groupKind(const std::string& k) { return k == "baseline" || k == "chain" || k == "ordinate"; }
constexpr const char* DEFAULT_LOCAL_FIT = "H7";
constexpr int DEFAULT_LOCAL_ANGLE_CLASS = 8;
const char* const TOLERANCE_MODES[][2] = {{"", "ui.drawingDim.fieldWithDeviations"}, {"hide", "ui.common.hide"}, {"field", "ui.drawingDim.fieldOnly"},
                                          {"deviations", "ui.common.deviations"}};

}

DimensionTool::DimensionTool(DrawingView* view, SheetHost host, std::function<void(bool)> activeChanged, QObject* parent)
    : SheetObjectTool(view, std::move(host), parent), activeChanged_(std::move(activeChanged)) {
    bar_ = toolPanelBlock(this);
    bar_->setObjectName("dimBar");
    auto* l = new QFormLayout(bar_);
    form_ = l;
    l->setContentsMargins(0, 6, 0, 0);
    auto* hdr = new QLabel(txt("ui.common.dimension"));
    hdr->setObjectName("dimPropsHeader");
    QFont hf = hdr->font();
    hf.setBold(true);
    hdr->setFont(hf);
    l->addRow(hdr);
    type_ = new QComboBox;
    type_->setObjectName("dimType");
    l->addRow(txt("ui.common.type"), type_);
    for (int i = 0; i < 2; ++i) {
        const QString row = i == 0 ? "dimArc1" : "dimArc2";
        std::vector<ChoiceBox::Option> opts;
        for (const auto& t : ARC_POINTS) opts.push_back({t[0], QString::fromUtf8(txt(t[1])), row + "_" + t[0]});
        arc_[i] = new ChoiceBox(opts);
        arc_[i]->setObjectName(row);
        l->addRow(txt(i == 0 ? "ui.drawingDim.point1" : "ui.drawingDim.point2"), arc_[i]);
        connect(arc_[i], &ChoiceBox::chosen, this, [this, i](const QString& id) {
            const SheetRef sh = sheet();
            const doc::SheetDimension* a = dimensionIn(sh, selected_);
            if (!a || a->refs.size() != 2) return;
            const std::string v = id == "center" ? std::string() : id.toStdString();
            if (a->refs[size_t(i)].arc == v) return;
            doc::SheetDimension probe = *a;
            probe.refs[size_t(i)].arc = v;
            if (auto p = api_drawing::drawingsOf(h_.session()).previewDimension(h_.currentSheet(), probe, std::nullopt); !p) {
                failed(h_, p.error());
                refreshBar();
                return;
            }
            api::Json refs = api::Json::array();
            for (size_t k = 0; k < a->refs.size(); ++k) {
                const auto& rf = a->refs[k];
                api::Json rj{{rf.kind, rf.name}};
                if (rf.side != 0) rj["side"] = rf.side;
                const std::string arc = k == size_t(i) ? v : rf.arc;
                if (!arc.empty()) rj["arc"] = arc;
                refs.push_back(rj);
            }
            if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, api::Json{{"refs", refs}}); !s) {
                failed(h_, s.error());
                refreshBar();
            }
        });
    }
    auto field = [&](const char* label, const char* name) {
        QLineEdit* e = app_widgets::createSymbolLineEdit()->widget();
        e->setObjectName(name);
        l->addRow(QString::fromUtf8(label), e);
        return e;
    };
    prefix_ = field(txt("ui.drawingDim.prefix"), "dimPrefix");
    text_ = field(txt("ui.common.text"), "dimText");
    suffix_ = field(txt("ui.drawingDim.suffix"), "dimSuffix");
    tolerance_ = new QComboBox;
    tolerance_->setObjectName("dimTolerance");
    for (const auto& t : TOLERANCE_MODES) tolerance_->addItem(QString::fromUtf8(txt(t[1])), QString(t[0]));
    break_ = new QCheckBox(txt("ui.drawingDim.broken"));
    break_->setObjectName("dimBreak");
    l->addRow(break_);
    bisector_ = new QCheckBox(txt("ui.drawingDim.bisector"));
    bisector_->setObjectName("dimBisector");
    l->addRow(bisector_);
    shelf_ = new QCheckBox(txt("ui.drawingDim.shelf"));
    shelf_->setObjectName("dimShelf");
    l->addRow(shelf_);
    exact_ = new QCheckBox(txt("ui.drawingDim.exact"));
    exact_->setObjectName("dimExact");
    l->addRow(exact_);
    reference_ = new QCheckBox(txt("ui.drawingDim.reference"));
    reference_->setObjectName("dimReference");
    l->addRow(reference_);
    notToScale_ = new QCheckBox(txt("ui.drawingDim.notToScale"));
    notToScale_->setObjectName("dimNotToScale");
    l->addRow(notToScale_);
    limit_ = new ChoiceBox({{QString(), QString::fromUtf8(txt("ui.drawingDim.limitNone")), "dimLimit_none"},
                            {"max", "max", "dimLimit_max"},
                            {"min", "min", "dimLimit_min"}});
    limit_->setObjectName("dimLimit");
    l->addRow(txt("ui.drawingDim.limit"), limit_);
    sign_ = new QComboBox;
    sign_->setObjectName("dimSign");
    sign_->addItem(txt("ui.drawingDim.signNone"), QString());
    for (const char* s : {"square", "taper", "slope"}) sign_->addItem(txt((std::string("ui.drawingDim.sign.") + s).c_str()), QString(s));
    l->addRow(txt("ui.drawingDim.sign"), sign_);
    {
        auto* row = new QWidget;
        auto* hl = new QHBoxLayout(row);
        hl->setContentsMargins(0, 0, 0, 0);
        auto mk = [&](QPushButton*& b, const char* key, const char* name, const char* action) {
            b = new QPushButton(txt(key));
            b->setObjectName(name);
            b->setCheckable(true);
            hl->addWidget(b);
            connect(b, &QPushButton::clicked, this, [this, action](bool on) { armGroupEdit(on ? action : ""); });
        };
        mk(grpAdd_, "ui.drawingDim.groupAdd", "dimGroupAdd", "add");
        mk(grpRemove_, "ui.drawingDim.groupRemove", "dimGroupRemove", "remove");
        mk(grpBase_, "ui.drawingDim.groupBase", "dimGroupBase", "base");
        l->addRow(row);
    }
    local_ = new QCheckBox(txt("ui.drawingDim.setInDrawing"));
    local_->setObjectName("dimLocal");
    l->addRow(local_);
    l->addRow(txt("ui.common.tolerance"), tolerance_);
    fit_ = app_widgets::createToleranceField();
    fit_->widget()->setObjectName("dimFit");
    fit_->widget()->setPlaceholderText(txt("ui.sketch.tolerancePlaceholder"));
    l->addRow(txt("ui.common.toleranceField"), fit_->widget());
    bar_->hide();
    connect(local_, &QCheckBox::clicked, this, [this](bool on) {
        if (on && !fit_->valid()) {
            toast(h_, fit_->error(), true);
            refreshBar();
            return;
        }
        auto t = fit_->tolerance();
        if (t) t->erase("showDeviations");
        const SheetRef sh = sheet();
        const doc::SheetDimension* cur = dimensionIn(sh, selected_);
        const bool angle = cur && cur->kind == "angle";
        const api::Json byDefault = angle ? api::Json{{"angleClass", DEFAULT_LOCAL_ANGLE_CLASS}} : api::Json{{"field", std::string(DEFAULT_LOCAL_FIT)}};
        const api::Json def{{"fit", on ? (t ? *t : byDefault) : api::Json(nullptr)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) {
            failed(h_, s.error());
            refreshBar();
        }
    });
    connect(fit_->widget(), &QLineEdit::editingFinished, this, [this] {
        if (!fit_->widget()->isModified()) return;
        fit_->widget()->setModified(false);
        const SheetRef sh = sheet();
        const doc::SheetDimension* a = dimensionIn(sh, selected_);
        if (!a || !a->fit || fit_->isEmpty()) return;
        if (!fit_->valid()) {
            toast(h_, fit_->error(), true);
            refreshBar();
            return;
        }
        auto t = fit_->tolerance();
        if (!t) return;
        t->erase("showDeviations");
        if (*t == *a->fit) return;
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, api::Json{{"fit", *t}}); !s) {
            failed(h_, s.error());
            refreshBar();
        }
    });
    connect(type_, &QComboBox::activated, this, [this] {
        const SheetRef sh = sheet();
        const doc::SheetDimension* a = dimensionIn(sh, selected_);
        if (!a) return;
        const std::string v = type_->currentData().toString().toStdString();
        api::Json def = a->kind == "linear" ? api::Json{{"orientation", v}} : api::Json{{"kind", v}};
        if (a->bisector && v != "arcLength") def["bisector"] = nullptr;
        if (a->shelf && v != "diameter" && v != "radius") def["shelf"] = nullptr;
        if (a->kind != "linear" && a->refs.size() == 1 && v != a->kind)
            if (const auto e = arcEntityOf(*a)) {
                const double R = e->radius, mid = e->start + geom2::ccwSweepPositive(e->start, e->end) / 2;
                if (v == "arcLength") def["offset"] = drawing::MODEL_DIM_OFFSET_MM, def["angle"] = nullptr;
                else if (v == "angle") def["offset"] = R + drawing::MODEL_DIM_OFFSET_MM, def["angle"] = mid;
                else def["offset"] = R + drawing::MODEL_DIM_OFFSET_MM, def["angle"] = mid;
            }
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
    });
    connect(tolerance_, &QComboBox::activated, this, [this] {
        const std::string v = tolerance_->currentData().toString().toStdString();
        const api::Json def{{"tolerance", v.empty() ? api::Json(nullptr) : api::Json(v)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
    });
    connect(break_, &QCheckBox::clicked, this, [this](bool on) {
        const api::Json def{{"break", on ? api::Json(true) : api::Json(nullptr)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
    });
    connect(shelf_, &QCheckBox::clicked, this, [this](bool on) {
        const api::Json def{{"shelf", on ? api::Json(true) : api::Json(nullptr)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
    });
    connect(bisector_, &QCheckBox::clicked, this, [this](bool on) {
        const api::Json def{{"bisector", on ? api::Json(true) : api::Json(nullptr)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
    });
    connect(exact_, &QCheckBox::clicked, this, [this](bool on) {
        const api::Json def{{"exact", on ? api::Json(true) : api::Json(nullptr)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
    });
    connect(reference_, &QCheckBox::clicked, this, [this](bool on) {
        const api::Json def{{"reference", on ? api::Json(true) : api::Json(nullptr)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
    });
    connect(notToScale_, &QCheckBox::clicked, this, [this](bool on) {
        const api::Json def{{"notToScale", on ? api::Json(true) : api::Json(nullptr)}};
        if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
    });
    auto choice = [this](QComboBox* box, const char* key) {
        connect(box, &QComboBox::activated, this, [this, box, key] {
            const QString v = box->currentData().toString();
            const api::Json def{{key, v.isEmpty() ? api::Json(nullptr) : api::Json(v.toStdString())}};
            if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) failed(h_, s.error());
        });
    };
    choice(limit_, "limit");
    choice(sign_, "sign");
    connect(prefix_, &QLineEdit::editingFinished, this, [this] { applyText(prefix_, "prefix"); });
    connect(text_, &QLineEdit::editingFinished, this, [this] { applyText(text_, "text"); });
    connect(suffix_, &QLineEdit::editingFinished, this, [this] { applyText(suffix_, "suffix"); });
}

const doc::SheetDimension* DimensionTool::dimensionIn(const SheetRef& sh, const std::string& id) {
    if (!sh || id.empty()) return nullptr;
    const int ai = sh->dimensionIndex(id);
    return ai < 0 ? nullptr : &sh->dimensions()[size_t(ai)];
}

bool DimensionTool::exists(const SheetRef& s, const std::string& id) const { return dimensionIn(s, id) != nullptr; }

std::string DimensionTool::pickKey(const Pick& p) {
    return p.view + "\n" + p.e.ref + "\n" + p.e.name + "\n" + std::to_string(p.e.side);
}

std::vector<DimensionTool::Pick> DimensionTool::entitiesAt(const Point2& at) const {
    std::vector<Pick> out;
    std::vector<std::string> keys;
    auto add = [&](const Pick& p) {
        const std::string k = pickKey(p);
        if (std::find(keys.begin(), keys.end(), k) != keys.end()) return;
        keys.push_back(k);
        out.push_back(p);
    };
    if (const auto first = entityAt(at)) add(*first);
    const SheetRef sh = sheet();
    if (!sh) return out;
    std::vector<std::pair<double, Pick>> near;
    for (const auto& v : sh->views())
        for (const auto& e : entitiesOf(v.id())) {
            if (!filterTakesEntity(filter_, e)) continue;
            const bool point = e.kind == drawing::ViewEntity::Kind::Point;
            const double dist = entityDist(e, at);
            if (dist <= tolMm(point ? PICK_POINT_PX : PICK_CURVE_PX)) near.push_back({dist + (point ? 0.0 : 1e6), Pick{v.id(), e}});
        }
    std::stable_sort(near.begin(), near.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    for (const auto& n : near) add(n.second);
    return out;
}

std::vector<std::array<std::string, 3>> DimensionTool::linesAt(const Point2& at) const {
    std::vector<std::array<std::string, 3>> out;
    for (const auto& p : entitiesAt(at)) out.push_back({p.view, p.e.ref, p.e.name});
    return out;
}

std::optional<DimensionTool::Pick> DimensionTool::entityAt(const Point2& at) const {
    auto filterTakes = [this](const drawing::ViewEntity& e) { return filterTakesEntity(filter_, e); };
    const SheetRef sh = sheet();
    if (!sh) return std::nullopt;
    auto axial = [](const drawing::ViewEntity& e) { return e.ref == "axis" || e.ref == "center"; };
    auto coincide = [](const drawing::ViewEntity& a, const drawing::ViewEntity& b) {
        using K = drawing::ViewEntity::Kind;
        if (a.kind == K::Point || b.kind == K::Point) return a.kind == b.kind;
        if (a.kind != K::Line || b.kind != K::Line) return false;
        const Point2 ta = (a.b - a.a).normalized(), tb = (b.b - b.a).normalized();
        return std::abs(ta.x() * tb.y() - ta.y() * tb.x()) <= 1e-9;
    };
    std::optional<Pick> best;
    double bestD = 0;
    for (int pass = 0; pass < 2 && !best; ++pass) {
        const bool vertices = pass == 0;
        const double tol = tolMm(vertices ? PICK_POINT_PX : PICK_CURVE_PX);
        for (const auto& v : sh->views())
            for (const auto& e : entitiesOf(v.id())) {
                if ((e.kind == drawing::ViewEntity::Kind::Point) != vertices) continue;
                if (!filterTakes(e)) continue;
                const double dist = entityDist(e, at);
                if (dist > tol) continue;
                const bool tie = best && std::abs(dist - bestD) <= drawing::DIM_PICK_TIE;
                const bool mixed = tie && axial(e) != axial(best->e);
                const bool wins = mixed && (coincide(e, best->e) ? axial(e) : !axial(e));
                const bool loses = mixed && !wins;
                if (!best || dist < bestD - drawing::DIM_PICK_TIE || wins || (tie && !loses && !wins && e.depth > best->e.depth)) {
                    best = Pick{v.id(), e};
                    bestD = dist;
                }
            }
    }
    return best;
}

std::optional<std::pair<std::string, std::string>> DimensionTool::faceAt(const Point2& at) const {
    const SheetRef sh = sheet();
    if (!sh) return std::nullopt;
    const double tol = tolMm(PICK_CURVE_PX);
    std::optional<std::pair<std::string, std::string>> best;
    double bestD = 0, bestDepth = 0;
    for (const auto& v : sh->views())
        for (const auto& e : entitiesOf(v.id())) {
            if (e.kind == drawing::ViewEntity::Kind::Point || e.face.empty()) continue;
            const double dist = entityDist(e, at);
            if (dist > tol) continue;
            const bool tie = best && std::abs(dist - bestD) <= drawing::DIM_PICK_TIE;
            if (!best || dist < bestD - drawing::DIM_PICK_TIE || (tie && e.depth > bestDepth)) {
                best = std::make_pair(v.id(), e.face);
                bestD = dist;
                bestDepth = e.depth;
            }
        }
    return best;
}

std::vector<drawing::Primitive> DimensionTool::partLines(const std::string& view, const std::string& instance, const std::string& face) const {
    std::vector<drawing::Primitive> out;
    const std::string prefix = instance.empty() ? std::string() : instance + "/";
    for (const auto& e : entitiesOf(view)) {
        if (e.face.empty() || e.kind == drawing::ViewEntity::Kind::Point || e.ref == "axis" || e.ref == "center") continue;
        if (prefix.empty() ? e.face != face : e.face.rfind(prefix, 0) != 0) continue;
        drawing::Primitive p;
        p.role = "hover";
        switch (e.kind) {
            case drawing::ViewEntity::Kind::Line: p.kind = drawing::PrimitiveKind::Line, p.points = {e.a, e.b}; break;
            case drawing::ViewEntity::Kind::Circle: p.kind = drawing::PrimitiveKind::Circle, p.center = e.center, p.radius = e.radius; break;
            case drawing::ViewEntity::Kind::Arc:
                p.kind = drawing::PrimitiveKind::Arc, p.center = e.center, p.radius = e.radius, p.start = e.start, p.end = e.end;
                break;
            case drawing::ViewEntity::Kind::Curve:
                for (const auto& pl : e.polylines) {
                    drawing::Primitive q = p;
                    q.kind = drawing::PrimitiveKind::Polyline;
                    q.points = pl;
                    out.push_back(std::move(q));
                }
                continue;
            case drawing::ViewEntity::Kind::Point: continue;
        }
        out.push_back(std::move(p));
    }
    return out;
}

std::vector<std::pair<std::string, std::string>> DimensionTool::facesAt(const Point2& at) const {
    std::vector<std::pair<std::string, std::string>> out;
    const SheetRef sh = sheet();
    if (!sh) return out;
    if (const auto f = faceAt(at)) out.push_back(*f);
    const double tol = tolMm(PICK_CURVE_PX);
    struct Near {
        double dist, depth;
        std::pair<std::string, std::string> f;
    };
    std::vector<Near> near;
    for (const auto& v : sh->views())
        for (const auto& e : entitiesOf(v.id())) {
            if (e.kind == drawing::ViewEntity::Kind::Point || e.face.empty()) continue;
            if (const double dist = entityDist(e, at); dist <= tol) near.push_back({dist, e.depth, {v.id(), e.face}});
        }
    std::stable_sort(near.begin(), near.end(), [](const Near& a, const Near& b) {
        if (std::abs(a.dist - b.dist) > drawing::DIM_PICK_TIE) return a.dist < b.dist;
        return a.depth > b.depth;
    });
    for (const auto& n : near)
        if (std::find(out.begin(), out.end(), n.f) == out.end()) out.push_back(n.f);
    return out;
}

std::optional<doc::SheetDimension> DimensionTool::fromPicks() const {
    if (picks_.empty()) return std::nullopt;
    doc::SheetDimension a;
    a.view = picks_.front().view;
    if (!group_.empty()) {
        if (picks_.size() < 2) return std::nullopt;
        a.kind = group_;
        auto at = [](const drawing::ViewEntity& e) {
            using K = drawing::ViewEntity::Kind;
            return e.kind == K::Line ? Point2((e.a + e.b) / 2) : e.kind == K::Circle || e.kind == K::Arc ? e.center : e.a;
        };
        const Point2 v = at(picks_[1].e) - at(picks_[0].e);
        a.orientation = std::abs(v.x()) >= std::abs(v.y()) ? "horizontal" : "vertical";
        for (const auto& p : picks_) a.refs.push_back({p.e.ref, p.e.name, p.e.side, ""});
        a.offset = drawing::MODEL_DIM_OFFSET_MM;
        return a;
    }
    using K = drawing::ViewEntity::Kind;
    for (const auto& p : picks_) a.refs.push_back({p.e.ref, p.e.name, p.e.side, p.e.kind == K::Curve ? "far" : ""});
    const auto& e0 = picks_.front().e;
    if (picks_.size() == 1) {
        if (e0.kind == K::Circle) a.kind = "diameter";
        else if (e0.kind == K::Arc) a.kind = "radius";
        else if (e0.kind == K::Line) a.kind = "linear";
        else if (e0.kind == K::Curve && e0.ref == "edge") {
            a.kind = "radius";
            a.refs[0].arc.clear();
            a.refs[0].at = drawing::contract::curveShareAt(e0.polylines, picks_.front().at);
        } else {
            return std::nullopt;
        }
        return a;
    }
    const auto& e1 = picks_[1].e;
    if (picks_.size() == 3) {
        for (auto& r : a.refs) r.arc.clear();
        a.kind = "angle";
        a.offset = drawing::DIM_MIN_OFFSET;
        return a;
    }
    if (rimRef(e0) && rimRef(e1) && (e0.center - e1.center).norm() <= drawing::DIM_EPS) a.refs[0].arc = a.refs[1].arc = "near";
    if (e0.kind == K::Line && e1.kind == K::Line) {
        const Point2 t1 = (e0.b - e0.a).normalized(), t2 = (e1.b - e1.a).normalized();
        if (std::abs(t1.x() * t2.y() - t1.y() * t2.x()) > drawing::DIM_PARALLEL_TOL) {
            a.kind = "angle";
            a.offset = drawing::DIM_MIN_OFFSET;
            return a;
        }
    }
    a.kind = "linear";
    return a;
}

void DimensionTool::updatePreview(const Point2& at) {
    preview_.clear();
    previewDim_.reset();
    const auto a = fromPicks();
    if (!a) return;
    auto r = api_drawing::drawingsOf(h_.session()).previewDimension(h_.currentSheet(), *a, at);
    if (!r) {
        status(h_, errorText(r.error()));
        return;
    }
    preview_ = std::move(r->primitives);
    previewDim_ = r->dimension;
    status(h_, text("ui.status.placeDimension"));
}

void DimensionTool::resetPicks() {
    picks_.clear();
    preview_.clear();
    previewDim_.reset();
    if (active_) status(h_, measuring_ ? text("ui.measure.sheetHint") : text("ui.status.pickDimension"));
    if (measuring() && measureChanged_) measureChanged_();
    view_->update();
}

void DimensionTool::setActive(bool on) {
    group_.clear();
    setMode(on, false);
}

void DimensionTool::setGroupMode(const std::string& kind) {
    setMode(false, false);
    setMode(true, false);
    group_ = kind;
    status(h_, text("ui.status.pickGroup"));
}

void DimensionTool::armGroupEdit(const std::string& action) {
    groupEdit_ = action;
    for (auto [b, a] : {std::pair{grpAdd_, "add"}, std::pair{grpRemove_, "remove"}, std::pair{grpBase_, "base"}}) {
        const QSignalBlocker bl(b);
        b->setChecked(action == a);
    }
    if (!action.empty()) status(h_, text("ui.status.pickGroupLine"));
}

void DimensionTool::groupEditClick(const Point2& at) {
    const std::string action = groupEdit_;
    armGroupEdit("");
    const SheetRef sh = sheet();
    const doc::SheetDimension* a = dimensionIn(sh, selected_);
    if (!a || !groupKind(a->kind)) return;
    std::optional<Pick> ent;
    for (const auto& p : entitiesAt(at))
        if (p.view == a->view) {
            ent = p;
            break;
        }
    if (!ent) return;
    std::vector<doc::DimensionRef> refs = a->refs;
    const auto it = std::find_if(refs.begin(), refs.end(), [&](const doc::DimensionRef& r) {
        return r.kind == ent->e.ref && r.name == ent->e.name && r.side == ent->e.side;
    });
    const doc::DimensionRef nr{ent->e.ref, ent->e.name, ent->e.side, ""};
    if (action == "add") {
        if (it != refs.end()) return;
        refs.push_back(nr);
    } else if (action == "remove") {
        if (it == refs.end() || refs.size() <= 2) return;
        refs.erase(it);
    } else if (action == "base") {
        if (it == refs.begin()) return;
        if (it != refs.end()) std::rotate(refs.begin(), it, it + 1);
        else refs.front() = nr;
    } else {
        return;
    }
    api::Json rj = api::Json::array();
    for (const auto& r : refs) {
        api::Json j{{r.kind, r.name}};
        if (r.side != 0) j["side"] = r.side;
        rj.push_back(j);
    }
    if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, api::Json{{"refs", rj}}); !s) failed(h_, s.error());
}

void DimensionTool::setMeasuring(bool on) { setMode(on, true); }

void DimensionTool::setMode(bool on, bool measure) {
    if (on == active_ && (!on || measure == measuring_)) return;
    const bool wasMeasuring = measuring();
    active_ = on;
    measuring_ = on && measure;
    hover_.reset();
    picks_.clear();
    preview_.clear();
    previewDim_.reset();
    if (on) select({});
    status(h_, !on ? QString() : measuring_ ? text("ui.measure.sheetHint") : text("ui.status.pickDimension"));
    view_->setCursor(on ? Qt::CrossCursor : Qt::ArrowCursor);
    if (activeChanged_) activeChanged_(on);
    if ((wasMeasuring || measuring_) && measureChanged_) measureChanged_();
    view_->update();
}

std::vector<DimensionTool::MeasurePick> DimensionTool::measurePicks() const {
    std::vector<MeasurePick> out;
    if (!measuring()) return out;
    for (const auto& p : picks_) out.push_back({p.view, doc::DimensionRef{p.e.ref, p.e.name, p.e.side, ""}});
    return out;
}

void DimensionTool::clickMeasure(const std::optional<Pick>& ent) {
    const bool ctrl = view_->clickModifiers() & Qt::ControlModifier;
    auto same = [&](const Pick& p) { return ent && pickKey(p) == pickKey(*ent); };
    if (!ent) {
        if (!ctrl) picks_.clear();
    } else if (ctrl && std::any_of(picks_.begin(), picks_.end(), same)) {
        picks_.erase(std::remove_if(picks_.begin(), picks_.end(), same), picks_.end());
    } else if (ctrl && !picks_.empty() && picks_.front().view == ent->view) {
        if (picks_.size() == 2) picks_.back() = *ent;
        else picks_.push_back(*ent);
    } else {
        picks_.assign(1, *ent);
    }
    if (measureChanged_) measureChanged_();
    view_->update();
}

void DimensionTool::selectionChanged() {
    if (showUndimensioned_) recomputeUndimensioned();
    if (!groupEdit_.empty()) armGroupEdit("");
    refreshBar();
}

void DimensionTool::setShowUndimensioned(bool on) {
    if (on == showUndimensioned_) return;
    showUndimensioned_ = on;
    recomputeUndimensioned();
    view_->update();
}

void DimensionTool::recomputeUndimensioned() {
    undimensioned_.clear();
    unplacedMarks_.clear();
    if (!showUndimensioned_ || h_.currentSheet().empty()) return;
    const SheetRef sh = sheet();
    if (!sh) return;
    std::vector<std::string> views = h_.contextViews ? h_.contextViews() : view_->selectedViews();
    if (views.empty())
        if (const doc::SheetDimension* a = selected_.empty() ? nullptr : dimensionIn(sh, selected_)) views.push_back(a->view);
    if (auto r = busyRun("undimensioned", [&] { return api_drawing::drawingsOf(h_.session()).undimensioned(h_.currentSheet(), views); })) undimensioned_ = std::move(*r);
    if (auto r = busyRun("unplacedMarks", [&] { return api_drawing::drawingsOf(h_.session()).unplacedMarks(h_.currentSheet(), views); })) unplacedMarks_ = std::move(*r);
    schedulePrefetch();
}

void DimensionTool::schedulePrefetch() {
    const uint64_t rev = api::core(h_.session()).revision();
    if (!showUndimensioned_) return;
    if (rev != prefetchRevision_ || h_.currentSheet() != prefetchSheet_) {
        prefetchRevision_ = rev;
        prefetchSheet_ = h_.currentSheet();
        prefetch_.clear();
        if (const SheetRef sh = sheet()) {
            prefetch_.push_back({});
            for (const auto& v : sh->views()) prefetch_.push_back(v.id());
        }
    }
    if (prefetchArmed_ || prefetch_.empty()) return;
    prefetchArmed_ = true;
    QTimer::singleShot(0, this, [this] { prefetchStep(); });
}

void DimensionTool::prefetchStep() {
    prefetchArmed_ = false;
    if (!showUndimensioned_ || prefetch_.empty() || api::core(h_.session()).revision() != prefetchRevision_ || h_.currentSheet().empty()) return;
    const std::string v = prefetch_.front();
    prefetch_.erase(prefetch_.begin());
    const std::vector<std::string> views = v.empty() ? std::vector<std::string>{} : std::vector<std::string>{v};
    (void)api_drawing::drawingsOf(h_.session()).undimensioned(h_.currentSheet(), views);
    (void)api_drawing::drawingsOf(h_.session()).unplacedMarks(h_.currentSheet(), views);
    if (!prefetch_.empty()) {
        prefetchArmed_ = true;
        QTimer::singleShot(0, this, [this] { prefetchStep(); });
    }
}

int DimensionTool::unplacedMarkAt(const Point2& at) const {
    const double tol = tolMm(PICK_CURVE_PX);
    for (int i = int(unplacedMarks_.size()) - 1; i >= 0; --i)
        for (const auto& pr : unplacedMarks_[size_t(i)].primitives)
            if (primDist(pr, at) <= (pr.kind == drawing::PrimitiveKind::Text ? 0.0 : tol)) return i;
    return -1;
}

int DimensionTool::undimensionedAt(const Point2& at) const {
    const double tol = tolMm(PICK_CURVE_PX);
    for (int i = int(undimensioned_.size()) - 1; i >= 0; --i)
        for (const auto& pr : undimensioned_[size_t(i)].primitives)
            if (primDist(pr, at) <= (pr.kind == drawing::PrimitiveKind::Text ? 0.0 : tol)) return i;
    return -1;
}

bool DimensionTool::adoptUndimensioned(const Point2& at) {
    if (!showUndimensioned_ || active_) return false;
    const int i = undimensionedAt(at);
    if (i < 0) {
        const int mi = unplacedMarkAt(at);
        if (mi < 0) return false;
        if (auto r = api_drawing::drawingsOf(h_.session()).addModelMark(h_.currentSheet(), unplacedMarks_[size_t(mi)].mark); !r) failed(h_, r.error());
        return true;
    }
    auto r = api_drawing::drawingsOf(h_.session()).addDimension(h_.currentSheet(), undimensioned_[size_t(i)].dimension);
    if (!r) {
        failed(h_, r.error());
        return true;
    }
    select(*r);
    return true;
}

void DimensionTool::refresh() {
    hover_.reset();
    SheetObjectTool::refresh();
}

bool DimensionTool::escape() {
    if (!groupEdit_.empty()) {
        armGroupEdit("");
        return true;
    }
    if (active_) {
        if (!picks_.empty()) resetPicks();
        else setActive(false);
        return true;
    }
    return SheetObjectTool::escape();
}

std::vector<std::string> DimensionTool::dimensionsAt(const Point2& at) const {
    std::vector<std::string> out;
    if (const std::string first = dimensionAt(at); !first.empty()) out.push_back(first);
    const double tol = tolMm(PICK_CURVE_PX);
    const auto& prims = view_->graphics().primitives;
    for (auto it = prims.rbegin(); it != prims.rend(); ++it) {
        if (it->role.rfind("dim:", 0) != 0) continue;
        const std::string id = it->role.substr(4);
        if (std::find(out.begin(), out.end(), id) == out.end() && primDist(*it, at) <= (it->kind == drawing::PrimitiveKind::Text ? 0.0 : tol))
            out.push_back(id);
    }
    return out;
}

std::string DimensionTool::dimensionAt(const Point2& at) const {
    const double tol = tolMm(PICK_CURVE_PX);
    const auto& prims = view_->graphics().primitives;
    for (auto it = prims.rbegin(); it != prims.rend(); ++it) {
        if (it->role.rfind("dim:", 0) != 0) continue;
        if (primDist(*it, at) <= (it->kind == drawing::PrimitiveKind::Text ? 0.0 : tol)) return it->role.substr(4);
    }
    return {};
}

std::vector<std::string> DimensionTool::objectsAt(const Point2& at) const {
    return active_ || view_->toolActive() ? std::vector<std::string>{} : dimensionsAt(at);
}

QString DimensionTool::caption(const std::string& id) const {
    return text("ui.sel.sheetDimension", {{"name", drawnText({"dim:" + id}, id)}});
}

std::vector<std::string> DimensionTool::rolesOf(const std::string& id) const { return {"dim:" + id}; }

std::vector<std::string> DimensionTool::objectIds() const {
    std::vector<std::string> out;
    if (const SheetRef sh = sheet())
        for (const auto& o : sh->dimensions()) out.push_back(o.id);
    return out;
}

Status DimensionTool::moveBy(const std::string& id, const Point2& d) {
    const SheetRef sh = sheet();
    const doc::SheetDimension* a = dimensionIn(sh, id);
    if (!a) return okStatus();
    Point2 grab(0, 0);
    double len = -1;
    for (const auto& p : view_->graphics().primitives)
        if (p.role == "dim:" + id && p.kind == drawing::PrimitiveKind::Line && p.points.size() == 2 && (p.points[1] - p.points[0]).norm() > len) {
            len = (p.points[1] - p.points[0]).norm();
            grab = (p.points[0] + p.points[1]) / 2;
        }
    if (len < 0) return okStatus();
    doc::SheetDimension dim = *a;
    if (dim.kind == "angle" && dim.refs.size() == 2 && !dim.sector)
        if (auto r = api_drawing::drawingsOf(h_.session()).previewDimension(h_.currentSheet(), dim, std::nullopt)) dim.sector = r->sector;
    auto r = api_drawing::drawingsOf(h_.session()).previewDimension(h_.currentSheet(), dim, grab + d);
    if (!r) return r.error();
    const doc::SheetDimension& placed = r->dimension;
    api::Json def{{"offset", placed.offset}};
    if (placed.kind != "linear" && placed.kind != "arcLength" && !groupKind(placed.kind)) def["angle"] = placed.angle;
    if (placed.sector) def["sector"] = api::Json::array({(*placed.sector)[0], (*placed.sector)[1]});
    return api_drawing::drawingsOf(h_.session()).updateDimension(id, def);
}

Status DimensionTool::deleteObject(const std::string& id) { return api_drawing::drawingsOf(h_.session()).deleteDimension(id); }

void DimensionTool::addMenuItems(const std::string& id, QMenu& menu) {
    const SheetRef sh = sheet();
    const doc::SheetDimension* a = dimensionIn(sh, id);
    if (!a) return;
    if (a->kind == "angle" && a->refs.size() == 2)
        addCommandItem(menu, "actionDimSupplementary", [this, id] {
            if (auto s = api_drawing::drawingsOf(h_.session()).setSupplementaryAngle(id); !s) failed(h_, s.error());
        });
    const auto v = api_drawing::drawingsOf(h_.session()).dimensionVariants(id);
    if (!v) return;
    const bool round = a->kind == "diameter" || a->kind == "radius";
    auto submenu = [&](const char* aspect, const char* title, const std::vector<std::string>& values, const std::string& current,
                       const std::function<api::Json(const std::string&)>& def) {
        if (values.size() < 2) return;
        QMenu* m = menu.addMenu(QString::fromUtf8(txt(title)));
        m->setObjectName(QString("dimMenu_") + aspect);
        for (const auto& val : values) {
            QAction* act = m->addAction(QString::fromUtf8(txt(("ui.dimMenu." + val).c_str())));
            act->setObjectName(QString("dimMenu_%1_%2").arg(aspect, QString::fromStdString(val)));
            act->setCheckable(true);
            act->setChecked(val == current);
            const api::Json d = def(val);
            QObject::connect(act, &QAction::triggered, view_, [this, id, d] {
                if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(id, d); !s) failed(h_, s.error());
            });
        }
    };
    auto field = [](const char* key) {
        return [key](const std::string& val) { return api::Json{{key, val == "auto" ? api::Json(nullptr) : api::Json(val)}}; };
    };
    submenu("arrows", "ui.dimMenu.arrows", v->arrows, a->arrows.value_or("auto"), field("arrows"));
    if (round) {
        submenu("place", "ui.dimMenu.number", v->place, a->shelf ? "shelf" : "line", [](const std::string& val) {
            return api::Json{{"shelf", val == "shelf" ? api::Json(true) : api::Json(nullptr)}};
        });
    } else {
        submenu("place", "ui.dimMenu.number", v->place, a->place.value_or("auto"), field("place"));
    }
    submenu("steps", "ui.dimMenu.steps", v->steps, a->plainSteps ? "plain" : "auto", [](const std::string& val) {
        return api::Json{{"plainSteps", val == "plain" ? api::Json(true) : api::Json(nullptr)}};
    });
    submenu("terminator", "ui.dimMenu.terminator", v->terminator, a->terminator.value_or("auto"), field("terminator"));
    submenu("jog", "ui.dimMenu.radiusLine", v->jog, a->jog ? "jog" : "auto", [](const std::string& val) {
        return api::Json{{"jog", val == "jog" ? api::Json(true) : api::Json(nullptr)}};
    });
    submenu("holeSign", "ui.dimMenu.holeSign", v->holeSign, a->holeSign.value_or("auto"), field("holeSign"));
    submenu("commonShelf", "ui.dimMenu.shelfOf", v->commonShelf, a->commonShelf ? "common" : "auto", [](const std::string& val) {
        return api::Json{{"commonShelf", val == "common" ? api::Json(true) : api::Json(nullptr)}};
    });
    submenu("stagger", "ui.dimMenu.numbers", v->stagger, a->stagger ? "stagger" : "auto", [](const std::string& val) {
        return api::Json{{"stagger", val == "stagger" ? api::Json(true) : api::Json(nullptr)}};
    });
    submenu("tolerance", "ui.dimMenu.tolerance", v->tolerance, a->referenceTolerance ? "shown" : "auto", [](const std::string& val) {
        return api::Json{{"referenceTolerance", val == "shown" ? api::Json(true) : api::Json(nullptr)}};
    });
}

bool DimensionTool::press(const Point2& at) {
    if (active_) return true;
    if (view_->toolActive()) return false;
    if (!groupEdit_.empty()) {
        groupEditClick(at);
        return true;
    }
    const std::string id = dimensionAt(at);
    if (id.empty()) return showUndimensioned_ && (undimensionedAt(at) >= 0 || unplacedMarkAt(at) >= 0);
    select(id);
    pressed_ = true;
    dragging_ = false;
    pressAt_ = at;
    dragId_ = id;
    dragDim_.reset();
    {
        const SheetRef sh = sheet();
        const doc::SheetDimension* a = dimensionIn(sh, id);
        dragText_ = a && a->kind == "linear" && !a->brk && onNumber(id, at);
    }
    return true;
}

bool DimensionTool::onNumber(const std::string& id, const Point2& at) const {
    for (const auto& p : view_->graphics().primitives) {
        if (p.role != "dim:" + id || p.kind != drawing::PrimitiveKind::Text || p.text.empty()) continue;
        size_t cps = 0;
        for (unsigned char ch : p.text) cps += (ch & 0xC0) != 0x80;
        const double h = p.height, w = 0.8 * h * double(cps);
        const Point2 u(std::cos(p.angle), std::sin(p.angle)), v(-u.y(), u.x());
        const Point2 q = at - p.position;
        const double x = q.dot(u), y = q.dot(v);
        const double x0 = p.align.rfind("left", 0) == 0 ? 0.0 : p.align.rfind("right", 0) == 0 ? -w : -w / 2;
        const double pad = tolMm(PICK_CURVE_PX);
        if (x >= x0 - pad && x <= x0 + w + pad && y >= -pad && y <= h + pad) return true;
    }
    return false;
}

void DimensionTool::move(const Point2& at, bool leftDown) {
    if (active_) {
        hover_ = entityAt(at);
        if (!picks_.empty() && !measuring_) updatePreview(at);
        view_->update();
        return;
    }
    if (!leftDown || !pressed_) return;
    if (!dragging_ && (at - pressAt_).norm() * view_->zoom() > DRAG_THRESHOLD_PX) dragging_ = true;
    if (!dragging_) return;
    preview_.clear();
    previewDim_.reset();
    if (!dragDim_) {
        const SheetRef sh = sheet();
        if (const doc::SheetDimension* a = dimensionIn(sh, dragId_)) {
            dragDim_ = *a;
            if (a->kind == "angle" && a->refs.size() == 2 && !a->sector)
                if (auto r = api_drawing::drawingsOf(h_.session()).previewDimension(h_.currentSheet(), *a, std::nullopt)) dragDim_->sector = r->sector;
        }
    }
    if (dragDim_)
        if (auto r = api_drawing::drawingsOf(h_.session()).previewDimension(h_.currentSheet(), *dragDim_, at)) {
            if (dragText_ && r->lineDir.norm() > 0) {
                doc::SheetDimension b = r->dimension;
                const double sh = (at - r->lineMid).dot(r->lineDir);
                if (std::abs(sh) <= drawing::DIM_TEXT_SNAP_MM) b.textShift.reset();
                else b.textShift = sh;
                if (auto r2 = api_drawing::drawingsOf(h_.session()).previewDimension(h_.currentSheet(), b, std::nullopt)) r = std::move(r2);
            }
            preview_ = std::move(r->primitives);
            previewDim_ = r->dimension;
        }
    view_->update();
}

void DimensionTool::release(const Point2& at) {
    if (active_) {
        clickPlace(at);
        return;
    }
    pressed_ = false;
    dragDim_.reset();
    if (!dragging_) return;
    dragging_ = false;
    const auto placed = previewDim_;
    preview_.clear();
    previewDim_.reset();
    view_->update();
    if (!placed) return;
    api::Json def{{"offset", placed->offset}};
    if (placed->kind != "linear" && placed->kind != "arcLength" && !groupKind(placed->kind)) def["angle"] = placed->angle;
    if (placed->sector) def["sector"] = api::Json::array({(*placed->sector)[0], (*placed->sector)[1]});
    if (dragText_) def["textShift"] = placed->textShift ? api::Json(*placed->textShift) : api::Json(nullptr);
    if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(dragId_, def); !s) failed(h_, s.error());
}

void DimensionTool::clickPlace(const Point2& at) {
    std::optional<Pick> ent;
    QString cycleMsg;
    struct ShowLast {
        const SheetHost& h;
        const QString& msg;
        ~ShowLast() {
            if (!msg.isEmpty()) status(h, msg);
        }
    } showLast{h_, cycleMsg};
    {
        const std::vector<Pick> cands = entitiesAt(at);
        std::vector<std::string> keys;
        for (const auto& p : cands) keys.push_back(pickKey(p));
        const bool alt = view_->clickModifiers() & Qt::AltModifier;
        const QPoint px = view_->sheetToWidget(at).toPoint();
        const bool same = alt && lastPickCycled_ && !picks_.empty() && lineCycle_.samePoint(px, keys);
        const auto st = lineCycle_.click(px, keys, same, alt);
        if (st.pick) ent = cands[size_t(st.index)];
        if (ent) ent->at = at;
        if (same && st.cycled) picks_.pop_back();
        lastPickCycled_ = st.cycled;
        if (st.cycled) {
            using K = drawing::ViewEntity::Kind;
            const SheetRef sh = sheet();
            std::string vname = ent->view;
            if (sh)
                for (const auto& v : sh->views())
                    if (v.id() == ent->view && !v.name().empty()) vname = v.name();
            const ObjectKind k = ent->e.ref == "axis" || ent->e.ref == "center" ? ObjectKind::Centerline
                                 : ent->e.kind == K::Point                    ? ObjectKind::Vertex
                                 : ent->e.kind == K::Circle || ent->e.kind == K::Arc ? ObjectKind::CircularEdge
                                                                                     : ObjectKind::Edge;
            const QString name = QString::fromStdString(vname) + ": " + objectKindCaption(k);
            cycleMsg = text("ui.sel.cycle", {{"name", text("ui.sel.sheetLine", {{"name", name}})}, {"k", QString::number(st.index + 1)},
                                             {"n", QString::number(st.count)}});
        }
    }
    if (measuring_) {
        clickMeasure(ent);
        return;
    }
    const bool same = ent && !picks_.empty() && std::any_of(picks_.begin(), picks_.end(), [&](const Pick& p) {
                          return p.view == ent->view && p.e.ref == ent->e.ref && p.e.name == ent->e.name && p.e.side == ent->e.side;
                      });
    if (!group_.empty() && (picks_.size() < 2 || (ent && !same && ent->view == picks_.front().view))) {
        if (!ent || same) return;
        if (!picks_.empty() && ent->view != picks_.front().view) picks_.clear();
        picks_.push_back(*ent);
        updatePreview(at);
        view_->update();
        return;
    }
    if (picks_.empty()) {
        if (!ent) return;
        picks_.push_back(*ent);
        updatePreview(at);
        view_->update();
        return;
    }
    if (!group_.empty() && ent && !same && ent->view != picks_.front().view) {
        picks_.assign(1, *ent);
        updatePreview(at);
        view_->update();
        return;
    }
    if (ent && !same && ent->view != picks_.front().view) {
        picks_.assign(1, *ent);
        updatePreview(at);
        view_->update();
        return;
    }
    if (ent && !same && picks_.size() == 1) {
        picks_.push_back(*ent);
        updatePreview(at);
        view_->update();
        return;
    }
    auto pointLikeEnt = [](const drawing::ViewEntity& e) {
        using K = drawing::ViewEntity::Kind;
        return e.kind == K::Point || e.kind == K::Circle || e.kind == K::Arc;
    };
    if (ent && !same && picks_.size() == 2 && pointLikeEnt(picks_[0].e) && pointLikeEnt(picks_[1].e) && pointLikeEnt(ent->e)) {
        picks_.push_back(*ent);
        updatePreview(at);
        view_->update();
        return;
    }
    updatePreview(at);
    if (!previewDim_) return;
    const doc::SheetDimension& pa = *previewDim_;
    api::Json refs = api::Json::array();
    for (const auto& rf : pa.refs) {
        api::Json rj{{rf.kind, rf.name}};
        if (rf.side != 0) rj["side"] = rf.side;
        if (const size_t i = size_t(refs.size()); !rf.arc.empty() && pa.kind == "linear" && i < picks_.size() && rimRef(picks_[i].e))
            rj["arc"] = rf.arc;
        if (rf.at) rj["at"] = *rf.at;
        refs.push_back(rj);
    }
    api::Json def{{"kind", pa.kind}, {"view", pa.view}, {"refs", refs}, {"offset", pa.offset}};
    if (pa.kind == "linear" || groupKind(pa.kind)) def["orientation"] = pa.orientation;
    else if (!groupKind(pa.kind)) def["angle"] = pa.angle;
    if (pa.sector) def["sector"] = api::Json::array({(*pa.sector)[0], (*pa.sector)[1]});
    auto r = api_drawing::drawingsOf(h_.session()).addDimension(h_.currentSheet(), def);
    resetPicks();
    if (!r) {
        failed(h_, r.error());
        return;
    }
    select(*r);
}

void DimensionTool::paint(QPainter& p) {
    for (const auto& u : undimensioned_) drawPrims(p, *view_, u.primitives, COLOR_SK_UNDER.color);
    for (const auto& u : unplacedMarks_) drawPrims(p, *view_, u.primitives, COLOR_SK_UNDER.color);
    if (!selected_.empty() && !dragging_) {
        std::vector<drawing::Primitive> sel;
        for (const auto& pr : view_->graphics().primitives)
            if (pr.role == "dim:" + selected_) sel.push_back(pr);
        drawPrims(p, *view_, sel, COLOR_SELECTED.color);
    }
    for (const auto& pk : picks_) drawPrims(p, *view_, entityPrims(pk.e), COLOR_SELECTED.color);
    if (hover_) drawPrims(p, *view_, entityPrims(hover_->e), COLOR_HOVER.color);
    drawPrims(p, *view_, preview_, COLOR_HOVER.color);
}

std::optional<drawing::ViewEntity> DimensionTool::arcEntityOf(const doc::SheetDimension& a) const {
    if (a.refs.size() != 1) return std::nullopt;
    const auto& rf = a.refs.front();
    for (const auto& e : entitiesOf(a.view))
        if (e.ref == rf.kind && e.name == rf.name && e.side == rf.side && e.kind == drawing::ViewEntity::Kind::Arc) return e;
    return std::nullopt;
}

void DimensionTool::refreshBar() {
    const SheetRef sh = sheet();
    const doc::SheetDimension* a = dimensionIn(sh, selected_);
    bar_->setVisible(a != nullptr);
    if (!a) return;
    {
        const QSignalBlocker b(type_);
        type_->clear();
        if (groupKind(a->kind)) {
            for (const auto& t : GROUP_TYPES) type_->addItem(QString::fromUtf8(txt(t[1])), QString(t[0]));
        } else if (a->kind == "linear") {
            for (const auto& t : LINEAR_TYPES) type_->addItem(QString::fromUtf8(txt(t[1])), QString(t[0]));
        } else if (a->refs.size() == 1 && arcEntityOf(*a)) {
            for (const auto& t : ARC_TYPES) type_->addItem(QString::fromUtf8(txt(t[1])), QString(t[0]));
        } else if (a->kind == "angle") {
            type_->addItem(txt("ui.drawingDim.angular"), QString("angle"));
        } else if (a->kind == "arcLength") {
            type_->addItem(txt("ui.common.arcLength"), QString("arcLength"));
        } else if (a->kind == "pathLength") {
            type_->addItem(txt("ui.drawingDim.pathLength"), QString("pathLength"));
        } else {
            for (const auto& t : CIRCLE_TYPES) type_->addItem(QString::fromUtf8(txt(t[1])), QString(t[0]));
        }
        type_->setEnabled(type_->count() > 1);
        type_->setCurrentIndex(std::max(0, type_->findData(QString::fromStdString(a->kind == "linear" ? a->orientation : a->kind))));
    }
    for (int i = 0; i < 2; ++i) {
        bool rim = false;
        if (a->kind == "linear" && a->refs.size() == 2) {
            const auto& rf = a->refs[size_t(i)];
            for (const auto& e : entitiesOf(a->view))
                if (e.ref == rf.kind && e.name == rf.name && e.side == rf.side && rimRef(e)) rim = true;
        }
        form_->setRowVisible(arc_[i], rim);
        if (!rim) continue;
        const std::string& arc = a->refs[size_t(i)].arc;
        arc_[i]->setCurrent(arc.empty() ? QString("center") : QString::fromStdString(arc));
    }
    auto setField = [](QLineEdit* e, const std::optional<std::string>& v, const QString& hint) {
        const QString t = v ? QString::fromStdString(*v) : QString();
        if (!(e->hasFocus() && e->isModified()) && e->text() != t) e->setText(t);
        e->setPlaceholderText(hint);
    };
    doc::SheetDimension plain = *a;
    plain.prefix = std::string();
    plain.text.reset();
    plain.suffix.reset();
    QString measured;
    bool modelTolerance = false;
    if (auto r = api_drawing::drawingsOf(h_.session()).previewDimension(h_.currentSheet(), plain, std::nullopt)) {
        measured = QString::fromStdString(r->text);
        modelTolerance = r->modelTolerance;
    }
    {
        const QSignalBlocker b1(tolerance_), b2(break_);
        tolerance_->setEnabled(modelTolerance);
        const std::string tm = a->tolerance.value_or(std::string());
        tolerance_->setCurrentIndex(std::max(0, tolerance_->findData(QString::fromStdString(tm == "fieldDeviations" ? std::string() : tm))));
        break_->setEnabled(a->kind == "linear" || a->kind == "diameter");
        break_->setChecked(a->brk);
        const QSignalBlocker b5(bisector_);
        bisector_->setEnabled(a->kind == "arcLength");
        bisector_->setChecked(a->bisector);
        const QSignalBlocker b6(shelf_);
        shelf_->setEnabled(a->kind == "diameter" || a->kind == "radius");
        shelf_->setChecked(a->shelf);
        const QSignalBlocker b4(exact_);
        exact_->setChecked(a->exact);
        const QSignalBlocker b7(reference_);
        reference_->setChecked(a->reference);
        const QSignalBlocker b8(notToScale_), b9(limit_), b10(sign_);
        notToScale_->setChecked(a->notToScale);
        limit_->setCurrentIndex(std::max(0, limit_->findData(QString::fromStdString(a->limit.value_or(std::string())))));
        sign_->setCurrentIndex(std::max(0, sign_->findData(QString::fromStdString(a->sign.value_or(std::string())))));
        if (a->exact) tolerance_->setEnabled(false);
        const bool grp = groupKind(a->kind);
        exact_->setEnabled(!grp);
        local_->setEnabled(!grp);
        for (auto* b : {grpAdd_, grpRemove_, grpBase_}) b->parentWidget()->setVisible(grp);
        const QSignalBlocker b3(local_);
        local_->setChecked(a->fit.has_value());
        fit_->widget()->setEnabled(a->fit.has_value());
        const bool angle = a->kind == "angle";
        if (fit_->angular() != angle) {
            const QSignalBlocker b4(fit_->widget());
            fit_->setAngular(angle);
            fit_->setAngleClassAllowed(angle);
        }
        const QString f = a->fit ? app_widgets::ToleranceField::record(*a->fit, angle) : QString();
        if (!(fit_->widget()->hasFocus() && fit_->widget()->isModified()) && fit_->widget()->text() != f) fit_->setTolerance(a->fit ? &*a->fit : nullptr);
    }
    setField(prefix_, a->prefix,
             a->kind == "diameter"    ? QString::fromUtf8("\xC3\x98")
             : a->kind == "radius"    ? QString("R")
             : a->kind == "arcLength" ? QString::fromUtf8("\xE2\x8C\x92")
                                      : QString());
    setField(text_, a->text, measured);
    setField(suffix_, a->suffix, QString());
}

void DimensionTool::applyText(QLineEdit* e, const char* field) {
    if (!e->isModified()) return;
    const SheetRef sh = sheet();
    const doc::SheetDimension* a = dimensionIn(sh, selected_);
    e->setModified(false);
    if (!a) return;
    const std::string v = e->text().trimmed().toStdString();
    const std::string f = field;
    const std::optional<std::string>& cur = f == "prefix" ? a->prefix : f == "text" ? a->text : a->suffix;
    if (v.empty() ? !cur : cur && *cur == v) return;
    const api::Json def{{field, v.empty() ? api::Json(nullptr) : api::Json(v)}};
    if (auto s = api_drawing::drawingsOf(h_.session()).updateDimension(selected_, def); !s) {
        failed(h_, s.error());
        refreshBar();
    }
}

}
