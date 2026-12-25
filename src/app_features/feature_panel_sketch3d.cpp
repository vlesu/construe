// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel_sketch3d.h"

#include "app_features/panel_model.h"
#include "app_widgets/choice_box.h"
#include "app_widgets/expr_field_api.h"
#include "app_widgets/messages.h"
#include "api/core.h"
#include "api_variables/variables.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>

#include <algorithm>
#include <cmath>
#include <set>

namespace construe::app {

namespace {

constexpr int ARC_SAMPLES = 24;
constexpr int SPLINE_SAMPLES = 48;
constexpr double COLLINEAR_EPS = 1e-9;
constexpr int ID_ROLE = Qt::UserRole + 1;

struct Command {
    const char* type;
    const char* name;
    const char* label;
};
const Command COMMANDS[] = {{"coincident", "sketch3dCoincident", "ui.sketch3d.coincident"},
                            {"alongX", "sketch3dAlongX", "ui.sketch3d.alongX"},
                            {"alongY", "sketch3dAlongY", "ui.sketch3d.alongY"},
                            {"alongZ", "sketch3dAlongZ", "ui.sketch3d.alongZ"},
                            {"parallel", "sketch3dParallel", "ui.sketch3d.parallel"},
                            {"perpendicular", "sketch3dPerpendicular", "ui.sketch3d.perpendicular"},
                            {"tangent", "sketch3dTangent", "ui.sketch3d.tangent"},
                            {"pointOnCurve", "sketch3dOnCurve", "ui.sketch3d.onCurve"},
                            {"fix", "sketch3dFix", "ui.sketch3d.fix"},
                            {"dimension", "sketch3dDimension", "ui.sketch3d.dimension"},
                            {"delete", "sketch3dDelete", "ui.sketch3d.delete"}};

QVector3D q3(const Json& p) { return QVector3D(p.value("x", 0.0f), p.value("y", 0.0f), p.value("z", 0.0f)); }

std::optional<QVector3D> circumcenter(const QVector3D& a, const QVector3D& b, const QVector3D& c) {
    const QVector3D ab = b - a, ac = c - a, n = QVector3D::crossProduct(ab, ac);
    const double nn = QVector3D::dotProduct(n, n);
    if (nn <= COLLINEAR_EPS * std::max(1.0, double(ab.lengthSquared() * ac.lengthSquared()))) return std::nullopt;
    const QVector3D t = (QVector3D::crossProduct(n, ab) * ac.lengthSquared() + QVector3D::crossProduct(ac, n) * ab.lengthSquared()) / float(2 * nn);
    return a + t;
}

template <class Pred>
void eraseIf(Json& a, Pred drop) {
    Json kept = Json::array();
    for (const auto& x : a)
        if (!drop(x)) kept.push_back(x);
    a = std::move(kept);
}

}

Sketch3dPanel::Sketch3dPanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.common.sketch3d"), parent, Profiles::Hidden) {
    setObjectName("sketch3dPanel");
    tool_ = new ChoiceBox({{"line", txt("ui.sketch3d.line"), "sketch3dTool_line"},
                           {"arc", txt("ui.sketch3d.arc"), "sketch3dTool_arc"},
                           {"spline", txt("ui.sketch3d.spline"), "sketch3dTool_spline"},
                           {"point", txt("ui.sketch3d.point"), "sketch3dTool_point"}});
    tool_->setObjectName("sketch3dTool");
    form_->addRow(txt("ui.sketch3d.tool"), tool_);
    connect(tool_, &ChoiceBox::chosen, this, [this] { finishChain(); });
    list_ = new QListWidget;
    list_->setObjectName("sketch3dItems");
    list_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    form_->addRow(txt("ui.sketch3d.items"), list_);
    connect(list_, &QListWidget::itemSelectionChanged, this, [this] { selectedChanged(); });
    auto* grid = new QGridLayout;
    int i = 0;
    for (const auto& c : COMMANDS) {
        auto* b = new QPushButton(txt(c.label));
        b->setObjectName(c.name);
        const std::string type = c.type;
        connect(b, &QPushButton::clicked, this, [this, type] { apply(type); });
        grid->addWidget(b, i / 3, i % 3);
        commands_.push_back(b);
        ++i;
    }
    form_->addRow(QString(), grid);
    value_ = newPlainDimensionField("", expr::LENGTH);
    value_->widget()->setObjectName("sketch3dValue");
    form_->addRow(txt("ui.sketch3d.value"), dimRow(value_->widget()));
    connect(value_->widget(), &QLineEdit::editingFinished, this, [this] {
        const auto sel = selection();
        if (sel.size() != 1) return;
        for (auto& c : constraints_)
            if (c.value("id", std::string()) == sel.front() && c.contains("value") && c["value"].get<std::string>() != value_->expression()) {
                c["value"] = value_->expression();
                rebuildList();
                changed();
            }
    });
    state_ = new QLabel;
    state_->setObjectName("sketch3dState");
    form_->addRow(txt("ui.sketch3d.state"), state_);
    constraintsSection_ = addSectionOf("sketch3dConstraints", "ui.panelSection.constraints", {commands_.front(), value_->widget()});
    constraintsSection_->setAvailable(false);
}

