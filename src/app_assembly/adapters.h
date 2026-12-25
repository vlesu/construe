// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/connection_scheme_api.h"
#include "app_assembly/instance_pattern_panel_api.h"
#include "app_assembly/mate_logic_api.h"
#include "app_assembly/mate_panel_api.h"
#include "app_assembly/weld_panel_api.h"

#include <QObject>

#include <memory>
#include <type_traits>
#include <utility>

namespace construe::app_assembly::detail {

template <class A, class T>
A* adapt(T* impl) {
    auto* a = new A(impl);
    QObject::connect(impl, &QObject::destroyed, [a] { delete a; });
    return a;
}

template <class I, class T>
class ConnectionSchemeFwd : public I {
public:
    explicit ConnectionSchemeFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().widget()) widget() override { return this->impl_; }
    void setParts(std::vector<app::SchemePart> parts) override { return this->impl_->setParts(parts); }
    void setInvalid() override { return this->impl_->setInvalid(); }
    const std::vector<app::SchemePart>& parts() const override { return this->impl_->parts(); }
    bool ready() const override { return this->impl_->ready(); }
    std::vector<std::pair<QString, QRectF>> items() const override { return this->impl_->items(); }
    bool grey() const override { return this->impl_->grey(); }
    void clear() override { this->impl_->clear(); }

protected:
    T* impl_;
};

