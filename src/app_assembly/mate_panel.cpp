// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/mate_panel.h"
#include "app_assembly/mate_panel_api.h"

#include "app_assembly/widgets.h"
#include "app_features/panel_model.h"
#include "app_widgets/icons.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "api_assembly/assembly_state.h"
#include "api_assembly/motion.h"
#include "doc/model.h"
#include "expr/quantity.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <QFormLayout>
#include <QKeyEvent>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace construe::app {

namespace {

class EnterApplies final : public QObject {
public:
    EnterApplies(std::function<void()> apply, QObject* parent) : QObject(parent), apply_(std::move(apply)) {}
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() != QEvent::KeyPress) return false;
        const int k = static_cast<QKeyEvent*>(e)->key();
        if (k != Qt::Key_Return && k != Qt::Key_Enter) return false;
        apply_();
        return true;
    }

private:
    std::function<void()> apply_;
};

constexpr const char* PANEL_OWN_ENTER = "construeOwnEnter";

}

namespace {
const std::pair<const char*, const char*> TYPES[] = {{"coincident", "ui.common.coincident"}, {"concentric", "ui.common.concentric"}, {"distance", "ui.common.distance"},
                                                     {"angle", "ui.common.angle"}, {"parallel", "ui.common.parallel"}, {"perpendicular", "ui.common.perpendicular"},
                                                     {"tangent", "ui.mate.tangent"}, {"gear", "ui.mate.gear"}, {"lock", "ui.mate.lock"},
                                                     {"csys", "ui.mate.csys"},
                                                     {"symmetric", "ui.mate.symmetric"}, {"width", "ui.mate.width"}, {"path", "ui.mate.path"},
                                                     {"screw", "ui.mate.screw"}, {"cam", "ui.mate.cam"}};
const std::pair<const char*, const char*> MECHANICAL[] = {{"joint:revolute", "ui.mate.jointRevolute"}, {"joint:slider", "ui.mate.jointSlider"},
                                                          {"joint:cylindrical", "ui.mate.jointCylindrical"}, {"joint:planar", "ui.mate.jointPlanar"},
                                                          {"joint:ball", "ui.mate.jointBall"}, {"slot", "ui.mate.slot"}, {"universal", "ui.mate.universal"}};
constexpr double ROCK_STEPS = 1000;
const std::pair<const char*, const char*> TYPE_ICONS[] = {{"screw", "mateScrew"}, {"cam", "mateCam"}};
}