void Sketch3dPanel::startNew(const std::optional<std::string>&) {
    editing_.reset();
    title_->setText(baseTitle_);
    banner_->hide();
    sketch_.clear();
    regions_.reset();
    entities_ = Json::array();
    constraints_ = Json::array();
    next_ = 1;
    anchor_.reset();
    pending_.clear();
    tool_->setCurrent("line");
    status_ = sketch::SketchStatus::UnderConstrained;
    dof_ = -1;
    rebuildList();
    constraintsSection_->setAvailable(false);
    changed();
}

void Sketch3dPanel::startEdit(const std::string& featureId) {
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Sketch3d) return;
    startNew(std::nullopt);
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    const Json& def = f->pattern()->def();
    entities_ = def.value("entities", Json::array());
    constraints_ = def.value("constraints", Json::array());
    rebuildList();
    constraintsSection_->setAvailable(false);
    changed();
}

Json Sketch3dPanel::definition() const { return {{"type", "sketch3d"}, {"entities", entities_}, {"constraints", constraints_}}; }

bool Sketch3dPanel::canAccept() const { return !entities_.empty(); }

QString Sketch3dPanel::needed() const {
    const std::string t = tool();
    if (t == "arc") return txt(pending_.empty() ? "ui.sketch3d.arcStart" : pending_.size() == 1 ? "ui.sketch3d.arcEnd" : "ui.sketch3d.arcThrough");
    if (t == "spline") return txt(pending_.empty() ? "ui.sketch3d.splineFirst" : "ui.sketch3d.splineNext");
    if (t == "point") return txt("ui.sketch3d.pointNext");
    return txt(anchor_ ? "ui.sketch3d.lineNext" : "ui.sketch3d.lineFirst");
}

std::string Sketch3dPanel::tool() const { return tool_->current().toStdString(); }

void Sketch3dPanel::setTool(const std::string& t) {
    tool_->setCurrent(QString::fromStdString(t));
    finishChain();
}

const Json* Sketch3dPanel::entity(const std::string& id) const {
    for (const auto& e : entities_)
        if (e.value("id", std::string()) == id) return &e;
    return nullptr;
}

std::optional<QVector3D> Sketch3dPanel::pointAt(const std::string& id) const {
    const Json* e = entity(id);
    if (!e || e->value("type", std::string()) != "point") return std::nullopt;
    return q3(*e);
}

Sketch3dView Sketch3dPanel::view() const {
    Sketch3dView v;
    for (const auto& e : entities_)
        if (e.value("type", std::string()) == "point") v.points[e["id"].get<std::string>()] = q3(e);
    auto at = [&](const Json& e, const char* k) { return v.points.count(e.value(k, std::string())) ? v.points.at(e[k].get<std::string>()) : QVector3D(); };
    for (const auto& e : entities_) {
        const std::string t = e.value("type", std::string());
        if (t == "line") v.curves.push_back({at(e, "p1"), at(e, "p2")});
        if (t == "arc") {
            const QVector3D c = at(e, "center"), s = at(e, "start"), en = at(e, "end");
            const QVector3D r0 = s - c, n = QVector3D::crossProduct(r0, en - c).normalized(), y = QVector3D::crossProduct(n, r0);
            const double sweep = std::atan2(double(QVector3D::dotProduct(n, QVector3D::crossProduct(r0, en - c))), double(QVector3D::dotProduct(r0, en - c)));
            std::vector<QVector3D> pl;
            for (int k = 0; k <= ARC_SAMPLES; ++k) {
                const double a = sweep * k / ARC_SAMPLES;
                pl.push_back(c + r0 * float(std::cos(a)) + y * float(std::sin(a)));
            }
            v.curves.push_back(std::move(pl));
        }
        if (t == "spline") {
            std::vector<QVector3D> P;
            for (const auto& q : e.value("poles", Json::array())) P.push_back(v.points.count(q.get<std::string>()) ? v.points.at(q.get<std::string>()) : QVector3D());
            std::vector<QVector3D> pl;
            for (int k = 0; k <= SPLINE_SAMPLES && !P.empty(); ++k) {
                std::vector<QVector3D> w = P;
                const float s = float(k) / SPLINE_SAMPLES;
                for (size_t r = 1; r < w.size(); ++r)
                    for (size_t j = 0; j + r < w.size(); ++j) w[j] = w[j] * (1 - s) + w[j + 1] * s;
                pl.push_back(w.front());
            }
            v.curves.push_back(std::move(pl));
        }
    }
    v.anchor = anchor_;
    if (!anchor_ && !pending_.empty()) v.anchor = pending_.back();
    return v;
}