template <class I, class T>
class InstancePatternPanelFwd : public I {
public:
    explicit InstancePatternPanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().commandPanel()) commandPanel() override { return this->impl_; }
    void start(const std::optional<std::string>& editing, const Json& def) override { return this->impl_->start(editing, def); }
    const std::optional<std::string>& editing() const override { return this->impl_->editing(); }
    app::InstancePatternField activeField() const override { return this->impl_->activeField(); }
    void setSource(const std::string& instance) override { return this->impl_->setSource(instance); }
    void setRef(const std::string& ref) override { return this->impl_->setRef(ref); }
    const std::string& source() const override { return this->impl_->source(); }
    const std::string& ref() const override { return this->impl_->ref(); }
    Json definition() const override { return this->impl_->definition(); }
    bool ready() const override { return this->impl_->ready(); }
    void setLabeler(std::function<QString (const std::string&)> f) override { return this->impl_->setLabeler(f); }
    void setFeatureLister(std::function<std::vector<std::pair<std::string, QString>> (const std::string&)> f) override { return this->impl_->setFeatureLister(f); }
    void setSketchLister(std::function<std::vector<std::pair<std::string, QString>> ()> f) override { return this->impl_->setSketchLister(f); }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::accepted, receiver, std::move(slot));
    }
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::cancelled, receiver, std::move(slot));
    }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::changed, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class MatePanelFwd : public I {
public:
    explicit MatePanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().commandPanel()) commandPanel() override { return this->impl_; }
    void start(const std::optional<std::string>& editing, const std::vector<std::string>& refs, const std::string& type, const std::string& value) override { return this->impl_->start(editing, refs, type, value); }
    const std::optional<std::string>& editing() const override { return this->impl_->editing(); }
    void toggleRef(const std::string& ref) override { return this->impl_->toggleRef(ref); }
    const std::vector<std::string>& refs() const override { return this->impl_->refs(); }
    Json definition() const override { return this->impl_->definition(); }
    bool ready() const override { return this->impl_->ready(); }
    void setRefusal(const QString& why) override { return this->impl_->setRefusal(why); }
    void suggestType(const std::string& type) override { return this->impl_->suggestType(type); }
    std::string type() const override { return this->impl_->type(); }
    bool typeChosenByUser() const override { return this->impl_->typeChosenByUser(); }
    void adjustType(const std::string& type, const QString& hint, const std::optional<QString>& value) override { return this->impl_->adjustType(type, hint, value); }
    bool constructionShown() const override { return this->impl_->constructionShown(); }
    void setSeriesHint(const QString& text) override { return this->impl_->setSeriesHint(text); }
    void setRefLabeler(std::function<QString (const std::string&)> f) override { return this->impl_->setRefLabeler(f); }
    void setStatus(const QString& text, bool error) override { return this->impl_->setStatus(text, error); }
    void setNextVisible(bool v) override { return this->impl_->setNextVisible(v); }
    void setTurnAvailable(bool v) override { return this->impl_->setTurnAvailable(v); }
    void setOptionsOffered(bool nonParallel, bool contact) override { return this->impl_->setOptionsOffered(nonParallel, contact); }
    void setOptions(bool nonParallel, const std::string& contact) override { return this->impl_->setOptions(nonParallel, contact); }
    void setNoRotation(bool on) override { return this->impl_->setNoRotation(on); }
    void setTolerance(const Json* tolerance) override { return this->impl_->setTolerance(tolerance); }
    bool toleranceValid() const override { return this->impl_->toleranceValid(); }
    QString toleranceError() const override { return this->impl_->toleranceError(); }
    bool noRotation() const override { return this->impl_->noRotation(); }
    void setRefModeChoices(int i, app::RefModeLabels labels) override { return this->impl_->setRefModeChoices(i, labels); }
    void setRefModes(const regen::MateRefModes& modes) override { return this->impl_->setRefModes(modes); }
    regen::MateRefModes refModes() const override { return this->impl_->refModes(); }
    bool refModesTouched() const override { return this->impl_->refModesTouched(); }
    void setMeaning(const QString& text) override { return this->impl_->setMeaning(text); }
    void setTurnKind(api::MateTurnKind kind) override { return this->impl_->setTurnKind(kind); }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::accepted, receiver, std::move(slot));
    }
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::cancelled, receiver, std::move(slot));
    }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::changed, receiver, std::move(slot));
    }
    QMetaObject::Connection onNextRequested(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::nextRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onConstructionToggled(QObject* receiver, std::function<void(bool)> slot) override {
        return QObject::connect(this->impl_, &T::constructionToggled, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

template <class I, class T>
class ScreenTurnFwd : public I {
public:
    explicit ScreenTurnFwd(std::unique_ptr<T> impl) : own_(std::move(impl)), impl_(own_.get()) {}
    explicit ScreenTurnFwd(T* impl) : impl_(impl) {}
    void start(const QPointF& centre, const QPointF& press) override { return this->impl_->start(centre, press); }
    double update(const QPointF& cur) override { return this->impl_->update(cur); }
    double angle() const override { return this->impl_->angle(); }

protected:
    std::unique_ptr<T> own_;
    T* impl_;
};

template <class I, class T>
class WeldPanelFwd : public I {
public:
    explicit WeldPanelFwd(T* impl) : impl_(impl) {}
    decltype(std::declval<I&>().commandPanel()) commandPanel() override { return this->impl_; }
    void start(const std::optional<std::string>& editing, const Json& weld) override { return this->impl_->start(editing, weld); }
    const std::optional<std::string>& editing() const override { return this->impl_->editing(); }
    void startFrame(const std::string& frame, int nodes) override { return this->impl_->startFrame(frame, nodes); }
    const std::optional<std::string>& frame() const override { return this->impl_->frame(); }
    void toggleFrameNode(size_t node) override { return this->impl_->toggleFrameNode(node); }
    const std::vector<size_t>& frameNodes() const override { return this->impl_->frameNodes(); }
    void toggleFace(const std::string& ref) override { return this->impl_->toggleFace(ref); }
    void toggleEdge(const std::string& ref) override { return this->impl_->toggleEdge(ref); }
    void togglePoint(const std::string& ref) override { return this->impl_->togglePoint(ref); }
    const std::vector<std::string>& faces() const override { return this->impl_->faces(); }
    const std::vector<std::string>& edges() const override { return this->impl_->edges(); }
    const std::vector<std::string>& points() const override { return this->impl_->points(); }
    bool spot() const override { return this->impl_->spot(); }
    bool ready() const override { return this->impl_->ready(); }
    Json definition() const override { return this->impl_->definition(); }
    void setRefLabeler(std::function<QString (const std::string&)> f) override { return this->impl_->setRefLabeler(f); }
    void retranslate() override { return this->impl_->retranslate(); }
    QMetaObject::Connection onAccepted(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::accepted, receiver, std::move(slot));
    }
    QMetaObject::Connection onCancelled(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::cancelled, receiver, std::move(slot));
    }
    QMetaObject::Connection onChanged(QObject* receiver, std::function<void()> slot) override {
        return QObject::connect(this->impl_, &T::changed, receiver, std::move(slot));
    }

protected:
    T* impl_;
};

}
