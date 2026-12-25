// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_panel_frame.h"

#include "app_features/widgets.h"
#include "app_features/panel_model.h"
#include "app_features/properties_panel_api.h"
#include "app_widgets/messages.h"

#include "app_widgets/theme.h"
#include "api_library/parts.h"
#include "api_assembly/assembly_state.h"
#include "api_library/catalogs.h"
#include "api_sketch/sketch.h"
#include "api/core.h"
#include "sketch/data.h"
#include "sketch/sketch3d.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QPainterPath>
#include <QHBoxLayout>
#include <QPainter>
#include <QSignalBlocker>

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <set>

namespace construe::app {

namespace {

constexpr double CHAIN_TOL = 1e-6;

constexpr std::pair<const char*, const char*> BBOX_ANCHORS[] = {
    {"tl", "ui.frame.anchor.tl"}, {"tc", "ui.frame.anchor.tc"}, {"tr", "ui.frame.anchor.tr"},
    {"ml", "ui.frame.anchor.ml"}, {"mc", "ui.frame.anchor.mc"}, {"mr", "ui.frame.anchor.mr"},
    {"bl", "ui.frame.anchor.bl"}, {"bc", "ui.frame.anchor.bc"}, {"br", "ui.frame.anchor.br"}};
constexpr std::pair<const char*, const char*> CORNERS[] = {
    {"miter", "ui.frame.corner.miter"}, {"butt1", "ui.frame.corner.butt1"}, {"butt2", "ui.frame.corner.butt2"}, {"none", "ui.frame.corner.none"}};

void selectData(QComboBox* box, const QString& data) {
    const int i = box->findData(data);
    box->setCurrentIndex(i);
}

std::string jsonText(const Json& v, const std::string& def) { return v.is_string() ? v.get<std::string>() : def; }

}

FrameSectionPreview::FrameSectionPreview(QWidget* parent) : QWidget(parent) {
    setObjectName("frameSectionPreview");
    setMinimumHeight(110);
}

void FrameSectionPreview::setPreview(std::optional<api::FrameProfilePreview> p) {
    preview_ = std::move(p);
    update();
}

void FrameSectionPreview::setCurrent(const std::string& anchor) {
    if (anchor == current_) return;
    current_ = anchor;
    update();
}

void FrameSectionPreview::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), palette().base());
    if (!preview_ || preview_->loops.empty()) return;
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    auto grow = [&](const Point2& q) { x0 = std::min(x0, q.x()), x1 = std::max(x1, q.x()), y0 = std::min(y0, q.y()), y1 = std::max(y1, q.y()); };
    for (const auto& l : preview_->loops)
        for (const auto& q : l) grow(q);
    for (const auto& a : preview_->anchors) grow(a.point);
    constexpr double MARGIN = 12;
    const double sx = (width() - 2 * MARGIN) / std::max(x1 - x0, 1e-9), sy = (height() - 2 * MARGIN) / std::max(y1 - y0, 1e-9);
    const double sc = std::min(sx, sy);
    const double ox = (width() - sc * (x1 - x0)) / 2, oy = (height() - sc * (y1 - y0)) / 2;
    auto map = [&](const Point2& q) { return QPointF(ox + sc * (q.x() - x0), height() - (oy + sc * (q.y() - y0))); };
    QPainterPath path;
    for (const auto& l : preview_->loops) {
        if (l.empty()) continue;
        path.moveTo(map(l.front()));
        for (size_t i = 1; i < l.size(); ++i) path.lineTo(map(l[i]));
        path.closeSubpath();
    }
    path.setFillRule(Qt::OddEvenFill);
    QColor fill = COLOR_BODY.color;
    p.setPen(QPen(COLOR_EDGE.color, 1.2));
    p.setBrush(fill);
    p.drawPath(path);
    for (const auto& a : preview_->anchors) {
        const bool cur = a.key == current_;
        p.setPen(QPen(cur ? COLOR_SELECTED.color : COLOR_EDGE.color, 1));
        p.setBrush(cur ? COLOR_SELECTED.color : palette().base().color());
        p.drawEllipse(map(a.point), cur ? 4.5 : 3.0, cur ? 4.5 : 3.0);
    }
}