MatePanel::MatePanel(PanelModel& model, QWidget* parent) : CommandPanel(parent), model_(model) {
    setObjectName("matePanel");
    QVBoxLayout* col = new QVBoxLayout(this);
    auto* head = app_widgets::createPanelHeader(txt("ui.common.mate"), PanelHeader::CommandButtons{"mateOk", "mateCancel"});
    col->addWidget(head->widget());
    setAcceptButton(head->okButton());
    seriesHint_ = new QLabel;
    seriesHint_->setObjectName("mateSeriesHint");
    seriesHint_->setWordWrap(true);
    seriesHint_->hide();
    col->addWidget(seriesHint_);
    auto* body = new QWidget;
    body->setObjectName("panelBody");
    auto* bodyCol = new QVBoxLayout(body);
    bodyCol->setContentsMargins(0, 0, 0, 0);
    col->addWidget(new PanelScroll(body), 1);
    col = bodyCol;
    auto* form = form_ = new PanelForm;
    col->addLayout(form);
    refsLabel_ = app_widgets::createSelectionFieldWidget("mateRefs", txt("ui.mate.clickTwoObjectsInThe"), this);
    refsLabel_->setRequired(true);
    refsLabel_->addTo(form, txt("ui.mate.objects"));
    refItems_ = refsLabel_->items();
    refsLabel_->onRemoved(this, [this](int i) {
        if (i < int(refs_.size())) toggleRef(refs_[size_t(i)]);
    });
    meaning_ = new QLabel;
    meaning_->setObjectName("mateMeaning");
    meaning_->setWordWrap(true);
    meaning_->hide();
    form->addRow(meaning_);
    type_ = new QComboBox;
    type_->setObjectName("mateType");
    for (const auto& [id, label] : TYPES) type_->addItem(QString::fromUtf8(txt(label)), QString(id));
    for (const auto& [id, icon] : TYPE_ICONS) type_->setItemIcon(type_->findData(QString(id)), app::commandIcon(icon));
    type_->insertSeparator(type_->count());
    for (const auto& [id, label] : MECHANICAL) type_->addItem(QString::fromUtf8(txt(label)), QString(id));
    form->addRow(txt("ui.common.type"), type_);
    value_ = app_widgets::createExprField();
    value_->setChecker(&model_.session(), expr::LENGTH);
    value_->widget()->setObjectName("mateValue");
    valueLabel_ = new QLabel(txt("ui.common.value"));
    tolerance_ = app_widgets::createToleranceField();
    tolerance_->widget()->setObjectName("mateTolerance");
    tolerance_->widget()->setPlaceholderText(txt("ui.sketch.tolerancePlaceholder"));
    tolerance_->setTipKey("ui.feature.toleranceTip");
    tolerance_->setSizeAllowed(false);
    tolerance_->widget()->setFixedWidth(DIM_TOL_FIELD_W_PX);
    valueRow_ = new QWidget;
    auto* vrow = new QHBoxLayout(valueRow_);
    vrow->setContentsMargins(0, 0, 0, 0);
    vrow->setSpacing(2);
    vrow->addWidget(value_->widget(), 1);
    vrow->addWidget(tolerance_->widget());
    form->addRow(valueLabel_, valueRow_);
    limitsMode_ = new QComboBox;
    limitsMode_->setObjectName("mateLimitsMode");
    limitsMode_->addItem(QString::fromUtf8(txt("ui.mate.modeValue")), QString("value"));
    limitsMode_->addItem(QString::fromUtf8(txt("ui.mate.modeLimits")), QString("limits"));
    limitsModeLabel_ = new QLabel(txt("ui.mate.mode"));
    form->addRow(limitsModeLabel_, limitsMode_);
    limitsOn_ = new QCheckBox(txt("ui.mate.limits"));
    limitsOn_->setObjectName("mateLimits");
    form->addRow(limitsOn_);
    limitsBox_ = new QWidget;
    limitsBox_->setObjectName("mateLimitsBox");
    new QVBoxLayout(limitsBox_);
    limitsBox_->layout()->setContentsMargins(0, 0, 0, 0);
    form->addRow(limitsBox_);
    connect(limitsMode_, &QComboBox::activated, this, [this] {
        sync();
        emit changed();
    });
    connect(limitsOn_, &QCheckBox::toggled, this, [this] {
        sync();
        emit changed();
    });
    ratioMode_ = new QComboBox;
    ratioMode_->setObjectName("mateRatioMode");
    ratioMode_->addItem(QString::fromUtf8(txt("ui.mate.ratioByTeeth")), QString("teeth"));
    ratioMode_->addItem(QString::fromUtf8(txt("ui.mate.ratioByHand")), QString("hand"));
    ratioModeLabel_ = new QLabel(txt("ui.mate.ratioMode"));
    form->addRow(ratioModeLabel_, ratioMode_);
    reverse_ = new QCheckBox(txt("ui.mate.reverse"));
    reverse_->setObjectName("mateReverse");
    form->addRow(reverse_);
    connect(ratioMode_, &QComboBox::activated, this, [this] {
        if (ratioMode_->currentData().toString() == "hand" && value_->widget()->text().trimmed().isEmpty()) value_->widget()->setText("1");
        sync();
        emit changed();
    });
    connect(reverse_, &QCheckBox::toggled, this, [this] { emit changed(); });
    rock_ = new QPushButton(txt("ui.mate.rock"));
    rock_->setObjectName("mateRock");
    rock_->setCheckable(true);
    rock_->setToolTip(txt("ui.mate.rockTip"));
    form->addRow(rock_);
    rockBox_ = new QWidget;
    {
        auto* rl = new QHBoxLayout(rockBox_);
        rl->setContentsMargins(0, 0, 0, 0);
        rockCoord_ = new QComboBox;
        rockCoord_->setObjectName("mateRockCoordinate");
        rockSlider_ = new QSlider(Qt::Horizontal);
        rockSlider_->setObjectName("mateRockSlider");
        rockSlider_->setRange(0, int(ROCK_STEPS));
        rockValue_ = new QLineEdit;
        rockValue_->setObjectName("mateRockValue");
        rockValue_->setFixedWidth(70);
        rl->addWidget(rockCoord_);
        rl->addWidget(rockSlider_, 1);
        rl->addWidget(rockValue_);
    }
    form->addRow(rockBox_);
    rockBox_->hide();
    connect(rock_, &QPushButton::toggled, this, [this](bool on) {
        if (!on) return stopRock();
        rockCoord_->clear();
        for (const auto& c : doc::mateCoordinates(type(), kind())) rockCoord_->addItem(QString::fromUtf8(txt(("ui.motion.coord." + c).c_str())), QString::fromStdString(c));
        rockBox_->show();
        const auto [lo, hi] = rockRange();
        const QSignalBlocker b(rockSlider_);
        rockSlider_->setValue(int(ROCK_STEPS / 2));
        rockTo(lo + (hi - lo) / 2);
    });
    connect(rockCoord_, &QComboBox::activated, this, [this] {
        const auto [lo, hi] = rockRange();
        rockTo(lo + (hi - lo) / 2);
    });
    connect(rockSlider_, &QSlider::valueChanged, this, [this](int v) {
        const auto [lo, hi] = rockRange();
        rockTo(lo + (hi - lo) * v / ROCK_STEPS);
    });
    const auto applyRock = [this] {
        bool ok = false;
        const double v = rockValue_->text().replace(',', '.').toDouble(&ok);
        if (ok) rockTo(v);
    };
    connect(rockValue_, &QLineEdit::editingFinished, this, applyRock);
    rockValue_->installEventFilter(new EnterApplies(applyRock, rockValue_));
    for (int i = 0; i < 2; ++i) {
        refMode_[i] = new QComboBox;
        refMode_[i]->setObjectName(i == 0 ? "mateRefMode1" : "mateRefMode2");
        refModeLabel_[i] = new QLabel(txt(i == 0 ? "ui.mate.object1" : "ui.mate.object2"));
        form->addRow(refModeLabel_[i], refMode_[i]);
        refMode_[i]->hide();
        refModeLabel_[i]->hide();
        connect(refMode_[i], &QComboBox::activated, this, [this] {
            modesTouched_ = true;
            turned_ = false;
            emit changed();
        });
    }
    nonParallel_ = new QCheckBox(txt("ui.mate.nonParallel"));
    nonParallel_->setObjectName("mateNonParallel");
    nonParallel_->setToolTip(txt("ui.mate.nonParallelTip"));
    nonParallel_->hide();
    form->addRow(nonParallel_);
    contact_ = new QComboBox;
    contact_->setObjectName("mateContact");
    contact_->addItem(QString::fromUtf8(txt("ui.mate.contactCircle")), QString("circle"));
    contact_->addItem(QString::fromUtf8(txt("ui.mate.contactPoint")), QString("point"));
    contactLabel_ = new QLabel(txt("ui.mate.contact"));
    form->addRow(contactLabel_, contact_);
    contact_->hide();
    contactLabel_->hide();
    connect(nonParallel_, &QCheckBox::toggled, this, [this] {
        turned_ = false;
        emit changed();
    });
    connect(contact_, &QComboBox::activated, this, [this] {
        turned_ = false;
        emit changed();
    });
    noRotation_ = new QCheckBox(txt("ui.mate.noRotation"));
    noRotation_->setObjectName("mateNoRotation");
    noRotation_->setToolTip(txt("ui.mate.noRotationTip"));
    noRotation_->hide();
    form->addRow(noRotation_);
    connect(noRotation_, &QCheckBox::toggled, this, [this] { emit changed(); });
    gearKind_ = new QComboBox;
    gearKind_->setObjectName("mateGearKind");
    gearKind_->addItem(QString::fromUtf8(txt("ui.mate.gearParallel")), QString());
    gearKind_->addItem(QString::fromUtf8(txt("ui.mate.gearBevel")), QString("bevel"));
    gearKind_->addItem(QString::fromUtf8(txt("ui.mate.gearWorm")), QString("worm"));
    gearKindLabel_ = new QLabel(txt("ui.mate.gearKind"));
    form->addRow(gearKindLabel_, gearKind_);
    starts_ = new QSpinBox;
    starts_->setObjectName("mateStarts");
    starts_->setRange(1, 100);
    startsLabel_ = new QLabel(txt("ui.mate.starts"));
    form->addRow(startsLabel_, starts_);
    for (QWidget* w : {static_cast<QWidget*>(gearKind_), static_cast<QWidget*>(gearKindLabel_), static_cast<QWidget*>(starts_),
                       static_cast<QWidget*>(startsLabel_)})
        w->hide();
    connect(gearKind_, &QComboBox::activated, this, [this] {
        sync();
        emit changed();
    });
    connect(starts_, &QSpinBox::valueChanged, this, [this] { emit changed(); });
    construction_ = new QCheckBox(txt("ui.mate.partConstructionGeometry"));
    construction_->setObjectName("mateConstruction");
    construction_->setToolTip(txt("ui.mate.showPartPlanesAxesAnd"));
    col->addWidget(construction_);
    connect(construction_, &QCheckBox::toggled, this, [this](bool on) { emit constructionToggled(on); });
    turn_ = new QPushButton(txt("ui.mate.flip"));
    turn_->setObjectName("mateTurn");
    turn_->setToolTip(txt("ui.mate.flipThePartToThe"));
    turn_->hide();
    col->addWidget(turn_);
    status_ = app_widgets::createPanelMessage("mateStatus");
    col->addWidget(status_->widget());
    typeHint_ = new QLabel;
    typeHint_->setObjectName("mateTypeHint");
    typeHint_->setWordWrap(true);
    typeHint_->setStyleSheet(QString("color: %1").arg(COLOR_WARNING.color.name()));
    typeHint_->hide();
    col->addWidget(typeHint_);
    next_ = new QPushButton(txt("ui.mate.okNext"));
    next_->setObjectName("mateNext");
    next_->setToolTip(txt("ui.mate.saveTheMateAndStart"));
    next_->hide();
    col->addWidget(next_);
    col->addStretch(1);
    auto* reading = form->addSection("mateReading", txt("ui.panelSection.objectReading"));
    form->moveToSection(reading, {meaning_, refMode_[0], refMode_[1], nonParallel_, contact_, noRotation_});
    reading->setOpensWhenShown(true);
    connect(next_, &QPushButton::clicked, this, [this] { emit nextRequested(); });
    connect(type_, &QComboBox::activated, this, [this] {
        typeChosen_ = true;
        setTypeHint({});
        sync();
        emit changed();
    });
    connect(value_->widget(), &QLineEdit::textEdited, this, [this] { emit changed(); });
    tolerance_->onToleranceEdited(this, [this] { emit changed(); });
    tolerance_->widget()->setProperty(PANEL_OWN_ENTER, true);
    tolerance_->onAcceptRequested(this, [this] { emit accepted(); });
    connect(turn_, &QPushButton::clicked, this, [this] {
        turned_ = !turned_;
        emit changed();
    });
    head->onAccepted(this, [this] { accepted(); });
    head->onCancelled(this, [this] { cancelled(); });
    head->acceptOnEnter(this);
}

