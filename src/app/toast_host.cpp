// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app/toast_host.h"
#include "app_service/settings.h"

#include "app_widgets/messages.h"
#include "app_widgets/session_log_api.h"
#include "app_widgets/theme.h"

#include <QEnterEvent>
#include <QFrame>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QLabel>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

namespace {

class ToastText : public QScrollArea {
public:
    explicit ToastText(QLabel* label) : label_(label) {
        setObjectName("toastScroll");
        setWidget(label);
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        setFocusPolicy(Qt::NoFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        viewport()->setAutoFillBackground(false);
        label->setAutoFillBackground(false);
    }
    QSize sizeHint() const override {
        const int w = std::max(40, viewport()->width() > 40 ? viewport()->width() : TOAST_W_PX - 80);
        const int h = std::max(label_->heightForWidth(w), label_->fontMetrics().height());
        return QSize(w, std::min(h + 2 * frameWidth() + 2, TOAST_TEXT_MAX_H_PX));
    }
    QSize minimumSizeHint() const override { return QSize(40, std::min(sizeHint().height(), label_->fontMetrics().height() + 4)); }

protected:
    void resizeEvent(QResizeEvent* e) override {
        QScrollArea::resizeEvent(e);
        updateGeometry();
    }

private:
    QLabel* label_;
};

class ToastFrame : public QFrame {
public:
    ToastFrame(QWidget* parent, ToastKind kind) : QFrame(parent), kind_(kind) {
        timer_.setSingleShot(true);
        timer_.setTimerType(Qt::PreciseTimer);
        setProperty("toastKind", int(kind));
    }
    ToastKind kind() const { return kind_; }
    QTimer& timer() { return timer_; }
    void startTimer(int ms) {
        remaining_ = ms;
        if (ms > 0 && !hovered_) timer_.start(ms);
    }
    bool paused() const { return hovered_ && remaining_ > 0; }
    bool hovered() const { return hovered_; }
    std::function<void()> onHover;
    int remainingMs() const { return timer_.isActive() ? timer_.remainingTime() : remaining_; }

protected:
    void enterEvent(QEnterEvent* e) override {
        QFrame::enterEvent(e);
        hovered_ = true;
        if (timer_.isActive()) remaining_ = std::max(1, timer_.remainingTime()), timer_.stop();
        if (onHover) onHover();
    }
    void leaveEvent(QEvent* e) override {
        QFrame::leaveEvent(e);
        hovered_ = false;
        if (remaining_ > 0 && !timer_.isActive() && !property("toastClosing").toBool()) timer_.start(remaining_);
        if (onHover) onHover();
    }

private:
    ToastKind kind_;
    QTimer timer_;
    int remaining_ = 0;
    bool hovered_ = false;
};

const QColor& kindColor(ToastKind k) {
    switch (k) {
        case ToastKind::Info: return COLOR_INFO.color;
        case ToastKind::Warning: return COLOR_WARNING.color;
        case ToastKind::Error: return COLOR_ERROR.color;
    }
    return COLOR_INFO.color;
}

}

int toastDurationMs(ToastKind kind) {
    switch (kind) {
        case ToastKind::Info: return TOAST_INFO_MS;
        case ToastKind::Warning: return TOAST_WARNING_MS;
        case ToastKind::Error: return 0;
    }
    return 0;
}

QString toastIcon(ToastKind kind) {
    switch (kind) {
        case ToastKind::Info: return QString(QChar(0x24D8));
        case ToastKind::Warning: return QString(QChar(0x26A0));
        case ToastKind::Error: return QString(QChar(0x24E7));
    }
    return {};
}

unsigned toastLapseOf(const QString& t) {
    static const std::pair<const char*, unsigned> table[] = {
        {"error.API_SKETCH_OPEN", LAPSE_SKETCH_CLOSED},
        {"error.API_NO_SKETCH_CONTEXT", LAPSE_MODE_CHANGED},
        {"error.API_DRAG_ACTIVE", LAPSE_DOC_CHANGED | LAPSE_MODE_CHANGED},
        {"error.API_GROUP_OPEN", LAPSE_DOC_CHANGED | LAPSE_MODE_CHANGED},
        {"error.API_STATE_UNAVAILABLE", LAPSE_DOC_CHANGED | LAPSE_ACTIVE_CHANGED},
        {"error.API_NOT_PART", LAPSE_ACTIVE_CHANGED},
        {"error.API_NOT_BODY", LAPSE_ACTIVE_CHANGED},
        {"error.API_NOT_SPECIFICATION", LAPSE_ACTIVE_CHANGED},
        {"error.API_NO_CONTEXT", LAPSE_ACTIVE_CHANGED},
        {"error.SHEET_NO_PARAMS", LAPSE_DOC_CHANGED | LAPSE_ACTIVE_CHANGED},
        {"error.SHEET_NO_WALL", LAPSE_DOC_CHANGED | LAPSE_ACTIVE_CHANGED},
        {"error.API_NO_PATH", LAPSE_SAVED},
        {"ui.fromFile.needPath", LAPSE_SAVED},
        {"ui.record.needInput", LAPSE_MODE_CHANGED},
        {"ui.record.needFace", LAPSE_MODE_CHANGED},
        {"ui.weld.needEdge", LAPSE_MODE_CHANGED},
        {"ui.weld.needFaces", LAPSE_MODE_CHANGED},
        {"ui.instancePattern.incomplete", LAPSE_MODE_CHANGED},
        {"ui.mate.needTwo", LAPSE_MODE_CHANGED},
        {"ui.mate.needThree", LAPSE_MODE_CHANGED},
        {"ui.pmi.pickFace", LAPSE_MODE_CHANGED},
        {"ui.pmi.faceCylinder", LAPSE_MODE_CHANGED},
        {"ui.section.facePlanar", LAPSE_MODE_CHANGED},
    };
    for (const auto& [key, lapse] : table)
        if (t == text(key)) return lapse;
    return LAPSE_NONE;
}

bool toastLapsed(unsigned lapse, const ToastState& at, const ToastState& now) {
    return ((lapse & LAPSE_SKETCH_CLOSED) && !now.sketchOpen) || ((lapse & LAPSE_ACTIVE_CHANGED) && now.active != at.active) ||
           ((lapse & LAPSE_DOC_CHANGED) && now.revision != at.revision) || ((lapse & LAPSE_MODE_CHANGED) && now.mode != at.mode) ||
           ((lapse & LAPSE_SAVED) && now.hasPath);
}

ToastHost::ToastHost(QWidget* view) : QWidget(view), animMs_(ANIM_TOAST_MS) {
    setObjectName("toasts");
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    new QVBoxLayout(this);
}

void ToastHost::relayout() {
    adjustSize();
    setFixedWidth(TOAST_W_PX);
    if (QWidget* v = parentWidget()) move(v->width() - TOAST_W_PX - TOAST_MARGIN_PX, v->height() - height() - TOAST_MARGIN_PX);
}

void ToastHost::post(const QString& t, ToastKind kind, std::vector<ToastAction> actions, const QString& title, unsigned lapse,
                     const ToastState& at) {
    QWidget* frame = add(t, kind, std::move(actions), title);
    if (lapse != LAPSE_NONE) conditional_.push_back({frame, lapse, at});
}

void ToastHost::post(const QString& t, bool error, std::vector<ToastAction> actions, unsigned lapse, const ToastState& at) {
    post(t, error ? ToastKind::Error : ToastKind::Info, std::move(actions), QString(), lapse, at);
}

void ToastHost::post(const QString& t, bool error, std::vector<ToastAction> actions) {
    post(t, error ? ToastKind::Error : ToastKind::Info, std::move(actions), QString());
}

void ToastHost::recheck(const ToastState& now) {
    for (auto it = conditional_.begin(); it != conditional_.end();) {
        const bool exists = it->frame && !it->frame->isHidden() && !it->frame->property("toastClosing").toBool();
        if (exists && !toastLapsed(it->lapse, it->at, now)) {
            ++it;
            continue;
        }
        if (exists) dismiss(it->frame);
        it = conditional_.erase(it);
    }
}

bool ToastHost::dismissShown(int id) {
    for (auto* f : findChildren<QWidget*>("toastFrame"))
        if (f->property("shownId").toInt() == id && !f->property("toastClosing").toBool()) {
            dismiss(f);
            return true;
        }
    return false;
}

void ToastHost::markLast(const std::string& feature, const std::string& element, const std::string& code) {
    if (!last_) return;
    last_->setProperty("toastFeature", QString::fromStdString(feature));
    setShownMessageSubject(last_->property("shownId").toInt(), feature, element, code);
}

int ToastHost::dismissFeature(const std::string& feature) {
    int n = 0;
    for (auto* f : findChildren<QWidget*>("toastFrame"))
        if (f->property("toastFeature").toString().toStdString() == feature && !f->property("toastClosing").toBool()) {
            dismiss(f);
            ++n;
        }
    return n;
}

void ToastHost::dismiss(QWidget* frame) {
    if (!frame || frame->property("toastClosing").toBool()) return;
    frame->setProperty("toastClosing", true);
    markShownMessageClosed(frame->property("shownId").toInt());
    static_cast<ToastFrame*>(frame)->timer().stop();
    emit placesChanged();
    auto finish = [this, f = QPointer<QWidget>(frame)] {
        if (!f) return;
        f->hide();
        f->deleteLater();
        QTimer::singleShot(0, this, [this] { relayout(); });
    };
    for (auto* a : frame->findChildren<QPropertyAnimation*>()) a->stop();
    if (animMs_ <= 0 || !frame->isVisible()) return finish();
    auto* fx = qobject_cast<QGraphicsOpacityEffect*>(frame->graphicsEffect());
    if (!fx) {
        fx = new QGraphicsOpacityEffect(frame);
        fx->setOpacity(1.0);
        frame->setGraphicsEffect(fx);
    }
    auto* anim = new QPropertyAnimation(fx, "opacity", frame);
    anim->setDuration(animMs_);
    anim->setStartValue(fx->opacity());
    anim->setEndValue(0.0);
    connect(anim, &QPropertyAnimation::finished, this, finish);
    anim->start(QAbstractAnimation::DeleteWhenStopped);
}

QWidget* ToastHost::add(const QString& t, ToastKind kind, std::vector<ToastAction> actions, const QString& title) {
    history_ << t;
    const bool error = kind == ToastKind::Error;
    const QString logged = title.isEmpty() ? t : title + ": " + t;
    logSessionRaw(error ? "error" : kind == ToastKind::Warning ? "warning" : "info", "notification: " + logged);
    traceAction(QString(error ? "error notification «" : kind == ToastKind::Warning ? "warning notification «" : "notification «") + logged + "»");
    auto* frame = new ToastFrame(this, kind);
    frame->setObjectName("toastFrame");
    {
        ShownMessage m;
        m.channel = "notification";
        m.level = error ? "error" : kind == ToastKind::Warning ? "warning" : "info";
        m.title = title.toStdString();
        m.text = t.toStdString();
        m.window = window();
        const int id = postShownMessage(std::move(m));
        frame->setProperty("shownId", id);
        connect(frame, &QObject::destroyed, [id] { markShownMessageClosed(id); });
    }
    frame->setStyleSheet(QString("QFrame#toastFrame { background: palette(base); border: 1px solid %1; }").arg(kindColor(kind).name()));
    auto* h = new QHBoxLayout(frame);
    h->setContentsMargins(6, 4, 4, 4);
    auto* icon = new QLabel(toastIcon(kind));
    icon->setObjectName("toastIcon");
    icon->setStyleSheet(QString("QLabel { color: %1; font-weight: bold; border: none; }").arg(kindColor(kind).name()));
    icon->setFocusPolicy(Qt::NoFocus);
    h->addWidget(icon, 0, Qt::AlignTop);
    auto* body = new QVBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(2);
    auto* head = new QLabel(title);
    head->setObjectName("toastTitle");
    head->setStyleSheet("QLabel { font-weight: bold; border: none; }");
    head->setWordWrap(true);
    head->setTextInteractionFlags(Qt::TextSelectableByMouse);
    head->setFocusPolicy(Qt::NoFocus);
    if (title.isEmpty()) head->hide();
    body->addWidget(head);
    auto* l = new QLabel(t);
    l->setObjectName("toast");
    l->setWordWrap(true);
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    if (t.startsWith("<a href=\"setting:")) {
        l->setTextFormat(Qt::RichText);
        app_service::enableSettingLinks(l);
        l->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
    }
    l->setFocusPolicy(Qt::NoFocus);
    l->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    body->addWidget(new ToastText(l), 1);
    h->addLayout(body, 1);
    auto close = [this, frame = QPointer<QWidget>(frame)] { dismiss(frame); };
    for (auto& a : actions) {
        auto* b = new QPushButton(a.label);
        b->setObjectName("toastAction");
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, [close, run = a.run] {
            close();
            run();
        });
        h->addWidget(b);
    }
    auto* x = new QToolButton;
    x->setObjectName("toastClose");
    x->setText(QString::fromUtf8("✕"));
    x->setAutoRaise(true);
    x->setFocusPolicy(Qt::NoFocus);
    connect(x, &QToolButton::clicked, this, close);
    h->addWidget(x, 0, Qt::AlignTop);
    layout()->addWidget(frame);
    frame->show();
    bool dropped = false;
    while (layout()->count() > TOAST_MAX) {
        auto* item = layout()->takeAt(0);
        delete item->widget();
        delete item;
        dropped = true;
    }
    if (dropped) emit placesChanged();
    QWidget::show();
    raise();
    relayout();
    if (animMs_ > 0) {
        auto* fx = new QGraphicsOpacityEffect(frame);
        fx->setOpacity(0.0);
        frame->setGraphicsEffect(fx);
        auto* anim = new QPropertyAnimation(fx, "opacity", frame);
        anim->setDuration(animMs_);
        anim->setStartValue(0.0);
        anim->setEndValue(1.0);
        connect(anim, &QPropertyAnimation::finished, frame, [f = QPointer<QWidget>(frame)] {
            if (f && !f->property("toastClosing").toBool()) f->setGraphicsEffect(nullptr);
        });
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }
    connect(&frame->timer(), &QTimer::timeout, this, close);
    frame->startTimer(toastDurationMs(kind));
    frame->onHover = [this] { emit placesChanged(); };
    last_ = frame;
    return frame;
}