FramePanel::FramePanel(PanelModel& model, QWidget* parent) : FeaturePanel(model, txt("ui.frame.title"), parent, Profiles::Hidden) {
    setObjectName("framePanel");
    groups_ = {Group{}};
    groups_[0].id = "g1";
    {
        auto* row = new QHBoxLayout;
        group_ = new QComboBox;
        group_->setObjectName("frameGroup");
        addGroup_ = new QToolButton;
        addGroup_->setObjectName("frameAddGroup");
        addGroup_->setText("+");
        addGroup_->setToolTip(txt("ui.frame.addGroup"));
        removeGroup_ = new QToolButton;
        removeGroup_->setObjectName("frameRemoveGroup");
        removeGroup_->setText(QString::fromUtf8("−"));
        removeGroup_->setToolTip(txt("ui.frame.removeGroup"));
        row->addWidget(group_, 1);
        row->addWidget(addGroup_);
        row->addWidget(removeGroup_);
        form_->addRow(txt("ui.frame.group"), row);
        connect(group_, &QComboBox::activated, this, [this](int i) {
            if (i < 0 || i >= int(groups_.size())) return;
            current_ = i;
            member_.clear();
            loadFields();
            changed();
        });
        connect(addGroup_, &QToolButton::clicked, this, [this] {
            Group g;
            g.id = nextGroupId();
            if (!groups_.empty()) {
                const Group& c = group();
                g.profile = c.profile, g.anchor = c.anchor, g.corner = c.corner, g.gap = c.gap;
                g.bendRadius = c.bendRadius, g.bendGrip = c.bendGrip;
            }
            groups_.push_back(g);
            current_ = int(groups_.size()) - 1;
            member_.clear();
            loadFields();
            changed();
        });
        connect(removeGroup_, &QToolButton::clicked, this, [this] {
            if (groups_.size() <= 1) return;
            groups_.erase(groups_.begin() + current_);
            current_ = std::min(current_, int(groups_.size()) - 1);
            member_.clear();
            loadFields();
            changed();
        });
    }
    segmentsLabel_ = addSelectionField("frameSegments", txt("ui.frame.segments"), txt("ui.frame.selectSegments"), [this](int i) {
        auto& s = group().segments;
        if (i < int(s.size())) {
            group().members.erase(s[size_t(i)]);
            if (member_ == s[size_t(i)]) member_.clear();
            s.erase(s.begin() + i);
            loadFields();
        }
    });
    segmentsLabel_->setManyFormat(txt("ui.frame.segmentsN"));
    segmentsLabel_->setRequired(true);
    chain_ = new QCheckBox(txt("ui.frame.chain"));
    chain_->setObjectName("frameChain");
    chain_->setChecked(true);
    form_->addRow(QString(), chain_);
    {
        auto* row = new QHBoxLayout;
        member_box_ = new QComboBox;
        member_box_->setObjectName("frameMember");
        memberReset_ = new QToolButton;
        memberReset_->setObjectName("frameMemberReset");
        memberReset_->setText(txt("ui.frame.memberReset"));
        memberReset_->setToolTip(txt("ui.frame.memberResetTip"));
        row->addWidget(member_box_, 1);
        row->addWidget(memberReset_);
        form_->addRow(txt("ui.frame.member"), row);
        connect(member_box_, &QComboBox::activated, this, [this](int i) {
            member_ = member_box_->itemData(i).toString().toStdString();
            loadFields();
            refreshLabels();
        });
        connect(memberReset_, &QToolButton::clicked, this, [this] {
            if (member_.empty()) return;
            group().members.erase(member_);
            loadFields();
            changed();
        });
    }
    search_ = new QLineEdit;
    search_->setObjectName("frameProfileSearch");
    markNotDimension(search_);
    search_->setPlaceholderText(txt("ui.frame.profileSearch"));
    connect(search_, &QLineEdit::textEdited, this, [this] { fillProfiles(); });
    profile_ = new QComboBox;
    profile_->setObjectName("frameProfile");
    {
        auto* row = new QHBoxLayout;
        row->addWidget(search_, 1);
        row->addWidget(profile_, 2);
        form_->addRow(txt("ui.frame.profile"), row);
    }
    connect(profile_, &QComboBox::activated, this, [this](int i) {
        const std::string pkg = profile_->itemData(i).toString().toStdString();
        if (pkg.empty() || !chooseProfile(pkg)) loadFields();
    });
    size_ = new QComboBox;
    size_->setObjectName("frameSize");
    form_->addRow(txt("ui.frame.size"), size_);
    connect(size_, &QComboBox::activated, this, [this](int i) {
        Json p = memberValue("profile");
        if (!p.is_object()) return;
        p["size"] = size_->itemData(i).toString().toStdString();
        setValue("profile", p);
    });
    anchor_ = new QComboBox;
    anchor_->setObjectName("frameAnchor");
    form_->addRow(txt("ui.frame.anchor"), anchor_);
    connect(anchor_, &QComboBox::activated, this, [this](int i) {
        setValue("anchor", anchor_->itemData(i).toString().toStdString());
        preview_->setCurrent(jsonText(memberValue("anchor"), ""));
    });
    preview_ = new FrameSectionPreview;
    preview_->setToolTip(txt("ui.frame.previewTip"));
    form_->addRow(QString(), preview_);
    {
        auto* row = new QHBoxLayout;
        offsetX_ = newPlainDimensionField("", expr::LENGTH);
        offsetX_->widget()->setObjectName("frameOffsetX");
        offsetY_ = newPlainDimensionField("", expr::LENGTH);
        offsetY_->widget()->setObjectName("frameOffsetY");
        row->addWidget(dimRow(offsetX_->widget()), 1);
        row->addWidget(dimRow(offsetY_->widget()), 1);
        form_->addRow(txt("ui.frame.offset"), row);
    }
    angle_ = newPlainDimensionField("", expr::ANGLE);
    angle_->widget()->setObjectName("frameAngle");
    form_->addRow(txt("ui.frame.angle"), dimRow(angle_->widget()));
    mirror_ = new QCheckBox(txt("ui.frame.mirror"));
    mirror_->setObjectName("frameMirror");
    form_->addRow(QString(), mirror_);
    corner_ = new QComboBox;
    corner_->setObjectName("frameCorner");
    for (const auto& [k, label] : CORNERS) corner_->addItem(txt(label), QString::fromLatin1(k));
    form_->addRow(txt("ui.frame.corner"), corner_);
    gap_ = newPlainDimensionField("", expr::LENGTH);
    gap_->widget()->setObjectName("frameGap");
    form_->addRow(txt("ui.frame.gap"), dimRow(gap_->widget()));
    bendRadius_ = newPlainDimensionField("", expr::LENGTH);
    bendRadius_->widget()->setObjectName("frameBendRadius");
    form_->addRow(txt("ui.frame.bendRadius"), dimRow(bendRadius_->widget()));
    bendGrip_ = newPlainDimensionField("", expr::LENGTH);
    bendGrip_->widget()->setObjectName("frameBendGrip");
    form_->addRow(txt("ui.frame.bendGrip"), dimRow(bendGrip_->widget()));
    for (ExprField* f : {bendRadius_}) f->setAllowEmpty(true);
    connect(bendRadius_->widget(), &QLineEdit::textEdited, this, [this] {
        group().bendRadius = bendRadius_->widget()->text().trimmed().isEmpty() ? std::string() : bendRadius_->expression();
        bendGrip_->widget()->setEnabled(member_.empty() && !group().bendRadius.empty());
        changed();
    });
    connect(bendGrip_->widget(), &QLineEdit::textEdited, this, [this] {
        group().bendGrip = bendGrip_->widget()->text().trimmed().isEmpty() ? std::string("0") : bendGrip_->expression();
        changed();
    });
    connect(corner_, &QComboBox::activated, this, [this](int i) {
        group().corner = corner_->itemData(i).toString().toStdString();
        changed();
    });
    connect(mirror_, &QCheckBox::toggled, this, [this](bool on) {
        if (!loading_) setValue("mirror", on);
    });
    auto exprEdited = [this](ExprField* f, const char* key) {
        connect(f->widget(), &QLineEdit::textEdited, this, [this, f, key] {
            if (std::string(key) == "offset") setValue("offset", Json::array({offsetX_->expression(), offsetY_->expression()}));
            else if (std::string(key) == "gap") group().gap = f->expression(), changed();
            else setValue(key, f->expression());
        });
    };
    exprEdited(angle_, "angle");
    exprEdited(offsetX_, "offset");
    exprEdited(offsetY_, "offset");
    exprEdited(gap_, "gap");
    jointLabel_ = new QLabel(txt("ui.frame.jointPick"));
    jointLabel_->setObjectName("frameJoint");
    jointLabel_->setWordWrap(true);
    form_->addRow(txt("ui.frame.joint"), jointLabel_);
    jointPair_ = new QComboBox;
    jointPair_->setObjectName("frameJointPair");
    jointPairCaption_ = new QLabel(txt("ui.frame.jointPair"));
    form_->addRow(jointPairCaption_, jointPair_);
    jointPairCaption_->setVisible(false);
    jointPair_->setVisible(false);
    connect(jointPair_, &QComboBox::activated, this, [this](int i) {
        if (i < 0 || size_t(i) >= jointPairs_.size()) return;
        joint_ = jointPairs_[size_t(i)];
        loadJoint();
        loadGusset();
        refreshLabels();
    });
    jointCorner_ = new QComboBox;
    jointCorner_->setObjectName("frameJointCorner");
    jointCorner_->addItem(txt("ui.frame.jointCorner.rule"), QString());
    jointCorner_->addItem(txt("ui.frame.corner.miter"), QString("miter"));
    jointCorner_->addItem(txt("ui.frame.jointCorner.butt"), QString("butt"));
    jointCorner_->addItem(txt("ui.frame.corner.none"), QString("none"));
    form_->addRow(txt("ui.frame.jointCorner"), jointCorner_);
    jointThrough_ = new QComboBox;
    jointThrough_->setObjectName("frameJointThrough");
    form_->addRow(txt("ui.frame.jointThrough"), jointThrough_);
    {
        auto* row = new QHBoxLayout;
        jointGap_ = newPlainDimensionField("", expr::LENGTH);
        jointGap_->widget()->setObjectName("frameJointGap");
        jointGap_->widget()->setPlaceholderText(txt("ui.frame.jointCorner.rule"));
        jointReset_ = new QToolButton;
        jointReset_->setObjectName("frameJointReset");
        jointReset_->setText(txt("ui.frame.memberReset"));
        jointReset_->setToolTip(txt("ui.frame.jointResetTip"));
        row->addWidget(dimRow(jointGap_->widget()), 1);
        row->addWidget(jointReset_);
        form_->addRow(txt("ui.frame.jointGap"), row);
    }
    jointGap_->setAllowEmpty(true);
    connect(jointCorner_, &QComboBox::activated, this, [this](int i) {
        const QString v = jointCorner_->itemData(i).toString();
        setJointField("corner", v.isEmpty() ? Json() : Json(v.toStdString()));
    });
    connect(jointThrough_, &QComboBox::activated, this, [this](int i) {
        const QString v = jointThrough_->itemData(i).toString();
        setJointField("through", v.isEmpty() ? Json() : Json(v.toStdString()));
    });
    connect(jointGap_->widget(), &QLineEdit::textEdited, this, [this] {
        const std::string e = jointGap_->expression();
        setJointField("gap", jointGap_->widget()->text().trimmed().isEmpty() ? Json() : Json(e));
    });
    connect(jointReset_, &QToolButton::clicked, this, [this] {
        if (const int k = jointIndex(); k >= 0) joints_.erase(size_t(k));
        loadJoint();
        changed();
    });
    gusset_ = new QCheckBox(txt("ui.frame.gusset"));
    gusset_->setObjectName("frameGusset");
    form_->addRow(QString(), gusset_);
    {
        auto* row = new QHBoxLayout;
        gussetLeg1_ = newDimensionField("", expr::LENGTH);
        gussetLeg1_->widget()->setObjectName("frameGussetLeg1");
        gussetLeg2_ = newDimensionField("", expr::LENGTH);
        gussetLeg2_->widget()->setObjectName("frameGussetLeg2");
        row->addWidget(dimRow(gussetLeg1_->widget()), 1);
        row->addWidget(dimRow(gussetLeg2_->widget()), 1);
        form_->addRow(txt("ui.frame.gussetLegs"), row);
    }
    gussetChamfer_ = newDimensionField("", expr::LENGTH);
    gussetChamfer_->widget()->setObjectName("frameGussetChamfer");
    gussetChamfer_->setAllowEmpty(true);
    form_->addRow(txt("ui.frame.gussetChamfer"), dimRow(gussetChamfer_->widget()));
    gussetThickness_ = newDimensionField("", expr::LENGTH);
    gussetThickness_->widget()->setObjectName("frameGussetThickness");
    form_->addRow(txt("ui.frame.plateThickness"), dimRow(gussetThickness_->widget()));
    gussetPosition_ = new QComboBox;
    gussetPosition_->setObjectName("frameGussetPosition");
    for (const char* k : {"center", "top", "bottom"}) gussetPosition_->addItem(txt((std::string("ui.frame.gussetPosition.") + k).c_str()), QString(k));
    form_->addRow(txt("ui.frame.platePosition"), gussetPosition_);
    gussetMaterial_ = newPlateMaterial("frameGussetMaterial");
    form_->addRow(txt("ui.frame.plateMaterial"), gussetMaterial_);
    connect(gussetMaterial_, &QComboBox::activated, this, [this](int i) { setPlateMaterial(gussetIndex(), i, gussetMaterial_); });
    auto gussetOwner = [this]() -> Json* { const int k = gussetIndex(); return k < 0 ? nullptr : &plates_[size_t(k)]; };
    bindTolerance(gussetLeg1_, gussetOwner, "legs.0");
    bindTolerance(gussetLeg2_, gussetOwner, "legs.1");
    bindTolerance(gussetChamfer_, gussetOwner, "chamfer");
    bindTolerance(gussetThickness_, gussetOwner, "thickness");
    connect(gusset_, &QCheckBox::toggled, this, [this](bool on) {
        if (loading_ || joint_.first.empty()) return;
        const int k = gussetIndex();
        if (on && k < 0)
            plates_.push_back(Json{{"id", nextPlateId()}, {"kind", "gusset"}, {"members", Json::array({joint_.first, joint_.second})},
                                        {"legs", Json::array({"100 mm", "100 mm"})}, {"thickness", "5 mm"}});
        else if (!on && k >= 0)
            plates_.erase(size_t(k));
        loadGusset();
        changed();
    });
    connect(gussetLeg1_->widget(), &QLineEdit::textEdited, this, [this] {
        setGussetField("legs", Json::array({gussetLeg1_->expression(), gussetLeg2_->expression()}));
    });
    connect(gussetLeg2_->widget(), &QLineEdit::textEdited, this, [this] {
        setGussetField("legs", Json::array({gussetLeg1_->expression(), gussetLeg2_->expression()}));
    });
    connect(gussetChamfer_->widget(), &QLineEdit::textEdited, this, [this] {
        setGussetField("chamfer", gussetChamfer_->widget()->text().trimmed().isEmpty() ? Json() : Json(gussetChamfer_->expression()));
    });
    connect(gussetThickness_->widget(), &QLineEdit::textEdited, this, [this] { setGussetField("thickness", gussetThickness_->expression()); });
    connect(gussetPosition_, &QComboBox::activated, this, [this](int i) {
        const QString v = gussetPosition_->itemData(i).toString();
        setGussetField("position", v == "center" ? Json() : Json(v.toStdString()));
    });
    end_box_ = new QComboBox;
    end_box_->setObjectName("frameEnd");
    end_box_->addItem(txt("ui.frame.end.start"), 0);
    end_box_->addItem(txt("ui.frame.end.end"), 1);
    form_->addRow(txt("ui.frame.end"), end_box_);
    connect(end_box_, &QComboBox::activated, this, [this](int i) {
        end_ = end_box_->itemData(i).toInt();
        loadEnd();
    });
    trimMode_ = new QComboBox;
    trimMode_->setObjectName("frameTrimMode");
    trimMode_->addItem(txt("ui.frame.trim.none"), QString());
    for (const char* k : {"plane", "square", "cope"}) trimMode_->addItem(txt((std::string("ui.frame.trim.") + k).c_str()), QString(k));
    form_->addRow(txt("ui.frame.trim"), trimMode_);
    trimTo_ = new QComboBox;
    trimTo_->setObjectName("frameTrimTo");
    form_->addRow(txt("ui.frame.trimTo"), trimTo_);
    trimGap_ = newDimensionField("", expr::LENGTH);
    trimGap_->widget()->setObjectName("frameTrimGap");
    trimGap_->setAllowEmpty(true);
    form_->addRow(txt("ui.frame.trimGap"), dimRow(trimGap_->widget()));
    bindTolerance(trimGap_, [this]() -> Json* { const int k = trimIndex(); return k < 0 ? nullptr : &trims_[size_t(k)]; }, "gap");
    connect(trimMode_, &QComboBox::activated, this, [this](int i) {
        const QString v = trimMode_->itemData(i).toString();
        setTrimField("mode", v.isEmpty() ? Json() : Json(v.toStdString()));
    });
    connect(trimTo_, &QComboBox::activated, this, [this](int i) {
        setTrimField("to", Json::array({trimTo_->itemData(i).toString().toStdString()}));
    });
    connect(trimGap_->widget(), &QLineEdit::textEdited, this, [this] {
        setTrimField("gap", trimGap_->widget()->text().trimmed().isEmpty() ? Json() : Json(trimGap_->expression()));
    });
    cap_ = new QComboBox;
    cap_->setObjectName("frameCap");
    cap_->addItem(txt("ui.frame.cap.none"), QString());
    cap_->addItem(txt("ui.frame.cap.outer"), QString("outer"));
    cap_->addItem(txt("ui.frame.cap.inner"), QString("inner"));
    form_->addRow(txt("ui.frame.cap"), cap_);
    capThickness_ = newDimensionField("", expr::LENGTH);
    capThickness_->widget()->setObjectName("frameCapThickness");
    form_->addRow(txt("ui.frame.plateThickness"), dimRow(capThickness_->widget()));
    capInset_ = newDimensionField("", expr::LENGTH);
    capInset_->widget()->setObjectName("frameCapInset");
    capInset_->setAllowEmpty(true);
    form_->addRow(txt("ui.frame.capInset"), dimRow(capInset_->widget()));
    capMaterial_ = newPlateMaterial("frameCapMaterial");
    form_->addRow(txt("ui.frame.plateMaterial"), capMaterial_);
    connect(capMaterial_, &QComboBox::activated, this, [this](int i) { setPlateMaterial(capIndex(), i, capMaterial_); });
    auto capOwner = [this]() -> Json* { const int k = capIndex(); return k < 0 ? nullptr : &plates_[size_t(k)]; };
    bindTolerance(capThickness_, capOwner, "thickness");
    bindTolerance(capInset_, capOwner, "inset");
    connect(cap_, &QComboBox::activated, this, [this](int i) {
        const QString v = cap_->itemData(i).toString();
        setCapField("fit", v.isEmpty() ? Json() : Json(v.toStdString()));
    });
    connect(capThickness_->widget(), &QLineEdit::textEdited, this, [this] { setCapField("thickness", capThickness_->expression()); });
    connect(capInset_->widget(), &QLineEdit::textEdited, this, [this] {
        setCapField("inset", capInset_->widget()->text().trimmed().isEmpty() ? Json() : Json(capInset_->expression()));
    });
    {
        auto* row = new QHBoxLayout;
        sheet_box_ = new QComboBox;
        sheet_box_->setObjectName("frameSheet");
        addSheet_ = new QToolButton;
        addSheet_->setObjectName("frameAddSheet");
        addSheet_->setText("+");
        addSheet_->setToolTip(txt("ui.frame.addSheet"));
        removeSheet_ = new QToolButton;
        removeSheet_->setObjectName("frameRemoveSheet");
        removeSheet_->setText(QString::fromUtf8("−"));
        removeSheet_->setToolTip(txt("ui.frame.removeSheet"));
        row->addWidget(sheet_box_, 1);
        row->addWidget(addSheet_);
        row->addWidget(removeSheet_);
        form_->addRow(txt("ui.frame.sheet"), row);
    }
    sheetSketch_ = new QComboBox;
    sheetSketch_->setObjectName("frameSheetSketch");
    form_->addRow(txt("ui.frame.sheetSketch"), sheetSketch_);
    sheetThickness_ = newDimensionField("", expr::LENGTH);
    sheetThickness_->widget()->setObjectName("frameSheetThickness");
    form_->addRow(txt("ui.frame.plateThickness"), dimRow(sheetThickness_->widget()));
    sheetPosition_ = new QComboBox;
    sheetPosition_->setObjectName("frameSheetPosition");
    for (const char* k : {"center", "front", "back"}) sheetPosition_->addItem(txt((std::string("ui.frame.sheetPosition.") + k).c_str()), QString(k));
    form_->addRow(txt("ui.frame.platePosition"), sheetPosition_);
    sheetMaterial_ = newPlateMaterial("frameSheetMaterial");
    form_->addRow(txt("ui.frame.plateMaterial"), sheetMaterial_);
    connect(sheetMaterial_, &QComboBox::activated, this, [this](int i) {
        setPlateMaterial(plateIndex([&](const Json& p) { return !sheet_.empty() && p["id"] == sheet_; }), i, sheetMaterial_);
    });
    bindTolerance(sheetThickness_, [this]() -> Json* {
        const int k = plateIndex([&](const Json& p) { return !sheet_.empty() && p["id"] == sheet_; });
        return k < 0 ? nullptr : &plates_[size_t(k)];
    }, "thickness");
    connect(sheet_box_, &QComboBox::activated, this, [this](int i) {
        sheet_ = sheet_box_->itemData(i).toString().toStdString();
        loadSheets();
    });
    {
        auto* row = new QHBoxLayout;
        nodeButton_ = new QToolButton;
        nodeButton_->setObjectName("frameNodeButton");
        nodeButton_->setText(txt("ui.panelSection.frameNode"));
        nodeButton_->setToolTip(txt("ui.frame.nodeButtonTip"));
        endButton_ = new QToolButton;
        endButton_->setObjectName("frameEndButton");
        endButton_->setText(txt("ui.panelSection.frameEnd"));
        endButton_->setToolTip(txt("ui.frame.endButtonTip"));
        row->addWidget(nodeButton_, 1);
        row->addWidget(endButton_, 1);
        int at = -1;
        QFormLayout::ItemRole role{};
        form_->getWidgetPosition(corner_, &at, &role);
        form_->insertRow(at + 1, QString(), row);
        connect(nodeButton_, &QToolButton::clicked, this, [this] {
            if (joint_.first.empty()) nodeArmed_ = !nodeArmed_;
            else {
                nodeArmed_ = false;
                joint_ = {};
                jointPairs_.clear();
                jointPairCaption_->setVisible(false);
                jointPair_->setVisible(false);
                loadJoint();
                loadGusset();
            }
            showObjectSections();
            refreshLabels();
        });
        connect(endButton_, &QToolButton::clicked, this, [this] {
            endShown_ = !endShown_;
            showObjectSections();
            if (endSection_->available()) endSection_->setExpanded(true);
            refreshLabels();
        });
    }
    placementSection_ = form_->addSection("framePlacement", txt("ui.panelSection.framePlacement"));
    form_->moveToSection(placementSection_, {anchor_, preview_, offsetX_->widget(), angle_->widget(), mirror_});
    jointSection_ = form_->addSection("frameJointRule", txt("ui.panelSection.frameJoint"));
    form_->moveToSection(jointSection_, {gap_->widget(), bendRadius_->widget(), bendGrip_->widget()});
    nodeSection_ = form_->addSection("frameNode", txt("ui.panelSection.frameNode"));
    form_->moveToSection(nodeSection_, {jointLabel_, jointPair_, jointCorner_, jointThrough_, jointGap_->widget()});
    gussetSection_ = form_->addSection("frameGusset", txt("ui.panelSection.frameGusset"), nodeSection_);
    form_->moveToSection(gussetSection_, {gusset_, gussetLeg1_->widget(), gussetChamfer_->widget(), gussetThickness_->widget(),
                                          gussetPosition_, gussetMaterial_});
    endSection_ = form_->addSection("frameEnd", txt("ui.panelSection.frameEnd"));
    form_->moveToSection(endSection_, {end_box_, trimMode_, trimTo_, trimGap_->widget(), cap_, capThickness_->widget(),
                                       capInset_->widget(), capMaterial_});
    sheetSection_ = form_->addSection("frameSheet", txt("ui.panelSection.frameSheet"));
    form_->moveToSection(sheetSection_, {sheetSketch_, sheetThickness_->widget(), sheetPosition_, sheetMaterial_});
    {
        int at = -1;
        for (int r = 0; r < form_->rowCount() && at < 0; ++r)
            if (QLayoutItem* it = form_->itemAt(r, QFormLayout::FieldRole); it && it->layout() && it->layout()->indexOf(sheet_box_) >= 0) at = r;
        if (at >= 0) {
            const QFormLayout::TakeRowResult taken = form_->takeRow(at);
            if (taken.labelItem && taken.labelItem->widget()) taken.labelItem->widget()->deleteLater();
            delete taken.labelItem;
            delete taken.fieldItem;
        }
        sheetSection_->addHeaderWidget(sheet_box_, 1);
        sheetSection_->addHeaderWidget(addSheet_);
        sheetSection_->addHeaderWidget(removeSheet_);
    }
    placementSection_->setSetTest([this] {
        const Json off = memberValue("offset"), ang = memberValue("angle"), mir = memberValue("mirror"), anc = memberValue("anchor");
        const auto nonZero = [](const Json& v) { return v.is_string() && v.get<std::string>() != "0"; };
        return (off.is_array() && off.size() == 2 && (nonZero(off[0]) || nonZero(off[1]))) || nonZero(ang) ||
               (mir.is_boolean() && mir.get<bool>()) || anchorSet(anc);
    });
    jointSection_->setSetTest([this] { return group().gap != "0" || !group().bendRadius.empty(); });
    nodeSection_->setSetTest([this] { return jointIndex() >= 0 || gussetIndex() >= 0; });
    gussetSection_->setSetTest([this] { return gussetIndex() >= 0; });
    endSection_->setSetTest([this] { return trimIndex() >= 0 || capIndex() >= 0; });
    sheetSection_->setSetTest([this] { return plateIndex([&](const Json& p) { return !sheet_.empty() && p["id"] == sheet_; }) >= 0; });
    showObjectSections();

    connect(addSheet_, &QToolButton::clicked, this, [this] {
        const auto sk = skeletonSketches();
        if (sk.empty()) return;
        std::set<std::string> used;
        for (const auto& g : groups_)
            for (const auto& seg : g.segments) used.insert(seg.substr(0, seg.find(':')));
        std::string pick = sk.front();
        for (const auto& id : sk)
            if (!used.count(id)) {
                pick = id;
                break;
            }
        sheet_ = nextPlateId();
        plates_.push_back(Json{{"id", sheet_}, {"kind", "sheet"}, {"sketch", pick}, {"thickness", "8 mm"}});
        loadSheets();
        changed();
    });
    connect(removeSheet_, &QToolButton::clicked, this, [this] {
        const int k = plateIndex([&](const Json& p) { return p["id"] == sheet_; });
        if (k >= 0) plates_.erase(size_t(k));
        sheet_.clear();
        loadSheets();
        changed();
    });
    connect(sheetSketch_, &QComboBox::activated, this, [this](int i) { setSheetField("sketch", sheetSketch_->itemData(i).toString().toStdString()); });
    connect(sheetThickness_->widget(), &QLineEdit::textEdited, this, [this] { setSheetField("thickness", sheetThickness_->expression()); });
    connect(sheetPosition_, &QComboBox::activated, this, [this](int i) {
        const QString v = sheetPosition_->itemData(i).toString();
        setSheetField("position", v == "center" ? Json() : Json(v.toStdString()));
    });
    for (auto [f, path] : std::initializer_list<std::pair<ExprField*, const char*>>{
             {trimGap_, "trims.gap"}, {capThickness_, "plates.thickness"}, {capInset_, "plates.inset"}, {gussetLeg1_, "plates.legs.0"},
             {gussetLeg2_, "plates.legs.1"}, {gussetChamfer_, "plates.chamfer"}, {gussetThickness_, "plates.thickness"},
             {sheetThickness_, "plates.thickness"}})
        if (auto* d = DimensionField::of(f->widget())) d->setParam(path);
}