void MatePanel::start(const std::optional<std::string>& editing, const std::vector<std::string>& refs, const std::string& type,
                      const std::string& value) {
    editing_ = editing;
    form_->collapseSections();
    turned_ = false;
    modesTouched_ = editing.has_value();
    for (int i = 0; i < 2; ++i) setRefModeChoices(i, RefModeLabels::None);
    setOptions(false, {});
    setOptionsOffered(false, false);
    refs_ = refs;
    typeChosen_ = editing.has_value() || !type.empty();
    setTypeHint({});
    if (refs_.size() > 3) refs_.resize(3);
    {
        const QSignalBlocker b1(type_);
        std::string shown = type.empty() ? "coincident" : type;
        if (editing && type == "joint")
            if (const auto d = model_.doc())
                for (const auto& m : d->active().mates())
                    if (m.id() == *editing) shown = "joint:" + m.kind();
        type_->setCurrentIndex(std::max(0, type_->findData(QString::fromStdString(shown))));
        value_->widget()->setText(QString::fromStdString(value));
        const QSignalBlocker b3(tolerance_->widget());
        tolerance_->setAngular(type == "angle");
        tolerance_->setTolerance(nullptr);
        const QSignalBlocker b2(noRotation_);
        noRotation_->setChecked(false);
        std::string kind;
        int starts = 1;
        if (editing && type == "gear")
            if (const auto d = model_.doc())
                for (const auto& m : d->active().mates())
                    if (m.id() == *editing) kind = m.gearKind(), starts = m.starts().value_or(1);
        const QSignalBlocker b4(gearKind_);
        gearKind_->setCurrentIndex(std::max(0, gearKind_->findData(QString::fromStdString(kind))));
        const QSignalBlocker b5(starts_);
        starts_->setValue(starts);
    }
    stopRock();
    {
        Json lim;
        bool hand = false, rev = false;
        if (editing)
            if (const auto d = model_.doc())
                for (const auto& m : d->active().mates())
                    if (m.id() == *editing) {
                        if (m.limits()) lim = *m.limits();
                        hand = m.type() == "gear" && m.value().has_value();
                        rev = m.type() == "gear" && m.flip();
                    }
        const QSignalBlocker b6(ratioMode_), b7(reverse_);
        ratioMode_->setCurrentIndex(hand ? 1 : 0);
        reverse_->setChecked(rev);
        setLimits(lim);
    }
    sync();
    form_->captureSectionDefaults(!editing.has_value());
    form_->endOpening();
}