std::string Sketch3dPanel::newId() {
    std::set<std::string> used;
    for (const auto& e : entities_) used.insert(e.value("id", std::string()));
    std::string id;
    do id = "t" + std::to_string(next_++);
    while (used.count(id));
    return id;
}

void Sketch3dPanel::addConstraint(Json c) {
    c["id"] = "k" + std::to_string(next_++);
    constraints_.push_back(std::move(c));
}

std::string Sketch3dPanel::pointFor(const Sketch3dPlace& p) {
    if (p.kind == Sketch3dPlace::Kind::Point) return p.ref;
    const std::string id = newId();
    entities_.push_back({{"id", id}, {"type", "point"}, {"x", double(p.at.x())}, {"y", double(p.at.y())}, {"z", double(p.at.z())}});
    if (p.kind == Sketch3dPlace::Kind::Vertex) addConstraint({{"type", "onVertex"}, {"refs", Json::array({id})}, {"vertex", p.ref}});
    if (p.kind == Sketch3dPlace::Kind::Origin) addConstraint({{"type", "fix"}, {"refs", Json::array({id})}, {"target", Json::array({0, 0, 0})}});
    return id;
}

void Sketch3dPanel::place(const Sketch3dPlace& p) {
    const std::string t = tool();
    if (t == "point") {
        if (p.kind != Sketch3dPlace::Kind::Point) pointFor(p);
    } else if (t == "line") {
        const std::string q = pointFor(p);
        if (anchor_ && *anchor_ != q) {
            const std::string line = newId();
            entities_.push_back({{"id", line}, {"type", "line"}, {"p1", *anchor_}, {"p2", q}});
            if (p.kind == Sketch3dPlace::Kind::Axis) addConstraint({{"type", p.axis == 0 ? "alongX" : p.axis == 1 ? "alongY" : "alongZ"}, {"refs", Json::array({line})}});
        }
        anchor_ = q;
    } else if (t == "arc") {
        pending_.push_back(pointFor(p));
        if (pending_.size() == 3) {
            const auto a = pointAt(pending_[0]), b = pointAt(pending_[1]), m = pointAt(pending_[2]);
            const auto c = a && b && m ? circumcenter(*a, *b, *m) : std::nullopt;
            if (c) {
                const std::string center = pointFor({Sketch3dPlace::Kind::Free, *c, {}, -1});
                entities_.push_back({{"id", newId()}, {"type", "arc"}, {"center", center}, {"start", pending_[0]}, {"end", pending_[1]}});
            }
            const std::string through = pending_[2];
            bool used = through == pending_[0] || through == pending_[1];
            for (const auto& e : entities_)
                for (const char* k : {"p1", "p2", "start", "end", "center"}) used = used || e.value(k, std::string()) == through;
            for (const auto& cs : constraints_)
                for (const auto& r : cs.value("refs", Json::array())) used = used || r == through;
            if (!used) eraseIf(entities_, [&](const Json& e) { return e.value("id", std::string()) == through; });
            pending_.clear();
        }
    } else if (t == "spline") {
        pending_.push_back(pointFor(p));
    }
    rebuildList();
    changed();
}

void Sketch3dPanel::finishChain() {
    if (tool() == "spline" && pending_.size() >= 2) {
        Json poles = Json::array();
        for (const auto& q : pending_) poles.push_back(q);
        entities_.push_back({{"id", newId()}, {"type", "spline"}, {"poles", poles}});
    }
    anchor_.reset();
    pending_.clear();
    rebuildList();
    changed();
}