std::string FramePanel::memberId() const { return member_.empty() ? std::string() : group().id + ":" + member_; }

int FramePanel::trimIndex() const {
    const std::string m = memberId();
    if (m.empty()) return -1;
    for (size_t k = 0; k < trims_.size(); ++k)
        if (trims_[k]["member"] == m && trims_[k]["end"] == (end_ == 0 ? "start" : "end")) return int(k);
    return -1;
}

int FramePanel::plateIndex(const std::function<bool(const Json&)>& pred) const {
    for (size_t k = 0; k < plates_.size(); ++k)
        if (pred(plates_[k])) return int(k);
    return -1;
}

int FramePanel::capIndex() const {
    const std::string m = memberId();
    if (m.empty()) return -1;
    return plateIndex([&](const Json& p) { return p["kind"] == "cap" && p["member"] == m && p["end"] == (end_ == 0 ? "start" : "end"); });
}

int FramePanel::gussetIndex() const {
    if (joint_.first.empty()) return -1;
    return plateIndex([&](const Json& p) {
        if (p["kind"] != "gusset") return false;
        const std::string a = p["members"][0], b = p["members"][1];
        return (a == joint_.first && b == joint_.second) || (a == joint_.second && b == joint_.first);
    });
}

std::string FramePanel::nextPlateId() const {
    for (int n = 1;; ++n) {
        const std::string id = "p" + std::to_string(n);
        if (plateIndex([&](const Json& p) { return p["id"] == id; }) < 0) return id;
    }
}