void MatePanel::setNoRotation(bool on) {
    const QSignalBlocker b(noRotation_);
    noRotation_->setChecked(on);
}

bool MatePanel::noRotation() const { return noRotation_->isChecked(); }

void MatePanel::setStatus(const QString& text, bool error) {
    status_->setMessage(text, error ? PanelMessage::Kind::Error : PanelMessage::Kind::Info);
}

void MatePanel::setNextVisible(bool v) { next_->setVisible(v); }

void MatePanel::setTurnAvailable(bool v) {
    turn_->setVisible(v);
    if (!v) turned_ = false;
}

void MatePanel::setRefModeChoices(int i, RefModeLabels labels) {
    if (labels != refModeLabels_[i]) {
        const QString was = refMode_[i]->currentData().toString();
        const QSignalBlocker b(refMode_[i]);
        refMode_[i]->clear();
        if (labels == RefModeLabels::CircleCentre) {
            refMode_[i]->addItem(txt("ui.mate.onAxis"), QString("axis"));
            refMode_[i]->addItem(txt("ui.mate.fromCenter"), QString("center"));
            refMode_[i]->addItem(txt("ui.mate.fromCircle"), QString("surface"));
        } else if (labels != RefModeLabels::None) {
            refMode_[i]->addItem(txt(labels == RefModeLabels::Axis ? "ui.mate.fromAxis" : "ui.mate.fromCenter"), QString("axis"));
            refMode_[i]->addItem(txt(labels == RefModeLabels::Circle ? "ui.mate.fromCircle" : "ui.mate.fromSurface"), QString("surface"));
        }
        if (labels != RefModeLabels::None) refMode_[i]->setCurrentIndex(std::max(0, refMode_[i]->findData(was)));
        refModeLabels_[i] = labels;
    }
    refMode_[i]->setVisible(labels != RefModeLabels::None);
    refModeLabel_[i]->setVisible(labels != RefModeLabels::None);
}

