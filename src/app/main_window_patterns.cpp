// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/main_window.h"

#include <QAction>
#include <QDateTime>
#include <QMenu>
#include <QSignalBlocker>

#include <algorithm>

#include "app_widgets/messages.h"
#include "api/core.h"
#include "api_assembly/assembly_state.h"

namespace construe::app {

namespace {

std::string topInstanceOf(const PickTarget& t, const doc::Element& el) {
    if (t.body.empty()) return {};
    const std::string top = t.body.substr(0, t.body.find('/'));
    for (const auto& in : el.instances())
        if (in.id() == top) return top;
    return {};
}

std::string instancePathOf(const PickTarget& t) {
    const auto slash = t.body.rfind('/');
    return slash == std::string::npos ? std::string() : t.body.substr(0, slash);
}

}

void MainWindow::cmdInstancePattern() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    const auto d = api::core(model_->session()).document().document;
    api::Json def = {{"mode", "linear"}};
    if (const auto in = tree_->selectedInstance()) def["source"] = *in;
    else
        for (const auto& t : view_->selection())
            if (const std::string top = topInstanceOf(t, d->active()); !top.empty()) {
                def["source"] = top;
                break;
            }
    instancePattern_->start(std::nullopt, def);
    setMode(Mode::InstancePattern);
}

void MainWindow::editInstancePattern(const std::string& id) {
    if (mode_ != Mode::Part) return;
    const auto d = api::core(model_->session()).document().document;
    const int pi = d->active().patternIndex(id);
    if (pi < 0) return;
    instancePattern_->start(id, d->active().patterns()[size_t(pi)].def());
    setMode(Mode::InstancePattern);
}

std::string MainWindow::instancePatternMode() const { return instancePattern_->definition().value("mode", std::string()); }

CommandPanel::PickOutcome MainWindow::pickedInInstancePattern(const PickTarget& t) {
    using O = CommandPanel::PickOutcome;
    const auto d = api::core(model_->session()).document().document;
    if (instancePattern_->activeField() == InstancePatternField::Source) {
        const std::string top = topInstanceOf(t, d->active());
        if (top.empty()) return O::Refused;
        instancePattern_->setSource(top);
        return O::Taken;
    }
    if (instancePatternMode() == "feature") {
        const std::string path = instancePathOf(t);
        if (path.empty() || topInstanceOf(t, d->active()).empty()) return O::Refused;
        instancePattern_->commandPanel()->rememberTarget(path, t);
        instancePattern_->setRef(path);
        if (instancePattern_->definition()["feature"]["feature"].get<std::string>().empty()) showToast(text("ui.instancePattern.noPartPattern"));
        return O::Taken;
    }
    const std::string r = mateRefOf(t, d->active());
    if (r.empty()) return O::Refused;
    instancePattern_->commandPanel()->rememberTarget(r, t);
    instancePattern_->setRef(r);
    return O::Taken;
}

void MainWindow::acceptInstancePattern() {
    if (!instancePattern_->ready()) {
        showToast(text("ui.instancePattern.incomplete"), true);
        return;
    }
    auto& s = model_->session();
    Status r = okStatus();
    api::Json def = instancePattern_->definition();
    if (instancePattern_->editing()) {
        for (const char* k : {"directions", "axis", "count", "angle", "reverse", "feature", "plane", "sketch", "skip", "part"})
            if (!def.contains(k)) def[k] = nullptr;
        r = api_assembly::of(s).updateInstancePattern(*instancePattern_->editing(), def);
    } else if (auto a = api_assembly::of(s).addInstancePattern(def); !a) {
        r = a.error();
    }
    if (!r) {
        feedback_->fail(r.error());
        return;
    }
    setMode(Mode::Part);
}

QString MainWindow::instancePatternLabel(const std::string& ref) const {
    const auto d = api::core(model_->session()).document().document;
    if (ref.find('/') == std::string::npos) {
        for (const auto& in : d->active().instances())
            if (in.id() == ref) return QString::fromStdString(in.name());
        for (const auto& p : d->active().patterns())
            if (p.id() == ref) return QString::fromStdString(p.name());
    }
    if (instancePatternMode() == "feature" && ref == instancePattern_->ref()) {
        if (const auto a = api_assembly::of(model_->session()).assembly())
            if (const auto* e = a->find(ref)) return QString::fromStdString(e->name);
        return QString::fromStdString(ref);
    }
    return mateRefLabel(ref);
}