void FramePanel::setTrimField(const char* key, const Json& v) {
    if (loading_ || memberId().empty()) return;
    int k = trimIndex();
    const std::string sk = key;
    if (k < 0) {
        if (sk != "mode" || v.is_null() || trimTo_->count() == 0) return;
        trims_.push_back(Json{{"member", memberId()}, {"end", end_ == 0 ? "start" : "end"},
                                   {"to", Json::array({trimTo_->itemData(0).toString().toStdString()})}});
        k = int(trims_.size()) - 1;
    }
    Json& t = trims_[size_t(k)];
    if (sk == "mode" && v.is_null()) trims_.erase(size_t(k));
    else if (sk == "mode" && v == "plane") t.erase("mode");
    else if (v.is_null()) t.erase(key);
    else t[key] = v;
    loadEnd();
    changed();
}

void FramePanel::setCapField(const char* key, const Json& v) {
    if (loading_ || memberId().empty()) return;
    int k = capIndex();
    const std::string sk = key;
    if (k < 0) {
        if (sk != "fit" || v.is_null()) return;
        plates_.push_back(Json{{"id", nextPlateId()}, {"kind", "cap"}, {"member", memberId()}, {"end", end_ == 0 ? "start" : "end"}, {"thickness", "4 mm"}});
        k = int(plates_.size()) - 1;
    }
    Json& p = plates_[size_t(k)];
    if (sk == "fit" && v.is_null()) plates_.erase(size_t(k));
    else if (sk == "fit" && v == "outer") p.erase("fit");
    else if (v.is_null()) p.erase(key);
    else p[key] = v;
    loadEnd();
    changed();
}

void FramePanel::setGussetField(const char* key, const Json& v) {
    if (loading_) return;
    const int k = gussetIndex();
    if (k < 0) return;
    if (v.is_null()) plates_[size_t(k)].erase(key);
    else plates_[size_t(k)][key] = v;
    changed();
}

void FramePanel::setSheetField(const char* key, const Json& v) {
    if (loading_) return;
    const int k = plateIndex([&](const Json& p) { return p["id"] == sheet_; });
    if (k < 0) return;
    if (v.is_null()) plates_[size_t(k)].erase(key);
    else plates_[size_t(k)][key] = v;
    loadSheets();
    changed();
}

QString FramePanel::plateLabel(const Json& p) const {
    const auto d = model_.doc();
    const std::string sk = p.value("sketch", std::string());
    const auto f = d->active().find(sk);
    return text("ui.frame.sheetN", {{"id", QString::fromStdString(p["id"].get<std::string>())}, {"name", QString::fromStdString(f ? f->name() : sk)}});
}

void FramePanel::showObjectSections() {
    const bool loadingBefore = loading_;
    loading_ = true;
    const bool node = !joint_.first.empty();
    if (node) nodeArmed_ = false;
    nodeSection_->setAvailable(node);
    endButton_->setEnabled(!member_.empty());
    if (member_.empty()) endShown_ = false;
    endSection_->setAvailable(!member_.empty() && endShown_);
    loading_ = loadingBefore;
}

void FramePanel::loadEnd() {
    const bool loadingBefore = loading_;
    loading_ = true;
    const bool has = !member_.empty();
    const auto d = model_.doc();
    {
        const QSignalBlocker block(end_box_);
        end_box_->setCurrentIndex(end_);
    }
    const int k = trimIndex();
    const Json t = k >= 0 ? trims_[size_t(k)] : Json::object();
    {
        const QSignalBlocker block(trimMode_);
        selectData(trimMode_, k < 0 ? QString() : QString::fromStdString(t.value("mode", std::string("plane"))));
    }
    {
        const QSignalBlocker block(trimTo_);
        trimTo_->clear();
        const std::string self = memberId();
        for (const auto& g : groups_)
            for (const auto& seg : g.segments)
                if (g.id + ":" + seg != self) trimTo_->addItem(memberLabel(g.id + ":" + seg), QString::fromStdString(g.id + ":" + seg));
        for (const auto& p : plates_)
            if (p["kind"] == "sheet") trimTo_->addItem(plateLabel(p), QString::fromStdString(p["id"].get<std::string>()));
        for (const auto& in : d->active().instances()) trimTo_->addItem(QString::fromStdString(in.name()), QString::fromStdString(in.id()));
        const doc::Element& el = d->active();
        const int upTo = editing_ ? el.indexOf(*editing_) : int(el.features().size());
        for (int fi = 0; fi < upTo && fi < int(el.features().size()); ++fi) {
            const doc::Feature& other = *el.features()[size_t(fi)];
            if (other.type() != doc::FeatureType::Frame || !other.pattern() || other.suppressed()) continue;
            const Json& gs = other.pattern()->def().contains("groups") ? other.pattern()->def()["groups"] : Json::array();
            for (const auto& g : gs)
                for (const auto& seg : g.value("segments", Json::array())) {
                    const std::string ref = seg.get<std::string>();
                    const auto colon = ref.find(':');
                    const auto sk = colon == std::string::npos ? nullptr : el.find(ref.substr(0, colon));
                    const std::string label = other.name() + " / " + (sk ? sk->name() : ref.substr(0, colon)) + ": " + ref.substr(colon + 1);
                    trimTo_->addItem(QString::fromStdString(label), QString::fromStdString(other.id() + "/" + g["id"].get<std::string>() + ":" + ref));
                }
        }
        const std::string to = t.contains("to") && !t["to"].empty() ? t["to"][0].get<std::string>() : std::string();
        selectData(trimTo_, QString::fromStdString(to));
        if (trimTo_->currentIndex() < 0 && trimTo_->count() > 0) trimTo_->setCurrentIndex(0);
    }
    trimGap_->widget()->setText(t.contains("gap") ? displayExpr(t["gap"].get<std::string>(), d->lengthUnit()) : QString());
    const int c = capIndex();
    const Json cp = c >= 0 ? plates_[size_t(c)] : Json::object();
    {
        const QSignalBlocker block(cap_);
        selectData(cap_, c < 0 ? QString() : QString::fromStdString(cp.value("fit", std::string("outer"))));
    }
    capThickness_->widget()->setText(c >= 0 ? displayExpr(cp["thickness"].get<std::string>(), d->lengthUnit()) : QString());
    capInset_->widget()->setText(cp.contains("inset") ? displayExpr(cp["inset"].get<std::string>(), d->lengthUnit()) : QString());
    for (QWidget* w : std::initializer_list<QWidget*>{end_box_, trimMode_, cap_}) w->setEnabled(has);
    trimTo_->setEnabled(has && k >= 0);
    trimGap_->widget()->setEnabled(has && k >= 0);
    capThickness_->widget()->setEnabled(has && c >= 0);
    capInset_->widget()->setEnabled(has && c >= 0);
    capMaterial_->setEnabled(has && c >= 0);
    loadPlateMaterial(capMaterial_, c);
    loadTolerance(capThickness_, c >= 0 ? &plates_[size_t(c)] : nullptr, "thickness");
    loadTolerance(capInset_, c >= 0 ? &plates_[size_t(c)] : nullptr, "inset");
    loadTolerance(trimGap_, k >= 0 ? &trims_[size_t(k)] : nullptr, "gap");
    loading_ = loadingBefore;
    bindPaths();
}