void MatePanel::setRefModes(const regen::MateRefModes& modes) {
    for (int i = 0; i < 2; ++i) {
        const QSignalBlocker b(refMode_[i]);
        if (refMode_[i]->count() == 0) {
            refMode_[i]->addItem(QString(), QString("axis"));
            refMode_[i]->addItem(QString(), QString("surface"));
            refMode_[i]->addItem(QString(), QString("center"));
        }
        refMode_[i]->setCurrentIndex(std::max(0, refMode_[i]->findData(QString::fromStdString(modes[size_t(i)]))));
    }
}

regen::MateRefModes MatePanel::refModes() const {
    regen::MateRefModes m = regen::MATE_AXIS_MODES;
    for (int i = 0; i < 2; ++i)
        if (refModeLabels_[i] != RefModeLabels::None) {
            const QString v = refMode_[i]->currentData().toString();
            if (v == "surface" || v == "center") m[size_t(i)] = v.toStdString();
        }
    return m;
}

void MatePanel::setMeaning(const QString& text) {
    meaning_->setText(text);
    meaning_->setVisible(!text.isEmpty());
}

void MatePanel::setTurnKind(api::MateTurnKind kind) {
    const QString label = mateTurnLabel(kind);
    if (!label.isEmpty()) turn_->setText(label);
    setTurnAvailable(!label.isEmpty());
}

void MatePanel::setOptionsOffered(bool nonParallel, bool contact) {
    nonParallel_->setVisible(nonParallel);
    contact_->setVisible(contact);
    contactLabel_->setVisible(contact);
}

void MatePanel::setOptions(bool nonParallel, const std::string& contact) {
    const QSignalBlocker b1(nonParallel_), b2(contact_);
    nonParallel_->setChecked(nonParallel);
    contact_->setCurrentIndex(contact == "point" ? 1 : 0);
}

void MatePanel::setSeriesHint(const QString& text) {
    seriesHint_->setText(text);
    seriesHint_->setVisible(!text.isEmpty());
}

void MatePanel::toggleRef(const std::string& ref) {
    auto it = std::find(refs_.begin(), refs_.end(), ref);
    if (it != refs_.end()) refs_.erase(it);
    else if (refs_.size() < 3) refs_.push_back(ref);
    modesTouched_ = false;
    setTypeHint({});
    sync();
    emit changed();
}

void MatePanel::suggestType(const std::string& type) {
    const QSignalBlocker b(type_);
    type_->setCurrentIndex(std::max(0, type_->findData(QString::fromStdString(type))));
    sync();
}

std::string MatePanel::type() const {
    const std::string t = type_->currentData().toString().toStdString();
    return t.substr(0, t.find(':'));
}

std::string MatePanel::kind() const {
    const std::string t = type_->currentData().toString().toStdString();
    const size_t c = t.find(':');
    return c == std::string::npos ? std::string() : t.substr(c + 1);
}