static const QWidget* frameOf(const QWidget* w) {
    while (w && w->objectName() != "toastFrame") w = w->parentWidget();
    return w;
}

static bool frameShown(const QWidget* f) { return f && !f->isHidden() && !f->property("toastClosing").toBool(); }

QStringList ToastHost::texts() const {
    QStringList out;
    for (auto* l : findChildren<QLabel*>("toast"))
        if (frameShown(frameOf(l))) out << l->text();
    return out;
}

std::vector<ToastView> ToastHost::shown() const {
    std::vector<ToastView> out;
    for (auto* l : findChildren<QLabel*>("toast")) {
        const QWidget* f = frameOf(l);
        if (!frameShown(f)) continue;
        const auto* head = f->findChild<QLabel*>("toastTitle");
        const auto* tf = static_cast<const ToastFrame*>(f);
        out.push_back({l->text(), head ? head->text() : QString(), tf->kind(), tf->remainingMs(), tf->paused(), const_cast<QWidget*>(f)});
    }
    return out;
}

void ToastHost::clear() {
    history_.clear();
    conditional_.clear();
    for (auto* f : findChildren<QFrame*>("toastFrame")) delete f;
    places_.clear();
    emit placesChanged();
}

void ToastHost::setPlace(QWidget* frame, std::vector<std::vector<QVector3D>> lines) {
    if (!frame || lines.empty()) return;
    places_.push_back({frame, std::move(lines)});
    emit placesChanged();
}

std::vector<DrawErrorPlace> ToastHost::places() const {
    std::vector<DrawErrorPlace> out;
    for (const auto& pl : places_)
        if (frameShown(pl.frame)) out.push_back({pl.lines, static_cast<const ToastFrame*>(pl.frame.data())->hovered()});
    return out;
}

}