void FramePanel::loadGusset() {
    const bool loadingBefore = loading_;
    loading_ = true;
    const auto d = model_.doc();
    const int k = gussetIndex();
    const Json g = k >= 0 ? plates_[size_t(k)] : Json::object();
    {
        const QSignalBlocker block(gusset_);
        gusset_->setChecked(k >= 0);
    }
    gusset_->setEnabled(!joint_.first.empty());
    gussetLeg1_->widget()->setText(k >= 0 ? displayExpr(g["legs"][0].get<std::string>(), d->lengthUnit()) : QString());
    gussetLeg2_->widget()->setText(k >= 0 ? displayExpr(g["legs"][1].get<std::string>(), d->lengthUnit()) : QString());
    gussetChamfer_->widget()->setText(g.contains("chamfer") ? displayExpr(g["chamfer"].get<std::string>(), d->lengthUnit()) : QString());
    gussetThickness_->widget()->setText(k >= 0 ? displayExpr(g["thickness"].get<std::string>(), d->lengthUnit()) : QString());
    {
        const QSignalBlocker block(gussetPosition_);
        selectData(gussetPosition_, QString::fromStdString(g.value("position", std::string("center"))));
    }
    for (QWidget* w : std::initializer_list<QWidget*>{gussetLeg1_->widget(), gussetLeg2_->widget(), gussetChamfer_->widget(), gussetThickness_->widget(), gussetPosition_, gussetMaterial_}) w->setEnabled(k >= 0);
    loadPlateMaterial(gussetMaterial_, k);
    const Json* go = k >= 0 ? &plates_[size_t(k)] : nullptr;
    loadTolerance(gussetLeg1_, go, "legs.0");
    loadTolerance(gussetLeg2_, go, "legs.1");
    loadTolerance(gussetChamfer_, go, "chamfer");
    loadTolerance(gussetThickness_, go, "thickness");
    loading_ = loadingBefore;
    bindPaths();
}

void FramePanel::loadSheets() {
    const bool loadingBefore = loading_;
    loading_ = true;
    const auto d = model_.doc();
    {
        const QSignalBlocker block(sheet_box_);
        sheet_box_->clear();
        sheet_box_->addItem(txt("ui.frame.sheet.none"), QString());
        for (const auto& p : plates_)
            if (p["kind"] == "sheet") sheet_box_->addItem(plateLabel(p), QString::fromStdString(p["id"].get<std::string>()));
        selectData(sheet_box_, QString::fromStdString(sheet_));
        if (sheet_box_->currentIndex() < 0) sheet_.clear(), sheet_box_->setCurrentIndex(0);
    }
    const int k = plateIndex([&](const Json& p) { return p["id"] == sheet_; });
    const Json p = k >= 0 ? plates_[size_t(k)] : Json::object();
    {
        const QSignalBlocker block(sheetSketch_);
        sheetSketch_->clear();
        for (const auto& id : skeletonSketches())
            if (const auto f = d->active().find(id)) sheetSketch_->addItem(QString::fromStdString(f->name()), QString::fromStdString(id));
        selectData(sheetSketch_, QString::fromStdString(p.value("sketch", std::string())));
    }
    sheetThickness_->widget()->setText(k >= 0 ? displayExpr(p["thickness"].get<std::string>(), d->lengthUnit()) : QString());
    {
        const QSignalBlocker block(sheetPosition_);
        selectData(sheetPosition_, QString::fromStdString(p.value("position", std::string("center"))));
    }
    for (QWidget* w : std::initializer_list<QWidget*>{sheetSketch_, sheetThickness_->widget(), sheetPosition_, removeSheet_, sheetMaterial_}) w->setEnabled(k >= 0);
    loadPlateMaterial(sheetMaterial_, k);
    loadTolerance(sheetThickness_, k >= 0 ? &plates_[size_t(k)] : nullptr, "thickness");
    addSheet_->setEnabled(!skeletonSketches().empty());
    loading_ = loadingBefore;
    bindPaths();
}

Json FramePanel::trims() const {
    std::set<std::string> ids;
    for (const auto& g : groups_)
        for (const auto& s : g.segments) ids.insert(g.id + ":" + s);
    Json out = Json::array();
    for (const auto& t : trims_)
        if (ids.count(t["member"].get<std::string>())) {
            out.push_back(t);
            out.back().erase("_tol");
        }
    return out;
}

Json FramePanel::plates() const {
    std::set<std::string> ids;
    for (const auto& g : groups_)
        for (const auto& s : g.segments) ids.insert(g.id + ":" + s);
    Json out = Json::array();
    for (const auto& p : plates_) {
        if (p["kind"] == "cap" && !ids.count(p["member"].get<std::string>())) continue;
        if (p["kind"] == "gusset" && !(ids.count(p["members"][0].get<std::string>()) && ids.count(p["members"][1].get<std::string>()))) continue;
        out.push_back(p);
        out.back().erase("_tol");
    }
    return out;
}

QComboBox* FramePanel::newPlateMaterial(const char* name) {
    auto* box = new QComboBox;
    box->setObjectName(name);
    box->setToolTip(txt("ui.frame.plateMaterialTip"));
    return box;
}

void FramePanel::loadPlateMaterial(QComboBox* box, int k) {
    const QSignalBlocker block(box);
    box->clear();
    box->addItem(txt("ui.frame.plateMaterial.profile"), QString());
    const Json p = k >= 0 ? plates_[size_t(k)] : Json::object();
    const std::optional<Json> own = p.contains("material") ? std::optional<Json>(p["material"]) : std::nullopt;
    const MaterialChoice choice = materialChoice(api_library::Catalogs::materialLibrary(), own, materialTexts(model_.session()));
    for (const auto& [label, data] : choice.items) box->addItem(QString::fromStdString(label), QString::fromStdString(data));
    box->setCurrentIndex(own ? choice.current : 0);
}

void FramePanel::setPlateMaterial(int k, int index, QComboBox* box) {
    if (loading_ || k < 0) return;
    const QString id = box->itemData(index).toString();
    if (id == "__current__") return;
    Json& p = plates_[size_t(k)];
    if (id.isEmpty()) p.erase("material");
    else
        for (const auto& m : api_library::Catalogs::materialLibrary()["materials"])
            if (QString::fromStdString(m["id"].get<std::string>()) == id) p["material"] = api_library::Catalogs::documentMaterial(m);
    changed();
}

void FramePanel::bindTolerance(ExprField* f, std::function<Json*()> owner, const char* param) {
    auto* d = DimensionField::of(f->widget());
    if (!d) return;
    const std::string key = param;
    d->onToleranceEdited(this, [this, d, owner, key] {
        if (loading_) return;
        Json* o = owner();
        if (!o) return;
        Json& tol = (*o)["_tol"];
        if (!tol.is_object()) tol = Json::object();
        if (auto t = d->tolerance()) tol[key] = *t;
        else tol.erase(key);
        if (tol.empty()) o->erase("_tol");
        changed();
    });
}

void FramePanel::loadTolerance(ExprField* f, const Json* owner, const char* param) {
    auto* d = DimensionField::of(f->widget());
    if (!d) return;
    const Json* t = owner && owner->contains("_tol") && (*owner)["_tol"].contains(param) ? &(*owner)["_tol"][param] : nullptr;
    d->setTolerance(t);
}

void FramePanel::bindPaths() {
    auto indexIn = [](const Json& out, const std::function<bool(const Json&)>& pred) -> std::string {
        for (size_t k = 0; k < out.size(); ++k)
            if (pred(out[k])) return std::to_string(k);
        return {};
    };
    auto paths = [](const std::string& base, std::initializer_list<const char*> keys) {
        std::vector<std::string> out;
        if (!base.empty())
            for (const char* k : keys) out.push_back(base + "." + k);
        return out;
    };
    const std::string gp = groups_.empty() ? std::string() : "groups." + std::to_string(current_);
    auto memberPaths = [&](const char* key) {
        std::vector<std::string> out = paths(gp, {key});
        if (!gp.empty() && !member_.empty()) out.insert(out.begin(), gp + ".members." + member_ + "." + key);
        return out;
    };
    rebindParam(segmentsLabel_->widget(), paths(gp, {"segments"}));
    rebindParam(profile_, memberPaths("profile"));
    rebindParam(size_, memberPaths("profile.size"));
    rebindParam(anchor_, memberPaths("anchor"));
    rebindParam(angle_->widget(), memberPaths("angle"));
    rebindParam(offsetX_->widget(), memberPaths("offset.0"));
    rebindParam(offsetY_->widget(), memberPaths("offset.1"));
    rebindParam(mirror_, memberPaths("mirror"));
    rebindParam(corner_, paths(gp, {"corner"}));
    rebindParam(gap_->widget(), paths(gp, {"gap"}));
    rebindParam(bendRadius_->widget(), paths(gp, {"bend.radius", "bend"}));
    rebindParam(bendGrip_->widget(), paths(gp, {"bend.grip"}));
    const int j = jointIndex();
    const std::string ji = j < 0 ? std::string() : indexIn(joints(), [&](const Json& x) { return x == joints_[size_t(j)]; });
    const std::string jp = ji.empty() ? std::string() : "joints." + ji;
    rebindParam(jointCorner_, paths(jp, {"corner"}));
    rebindParam(jointThrough_, paths(jp, {"through"}));
    rebindParam(jointGap_->widget(), paths(jp, {"gap"}));
    const Json ts = trims(), ps = plates();
    const int t = trimIndex();
    const std::string ti = t < 0 ? std::string() : indexIn(ts, [&](const Json& x) { return x == trims_[size_t(t)]; });
    const std::string tp = ti.empty() ? std::string() : "trims." + ti;
    rebindParam(trimMode_, paths(tp, {"mode"}));
    rebindParam(trimTo_, paths(tp, {"to"}));
    rebindParam(trimGap_->widget(), paths(tp, {"gap"}));
    auto platePath = [&](int k) -> std::string {
        if (k < 0) return {};
        const std::string id = plates_[size_t(k)]["id"].get<std::string>();
        const std::string i = indexIn(ps, [&](const Json& x) { return x["id"] == id; });
        return i.empty() ? std::string() : "plates." + i;
    };
    const std::string cp = platePath(capIndex());
    rebindParam(cap_, paths(cp, {"fit"}));
    rebindParam(capThickness_->widget(), paths(cp, {"thickness"}));
    rebindParam(capInset_->widget(), paths(cp, {"inset"}));
    const std::string up = platePath(gussetIndex());
    rebindParam(gusset_, up.empty() ? std::vector<std::string>() : std::vector<std::string>{up});
    rebindParam(gussetLeg1_->widget(), paths(up, {"legs.0"}));
    rebindParam(gussetLeg2_->widget(), paths(up, {"legs.1"}));
    rebindParam(gussetChamfer_->widget(), paths(up, {"chamfer"}));
    rebindParam(gussetThickness_->widget(), paths(up, {"thickness"}));
    rebindParam(gussetPosition_, paths(up, {"position"}));
    const std::string sp = platePath(plateIndex([&](const Json& p) { return !sheet_.empty() && p["id"] == sheet_; }));
    rebindParam(sheet_box_, sp.empty() ? std::vector<std::string>() : std::vector<std::string>{sp});
    rebindParam(sheetSketch_, paths(sp, {"sketch"}));
    rebindParam(sheetThickness_->widget(), paths(sp, {"thickness"}));
    rebindParam(sheetPosition_, paths(sp, {"position"}));
    auto param = [](ExprField* f, const std::string& base, const char* key, const char* none) {
        if (auto* d = DimensionField::of(f->widget())) d->setParam(base.empty() ? std::string(none) : base + "." + key);
    };
    param(trimGap_, tp, "gap", "trims.gap");
    param(capThickness_, cp, "thickness", "plates.thickness");
    param(capInset_, cp, "inset", "plates.inset");
    param(gussetLeg1_, up, "legs.0", "plates.legs.0");
    param(gussetLeg2_, up, "legs.1", "plates.legs.1");
    param(gussetChamfer_, up, "chamfer", "plates.chamfer");
    param(gussetThickness_, up, "thickness", "plates.thickness");
    param(sheetThickness_, sp, "thickness", "plates.thickness");
}