void MatePanel::syncLimits() {
    const auto coords = doc::mateCoordinates(type(), kind());
    const bool valueMode = type() == "distance" || type() == "angle";
    const bool on = valueMode ? limitsMode_->currentData().toString() == "limits" : limitsOn_->isChecked();
    for (auto it = limitRows_.begin(); it != limitRows_.end();) {
        if (std::find(coords.begin(), coords.end(), it->first) == coords.end()) {
            delete it->second.row;
            it = limitRows_.erase(it);
        } else {
            ++it;
        }
    }
    for (const auto& c : coords) {
        if (limitRows_.count(c)) continue;
        LimitRow r;
        r.row = new QWidget;
        auto* l = new QHBoxLayout(r.row);
        l->setContentsMargins(0, 0, 0, 0);
        r.label = new QLabel(QString::fromUtf8(txt(("ui.motion.coord." + c).c_str())));
        r.from = app_widgets::createExprField();
        r.to = app_widgets::createExprField();
        const bool angle = c.rfind("angle", 0) == 0 || (c == "value" && type() == "angle");
        r.from->setChecker(&model_.session(), angle ? expr::ANGLE : expr::LENGTH);
        r.to->setChecker(&model_.session(), angle ? expr::ANGLE : expr::LENGTH);
        r.from->widget()->setObjectName(QString::fromStdString("mateLimitFrom_" + c));
        r.to->widget()->setObjectName(QString::fromStdString("mateLimitTo_" + c));
        r.from->widget()->setPlaceholderText(txt("ui.mate.limitNone"));
        r.to->widget()->setPlaceholderText(txt("ui.mate.limitNone"));
        l->addWidget(r.label);
        l->addWidget(new QLabel(txt("ui.mate.limitFrom")));
        l->addWidget(r.from->widget(), 1);
        l->addWidget(new QLabel(txt("ui.mate.limitTo")));
        l->addWidget(r.to->widget(), 1);
        limitsBox_->layout()->addWidget(r.row);
        for (ExprField* f : {r.from, r.to}) connect(f->widget(), &QLineEdit::textEdited, this, [this] { emit changed(); });
        limitRows_[c] = r;
    }
    limitsModeLabel_->setVisible(valueMode);
    limitsMode_->setVisible(valueMode);
    limitsOn_->setVisible(!valueMode && !coords.empty());
    limitsBox_->setVisible(on && !coords.empty());
    if (valueMode) {
        valueRow_->setVisible(!on);
        value_->widget()->setVisible(!on);
        valueLabel_->setVisible(!on);
    }
}

Json MatePanel::limits() const {
    const bool valueMode = type() == "distance" || type() == "angle";
    const bool on = valueMode ? limitsMode_->currentData().toString() == "limits" : limitsOn_->isChecked();
    Json out = Json::object();
    if (!on) return out;
    for (const auto& [c, r] : limitRows_) {
        const std::string a = r.from->widget()->text().trimmed().isEmpty() ? std::string() : r.from->expression();
        const std::string b = r.to->widget()->text().trimmed().isEmpty() ? std::string() : r.to->expression();
        if (a.empty() && b.empty()) continue;
        out[c] = Json::array({a.empty() ? Json(nullptr) : Json(a), b.empty() ? Json(nullptr) : Json(b)});
    }
    return out;
}

void MatePanel::setLimits(const Json& limits) {
    const bool valueMode = type() == "distance" || type() == "angle";
    const bool on = limits.is_object() && !limits.empty();
    {
        const QSignalBlocker b1(limitsMode_), b2(limitsOn_);
        limitsMode_->setCurrentIndex(valueMode && on && limits.contains("value") ? 1 : 0);
        limitsOn_->setChecked(!valueMode && on);
    }
    syncLimits();
    for (auto& [c, r] : limitRows_) {
        const Json& v = on && limits.contains(c) ? limits[c] : Json(nullptr);
        r.from->widget()->setText(v.is_array() && v[0].is_string() ? QString::fromStdString(v[0].get<std::string>()) : QString());
        r.to->widget()->setText(v.is_array() && v[1].is_string() ? QString::fromStdString(v[1].get<std::string>()) : QString());
    }
}

std::pair<double, double> MatePanel::rockRange() const {
    const std::string c = rockCoord_->currentData().toString().toStdString();
    const bool angle = c.rfind("angle", 0) == 0 || (c == "value" && type() == "angle");
    double lo = angle ? 0 : -200, hi = angle ? 360 : 200;
    if (auto it = limitRows_.find(c); it != limitRows_.end() && !limitsBox_->isHidden()) {
        const auto unit = angle ? expr::ANGLE : expr::LENGTH;
        auto val = [&](ExprField* f) -> std::optional<double> {
            if (f->widget()->text().trimmed().isEmpty()) return std::nullopt;
            auto q = expr::evaluateField(f->expression(), expr::Expected(unit), {}, {});
            if (!q) return std::nullopt;
            return angle ? q->value * 180 / std::numbers::pi : q->value;
        };
        if (auto a = val(it->second.from)) lo = *a;
        if (auto b = val(it->second.to)) hi = *b;
    }
    return {lo, hi};
}

