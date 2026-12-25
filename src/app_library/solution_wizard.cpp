// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_library/solution_wizard.h"

#include "api/core.h"
#include "api_library/catalogs.h"
#include "api_solutions/commands.h"
#include "api_solutions/solution_catalog.h"
#include "api_solutions/solutions.h"
#include "app_assembly/connection_scheme_api.h"
#include "app_features/slot_tree_api.h"
#include "app_library/library_panel.h"
#include "app_view/part_picture_view.h"
#include "app_view/place_pick.h"
#include "app_widgets/dialog_buttons_api.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_header_api.h"
#include "app_widgets/panel_message_api.h"
#include "app_widgets/theme.h"
#include "doc/model.h"
#include "solutions/solutions.h"

#include <QCheckBox>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QStandardItemModel>
#include <QScrollBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace construe::app {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString number(double v) { return QString::number(v, 'g', 6); }

class HintScroll : public QScrollArea {
public:
    explicit HintScroll(bool whole) : whole_(whole) {
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    }
    void setContent(QWidget* w) {
        setWidget(w);
        w->installEventFilter(this);
    }
    QSize minimumSizeHint() const override {
        const QMargins m = contentsMargins();
        return {QScrollArea::minimumSizeHint().width(), 2 * fontMetrics().lineSpacing() + m.top() + m.bottom()};
    }
    QSize sizeHint() const override {
        if (!whole_ || !widget()) return minimumSizeHint();
        const QSize c = widget()->sizeHint();
        const QMargins m = contentsMargins();
        return {c.width() + m.left() + m.right() + verticalScrollBar()->sizeHint().width(), c.height() + m.top() + m.bottom()};
    }

protected:
    bool eventFilter(QObject* o, QEvent* e) override {
        if (o == widget() && e->type() == QEvent::LayoutRequest) updateGeometry();
        return QScrollArea::eventFilter(o, e);
    }

private:
    bool whole_;
};

}

}

namespace construe::app_library {

using namespace construe::app;

QStringList solutionPlanLines(const Json& r, const api::Session* s) {
    auto title = [s](const Json& j) {
        const std::string t = j["title"].get<std::string>();
        return q(s ? api_library::of(*s).libraryText(t) : t);
    };
    QStringList lines;
    for (const auto& c : r["cuts"]) {
        QString line = title(c);
        if (c.contains("diameter") && c["diameter"].get<double>() > 0) line += " Ø" + number(c["diameter"].get<double>());
        if (c.contains("thread")) line += " " + text("ui.solution.thread", {{"d", number(c["thread"]["d"].get<double>())},
                                                                              {"length", number(c["thread"]["length"].get<double>())}});
        if (c.contains("fit")) line += " " + q(c["fit"].get<std::string>());
        lines << line;
    }
    for (const auto& p : r["parts"])
        lines << title(p) + ": " + q(p["designation"].get<std::string>().empty() ? p["row"].get<std::string>()
                                                                                                          : p["designation"].get<std::string>());
    return lines;
}

}