std::vector<std::string> Sketch3dPanel::selection() const {
    std::vector<std::string> out;
    for (int r = 0; r < list_->count(); ++r)
        if (list_->item(r)->isSelected()) out.push_back(list_->item(r)->data(ID_ROLE).toString().toStdString());
    return out;
}

void Sketch3dPanel::selectItems(const std::vector<std::string>& ids) {
    for (int r = 0; r < list_->count(); ++r) {
        const std::string id = list_->item(r)->data(ID_ROLE).toString().toStdString();
        list_->item(r)->setSelected(std::find(ids.begin(), ids.end(), id) != ids.end());
    }
}

void Sketch3dPanel::selectedChanged() {
    const auto sel = selection();
    const bool before = constraintsSection_->available();
    constraintsSection_->setAvailable(!sel.empty());
    if (!sel.empty() && !before) constraintsSection_->setExpanded(true);
    value_->widget()->clear();
    value_->widget()->setEnabled(false);
    if (sel.size() != 1) return;
    for (const auto& c : constraints_)
        if (c.value("id", std::string()) == sel.front() && c.contains("value")) {
            value_->setDim(c.value("type", std::string()) == "angle" ? expr::ANGLE : expr::LENGTH);
            value_->widget()->setText(QString::fromStdString(c["value"].get<std::string>()));
            value_->widget()->setEnabled(true);
        }
}

bool Sketch3dPanel::apply(const std::string& command) {
    const auto sel = selection();
    auto typeOf = [&](const std::string& id) {
        const Json* e = entity(id);
        return e ? e->value("type", std::string()) : std::string();
    };
    std::vector<std::string> pts, lines, curves;
    for (const auto& id : sel) {
        const std::string t = typeOf(id);
        if (t == "point") pts.push_back(id);
        if (t == "line") lines.push_back(id);
        if (t == "line" || t == "arc" || t == "spline") curves.push_back(id);
    }
    auto len = [&](const std::string& a, const std::string& b) { return double((*pointAt(a) - *pointAt(b)).length()); };
    auto mm = [&](double v) { return (plainNumber(v) + " mm").toStdString(); };
    Json c;
    if (command == "delete") {
        std::set<std::string> gone(sel.begin(), sel.end());
        for (bool more = true; more;) {
            more = false;
            for (const auto& e : entities_) {
                const std::string id = e.value("id", std::string());
                if (gone.count(id)) continue;
                bool uses = false;
                for (const char* k : {"p1", "p2", "start", "end", "center"}) uses = uses || gone.count(e.value(k, std::string()));
                for (const auto& q : e.value("poles", Json::array())) uses = uses || gone.count(q.get<std::string>());
                if (uses) gone.insert(id), more = true;
            }
        }
        eraseIf(entities_, [&](const Json& e) { return gone.count(e.value("id", std::string())) > 0; });
        eraseIf(constraints_, [&](const Json& k) {
            if (gone.count(k.value("id", std::string()))) return true;
            for (const auto& r : k.value("refs", Json::array()))
                if (gone.count(r.get<std::string>())) return true;
            return false;
        });
        if (anchor_ && gone.count(*anchor_)) anchor_.reset();
    } else if (command == "dimension") {
        if (lines.size() == 1 && sel.size() == 1) {
            const Json* e = entity(lines[0]);
            c = Json{{"type", "length"}, {"refs", Json::array({lines[0]})}, {"value", mm(len((*e)["p1"], (*e)["p2"]))}};
        } else if (pts.size() == 2 && sel.size() == 2) {
            c = Json{{"type", "distance"}, {"refs", Json::array({pts[0], pts[1]})}, {"value", mm(len(pts[0], pts[1]))}};
        } else if (sel.size() == 1 && typeOf(sel[0]) == "arc") {
            const Json* e = entity(sel[0]);
            c = Json{{"type", "radius"}, {"refs", Json::array({sel[0]})}, {"value", mm(len((*e)["center"], (*e)["start"]))}};
        } else if (lines.size() == 2 && sel.size() == 2) {
            const Json *a = entity(lines[0]), *b = entity(lines[1]);
            const QVector3D u = *pointAt((*a)["p2"]) - *pointAt((*a)["p1"]), v = *pointAt((*b)["p2"]) - *pointAt((*b)["p1"]);
            const double deg = std::atan2(double(QVector3D::crossProduct(u, v).length()), double(QVector3D::dotProduct(u, v))) * 180 / std::acos(-1.0);
            c = Json{{"type", "angle"}, {"refs", Json::array({lines[0], lines[1]})}, {"value", (plainNumber(deg) + " deg").toStdString()}};
        } else {
            return false;
        }
    } else if (command == "coincident" && pts.size() == 2 && sel.size() == 2) {
        c = Json{{"type", "coincident"}, {"refs", Json::array({pts[0], pts[1]})}};
    } else if ((command == "alongX" || command == "alongY" || command == "alongZ") && lines.size() == 1 && sel.size() == 1) {
        c = Json{{"type", command}, {"refs", Json::array({lines[0]})}};
    } else if ((command == "parallel" || command == "perpendicular") && lines.size() == 2 && sel.size() == 2) {
        c = Json{{"type", command}, {"refs", Json::array({lines[0], lines[1]})}};
    } else if (command == "tangent" && curves.size() == 2 && sel.size() == 2) {
        c = Json{{"type", "tangent"}, {"refs", Json::array({curves[0], curves[1]})}};
    } else if (command == "pointOnCurve" && pts.size() == 1 && curves.size() == 1 && sel.size() == 2) {
        c = Json{{"type", "pointOnCurve"}, {"refs", Json::array({pts[0], curves[0]})}};
    } else if (command == "fix" && pts.size() == 1 && sel.size() == 1) {
        const QVector3D p = *pointAt(pts[0]);
        c = Json{{"type", "fix"}, {"refs", Json::array({pts[0]})}, {"target", Json::array({double(p.x()), double(p.y()), double(p.z())})}};
    } else {
        return false;
    }
    std::string added;
    if (!c.is_null()) {
        addConstraint(c);
        added = constraints_.back()["id"];
    }
    rebuildList();
    if (!added.empty()) selectItems({added});
    changed();
    return true;
}