void FramePanel::loadPreview() {
    const Json p = memberValue("profile");
    const std::string lib = p.is_object() ? p.value("library", std::string()) : std::string();
    const std::string row = p.is_object() ? p.value("size", std::string()) : std::string();
    const std::string key = lib + "#" + row;
    if (key != previewKey_) {
        previewKey_ = key;
        std::optional<api::FrameProfilePreview> pv;
        if (!lib.empty())
            if (auto r = api_assembly::of(model_.session()).frameProfilePreview(lib, row)) pv = std::move(*r);
        preview_->setPreview(std::move(pv));
    }
    preview_->setCurrent(jsonText(memberValue("anchor"), ""));
}

std::optional<Point3> FramePanel::worldPoint(const std::string& sketch, const std::string& point) const {
    if (const auto* sp = spaceOf(sketch)) {
        const auto it = sp->points.find(point);
        return it == sp->points.end() ? std::nullopt : std::optional<Point3>(it->second);
    }
    auto st = api_sketch::of(model_.session()).sketchState(sketch);
    if (!st) return std::nullopt;
    const auto& P = st->result.state.points;
    const auto it = P.find(point);
    if (it == P.end()) return std::nullopt;
    return st->frame.toWorld(it->second);
}

QString FramePanel::memberLabel(const std::string& memberId) const {
    const auto c1 = memberId.find(':');
    const auto c2 = c1 == std::string::npos ? std::string::npos : memberId.find(':', c1 + 1);
    if (c2 == std::string::npos) return QString::fromStdString(memberId);
    const std::string gid = memberId.substr(0, c1), sk = memberId.substr(c1 + 1, c2 - c1 - 1), ent = memberId.substr(c2 + 1);
    int n = 0;
    for (size_t i = 0; i < groups_.size(); ++i)
        if (groups_[i].id == gid) n = int(i) + 1;
    const auto d = model_.doc();
    const auto f = d->active().find(sk);
    return text("ui.frame.jointMember", {{"n", QString::number(n)}, {"name", QString::fromStdString((f ? f->name() : sk) + ": " + ent)}});
}

namespace {
bool skeletonCurve(const sketch::Entity& e) {
    if (e.construction) return false;
    if (e.type == sketch::EntityType::BSpline && e.periodic) return true;
    return e.type == sketch::EntityType::Line || e.type == sketch::EntityType::Arc || e.type == sketch::EntityType::EllipseArc ||
           sketch::isSplineType(e.type);
}
std::optional<std::pair<std::string, std::string>> curveEnds(const sketch::Entity& e) {
    if (e.type == sketch::EntityType::Line) return std::make_pair(e.p1, e.p2);
    if (e.type == sketch::EntityType::Arc || e.type == sketch::EntityType::EllipseArc) return std::make_pair(e.start, e.end);
    if (sketch::isSplineType(e.type) && !e.poles.empty() && !(e.type == sketch::EntityType::BSpline && e.periodic))
        return std::make_pair(e.poles.front(), e.poles.back());
    return std::nullopt;
}
}

const sketch3d::Solution* FramePanel::spaceOf(const std::string& sketch) const {
    const auto d = model_.doc();
    const auto f = d->active().find(sketch);
    const auto pr = model_.result();
    if (!f || f->type() != doc::FeatureType::Sketch3d || !pr || !pr->final) return nullptr;
    const auto it = pr->final->sketches.find(sketch);
    return it == pr->final->sketches.end() ? nullptr : it->second.space.get();
}

const sketch3d::Curve* FramePanel::spaceCurve(const std::string& sketch, const std::string& entity) const {
    const auto* sp = spaceOf(sketch);
    if (!sp) return nullptr;
    for (const auto& c : sp->curves)
        if (c.id == entity && !c.construction && (c.type == sketch3d::EntityType::Line || c.type == sketch3d::EntityType::Arc)) return &c;
    return nullptr;
}

bool FramePanel::pickJoint(const std::string& sketch, const std::string& point) {
    const auto at = worldPoint(sketch, point);
    if (!at) return false;
    std::vector<std::string> ids;
    const auto d = model_.doc();
    for (const auto& g : groups_)
        for (const auto& seg : g.segments) {
            const auto colon = seg.find(':');
            const auto f = colon == std::string::npos ? nullptr : d->active().find(seg.substr(0, colon));
            if (const auto* sc = f ? spaceCurve(seg.substr(0, colon), seg.substr(colon + 1)) : nullptr) {
                for (const Point3& w : {sc->a, sc->b})
                    if ((w - *at).norm() < CHAIN_TOL) ids.push_back(g.id + ":" + seg);
                continue;
            }
            if (!f || !f->sketchData()) continue;
            const auto* e = f->sketchData()->findEntity(seg.substr(colon + 1));
            if (!e) continue;
            const auto ends = curveEnds(*e);
            if (!ends) continue;
            for (const std::string& pid : {ends->first, ends->second}) {
                const auto w = worldPoint(seg.substr(0, colon), pid);
                if (w && (*w - *at).norm() < CHAIN_TOL) ids.push_back(g.id + ":" + seg);
            }
        }
    std::vector<std::string> uniq;
    for (const auto& id : ids)
        if (std::find(uniq.begin(), uniq.end(), id) == uniq.end()) uniq.push_back(id);
    if (uniq.size() < 2 || ids.size() != uniq.size()) {
        setPreviewMessage(txt("ui.frame.jointNeedsTwo"), true);
        return false;
    }
    jointPairs_.clear();
    for (size_t i = 0; i < uniq.size(); ++i)
        for (size_t j = i + 1; j < uniq.size(); ++j) jointPairs_.push_back({uniq[i], uniq[j]});
    {
        const QSignalBlocker block(jointPair_);
        jointPair_->clear();
        for (const auto& [a, b] : jointPairs_) jointPair_->addItem(memberLabel(a) + QString::fromUtf8(" — ") + memberLabel(b));
        jointPair_->setCurrentIndex(0);
    }
    jointPairCaption_->setVisible(jointPairs_.size() > 1);
    jointPair_->setVisible(jointPairs_.size() > 1);
    joint_ = jointPairs_.front();
    loadJoint();
    loadGusset();
    showObjectSections();
    nodeSection_->setExpanded(true);
    refreshLabels();
    return true;
}

int FramePanel::jointIndex() const {
    if (joint_.first.empty()) return -1;
    for (size_t k = 0; k < joints_.size(); ++k) {
        const auto& m = joints_[k]["members"];
        const std::string a = m[0].get<std::string>(), b = m[1].get<std::string>();
        if ((a == joint_.first && b == joint_.second) || (a == joint_.second && b == joint_.first)) return int(k);
    }
    return -1;
}

void FramePanel::setJointField(const char* key, const Json& v) {
    if (loading_ || joint_.first.empty()) return;
    int k = jointIndex();
    if (k < 0) {
        if (v.is_null()) return;
        joints_.push_back(Json{{"members", Json::array({joint_.first, joint_.second})}});
        k = int(joints_.size()) - 1;
    }
    Json& j = joints_[size_t(k)];
    if (v.is_null()) j.erase(key);
    else j[key] = v;
    if (j.size() < 2) joints_.erase(size_t(k));
    loadJoint();
    changed();
}

void FramePanel::loadJoint() {
    const bool loadingBefore = loading_;
    loading_ = true;
    const bool has = !joint_.first.empty();
    jointLabel_->setText(has ? memberLabel(joint_.first) + QString::fromUtf8(" — ") + memberLabel(joint_.second) : txt("ui.frame.jointPick"));
    const int k = jointIndex();
    const Json j = k >= 0 ? joints_[size_t(k)] : Json::object();
    {
        const QSignalBlocker block(jointCorner_);
        selectData(jointCorner_, QString::fromStdString(j.value("corner", std::string())));
    }
    {
        const QSignalBlocker block(jointThrough_);
        jointThrough_->clear();
        jointThrough_->addItem(txt("ui.frame.jointCorner.rule"), QString());
        if (has)
            for (const auto& id : {joint_.first, joint_.second}) jointThrough_->addItem(memberLabel(id), QString::fromStdString(id));
        selectData(jointThrough_, QString::fromStdString(j.value("through", std::string())));
    }
    const auto d = model_.doc();
    jointGap_->widget()->setText(j.contains("gap") ? displayExpr(j["gap"].get<std::string>(), d->lengthUnit()) : QString());
    for (QWidget* w : std::initializer_list<QWidget*>{jointCorner_, jointThrough_, jointGap_->widget()}) w->setEnabled(has);
    jointReset_->setEnabled(k >= 0);
    loading_ = loadingBefore;
    bindPaths();
}

Json FramePanel::joints() const {
    std::set<std::string> ids;
    for (const auto& g : groups_)
        for (const auto& s : g.segments) ids.insert(g.id + ":" + s);
    Json out = Json::array();
    for (const auto& j : joints_)
        if (ids.count(j["members"][0].get<std::string>()) && ids.count(j["members"][1].get<std::string>())) out.push_back(j);
    return out;
}

std::string FramePanel::nextGroupId() const {
    for (int n = 1;; ++n) {
        const std::string id = "g" + std::to_string(n);
        if (std::none_of(groups_.begin(), groups_.end(), [&](const Group& g) { return g.id == id; })) return id;
    }
}

void FramePanel::startNew(const std::optional<std::string>&) {
    nodeArmed_ = false, endShown_ = false;
    editing_.reset();
    title_->setText(baseTitle_);
    groups_ = {Group{}};
    groups_[0].id = "g1";
    current_ = 0;
    member_.clear();
    joints_ = Json::array();
    joint_ = {};
    trims_ = Json::array(), plates_ = Json::array(), end_ = 1, sheet_.clear();
    search_->clear();
    chain_->setChecked(true);
    banner_->hide();
    loadFields();
    changed();
}