namespace construe::app {

SolutionWizard::~SolutionWizard() = default;

QMetaObject::Connection SolutionWizard::onSameHolesRequested(QObject* r, std::function<void()> f) {
    return connect(this, &SolutionWizard::sameHolesRequested, r, std::move(f));
}
QMetaObject::Connection SolutionWizard::onAccepted(QObject* r, std::function<void()> f) {
    return connect(this, &SolutionWizard::accepted, r, std::move(f));
}
QMetaObject::Connection SolutionWizard::onCancelled(QObject* r, std::function<void()> f) {
    return connect(this, &SolutionWizard::cancelled, r, std::move(f));
}
QMetaObject::Connection SolutionWizard::onChanged(QObject* r, std::function<void()> f) {
    return connect(this, &SolutionWizard::changed, r, std::move(f));
}

SolutionWizard::SolutionWizard(api::Session& session, QWidget* parent) : CommandPanel(parent), s_(session) {
    setObjectName("solutionWizard");
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* top = new QVBoxLayout;
    top->setContentsMargins(9, 9, 9, 0);
    auto* header = app_widgets::createPanelHeader(QString(), "solCancel");
    title_ = header->title();
    top->addWidget(header->widget());
    solution_ = new QComboBox;
    solution_->setObjectName("solSolution");
    top->addWidget(solution_);
    top->addWidget(new QLabel(text("ui.solution.inputs")));
    slots_ = app_features::createSlotTree("sol");
    auto* placesScroll = new HintScroll(true);
    placesScroll->setObjectName("solPlacesScroll");
    placesScroll->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    placesScroll->setContent(slots_->widget());
    top->addWidget(placesScroll);
    sameHoles_ = new QPushButton(text("ui.solution.sameHoles"));
    sameHoles_->setObjectName("solSameHoles");
    sameHoles_->setToolTip(text("ui.solution.sameHolesTip"));
    top->addWidget(sameHoles_);
    outer->addLayout(top);
    auto* scroll = new HintScroll(false);
    scroll->setObjectName("solScroll");
    outer->addWidget(scroll, 1);
    auto* body = new QWidget;
    scroll->setWidget(body);
    auto* v = new QVBoxLayout(body);
    auto* choicesRow = new QHBoxLayout;
    choicesRow->setContentsMargins(0, 0, 0, 0);
    picture_ = createPartPictureView("solPicture");
    choicesRow->addWidget(picture_, 0, Qt::AlignTop);
    choicesBox_ = new QWidget;
    choicesForm_ = new QFormLayout(choicesBox_);
    choicesForm_->setContentsMargins(0, 0, 0, 0);
    choicesRow->addWidget(choicesBox_, 1);
    v->addLayout(choicesRow);
    auto* cutRow = new QFormLayout;
    cutRow->setContentsMargins(0, 0, 0, 0);
    cut_ = new QComboBox;
    cut_->setObjectName("solCut");
    cut_->addItem(text("ui.solution.cutAssembly"), "assembly");
    cut_->addItem(text("ui.solution.cutParts"), "parts");
    cutRow->addRow(text("ui.solution.cut"), cut_);
    v->addLayout(cutRow);
    result_ = new QLabel;
    result_->setObjectName("solResult");
    result_->setWordWrap(true);
    result_->setTextFormat(Qt::PlainText);
    v->addWidget(result_);
    message_ = app_widgets::createPanelMessage("solMessage");
    v->addWidget(message_->widget());
    v->addStretch(1);
    scheme_ = app_assembly::createConnectionScheme(s_);
    auto* schemeRow = new QHBoxLayout;
    schemeRow->setContentsMargins(9, 0, 9, 0);
    schemeRow->addWidget(scheme_->widget());
    outer->addLayout(schemeRow);
    auto* buttons = app_widgets::createDialogButtons("solOk", QString());
    ok_ = buttons->ok();
    setAcceptButton(ok_, QString());
    buttons->widget()->setContentsMargins(9, 0, 9, 9);
    outer->addWidget(buttons->widget());
    connect(solution_, &QComboBox::currentIndexChanged, this, [this] {
        if (!syncing_) solutionChanged();
    });
    buttons->onAccepted(this, [this] {
        if (canAccept()) emit accepted();
    });
    header->onCloseRequested(this, [this] { emit cancelled(); });
    connect(sameHoles_, &QPushButton::clicked, this, &SolutionWizard::sameHolesRequested);
    slots_->onObjectRemoved(this, [this](int slot, const QString& ref) { removed(slot, ref.toStdString()); });
    slots_->onCurrentChanged(this, [this] {
        message_->clearMessage();
        sameHoles_->setEnabled(axisPlaceCurrent() && !axes_.empty());
        emit changed();
    });
    checkTimer_ = new QTimer(this);
    checkTimer_->setSingleShot(true);
    checkTimer_->setInterval(0);
    connect(checkTimer_, &QTimer::timeout, this, &SolutionWizard::checkNext);
}

namespace {
Json pointList(const std::vector<std::array<double, 3>>& pts) {
    Json list = Json::array();
    for (const auto& p : pts) list.push_back(Json::array({p[0], p[1], p[2]}));
    return list;
}
}

Json SolutionWizard::inputs() const {
    Json in = inputs_;
    if (!def_ || def_->framePoint.empty()) return in;
    if (!sketch_.empty()) {
        in[def_->framePoint] = Json{{"sketch", sketch_}};
        return in;
    }
    if (!editing_ && in.contains(def_->framePoint) && !points_.empty() && (axes_.empty() || mixedPoints())) in[def_->framePoint] = pointList(points_);
    return in;
}

std::vector<std::array<double, 3>> SolutionWizard::placePoints() const {
    if (firstPoint_ && (!axes_.empty() || !sketch_.empty())) return {};
    return points_;
}

Json SolutionWizard::commandPoints() const {
    const auto pp = placePoints();
    if (pp.empty()) return Json();
    if (!sketch_.empty() || (editing_ && !(pp.size() == 1 && axes_.empty()))) return pointList(pp);
    return Json();
}

void SolutionWizard::syncPointInput() {
    if (!def_ || def_->framePoint.empty()) return;
    if (!sketch_.empty()) inputs_[def_->framePoint] = Json{{"sketch", sketch_}};
    else if (!points_.empty()) inputs_[def_->framePoint] = Json::array({points_[0][0], points_[0][1], points_[0][2]});
    else inputs_.erase(def_->framePoint);
}

bool SolutionWizard::packEndNeeded() const { return def_ && !editing_ && !def_->framePackEnd.empty() && packEndRequired_; }

bool SolutionWizard::waitsForPackEnd() const {
    return packEndNeeded() && !inputs_.contains(def_->framePackEnd);
}

void SolutionWizard::checkNext() {
    if (pendingChecks_.empty() || !plan_ || !def_ || !isVisible()) {
        pendingChecks_.clear();
        return;
    }
    const auto [id, value] = pendingChecks_.front();
    pendingChecks_.erase(pendingChecks_.begin());
    Json trial = choices_;
    for (const auto& [k, v] : plan_->values)
        if (!v.is_null()) trial[k] = v;
    const solutions::ChoiceDef* c = nullptr;
    for (const auto& x : def_->choices)
        if (x.id == id) c = &x;
    trial[id] = c && c->type == "bool" ? Json(value == "true") : Json(value);
    if (c && !c->autoChoice.empty()) trial[c->autoChoice] = false;
    auto p = api_solutions::of(s_).solutionPlan(editing_ ? *editing_ : packageId(), planInputs_, trial, false);
    if (p && (p->error || !std::all_of(p->warnings.begin(), p->warnings.end(), [](const Error& e) {
                  return e.code != "SOL_NEAREST_ROW" && e.code != "SOL_WRENCH_SIZE";
              }))) {
        for (size_t i = 0; i < def_->choices.size(); ++i) {
            if (def_->choices[i].id != id && def_->choices[i].variants != id) continue;
            auto* cb = qobject_cast<QComboBox*>(choiceWidgets_[i]);
            const int at = cb ? cb->findData(q(value)) : -1;
            if (at >= 0 && at != cb->currentIndex()) {
                syncing_ = true;
                cb->removeItem(at);
                syncing_ = false;
            }
        }
    }
    if (!pendingChecks_.empty()) checkTimer_->start();
    else emit changed();
}

void SolutionWizard::start(const std::optional<std::string>& editing) {
    editing_ = editing;
    packEndRequired_ = true;
    catalog_ = api_solutions::catalogOf(s_).solutionCatalog();
    def_.reset();
    plan_.reset();
    inputs_ = Json::object();
    choices_ = Json::object();
    axes_.clear();
    points_.clear();
    sketch_.clear();
    firstPoint_ = false;
    placesGiven_ = editing.has_value();
    message_->clearMessage();
    scheme_->clear();
    scheme_->widget()->hide();
    picture_->showPart(s_, std::string(), std::string());
    title_->setText("<b>" + text(editing ? "ui.solution.editTitle" : "ui.solution.title") + "</b>");
    syncing_ = true;
    std::string cut = defaultCut_;
    solution_->clear();
    if (editing) {
        const auto d = api::core(s_).document().document;
        const auto f = d->active().find(*editing);
        const doc::SolutionCopy* copy = f && f->pattern() ? d->solution(f->pattern()->def()["solution"].get<std::string>()) : nullptr;
        if (copy) {
            def_ = solutions::parseDefinition(copy->definition);
            inputs_ = f->pattern()->def()["inputs"];
            choices_ = f->pattern()->def()["choices"];
            if (!def_->frameAxis.empty() && inputs_.contains(def_->frameAxis) && inputs_[def_->frameAxis].is_string())
                axes_ = {inputs_[def_->frameAxis].get<std::string>()};
            else if (!def_->frameAxis.empty() && inputs_.contains(def_->frameAxis) && inputs_[def_->frameAxis].is_array()) {
                for (const auto& a : inputs_[def_->frameAxis])
                    if (a.is_string()) axes_.push_back(a.get<std::string>());
                if (axes_.empty()) inputs_.erase(def_->frameAxis);
                else inputs_[def_->frameAxis] = axes_.front();
            }
            if (!def_->framePoint.empty() && inputs_.contains(def_->framePoint)) {
                const Json& pj = inputs_[def_->framePoint];
                if (pj.is_object() && pj.contains("sketch") && pj["sketch"].is_string()) sketch_ = pj["sketch"].get<std::string>();
                else if (pj.is_array() && pj.size() == 3 && pj[0].is_number()) {
                    points_ = {{pj[0].get<double>(), pj[1].get<double>(), pj[2].get<double>()}};
                    firstPoint_ = !axes_.empty();
                }
            }
            cut = f->pattern()->def().value("cut", std::string("assembly"));
            solution_->addItem(q(api_library::of(s_).libraryText(copy->title)), q(copy->package));
        }
        solution_->setEnabled(false);
    } else {
        fillSolutions();
        solution_->setEnabled(true);
    }
    cut_->setCurrentIndex(std::max(0, cut_->findData(q(cut))));
    syncing_ = false;
    if (!editing) {
        solutionChanged();
        return;
    }
    buildForm();
    replan();
}

}