void Sketch3dPanel::rebuildList() {
    const auto sel = selection();
    QSignalBlocker block(list_);
    list_->clear();
    auto row = [&](const std::string& id, const QString& text) {
        auto* it = new QListWidgetItem(text);
        it->setData(ID_ROLE, QString::fromStdString(id));
        list_->addItem(it);
    };
    for (const auto& e : entities_) {
        const std::string id = e.value("id", std::string()), t = e.value("type", std::string());
        row(id, QString::fromUtf8(txt(("ui.sketch3d." + t).c_str())) + " " + QString::fromStdString(id));
    }
    for (const auto& c : constraints_) {
        QStringList refs;
        for (const auto& r : c.value("refs", Json::array())) refs << QString::fromStdString(r.get<std::string>());
        QString label = QString::fromUtf8(txt(("ui.sketch3d.c." + c.value("type", std::string())).c_str())) + " (" + refs.join(", ") + ")";
        if (c.contains("value")) label += " = " + QString::fromStdString(c["value"].get<std::string>());
        row(c.value("id", std::string()), label);
    }
    selectItems(sel);
}

void Sketch3dPanel::previewSolved(sketch::SketchStatus status, int dof, const std::map<std::string, Point3>& points) {
    status_ = status;
    dof_ = dof;
    const bool solved = status == sketch::SketchStatus::FullyConstrained || status == sketch::SketchStatus::UnderConstrained ||
                        status == sketch::SketchStatus::OverConstrainedRedundant;
    if (solved)
        for (auto& e : entities_)
            if (const auto it = points.find(e.value("id", std::string())); it != points.end() && e.value("type", std::string()) == "point")
                e["x"] = it->second.x(), e["y"] = it->second.y(), e["z"] = it->second.z();
    refreshLabels();
}

QString Sketch3dPanel::stateText() const {
    if (dof_ < 0) return {};
    switch (status_) {
        case sketch::SketchStatus::FullyConstrained: return txt("ui.sketch3d.full");
        case sketch::SketchStatus::UnderConstrained: return text("ui.sketch3d.under", {{"dof", QString::number(dof_)}});
        case sketch::SketchStatus::OverConstrainedRedundant: return txt("ui.sketch3d.redundant");
        case sketch::SketchStatus::Conflict: return txt("ui.sketch3d.conflict");
        case sketch::SketchStatus::NotConverged:
        case sketch::SketchStatus::Error: return txt("ui.sketch3d.error");
    }
    return {};
}

void Sketch3dPanel::updateLabels() {
    FeaturePanel::updateLabels();
    state_->setText(stateText());
    if (value_->widget()->isEnabled()) showExprState(value_, value_->widget()->text().contains("deg") ? expr::ANGLE : expr::LENGTH);
}

}