std::vector<std::pair<std::string, QString>> MainWindow::partPatternFeatures(const std::string& instancePath) const {
    std::vector<std::pair<std::string, QString>> out;
    const auto a = api_assembly::of(model_->session()).assembly();
    const auto* e = a ? a->find(instancePath) : nullptr;
    if (!e || !e->file.empty()) return out;
    const auto d = api::core(model_->session()).document().document;
    const int ei = d->elementIndex(e->element);
    if (ei < 0) return out;
    for (const auto& f : d->elements()[size_t(ei)].features())
        if (f->type() == doc::FeatureType::Pattern) out.push_back({f->id(), QString::fromStdString(f->name())});
    return out;
}

void MainWindow::cmdExploded() {
    if (mode_ != Mode::Part || !assemblyActive()) {
        syncExplodedButton();
        return;
    }
    const bool on = !api::core(model_->session()).document().document->active().explodedActive();
    beginExplodeTransition();
    if (auto r = api_assembly::of(model_->session()).setExploded(on); !r) {
        explodePending_ = false;
        feedback_->fail(r.error());
    }
    syncExplodedButton();
}

void MainWindow::cmdExplodeReset() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    beginExplodeTransition();
    if (auto r = api_assembly::of(model_->session()).setExploded(true, true); !r) {
        explodePending_ = false;
        feedback_->fail(r.error());
    }
    syncExplodedButton();
}

void MainWindow::beginExplodeTransition() {
    explodeFrom_.clear();
    if (!explodeShown_.empty()) {
        explodeFrom_ = explodeShown_;
    } else if (const auto a = api_assembly::of(model_->session()).assembly()) {
        for (const auto& e : a->instances)
            if (e.depth == 0 && e.pattern.empty() && e.connection.empty()) explodeFrom_[e.path] = e.world;
    }
    explodeFrames_.clear();
    explodePending_ = true;
}

void MainWindow::startExplodeAnimation() {
    if (model_->regenPending()) return;
    explodePending_ = false;
    explodeTo_.clear();
    const auto a = api_assembly::of(model_->session()).assembly();
    if (!a) return;
    bool moved = false;
    for (const auto& e : a->instances)
        if (e.depth == 0 && e.pattern.empty() && e.connection.empty()) {
            explodeTo_[e.path] = e.world;
            if (auto it = explodeFrom_.find(e.path); it != explodeFrom_.end())
                moved = moved || (it->second.t - e.world.t).norm() > 1e-9 || (it->second.R - e.world.R).norm() > 1e-12;
        }
    if (!moved || explodeAnimMs_ <= 0) {
        explodeShown_.clear();
        if (explodeTimer_) explodeTimer_->stop();
        return;
    }
    if (!explodeTimer_) {
        explodeTimer_ = new QTimer(this);
        explodeTimer_->setInterval(16);
        connect(explodeTimer_, &QTimer::timeout, this, [this] { explodeTick(); });
    }
    explodeStartMs_ = explodeNowMs();
    explodeTick();
    explodeTimer_->start();
}

qint64 MainWindow::explodeNowMs() const { return explodeClock_ ? explodeClock_() : QDateTime::currentMSecsSinceEpoch(); }

void MainWindow::explodeTick() {
    const double t = std::clamp(double(explodeNowMs() - explodeStartMs_) / std::max(1, explodeAnimMs_), 0.0, 1.0);
    if (t >= 1.0) {
        explodeShown_.clear();
        if (explodeTimer_) explodeTimer_->stop();
        rebuildScene();
        return;
    }
    const double k = t * t * (3 - 2 * t);
    explodeShown_.clear();
    for (const auto& [id, to] : explodeTo_) {
        const auto it = explodeFrom_.find(id);
        if (it == explodeFrom_.end()) continue;
        const regen::Motion3& from = it->second;
        regen::Motion3 m;
        m.t = from.t + (to.t - from.t) * k;
        m.R = Eigen::Quaterniond(from.R).slerp(k, Eigen::Quaterniond(to.R)).toRotationMatrix();
        explodeShown_[id] = m;
    }
    explodeFrames_.push_back(explodeShown_);
    rebuildScene();
}