namespace construe::app_library {

using namespace construe::app;

std::vector<size_t> solutionListOrder(const std::vector<std::pair<QString, std::string>>& items) {
    std::vector<size_t> order(items.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        const int c = items[a].first.compare(items[b].first, Qt::CaseInsensitive);
        return c != 0 ? c < 0 : items[a].second < items[b].second;
    });
    return order;
}

}

namespace construe::app {

}

namespace construe::app_library {

using namespace construe::app;

int defaultSolutionIndex(const std::vector<std::string>& ids) {
    if (ids.empty()) return -1;
    const auto it = std::find(ids.begin(), ids.end(), std::string(DEFAULT_SOLUTION_ID));
    return it == ids.end() ? 0 : int(it - ids.begin());
}

}

namespace construe::app {

void SolutionWizard::fillSolutions() {
    std::vector<std::pair<QString, std::string>> items;
    for (const auto& it : catalog_->items) {
        if (!it.shadowedBy.empty()) continue;
        const auto& j = it.solution.definition;
        if (!solutionVisibleUnder(j, standards_)) continue;
        items.push_back({q(api_library::of(s_).libraryText(j["title"].get<std::string>())), j["id"].get<std::string>()});
    }
    std::vector<std::string> ids;
    for (size_t i : solutionListOrder(items)) {
        solution_->addItem(items[i].first, q(items[i].second));
        ids.push_back(items[i].second);
    }
    solution_->setCurrentIndex(defaultSolutionIndex(ids));
    if (solution_->count() == 0) message_->setMessage(settingMessage("ui.solution.empty"));
}

}

namespace construe::app_library {

using namespace construe::app;

bool solutionVariantVisibleUnder(const solutions::Definition& def, const std::string& variant, const library::Catalog& catalog,
                                 library::StandardFilter f) {
    std::string package;
    if (solutions::isLibraryTableId(variant)) package = variant.substr(4);
    else if (const solutions::TableDef* t = def.table(variant)) package = t->library;
    if (package.empty()) return true;
    const library::CatalogItem* it = catalog.find(package);
    return !it || library::visibleUnder(it->package, f);
}

}