void FramePanel::startEdit(const std::string& featureId) {
    nodeArmed_ = false, endShown_ = false;
    const auto d = model_.doc();
    const auto f = d->active().find(featureId);
    if (!f || f->type() != doc::FeatureType::Frame || !f->pattern()) return;
    editing_ = featureId;
    title_->setText(QString::fromStdString(f->name()));
    groups_.clear();
    const Json& def = f->pattern()->def();
    for (const auto& gj : def.value("groups", Json::array())) {
        Group g;
        g.id = gj.value("id", std::string());
        g.profile = gj.value("profile", Json());
        for (const auto& s : gj.value("segments", Json::array())) g.segments.push_back(s.get<std::string>());
        g.anchor = gj.value("anchor", std::string());
        if (gj.contains("offset") && gj["offset"].is_array() && gj["offset"].size() == 2)
            g.offsetX = gj["offset"][0].get<std::string>(), g.offsetY = gj["offset"][1].get<std::string>();
        g.angle = gj.value("angle", std::string("0"));
        g.mirror = gj.value("mirror", false);
        g.corner = gj.value("corner", std::string("miter"));
        g.gap = gj.value("gap", std::string("0"));
        if (gj.contains("bend") && gj["bend"].is_object()) {
            g.bendRadius = gj["bend"].value("radius", std::string());
            g.bendGrip = gj["bend"].value("grip", std::string("0"));
        }
        g.members = gj.value("members", Json::object());
        groups_.push_back(std::move(g));
    }
    if (groups_.empty()) groups_ = {Group{}}, groups_[0].id = "g1";
    joints_ = def.value("joints", Json::array());
    joint_ = {};
    trims_ = def.value("trims", Json::array()), plates_ = def.value("plates", Json::array()), end_ = 1, sheet_.clear();
    if (f->tolerances() && f->tolerances()->is_object())
        for (const auto& [key, tol] : f->tolerances()->items())
            for (auto* arr : {&plates_, &trims_}) {
                const std::string pre = arr == &plates_ ? "plates." : "trims.";
                if (key.rfind(pre, 0) != 0) continue;
                const size_t dot = key.find('.', pre.size());
                if (dot == std::string::npos) continue;
                const size_t i = std::strtoul(key.substr(pre.size(), dot - pre.size()).c_str(), nullptr, 10);
                if (i < arr->size()) (*arr)[i]["_tol"][key.substr(dot + 1)] = tol;
            }
    current_ = 0;
    member_.clear();
    search_->clear();
    chain_->setChecked(true);
    banner_->hide();
    loadFields();
    changed();
}

Json FramePanel::memberValue(const char* key) const {
    const Group& g = group();
    if (!member_.empty() && g.members.contains(member_) && g.members[member_].contains(key)) return g.members[member_][key];
    const std::string k = key;
    if (k == "profile") return g.profile;
    if (k == "anchor") return g.anchor;
    if (k == "angle") return g.angle;
    if (k == "mirror") return g.mirror;
    if (k == "offset") return Json::array({g.offsetX, g.offsetY});
    return {};
}

void FramePanel::setValue(const char* key, const Json& v) {
    if (loading_) return;
    Group& g = group();
    if (!member_.empty()) {
        g.members[member_][key] = v;
    } else {
        const std::string k = key;
        if (k == "profile") g.profile = v;
        else if (k == "anchor") g.anchor = v.get<std::string>();
        else if (k == "angle") g.angle = v.get<std::string>();
        else if (k == "mirror") g.mirror = v.get<bool>();
        else if (k == "offset") g.offsetX = v[0].get<std::string>(), g.offsetY = v[1].get<std::string>();
    }
    if (std::string(key) == "profile") loadFields();
    changed();
}

bool FramePanel::anchorSet(const Json& anchor) const {
    if (!anchor.is_string() || anchor.get<std::string>().empty()) return false;
    const Json p = memberValue("profile");
    const std::string lib = p.is_object() ? p.value("library", std::string()) : std::string();
    return anchor.get<std::string>() != (lib.empty() ? std::string("centroid") : defaultAnchor(lib));
}

std::string FramePanel::defaultAnchor(const std::string& library) const {
    const auto d = model_.doc();
    const doc::LibraryPart* lp = d->libraryPart(library);
    if (lp && lp->profile.is_object()) return lp->profile.value("defaultAnchor", std::string("centroid"));
    return "centroid";
}

bool FramePanel::chooseProfile(const std::string& packageId) {
    auto& s = model_.session();
    std::string size;
    if (const auto cat = api_library::of(s).libraryCatalog())
        if (const auto* item = cat->find(packageId)) {
            size = item->package.description.defaultSize;
            if (size.empty() && !item->package.sizes.rows.empty()) size = item->package.sizes.rows.front().name;
        }
    auto copy = api_library::partsOf(s).embedLibraryProfile(packageId);
    if (!copy) {
        setPreviewMessage(errorText(copy.error()), true);
        return false;
    }
    const Json p{{"library", *copy}, {"size", size}};
    if (member_.empty()) {
        const bool keep = group().anchor.rfind("point:", 0) != 0 && !group().anchor.empty();
        if (!keep) group().anchor = defaultAnchor(*copy);
    }
    setValue("profile", p);
    return true;
}

void FramePanel::fillGroups() {
    group_->clear();
    for (size_t i = 0; i < groups_.size(); ++i)
        group_->addItem(text("ui.frame.groupN", {{"n", QString::number(i + 1)}, {"count", QString::number(groups_[i].segments.size())}}),
                        QString::fromStdString(groups_[i].id));
    group_->setCurrentIndex(current_);
    removeGroup_->setEnabled(groups_.size() > 1);
}

void FramePanel::fillMembers() {
    member_box_->clear();
    member_box_->addItem(txt("ui.frame.wholeGroup"), QString());
    const auto d = model_.doc();
    for (const auto& seg : group().segments) {
        const auto colon = seg.find(':');
        const auto f = colon == std::string::npos ? nullptr : d->active().find(seg.substr(0, colon));
        QString label = QString::fromStdString((f ? f->name() : seg.substr(0, colon)) + ": " + (colon == std::string::npos ? seg : seg.substr(colon + 1)));
        if (group().members.contains(seg)) label += " *";
        member_box_->addItem(label, QString::fromStdString(seg));
    }
    if (std::find(group().segments.begin(), group().segments.end(), member_) == group().segments.end()) member_.clear();
    selectData(member_box_, QString::fromStdString(member_));
    memberReset_->setEnabled(!member_.empty() && group().members.contains(member_));
}

void FramePanel::fillProfiles() {
    const QSignalBlocker block(profile_);
    profile_->clear();
    profile_->addItem(txt("ui.frame.chooseProfile"), QString());
    auto& s = model_.session();
    const auto cat = api_library::of(s).libraryCatalog();
    const Json p = memberValue("profile");
    const auto d = model_.doc();
    const doc::LibraryPart* lp = p.is_object() ? d->libraryPart(p.value("library", std::string())) : nullptr;
    std::set<std::string> shown;
    if (cat) {
        const std::string q = search_->text().trimmed().toStdString();
        std::vector<size_t> idx;
        if (q.empty())
            for (size_t i = 0; i < cat->items.size(); ++i) idx.push_back(i);
        else
            idx = api_library::partsOf(s).librarySearch(q);
        for (size_t i : idx) {
            const auto& it = cat->items[i];
            if (!it.shadowedBy.empty() || !it.package.description.profile.is_object()) continue;
            if (!shown.insert(it.package.description.id).second) continue;
            profile_->addItem(QString::fromStdString(api_library::of(s).libraryText(it.package.description.title)), QString::fromStdString(it.package.description.id));
        }
    }
    if (lp && !shown.count(lp->package))
        profile_->addItem(QString::fromStdString(lp->title), QString::fromStdString(lp->package));
    selectData(profile_, lp ? QString::fromStdString(lp->package) : QString());
    if (profile_->currentIndex() < 0) profile_->setCurrentIndex(0);
}

void FramePanel::loadFields() {
    loading_ = true;
    if (current_ >= int(groups_.size())) current_ = 0;
    fillGroups();
    fillMembers();
    fillProfiles();
    const auto d = model_.doc();
    const Json p = memberValue("profile");
    const doc::LibraryPart* lp = p.is_object() ? d->libraryPart(p.value("library", std::string())) : nullptr;
    {
        const QSignalBlocker block(size_);
        size_->clear();
        const doc::VariantTable* vt = lp && lp->document ? lp->document->variantTable(lp->sizesTable) : nullptr;
        if (vt)
            for (const auto& r : vt->variants) size_->addItem(QString::fromStdString(r.name), QString::fromStdString(r.name));
        selectData(size_, p.is_object() ? QString::fromStdString(p.value("size", std::string())) : QString());
    }
    {
        const QSignalBlocker block(anchor_);
        anchor_->clear();
        anchor_->addItem(txt("ui.frame.anchor.centroid"), QString("centroid"));
        for (const auto& [k, label] : BBOX_ANCHORS) anchor_->addItem(txt(label), QString("bbox:") + k);
        if (lp && lp->profile.is_object())
            for (const auto& a : lp->profile.value("anchors", Json::array())) {
                const std::string name = a.value("name", std::string());
                anchor_->addItem(QString::fromStdString(a.value("label", name)), QString::fromStdString("point:" + name));
            }
        selectData(anchor_, QString::fromStdString(jsonText(memberValue("anchor"), "")));
    }
    loadPreview();
    const Json off = memberValue("offset");
    offsetX_->widget()->setText(displayExpr(jsonText(off.is_array() ? off[0] : Json(), "0"), d->lengthUnit()));
    offsetY_->widget()->setText(displayExpr(jsonText(off.is_array() ? off[1] : Json(), "0"), d->lengthUnit()));
    angle_->widget()->setText(displayExpr(jsonText(memberValue("angle"), "0"), d->angleUnit()));
    {
        const QSignalBlocker block(mirror_);
        mirror_->setChecked(memberValue("mirror").is_boolean() && memberValue("mirror").get<bool>());
    }
    {
        const QSignalBlocker block(corner_);
        selectData(corner_, QString::fromStdString(group().corner));
    }
    gap_->widget()->setText(displayExpr(group().gap, d->lengthUnit()));
    corner_->setEnabled(member_.empty());
    gap_->widget()->setEnabled(member_.empty());
    bendRadius_->widget()->setText(group().bendRadius.empty() ? QString() : displayExpr(group().bendRadius, d->lengthUnit()));
    bendGrip_->widget()->setText(displayExpr(group().bendGrip, d->lengthUnit()));
    bendRadius_->widget()->setEnabled(member_.empty());
    bendGrip_->widget()->setEnabled(member_.empty() && !group().bendRadius.empty());
    loadJoint();
    loadGusset();
    loadEnd();
    loadSheets();
    loading_ = false;
    showObjectSections();
}