void MainWindow::syncExplodedButton() {
    auto* b = ribbonButton("exploded");
    if (!b) return;
    const auto d = api::core(model_->session()).document().document;
    b->setChecked(d->active().isAssembly() && d->active().explodedActive());
    if (explodedMenu_) rebuildExplodedMenu();
    syncExplodeLines();
}

void MainWindow::rebuildExplodedMenu() {
    if (!explodedMenu_) return;
    for (QAction* old : explodedMenu_->actions())
        if (old->objectName().startsWith("actionExplodedView_") || old->objectName() == "explodedViewsEnd") {
            explodedMenu_->removeAction(old);
            old->deleteLater();
        }
    const auto d = api::core(model_->session()).document().document;
    const doc::Element& el = d->active();
    const doc::Exploded* current = el.isAssembly() ? el.explodedView() : nullptr;
    QAction* before = toolVariants_.count("explodedViewAdd") ? toolVariants_["explodedViewAdd"] : nullptr;
    if (el.isAssembly() && !el.explodedViews().empty()) {
        for (const auto& x : el.explodedViews()) {
            auto* a = new QAction(QString::fromStdString(x.name()), explodedMenu_);
            a->setObjectName("actionExplodedView_" + QString::fromStdString(x.id()));
            a->setCheckable(true);
            a->setChecked(x.active());
            const std::string id = x.id();
            connect(a, &QAction::triggered, this, [this, id] {
                if (mode_ != Mode::Part || !assemblyActive()) return;
                beginExplodeTransition();
                if (auto r = api_assembly::of(model_->session()).setExplodedView(id); !r) {
                    explodePending_ = false;
                    feedback_->fail(r.error());
                }
                syncExplodedButton();
            });
            explodedMenu_->insertAction(before, a);
        }
        QAction* end = explodedMenu_->insertSeparator(before);
        end->setObjectName("explodedViewsEnd");
    }
    if (toolVariants_.count("explodedViewDelete")) toolVariants_["explodedViewDelete"]->setEnabled(current != nullptr);
    if (toolVariants_.count("explodeLines")) {
        QAction* lines = toolVariants_["explodeLines"];
        lines->setEnabled(current != nullptr);
        const QSignalBlocker block(lines);
        lines->setChecked(current && current->lines());
    }
}

void MainWindow::cmdExplodedViewAdd() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    auto as = api_assembly::of(model_->session());
    auto id = as.addExplodedView();
    if (!id) {
        feedback_->fail(id.error());
        return;
    }
    beginExplodeTransition();
    if (auto r = as.setExplodedView(*id); !r) {
        explodePending_ = false;
        feedback_->fail(r.error());
    }
    syncExplodedButton();
}

void MainWindow::cmdExplodedViewDelete() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    const auto d = api::core(model_->session()).document().document;
    const doc::Exploded* x = d->active().explodedView();
    if (!x) return;
    beginExplodeTransition();
    if (auto r = api_assembly::of(model_->session()).deleteExplodedView(x->id()); !r) {
        explodePending_ = false;
        feedback_->fail(r.error());
    }
    syncExplodedButton();
}

void MainWindow::cmdExplodeLines() {
    if (mode_ != Mode::Part || !assemblyActive()) return;
    const auto d = api::core(model_->session()).document().document;
    const doc::Exploded* x = d->active().explodedView();
    if (!x) return;
    if (auto r = api_assembly::of(model_->session()).setExplodeLines(x->id(), !x->lines()); !r) feedback_->fail(r.error());
    syncExplodedButton();
}

void MainWindow::syncExplodeLines() {
    if (!view_) return;
    std::vector<std::vector<QVector3D>> out;
    if (assemblyActive() && mode_ != Mode::Sketch)
        for (const auto& l : api_assembly::of(model_->session()).explodeLines()) {
            auto& poly = out.emplace_back();
            for (const auto& p : l) poly.push_back(QVector3D(float(p[0]), float(p[1]), float(p[2])));
        }
    view_->setExplodeLines(std::move(out));
}

}