namespace construe::app {

void SolutionWizard::setStandards(library::StandardFilter f) {
    if (f == standards_) return;
    standards_ = f;
    if (def_ && isVisible()) replan();
}

QString SolutionWizard::optionLabel(const solutions::ChoiceDef& c, const std::string& value, const std::string& label) const {
    if (c.type == "bool" && !c.variants.empty() && value != "true") return text("ui.solution.none");
    if (c.type == "bool") return text(value == "true" ? "ui.variables.yes" : "ui.variables.no");
    if (solutions::isLibraryTableId(value))
        if (const size_t at = label.rfind(", "); at != std::string::npos)
            return q(api_library::of(s_).libraryText(label.substr(0, at))) + QStringLiteral(", ") + q(api_library::of(s_).libraryStandardText(label.substr(at + 2)));
    return q(api_library::of(s_).libraryText(label));
}

void SolutionWizard::disableItem(QComboBox* cb, const std::string& choice, const std::string& value) const {
    auto* model = qobject_cast<QStandardItemModel*>(cb->model());
    QStandardItem* item = model ? model->item(cb->count() - 1) : nullptr;
    if (!item) return;
    item->setFlags(item->flags() & ~(Qt::ItemIsEnabled | Qt::ItemIsSelectable));
    QString tip = text("ui.solution.unavailable");
    if (auto r = plan_->reasons.find(choice); r != plan_->reasons.end())
        if (auto e = r->second.find(value); e != r->second.end())
            tip = e->second.code == "SOL_NO_ROW" ? text("ui.solution.unavailableRow") : errorText(e->second);
    item->setToolTip(tip);
    item->setData(tip, Qt::UserRole + 1);
}

std::string SolutionWizard::packageId() const { return solution_->currentData().toString().toStdString(); }

std::string SolutionWizard::cut() const { return cut_->currentData().toString().toStdString(); }

const solutions::Definition* SolutionWizard::definition() const { return def_ ? &*def_ : nullptr; }

void SolutionWizard::solutionChanged() {
    def_.reset();
    axes_.clear();
    points_.clear();
    sketch_.clear();
    placesGiven_ = false;
    packEndRequired_ = true;
    inputs_ = Json::object();
    choices_ = Json::object();
    if (const auto* it = catalog_->find(packageId())) def_ = solutions::parseDefinition(it->solution.definition);
    buildForm();
    replan();
}

int SolutionWizard::currentPlace() const {
    const int c = slots_->places().current();
    return def_ && c >= 0 && c < int(def_->inputs.size()) ? c : -1;
}

void SolutionWizard::fillInputs() {
    if (!def_) return;
    for (size_t s = 0; s < def_->inputs.size(); ++s) {
        const auto& in = def_->inputs[s];
        std::vector<SlotObject> objs;
        auto face = [&](const std::string& ref) {
            SlotObject o;
            o.ref = ref;
            o.item.label = labeler_ ? labeler_(ref) : q(ref);
            o.item.ref = ref;
            objs.push_back(std::move(o));
        };
        if (in.id == def_->frameAxis && !axes_.empty()) {
            for (const auto& a : axes_) face(a);
        } else if (in.type == "point" && inputs_.contains(in.id)) {
            if (!sketch_.empty()) {
                SlotObject o;
                o.ref = "point:sketch";
                o.item.label = text("ui.solution.pointsSketch");
                objs.push_back(std::move(o));
            }
            for (size_t k = 0; k < points_.size(); ++k) {
                SlotObject o;
                o.ref = "point:" + std::to_string(k);
                o.item.label = text("ui.solution.point", {{"x", number(points_[k][0])}, {"y", number(points_[k][1])}, {"z", number(points_[k][2])}});
                objs.push_back(std::move(o));
            }
        } else if (inputs_.contains(in.id) && inputs_[in.id].is_string()) {
            face(inputs_[in.id].get<std::string>());
        }
        slots_->places().setObjects(int(s), std::move(objs));
    }
    slots_->refresh();
    sameHoles_->setVisible(!def_->frameAxis.empty());
    sameHoles_->setEnabled(axisPlaceCurrent() && !axes_.empty());
}

void SolutionWizard::removed(int slot, const std::string& ref) {
    if (!def_ || slot < 0 || slot >= int(def_->inputs.size())) return;
    const auto& in = def_->inputs[size_t(slot)];
    if (in.id == def_->frameAxis && !axes_.empty()) {
        axes_.erase(std::remove(axes_.begin(), axes_.end(), ref), axes_.end());
        if (axes_.empty()) inputs_.erase(in.id);
        else inputs_[in.id] = axes_.front();
    } else if (in.type == "point") {
        if (ref == "point:sketch") {
            sketch_.clear();
        } else {
            const size_t k = ref.rfind("point:", 0) == 0 ? size_t(std::stoul(ref.substr(6))) : 0;
            if (k < points_.size()) points_.erase(points_.begin() + long(k));
        }
        syncPointInput();
    } else {
        inputs_.erase(in.id);
        for (const auto& p : def_->inputs)
            if (p.type == "point" && p.face == in.id) {
                points_.clear();
                firstPoint_ = false;
                syncPointInput();
            }
    }
    message_->clearMessage();
    fillInputs();
    replan();
}

std::vector<SlotSpec> SolutionWizard::placeSpecs() const {
    std::vector<SlotSpec> specs;
    for (size_t i = 0; def_ && i < def_->inputs.size(); ++i) {
        const auto& in = def_->inputs[i];
        SlotSpec sp;
        sp.id = in.id;
        sp.title = q(api_library::of(s_).libraryText(in.title));
        sp.type = in.type == "cylinder" ? "face.cylinder" : in.type == "point" ? "point" : in.type == "edge" ? "edge.line" : "face.plane";
        sp.min = in.optional && !(in.id == def_->framePackEnd && packEndNeeded()) ? 0 : 1;
        sp.max = in.id == def_->frameAxis || in.id == def_->framePoint ? 0 : 1;
        if (in.type == "point") sp.accepts = {"face.plane"};
        sp.autoFill = in.type == "point" ? false : in.type == "cylinder" ? in.id == def_->frameAxis || sp.min > 0 : sp.min > 0;
        if (in.optional && sp.min == 0) sp.emptyText = text("ui.solution.optionalPlace");
        specs.push_back(std::move(sp));
    }
    return specs;
}

void SolutionWizard::retranslate() {
    title_->setText("<b>" + text(editing_ ? "ui.solution.editTitle" : "ui.solution.title") + "</b>");
    syncing_ = true;
    for (int i = 0; i < solution_->count(); ++i) {
        if (editing_) {
            const auto d = api::core(s_).document().document;
            const auto f = d->active().find(*editing_);
            const doc::SolutionCopy* copy = f && f->pattern() ? d->solution(f->pattern()->def()["solution"].get<std::string>()) : nullptr;
            if (copy) solution_->setItemText(i, q(api_library::of(s_).libraryText(copy->title)));
        } else if (const auto* it = catalog_ ? catalog_->find(solution_->itemData(i).toString().toStdString()) : nullptr) {
            solution_->setItemText(i, q(api_library::of(s_).libraryText(it->solution.definition["title"].get<std::string>())));
        }
    }
    if (!editing_ && solution_->count() > 1) {
        const QVariant chosen = solution_->currentData();
        std::vector<std::pair<QString, std::string>> items;
        for (int i = 0; i < solution_->count(); ++i) items.push_back({solution_->itemText(i), solution_->itemData(i).toString().toStdString()});
        solution_->clear();
        for (size_t i : solutionListOrder(items)) solution_->addItem(items[i].first, q(items[i].second));
        solution_->setCurrentIndex(std::max(0, solution_->findData(chosen)));
    }
    syncing_ = false;
    slots_->retitle(placeSpecs());
    for (size_t i = 0; def_ && i < def_->choices.size() && i < choiceWidgets_.size(); ++i)
        if (auto* l = qobject_cast<QLabel*>(choicesForm_->labelForField(choiceWidgets_[i])))
            l->setText(q(api_library::of(s_).libraryText(def_->choices[i].title)));
    if (def_) replan();
}

void SolutionWizard::buildForm() {
    slots_->setSpecs(placeSpecs());
    for (QWidget* w : choiceWidgets_) {
        choicesForm_->removeRow(w);
    }
    choiceWidgets_.clear();
    fillInputs();
    if (!def_) return;
    for (const auto& c : def_->choices) {
        QWidget* w = nullptr;
        if (c.type == "length" || c.type == "number") {
            auto* e = new QLineEdit;
            e->setText(choices_.contains(c.id) && choices_[c.id].is_string() ? q(choices_[c.id].get<std::string>())
                                                                               : c.defaultValue.is_string() ? q(c.defaultValue.get<std::string>()) : QString());
            const std::string id = c.id;
            connect(e, &QLineEdit::editingFinished, this, [this, e, id] {
                if (choices_.contains(id) && choices_[id] == e->text().toStdString()) return;
                choices_[id] = e->text().toStdString();
                replan();
            });
            w = e;
        } else if (c.type == "bool" && std::any_of(def_->choices.begin(), def_->choices.end(),
                                                   [&](const solutions::ChoiceDef& o) { return o.autoChoice == c.id; })) {
            auto* cb = new QCheckBox;
            const std::string id = c.id;
            connect(cb, &QCheckBox::toggled, this, [this, id](bool on) {
                if (syncing_) return;
                choices_[id] = on;
                replan();
            });
            w = cb;
        } else if (c.type == "bool" && !c.variants.empty()) {
            auto* cb = new QComboBox;
            const std::string id = c.id, table = c.variants;
            connect(cb, &QComboBox::currentIndexChanged, this, [this, cb, id, table] {
                if (syncing_ || cb->currentIndex() < 0) return;
                const std::string v = cb->currentData().toString().toStdString();
                choices_[id] = v != "false";
                if (v != "false") choices_[table] = v;
                if (v != "false")
                    if (auto r = api_solutions::of(s_).solutionChoicesAfter(editing_ ? *editing_ : packageId(), choices_, table)) choices_ = std::move(*r);
                replan();
            });
            w = cb;
        } else {
            auto* cb = new QComboBox;
            const std::string id = c.id, type = c.type, autoChoice = c.autoChoice;
            const bool typeChoice = solutions::isTypeChoice(*def_, c);
            connect(cb, &QComboBox::currentIndexChanged, this, [this, cb, id, type, typeChoice, autoChoice] {
                if (syncing_ || cb->currentIndex() < 0) return;
                const std::string v = cb->currentData().toString().toStdString();
                choices_[id] = type == "bool" ? Json(v == "true") : Json(v);
                if (!autoChoice.empty()) choices_[autoChoice] = false;
                if (typeChoice || type == "list")
                    if (auto r = api_solutions::of(s_).solutionChoicesAfter(editing_ ? *editing_ : packageId(), choices_, id)) choices_ = std::move(*r);
                replan();
            });
            w = cb;
        }
        w->setObjectName(q("solChoice_" + c.id));
        choicesForm_->addRow(q(api_library::of(s_).libraryText(c.title)), w);
        const bool merged = std::any_of(def_->choices.begin(), def_->choices.end(), [&](const solutions::ChoiceDef& o) {
            return o.type == "bool" && o.variants == c.id;
        });
        if (merged) choicesForm_->setRowVisible(w, false);
        choiceWidgets_.push_back(w);
    }
}

void SolutionWizard::replan() {
    plan_.reset();
    positions_.clear();
    planInputs_ = inputs_;
    pendingChecks_.clear();
    checkTimer_->stop();
    const bool waiting = waitsForPackEnd();
    std::optional<Error> positionsError;
    if (def_) {
        const std::string source = editing_ ? *editing_ : packageId();
        Json pin = inputs_;
        if (!def_->frameAxis.empty() && axes_.size() > 1) pin[def_->frameAxis] = axes_;
        const auto pp = placePoints();
        if (!def_->framePoint.empty() && sketch_.empty() && !pp.empty()) pin.erase(def_->framePoint);
        if (auto pos = api_solutions::of(s_).solutionPositions(source, pin, pp.empty() ? Json() : pointList(pp))) positions_ = std::move(*pos);
        else positionsError = pos.error();
        if (!positions_.empty()) planInputs_ = positions_.front();
        Json in = planInputs_;
        if (waiting) in.erase(def_->frameFace);
        auto p = api_solutions::of(s_).solutionPlan(source, in, choices_, true, true);
        if (p && !editing_ && p->packEndRequired != packEndRequired_) {
            packEndRequired_ = p->packEndRequired;
            slots_->retitle(placeSpecs());
            replan();
            return;
        }
        if (p) plan_ = std::move(*p);
        else message_->setMessage(errorText(p.error()));
    }
    const auto catalog = api_library::of(s_).libraryCatalog();
    auto shownByStandards = [&](const std::string& value) {
        return !catalog || standards_.all() || solutionVariantVisibleUnder(*def_, value, *catalog, standards_);
    };
    syncing_ = true;
    for (size_t i = 0; def_ && plan_ && i < def_->choices.size(); ++i) {
        const auto& c = def_->choices[i];
        if (auto* box = qobject_cast<QCheckBox*>(choiceWidgets_[i])) {
            const auto v = plan_->values.count(c.id) ? plan_->values.at(c.id) : Json();
            box->setChecked(v.is_boolean() && v.get<bool>());
            continue;
        }
        auto* cb = qobject_cast<QComboBox*>(choiceWidgets_[i]);
        if (!cb) continue;
        cb->clear();
        const auto cur = plan_->values.count(c.id) ? plan_->values.at(c.id) : Json();
        const std::string curText = cur.is_boolean() ? (cur.get<bool>() ? "true" : "false") : cur.is_string() ? cur.get<std::string>() : std::string();
        const auto& ok = plan_->suitable[c.id];
        if (c.type == "bool" && !c.variants.empty()) {
            for (const auto& [value, label] : plan_->options[c.id])
                if (value == "false") cb->addItem(optionLabel(c, value, label), q(value));
            const auto tv = plan_->values.count(c.variants) ? plan_->values.at(c.variants) : Json();
            const std::string tableText = tv.is_string() ? tv.get<std::string>() : std::string();
            const auto& tableOk = plan_->suitable[c.variants];
            const solutions::ChoiceDef* tc = def_->choice(c.variants);
            for (const auto& [value, label] : plan_->options[c.variants]) {
                const bool current = curText == "true" && value == tableText;
                const bool suitable = std::find(tableOk.begin(), tableOk.end(), value) != tableOk.end();
                if (!current && !suitable && !(tc && !tc->query.empty())) continue;
                if (!current && !shownByStandards(value)) continue;
                cb->addItem(tc ? optionLabel(*tc, value, label) : q(api_library::of(s_).libraryText(label)), q(value));
                if (!current && !suitable) disableItem(cb, c.variants, value);
                if (current) cb->setCurrentIndex(cb->count() - 1);
            }
            if (curText != "true") cb->setCurrentIndex(std::max(0, cb->findData(QString("false"))));
            continue;
        }
        if (c.type == "value") choicesForm_->setRowVisible(cb, !plan_->options[c.id].empty());
        for (const auto& [value, label] : plan_->options[c.id]) {
            const bool suitable = std::find(ok.begin(), ok.end(), value) != ok.end();
            if (value != curText && !suitable && c.query.empty()) continue;
            if (c.type == "table" && value != curText && !shownByStandards(value)) continue;
            cb->addItem(optionLabel(c, value, label), q(value));
            if (value != curText && !suitable) disableItem(cb, c.id, value);
            if (value == curText) cb->setCurrentIndex(cb->count() - 1);
        }
    }
    syncing_ = false;
    if (plan_ && !plan_->error && !waiting)
        for (const auto& [id, values] : plan_->unchecked)
            for (const auto& v : values) pendingChecks_.emplace_back(id, v);
    if (!pendingChecks_.empty()) checkTimer_->start();
    QStringList lines;
    if (waiting && inputs_.contains(def_->frameFace)) {
        const solutions::InputDef* in = def_->input(def_->framePackEnd);
        message_->setMessage(text("ui.solution.needPackEnd", {{"title", in ? q(api_library::of(s_).libraryText(in->title)) : q(def_->framePackEnd)}}));
    } else if (plan_ && !plan_->error) {
        lines = solutionPlanLines(plan_->report, &s_);
        message_->clearMessage();
        if (!plan_->warnings.empty()) message_->setMessage(errorText(plan_->warnings.front()));
    } else if (plan_ && plan_->error) {
        message_->setMessage(errorText(*plan_->error));
    }
    axesOk_ = true;
    if (positionsError) {
        axesOk_ = false;
        message_->setMessage(errorText(*positionsError));
    }
    const size_t count = positions_.size();
    if (plan_ && !plan_->error && count > 1) {
        QStringList all;
        size_t nAxis = 0, nPoint = 0;
        for (size_t k = 0; k < count; ++k) {
            const bool point = def_->frameAxis.empty() || !positions_[k].contains(def_->frameAxis);
            const size_t j = point ? nPoint++ : nAxis++;
            const QString prefix = text(point ? "ui.solution.pointPrefix" : "ui.solution.axisPrefix", {{"n", QString::number(j + 1)}}) + " ";
            auto p = k == 0 ? std::optional<api::SolutionPlan>(*plan_) : std::optional<api::SolutionPlan>();
            if (k > 0)
                if (auto r = api_solutions::of(s_).solutionPlan(editing_ ? *editing_ : packageId(), positions_[k], choices_, false); r) p = std::move(*r);
            if (!p || p->error) {
                axesOk_ = false;
                message_->setMessage(prefix + (p ? errorText(*p->error) : text("ui.solution.notSet")));
                break;
            }
            for (const QString& l : solutionPlanLines(p->report, &s_)) all << prefix + l;
        }
        lines = all;
    }
    if (!lines.isEmpty() && axesOk_)
        result_->setText(count > 1 ? text("ui.solution.countPoints", {{"n", QString::number(count)}})
                                   : text("ui.solution.count", {{"n", QString::number(1)}}));
    else
        result_->clear();
    result_->setToolTip(lines.join("\n"));
    updateScheme();
    refreshAccept();
    emit changed();
}

void SolutionWizard::updateScheme() {
    const auto catalog = api_library::of(s_).libraryCatalog();
    const bool valid = plan_ && !plan_->error && axesOk_;
    std::vector<SchemePart> parts;
    if (valid && catalog)
        parts = connectionSchemeParts(plan_->report, *catalog, def_ ? &*def_ : nullptr,
                                      [this](const std::string& t) { return q(api_library::of(s_).libraryText(t)); });
    if (!parts.empty()) {
        picture_->showPart(s_, parts.front().package, parts.front().row);
        scheme_->setParts(std::move(parts));
        scheme_->widget()->show();
        return;
    }
    picture_->showPart(s_, std::string(), std::string());
    if (valid || !def_) scheme_->clear();
    else scheme_->setInvalid();
    scheme_->widget()->setVisible(!scheme_->parts().empty());
}

bool SolutionWizard::canAccept() const { return def_ && plan_ && !plan_->error && axesOk_ && !waitsForPackEnd(); }

bool SolutionWizard::axisPlaceCurrent() const {
    const int c = currentPlace();
    return c >= 0 && def_->inputs[size_t(c)].type == "cylinder";
}

std::string SolutionWizard::frameFaceRef() const {
    return def_ && inputs_.contains(def_->frameFace) && inputs_[def_->frameFace].is_string() ? inputs_[def_->frameFace].get<std::string>()
                                                                                              : std::string();
}

void SolutionWizard::toggleAxis(const std::string& ref, bool toggle) {
    const auto it = std::find(axes_.begin(), axes_.end(), ref);
    if (it == axes_.end()) axes_.push_back(ref);
    else if (toggle) axes_.erase(it);
    if (axes_.empty()) inputs_.erase(def_->frameAxis);
    else inputs_[def_->frameAxis] = axes_.front();
}

void SolutionWizard::pickedAxes(const std::vector<std::string>& faces, bool toggle) {
    const int cur = currentPlace();
    if (cur < 0 || faces.empty() || def_->inputs[size_t(cur)].type != "cylinder") return;
    const std::string id = def_->inputs[size_t(cur)].id;
    message_->clearMessage();
    if (id == def_->frameAxis) {
        if (faces.size() == 1) toggleAxis(faces.front(), toggle);
        else
            for (const auto& f : faces) toggleAxis(f, false);
        fillInputs();
        replan();
        return;
    }
    picked(faces.front(), kernel::SurfaceInfo::Kind::Cylinder, std::nullopt);
}

int SolutionWizard::placeOf(const std::string& id) const {
    for (size_t i = 0; def_ && i < def_->inputs.size(); ++i)
        if (def_->inputs[i].id == id) return int(i);
    return -1;
}

int SolutionWizard::placesPlace() const {
    if (!def_) return -1;
    const int a = def_->frameAxis.empty() ? -1 : placeOf(def_->frameAxis);
    return a >= 0 ? a : def_->framePoint.empty() ? -1 : placeOf(def_->framePoint);
}

int SolutionWizard::targetPlace(bool plane, bool cyl, const std::string& ref) const {
    if (!def_ || currentPlace() < 0) return -1;
    SlotObject obj;
    obj.ref = ref;
    obj.types = slotObjectTypes(plane ? std::optional(kernel::SurfaceInfo::Kind::Plane)
                                : cyl ? std::optional(kernel::SurfaceInfo::Kind::Cylinder)
                                      : std::nullopt);
    if (const int t = slots_->places().target(obj); t >= 0) return t;
    if (plane && !def_->framePoint.empty()) {
        const solutions::InputDef* pt = def_->input(def_->framePoint);
        if (pt && inputs_.contains(pt->face) && inputs_[pt->face] == ref) return placeOf(def_->framePoint);
    }
    return -1;
}

int SolutionWizard::nextPlace(int cur) const {
    for (int k = 1; k <= int(def_->inputs.size()); ++k) {
        const int r = (cur + k) % int(def_->inputs.size());
        const auto& cand = def_->inputs[size_t(r)];
        if (!inputs_.contains(cand.id) && (!cand.optional || (cand.id == def_->framePackEnd && packEndNeeded()))) return r;
    }
    const int places = placesPlace();
    if (!editing_ && places >= 0 && !placesGiven_) return places;
    return cur;
}

bool SolutionWizard::picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind,
                            const std::optional<std::array<double, 3>>& at) {
    if (currentPlace() < 0) return false;
    const bool planeKind = kind == kernel::SurfaceInfo::Kind::Plane, cylKind = kind == kernel::SurfaceInfo::Kind::Cylinder;
    const int target = targetPlace(planeKind, cylKind, ref);
    if (target < 0) {
        setMessage(needed());
        return false;
    }
    const bool redirected = target != currentPlace();
    if (redirected) slots_->setCurrent(target);
    const int cur = target;
    if (redirected && !placesGiven_ && def_->inputs[size_t(cur)].type == "point" && points_.size() == 1) points_.clear();
    const solutions::InputDef* in = &def_->inputs[size_t(cur)];
    const std::string id = in->id;
    const bool plane = kind == kernel::SurfaceInfo::Kind::Plane, cyl = kind == kernel::SurfaceInfo::Kind::Cylinder;
    if (in->type == "cylinder") {
        if (!cyl) {
            setMessage(text("ui.solution.needCylinder"));
            return false;
        }
        if (id == def_->frameAxis) {
            const bool added = std::find(axes_.begin(), axes_.end(), ref) == axes_.end();
            toggleAxis(ref, true);
            placesGiven_ = !axes_.empty();
            if (!added || axes_.size() > 1 || !def_->framePackEnd.empty() || editing_) {
                message_->clearMessage();
                fillInputs();
                if (!editing_)
                    if (const int t = targetPlace(true, false, std::string()); t >= 0 && def_->inputs[size_t(t)].type == "face") slots_->setCurrent(t);
                replan();
                return true;
            }
        } else {
            inputs_[id] = ref;
        }
    } else {
        if (!plane) {
            setMessage(text("ui.solution.needPlane"));
            return false;
        }
        const std::string faceId = in->type == "point" ? in->face : id;
        if (in->type == "point" && at && inputs_.contains(faceId) && inputs_[faceId] == ref &&
            (inputs_.contains(id) || !axes_.empty() || !sketch_.empty())) {
            if (firstPoint_ && (!axes_.empty() || !sketch_.empty())) points_.clear();
            firstPoint_ = false;
            points_.push_back(*at);
            syncPointInput();
            if (redirected || points_.size() > 1) placesGiven_ = true;
            message_->clearMessage();
            fillInputs();
            replan();
            return true;
        }
        inputs_[faceId] = ref;
        for (const auto& p : def_->inputs)
            if (p.type == "point" && p.face == faceId && at && (p.id == id || !inputs_.contains(p.id))) {
                points_ = {*at};
                firstPoint_ = true;
                syncPointInput();
            }
    }
    message_->clearMessage();
    const int next = nextPlace(cur);
    fillInputs();
    slots_->setCurrent(next);
    replan();
    return true;
}