bool FramePanel::canAccept() const {
    if (groups_.empty()) return false;
    for (const auto& g : groups_)
        if (g.segments.empty() || !g.profile.is_object() || g.anchor.empty()) return false;
    return true;
}

QString FramePanel::whyNotAccept() const {
    for (const auto& g : groups_) {
        if (g.segments.empty()) return txt("ui.frame.requiredSegment");
        if (!g.profile.is_object()) return txt("ui.frame.requiredProfile");
    }
    return FeaturePanel::whyNotAccept();
}

QString FramePanel::needed() const { return txt("ui.frame.requiredSegment"); }
QString FramePanel::prompt() const {
    if (nodeArmed_ && joint_.first.empty()) return txt("ui.frame.jointPick");
    return txt(group().profile.is_object() ? "ui.frame.selectSegments" : "ui.frame.requiredProfile");
}

std::vector<std::string> FramePanel::skeletonSketches() const {
    std::vector<std::string> out;
    const auto d = model_.doc();
    const auto& el = d->active();
    const int end = editing_ ? el.indexOf(*editing_) : int(el.features().size());
    for (int i = 0; i < end && i < int(el.features().size()); ++i)
        if ((el.features()[size_t(i)]->sketchData() || el.features()[size_t(i)]->type() == doc::FeatureType::Sketch3d) &&
            !el.features()[size_t(i)]->suppressed())
            out.push_back(el.features()[size_t(i)]->id());
    return out;
}

std::vector<std::string> FramePanel::chainOf(const std::string& sketch, const std::string& entity) const {
    if (const auto* sp = spaceOf(sketch)) {
        std::vector<const sketch3d::Curve*> cs;
        for (const auto& c : sp->curves)
            if (spaceCurve(sketch, c.id)) cs.push_back(&c);
        auto touches = [](const sketch3d::Curve& x, const sketch3d::Curve& y) {
            for (const Point3& p : {x.a, x.b})
                for (const Point3& q : {y.a, y.b})
                    if ((p - q).norm() < CHAIN_TOL) return true;
            return false;
        };
        std::set<std::string> seen{entity};
        std::deque<std::string> todo{entity};
        while (!todo.empty()) {
            const std::string cur = todo.front();
            todo.pop_front();
            const auto it = std::find_if(cs.begin(), cs.end(), [&](const sketch3d::Curve* c) { return c->id == cur; });
            if (it == cs.end()) continue;
            for (const auto* c : cs)
                if (!seen.count(c->id) && touches(**it, *c)) seen.insert(c->id), todo.push_back(c->id);
        }
        std::vector<std::string> ordered;
        for (const auto* c : cs)
            if (seen.count(c->id)) ordered.push_back(c->id);
        return ordered.empty() ? std::vector<std::string>{entity} : ordered;
    }
    const auto d = model_.doc();
    const auto f = d->active().find(sketch);
    auto st = api_sketch::of(model_.session()).sketchState(sketch);
    if (!f || !f->sketchData() || !st) return {entity};
    const auto& P = st->result.state.points;
    struct L {
        std::string id;
        Point2 a, b;
    };
    std::vector<L> lines;
    for (const auto& e : f->sketchData()->entities) {
        if (!skeletonCurve(e)) continue;
        const auto ends = curveEnds(e);
        if (ends && P.count(ends->first) && P.count(ends->second)) lines.push_back({e.id, P.at(ends->first), P.at(ends->second)});
    }
    auto touches = [](const L& x, const L& y) {
        for (const Point2& p : {x.a, x.b})
            for (const Point2& q : {y.a, y.b})
                if ((p - q).norm() < CHAIN_TOL) return true;
        return false;
    };
    std::vector<std::string> out;
    std::set<std::string> seen{entity};
    std::deque<std::string> todo{entity};
    while (!todo.empty()) {
        const std::string cur = todo.front();
        todo.pop_front();
        out.push_back(cur);
        const auto it = std::find_if(lines.begin(), lines.end(), [&](const L& l) { return l.id == cur; });
        if (it == lines.end()) continue;
        for (const auto& l : lines)
            if (!seen.count(l.id) && touches(*it, l)) seen.insert(l.id), todo.push_back(l.id);
    }
    std::vector<std::string> ordered;
    for (const auto& l : lines)
        if (seen.count(l.id)) ordered.push_back(l.id);
    return ordered.empty() ? out : ordered;
}

void FramePanel::toggleSegment(const std::string& ref, bool chain) {
    auto& segs = group().segments;
    const bool had = std::find(segs.begin(), segs.end(), ref) != segs.end();
    std::vector<std::string> refs{ref};
    if (chain) {
        const auto colon = ref.find(':');
        refs.clear();
        for (const auto& e : chainOf(ref.substr(0, colon), ref.substr(colon + 1))) refs.push_back(ref.substr(0, colon) + ":" + e);
    }
    for (const auto& r : refs) {
        for (size_t gi = 0; gi < groups_.size(); ++gi) {
            if (int(gi) == current_) continue;
            auto& o = groups_[gi].segments;
            if (auto it = std::find(o.begin(), o.end(), r); it != o.end()) o.erase(it), groups_[gi].members.erase(r);
        }
        auto it = std::find(segs.begin(), segs.end(), r);
        if (had && it != segs.end()) {
            segs.erase(it);
            group().members.erase(r);
            if (member_ == r) member_.clear();
        } else if (!had && it == segs.end()) {
            segs.push_back(r);
        }
    }
    loadFields();
    changed();
}

bool FramePanel::pick(const PickTarget& t) {
    if (t.kind != PickTarget::Kind::SketchEntity || t.body.empty()) return false;
    const auto d = model_.doc();
    const auto f = d->active().find(t.body);
    const auto sk = skeletonSketches();
    if (!f || std::find(sk.begin(), sk.end(), t.body) == sk.end()) return false;
    if (const auto* sp = spaceOf(t.body)) {
        if (sp->points.count(t.name)) return pickJoint(t.body, t.name);
        if (!spaceCurve(t.body, t.name)) return false;
        toggleSegment(t.body + ":" + t.name, chain_->isChecked());
        return true;
    }
    if (!f->sketchData()) return false;
    const auto& ents = f->sketchData()->entities;
    const auto e = std::find_if(ents.begin(), ents.end(), [&](const sketch::Entity& x) { return x.id == t.name; });
    if (e != ents.end() && e->type == sketch::EntityType::Point) return pickJoint(t.body, t.name);
    if (e == ents.end() || !skeletonCurve(*e)) return false;
    toggleSegment(t.body + ":" + t.name, chain_->isChecked());
    return true;
}

std::vector<PickTarget> FramePanel::selectedTargets() const {
    std::vector<PickTarget> out;
    for (const auto& s : group().segments) {
        const auto colon = s.find(':');
        if (colon != std::string::npos) out.push_back({PickTarget::Kind::SketchEntity, s.substr(0, colon), s.substr(colon + 1)});
    }
    return out;
}

void FramePanel::updateLabels() {
    bindPaths();
    std::vector<SelectionItem> items;
    const auto d = model_.doc();
    for (const auto& s : group().segments) {
        const auto colon = s.find(':');
        if (colon == std::string::npos) continue;
        const auto f = d->active().find(s.substr(0, colon));
        items.push_back({QString::fromStdString((f ? f->name() : s.substr(0, colon)) + ": " + s.substr(colon + 1)),
                         {{PickTarget::Kind::SketchEntity, s.substr(0, colon), s.substr(colon + 1)}},
                         s});
    }
    segmentsLabel_->setSelection(std::move(items));
    for (auto* f : {offsetX_, offsetY_, gap_}) showExprState(f, expr::LENGTH);
    showExprState(bendRadius_, expr::LENGTH);
    if (bendGrip_->widget()->isEnabled()) showExprState(bendGrip_, expr::LENGTH);
    showExprState(jointGap_, expr::LENGTH);
    for (auto* f : {trimGap_, capInset_, gussetChamfer_})
        if (f->widget()->isEnabled()) showExprState(f, expr::LENGTH);
    for (auto* f : {capThickness_, gussetLeg1_, gussetLeg2_, gussetThickness_, sheetThickness_})
        if (f->widget()->isEnabled() && !f->widget()->text().trimmed().isEmpty()) showExprState(f, expr::LENGTH);
    showExprState(angle_, expr::ANGLE);
    for (int i = 0; i < group_->count() && i < int(groups_.size()); ++i)
        group_->setItemText(i, text("ui.frame.groupN", {{"n", QString::number(i + 1)}, {"count", QString::number(groups_[size_t(i)].segments.size())}}));
}

Json FramePanel::definition() const {
    Json groups = Json::array();
    for (const auto& g : groups_) {
        Json j{{"id", g.id}, {"segments", g.segments}, {"anchor", g.anchor}};
        if (g.profile.is_object()) j["profile"] = g.profile;
        if (g.offsetX != "0" || g.offsetY != "0") j["offset"] = Json::array({g.offsetX, g.offsetY});
        if (g.angle != "0") j["angle"] = g.angle;
        if (g.mirror) j["mirror"] = true;
        if (g.corner != "miter") j["corner"] = g.corner;
        if (g.gap != "0") j["gap"] = g.gap;
        if (!g.bendRadius.empty()) {
            j["bend"] = {{"radius", g.bendRadius}};
            if (g.bendGrip != "0") j["bend"]["grip"] = g.bendGrip;
        }
        if (!g.members.empty()) {
            Json m = Json::object();
            for (const auto& [k, v] : g.members.items())
                if (std::find(g.segments.begin(), g.segments.end(), k) != g.segments.end() && !v.empty()) m[k] = v;
            if (!m.empty()) j["members"] = m;
        }
        groups.push_back(j);
    }
    Json out{{"type", "frame"}, {"groups", groups}};
    if (const Json js = joints(); !js.empty()) out["joints"] = js;
    if (const Json ts = trims(); !ts.empty()) out["trims"] = ts;
    if (const Json ps = plates(); !ps.empty()) out["plates"] = ps;
    Json tols = Json::object();
    auto put = [&](const Json& arr, const Json& written, const char* pre) {
        size_t w = 0;
        for (const auto& o : arr) {
            if (w >= written.size()) break;
            Json clean = o;
            clean.erase("_tol");
            if (clean != written[w]) continue;
            if (o.contains("_tol"))
                for (const auto& [param, tol] : o["_tol"].items()) tols[std::string(pre) + std::to_string(w) + "." + param] = tol;
            ++w;
        }
    };
    put(trims_, out.value("trims", Json::array()), "trims.");
    put(plates_, out.value("plates", Json::array()), "plates.");
    if (!tols.empty()) out["tolerances"] = tols;
    return out;
}

}