void MatePanel::rockTo(double value) {
    if (!editing_) return;
    const std::string c = rockCoord_->currentData().toString().toStdString();
    const bool angle = c.rfind("angle", 0) == 0 || (c == "value" && type() == "angle");
    auto r = api_assembly::MotionApi(model_.session()).previewDrive(*editing_, c, angle ? value * std::numbers::pi / 180 : value);
    rockValue_->setText(QString::number(value, 'g', 6));
    if (!r || !r->solved) {
        setStatus(r ? QString::fromUtf8(txt("ui.mate.rockNotSolved")) : app::errorText(r.error()), true);
        return;
    }
    if (r->atLimit) {
        const double shown = angle ? r->value * 180 / std::numbers::pi : r->value;
        rockValue_->setText(QString::number(shown, 'g', 6));
        setStatus(text("ui.mate.rockAtLimit", {{"value", QString::number(shown, 'g', 6) + (angle ? "°" : " mm")}}), false);
    } else {
        setStatus({}, false);
    }
    rockPlacements_ = r->placements;
    if (rockSink_) rockSink_(rockPlacements_);
}

void MatePanel::stopRock() {
    rockPlacements_.clear();
    if (rockBox_) rockBox_->hide();
    if (rock_ && rock_->isChecked()) {
        const QSignalBlocker b(rock_);
        rock_->setChecked(false);
    }
    if (rockSink_) rockSink_({});
}

QString MatePanel::typeLabel(const std::string& type) {
    for (const auto& [id, label] : TYPES)
        if (type == id) return QString::fromUtf8(txt(label));
    for (const auto& [id, label] : MECHANICAL)
        if (type == id) return QString::fromUtf8(txt(label));
    if (type == "joint") return QString::fromUtf8(txt("ui.mate.joint"));
    return QString::fromStdString(type);
}

void MatePanel::adjustType(const std::string& type, const QString& hint, const std::optional<QString>& value) {
    if (value) value_->widget()->setText(*value);
    suggestType(type);
    setTypeHint(hint);
}

void MatePanel::setTypeHint(const QString& text) {
    typeHint_->setText(text);
    typeHint_->setVisible(!text.isEmpty());
}

std::vector<PickTarget::Kind> MatePanel::fieldKinds() const { return {PickTarget::Kind::Face, PickTarget::Kind::Edge, PickTarget::Kind::Vertex, PickTarget::Kind::Plane, PickTarget::Kind::Axis, PickTarget::Kind::Origin, PickTarget::Kind::SketchEntity}; }

QString MatePanel::prompt() const { return text("ui.wait.mate"); }

QString MatePanel::whyNotAccept() const {
    if (ready() && !refusal_.isEmpty()) return refusal_;
    return text(api_assembly::AssemblyState::mateRefCount(type()) == 3 ? "ui.mate.needThree" : "ui.mate.needTwo");
}

bool MatePanel::ready() const { return refs_.size() == api_assembly::AssemblyState::mateRefCount(type()); }

void MatePanel::setRefusal(const QString& why) {
    if (refusal_ == why) return;
    refusal_ = why;
    refreshAccept();
}

void MatePanel::sync() {
    refreshAccept();
    QStringList full;
    std::vector<SelectionItem> items;
    for (const auto& r : refs_) {
        full << QString::fromStdString(r);
        items.push_back({labeler_ ? labeler_(r) : QString::fromStdString(r), {}, r});
    }
    refsLabel_->setSelection(std::move(items));
    refsLabel_->widget()->setToolTip(full.join("\n"));
    const QString t = QString::fromStdString(type());
    refsLabel_->setPrompt(txt(api_assembly::AssemblyState::mateRefCount(t.toStdString()) == 3 ? "ui.mate.clickThreeObjectsInThe" : "ui.mate.clickTwoObjectsInThe"));
    const bool gear = t == "gear";
    const bool needsValue = t == "distance" || t == "angle" || t == "screw";
    value_->setDim(t == "angle" ? expr::ANGLE : gear ? expr::DIMLESS : expr::LENGTH);
    valueLabel_->setText(txt(gear ? "ui.mate.ratio" : "ui.common.value"));
    value_->widget()->setToolTip(gear ? txt("ui.mate.ratioTip") : QString());
    value_->widget()->setPlaceholderText(gear ? txt("ui.mate.ratioPlaceholder") : QString());
    gearKind_->setVisible(gear);
    gearKindLabel_->setVisible(gear);
    const bool worm = gear && gearKind_->currentData().toString() == "worm";
    starts_->setVisible(worm);
    startsLabel_->setVisible(worm);
    if (tolerance_->angular() != (t == "angle")) {
        const QSignalBlocker b(tolerance_->widget());
        const auto kept = tolerance_->tolerance();
        tolerance_->setAngular(t == "angle");
        tolerance_->setTolerance(kept ? &*kept : nullptr);
    }
    valueRow_->setVisible(needsValue || gear);
    value_->widget()->setVisible(needsValue || gear);
    tolerance_->widget()->setVisible(needsValue && t != "screw");
    valueLabel_->setVisible(needsValue || gear);
    if (needsValue && value_->widget()->text().isEmpty()) value_->widget()->setText("0");
    noRotation_->setVisible(t == "concentric");
    const bool byHand = gear && ratioMode_->currentData().toString() == "hand";
    ratioModeLabel_->setVisible(gear);
    ratioMode_->setVisible(gear);
    reverse_->setVisible(gear);
    if (gear) {
        valueRow_->setVisible(byHand);
        value_->widget()->setVisible(byHand);
        valueLabel_->setVisible(byHand);
    }
    syncLimits();
    const bool rockable = editing_ && !doc::mateCoordinates(type(), kind()).empty();
    rock_->setVisible(rockable);
    if (!rockable && rock_->isChecked()) stopRock();
}