bool SolutionWizard::pickedEdge(const std::string& ref) {
    if (!def_ || def_->frameEdge.empty() || currentPlace() < 0) return false;
    SlotObject obj;
    obj.ref = ref;
    obj.types = {"edge", "edge.line"};
    const int target = slots_->places().target(obj);
    if (target < 0 || def_->inputs[size_t(target)].type != "edge") {
        setMessage(needed());
        return true;
    }
    inputs_[def_->inputs[size_t(target)].id] = ref;
    message_->clearMessage();
    const int next = nextPlace(target);
    fillInputs();
    slots_->setCurrent(next);
    replan();
    return true;
}

bool SolutionWizard::toPlacesStep() {
    if (axisPlaceCurrent()) return true;
    const int a = def_ && !def_->frameAxis.empty() ? placeOf(def_->frameAxis) : -1;
    if (a < 0) return false;
    slots_->setCurrent(a);
    return true;
}

bool SolutionWizard::pickedPointsSketch(const std::string& sketch) {
    if (!def_ || def_->framePoint.empty()) return false;
    const solutions::InputDef* pt = def_->input(def_->framePoint);
    if (!pt) return false;
    sketch_ = sketch;
    syncPointInput();
    placesGiven_ = true;
    message_->clearMessage();
    fillInputs();
    slots_->setCurrent(nextPlace(placeOf(pt->id)));
    replan();
    return true;
}