void MatePanel::setTolerance(const Json* tolerance) {
    const QSignalBlocker b(tolerance_->widget());
    tolerance_->setTolerance(tolerance);
}

bool MatePanel::toleranceValid() const {
    return tolerance_->widget()->isHidden() || !valueRow_->isVisible() || tolerance_->valid();
}

QString MatePanel::toleranceError() const { return tolerance_->error(); }

Json MatePanel::definition() const {
    Json def = Json::object();
    def["type"] = type();
    def["refs"] = Json::array();
    for (const auto& r : refs_) def["refs"].push_back(r);
    const QString t = QString::fromStdString(type());
    if (t == "screw") def["value"] = value_->expression();
    if (t == "distance" || t == "angle") {
        const auto d = model_.doc();
        def["value"] = value_->expression();
        if (const auto tol = tolerance_->tolerance(); tol && tolerance_->valid() && !tolerance_->isEmpty())
            def["tolerances"] = Json{{"value", *tol}};
        else if (editing_)
            def["tolerances"] = nullptr;
    }
    if (!nonParallel_->isHidden() && (t == "distance" || t == "tangent")) def["nonParallel"] = nonParallel_->isChecked();
    if (!contact_->isHidden() && t == "tangent") def["contact"] = contact_->currentData().toString().toStdString();
    if ((t == "coincident" || t == "distance") &&
        (refModeLabels_[0] != RefModeLabels::None || refModeLabels_[1] != RefModeLabels::None)) {
        const auto m = refModes();
        def["refModes"] = Json::array({m[0], m[1]});
    }
    if (t == "gear") {
        if (ratioMode_->currentData().toString() == "hand" && !value_->widget()->text().trimmed().isEmpty()) def["value"] = value_->expression();
        else if (editing_) def["value"] = nullptr;
        if (reverse_->isChecked()) def["flip"] = true;
        else if (editing_) def["flip"] = nullptr;
        const std::string kind = gearKind_->currentData().toString().toStdString();
        if (!kind.empty()) def["gearKind"] = kind;
        else if (editing_) def["gearKind"] = nullptr;
        if (kind == "worm") def["starts"] = starts_->value();
    }
    if (turned_ && t != "gear") def["flip"] = true;
    if (t == "concentric") def["noRotation"] = noRotation_->isChecked();
    if (t == "joint") def["kind"] = kind();
    const Json lim = limits();
    if (!lim.empty()) def["limits"] = lim;
    else if (editing_) def["limits"] = nullptr;
    if ((t == "distance" || t == "angle") && limitsMode_->currentData().toString() == "limits") {
        def.erase("tolerances");
        if (editing_) def["value"] = nullptr;
        else def.erase("value");
    }
    return def;
}

}

namespace construe::app_assembly {

void setMateRockSink(app_assembly::MatePanel& p, std::function<void(const std::map<std::string, regen::Motion3>&)> sink) {
    if (auto* m = dynamic_cast<app::MatePanel*>(p.commandPanel())) m->setRockSink(std::move(sink));
}

std::map<std::string, regen::Motion3> mateRockPlacements(const app_assembly::MatePanel& p) {
    if (auto* m = dynamic_cast<const app::MatePanel*>(const_cast<app_assembly::MatePanel&>(p).commandPanel())) return m->rockPlacements();
    return {};
}

void stopMateRock(app_assembly::MatePanel& p) {
    if (auto* m = dynamic_cast<app::MatePanel*>(p.commandPanel())) m->stopRock();
}

}