std::vector<PickTarget::Kind> SolutionWizard::fieldKinds() const {
    return placePickKinds();
}

QString SolutionWizard::hint() const {
    if (!def_) return text("ui.solution.hint.solution");
    const int cur = currentPlace();
    if (cur < 0) return text("ui.solution.hint.solution");
    const auto& in = def_->inputs[size_t(cur)];
    const QString title = q(api_library::of(s_).libraryText(in.title));
    if (in.type == "cylinder") {
        if (in.id == def_->frameAxis && !def_->framePoint.empty()) return text("ui.solution.hint.places", {{"title", title}});
        return text(in.id == def_->frameAxis ? "ui.solution.hint.axes" : "ui.solution.hint.cylinder", {{"title", title}});
    }
    if (in.type == "edge") return text("ui.solution.hint.edge", {{"title", title}});
    if (in.type == "point") {
        if (inputs_.contains(in.id) && inputs_.contains(in.face)) {
            const solutions::InputDef* f = def_->input(in.face);
            return text("ui.solution.hint.morePoints", {{"title", title}, {"face", f ? q(api_library::of(s_).libraryText(f->title)) : q(in.face)}});
        }
        return text("ui.solution.hint.point", {{"title", title}});
    }
    return text("ui.solution.hint.face", {{"title", title}});
}

void SolutionWizard::setMessage(const QString& m) { message_->setMessage(m); }

QString SolutionWizard::needed() const { return text("ui.solution.notExpected", {{"hint", hint()}}); }

std::vector<std::string> SolutionWizard::chosenFaces() const {
    std::vector<std::string> out;
    for (const auto& [k, v] : inputs_.items())
        if (v.is_string()) out.push_back(v.get<std::string>());
    for (size_t i = 1; i < axes_.size(); ++i) out.push_back(axes_[i]);
    return out;
}

QString SolutionWizard::whyNotAccept() const {
    if (message_ && !message_->widget()->isHidden() && !message_->widget()->text().isEmpty()) return message_->widget()->text();
    return needed();
}

}
