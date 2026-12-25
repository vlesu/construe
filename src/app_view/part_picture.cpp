// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/part_picture.h"

#include "api/core.h"
#include "api_library/parts.h"
#include "app_widgets/messages.h"
#include "app_widgets/theme.h"

#include <QApplication>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPointer>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <thread>
#include <tuple>
#include <vector>

namespace construe::app {

namespace {

struct V3 {
    double x = 0, y = 0, z = 0;
};
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 unit(V3 a) {
    const double n = std::sqrt(dot(a, a));
    return n > 0 ? a * (1 / n) : a;
}

const V3 VIEW = unit({1, 1, 1});
const V3 RIGHT = unit(cross({0, 1, 0}, VIEW));
const V3 UP = unit(cross(VIEW, RIGHT));

constexpr double PICTURE_MARGIN = 0.08;
constexpr double PLANE_SIDE = 1.6;
constexpr double AXIS_OVERSHOOT = 0.3;
constexpr double ATTACH_POINT_PX = 6;
constexpr int ATTACH_ALPHA = 102;

QImage stub(int side, double dpr, const PictureColors& col) {
    QImage im(side, side, QImage::Format_ARGB32_Premultiplied);
    im.setDevicePixelRatio(dpr);
    im.fill(col.window);
    QPainter p(&im);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(col.ink, 1.5));
    const double s = side / dpr;
    const QRectF r(s * 0.2, s * 0.2, s * 0.6, s * 0.6);
    p.drawRect(r);
    p.drawLine(r.topLeft(), r.bottomRight());
    p.drawLine(r.topRight(), r.bottomLeft());
    return im;
}

}

PictureColors pictureColors() {
    QColor red = COLOR_ERROR.color;
    red.setAlpha(ATTACH_ALPHA);
    return {QApplication::palette().color(QPalette::Window), COLOR_ICON_SOLID.color, red, COLOR_ICON.color};
}

QImage renderPartPicture(const api::PartPicture& m, int px, double dpr, const PictureColors& col) {
    const int side = std::max(1, int(std::lround(px * dpr)));
    if (!m.error.empty() || m.triangles.empty()) return stub(side, dpr, col);
    V3 lo{1e300, 1e300, 1e300}, hi{-1e300, -1e300, -1e300};
    for (const auto& t : m.triangles)
        for (int v = 0; v < 3; ++v) {
            const V3 q{t[size_t(v) * 3], t[size_t(v) * 3 + 1], t[size_t(v) * 3 + 2]};
            lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)};
            hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)};
        }
    const V3 size = hi - lo;
    const double L = std::max({size.x, size.y, size.z, 1e-6});
    std::vector<std::vector<V3>> planes;
    std::vector<std::pair<V3, V3>> axes;
    std::vector<V3> points;
    for (const auto& a : m.attachments) {
        const V3 o{a.origin[0], a.origin[1], a.origin[2]}, d = unit({a.dir[0], a.dir[1], a.dir[2]});
        if (a.kind == "plane") {
            const V3 u = unit(std::abs(d.y) < 0.9 ? cross(d, {0, 1, 0}) : cross(d, {1, 0, 0})), w = cross(d, u);
            const double h = PLANE_SIDE * L / 2;
            planes.push_back({o + u * h + w * h, o - u * h + w * h, o - u * h - w * h, o + u * h - w * h});
        } else if (a.kind == "axis") {
            double a0 = 1e300, a1 = -1e300;
            for (const auto& t : m.triangles)
                for (int v = 0; v < 3; ++v) {
                    const double s = dot(V3{t[size_t(v) * 3], t[size_t(v) * 3 + 1], t[size_t(v) * 3 + 2]} - o, d);
                    a0 = std::min(a0, s), a1 = std::max(a1, s);
                }
            const double e = AXIS_OVERSHOOT * std::max(a1 - a0, 1e-6);
            axes.push_back({o + d * (a0 - e), o + d * (a1 + e)});
        } else {
            points.push_back(o);
        }
    }
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    auto extend = [&](V3 q) {
        const double x = dot(q, RIGHT), y = dot(q, UP);
        x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    };
    for (const auto& t : m.triangles)
        for (int v = 0; v < 3; ++v) extend({t[size_t(v) * 3], t[size_t(v) * 3 + 1], t[size_t(v) * 3 + 2]});
    for (const auto& pl : planes)
        for (const auto& q : pl) extend(q);
    for (const auto& [a, b] : axes) extend(a), extend(b);
    for (const auto& q : points) extend(q);
    const double s = px * (1 - 2 * PICTURE_MARGIN) / std::max({x1 - x0, y1 - y0, 1e-9});
    const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    auto screen = [&](V3 q) { return QPointF(px / 2.0 + (dot(q, RIGHT) - cx) * s, px / 2.0 - (dot(q, UP) - cy) * s); };

    QImage im(side, side, QImage::Format_ARGB32_Premultiplied);
    im.setDevicePixelRatio(dpr);
    im.fill(col.window);
    QPainter p(&im);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor red = col.attach;
    p.setPen(Qt::NoPen);
    p.setBrush(red);
    for (const auto& pl : planes) {
        QPolygonF poly;
        for (const auto& q : pl) poly << screen(q);
        p.drawPolygon(poly);
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(red, 2));
    for (const auto& [a, b] : axes) p.drawLine(screen(a), screen(b));
    p.setBrush(red);
    p.setPen(Qt::NoPen);
    for (const auto& q : points) p.drawEllipse(screen(q), ATTACH_POINT_PX / 2, ATTACH_POINT_PX / 2);
    struct Tri {
        double depth;
        std::array<V3, 3> v;
    };
    std::vector<Tri> tris;
    tris.reserve(m.triangles.size());
    for (const auto& t : m.triangles) {
        Tri x;
        for (int v = 0; v < 3; ++v) x.v[size_t(v)] = {t[size_t(v) * 3], t[size_t(v) * 3 + 1], t[size_t(v) * 3 + 2]};
        x.depth = dot(x.v[0] + x.v[1] + x.v[2], VIEW) / 3;
        tris.push_back(x);
    }
    std::sort(tris.begin(), tris.end(), [](const Tri& a, const Tri& b) { return a.depth < b.depth; });
    const QColor solid = col.solid;
    const V3 light = unit({0.4, 1, 0.7});
    for (const auto& t : tris) {
        const V3 n = unit(cross(t.v[1] - t.v[0], t.v[2] - t.v[0]));
        const double k = 0.6 + 0.55 * std::abs(dot(n, light));
        const QColor c = QColor::fromRgbF(std::min(1.0, solid.redF() * k), std::min(1.0, solid.greenF() * k), std::min(1.0, solid.blueF() * k));
        p.setBrush(c);
        p.setPen(QPen(c, 0.6));
        p.drawPolygon(QPolygonF({screen(t.v[0]), screen(t.v[1]), screen(t.v[2])}));
    }
    return im;
}

namespace {

using Key = std::tuple<std::string, std::string, bool, int>;
struct Cached {
    QImage image;
    QString error;
};
std::map<Key, Cached>& cache() {
    static std::map<Key, Cached> c;
    return c;
}

}

namespace {
struct Job {
    std::thread thread;
    std::shared_ptr<std::atomic<bool>> done;
};
std::mutex& jobsMutex() {
    static std::mutex m;
    return m;
}
std::vector<Job>& jobs() {
    static std::vector<Job> j;
    return j;
}
}

void runPictureJob(std::function<void()> job) {
    std::vector<Job> finished;
    {
        std::lock_guard<std::mutex> lock(jobsMutex());
        auto& all = jobs();
        for (auto it = all.begin(); it != all.end();)
            if (it->done->load()) {
                finished.push_back(std::move(*it));
                it = all.erase(it);
            } else {
                ++it;
            }
        auto done = std::make_shared<std::atomic<bool>>(false);
        all.push_back({std::thread([job = std::move(job), done] {
                           job();
                           done->store(true);
                       }),
                       done});
    }
    for (auto& j : finished) j.thread.join();
}

void waitPictureJobs() {
    std::vector<Job> all;
    {
        std::lock_guard<std::mutex> lock(jobsMutex());
        all.swap(jobs());
    }
    for (auto& j : all)
        if (j.thread.joinable()) j.thread.join();
}

PartPictureLabel::~PartPictureLabel() { waitPictureJobs(); }

PartPictureLabel::PartPictureLabel(const QString& name, QWidget* parent) : PartPictureView(parent) {
    setObjectName(name);
    setFixedSize(LIB_PICTURE_PX, LIB_PICTURE_PX);
    hide();
}

void PartPictureLabel::showPart(api::Session& s, const std::string& package, const std::string& row) {
    s_ = &s;
    if (package == package_ && row == row_ && (ready_ || !package.empty())) {
        setVisible(!package.empty());
        return;
    }
    package_ = package;
    row_ = row;
    request();
}

void PartPictureLabel::changeEvent(QEvent* e) {
    QLabel::changeEvent(e);
    if ((e->type() == QEvent::PaletteChange || e->type() == QEvent::StyleChange) && s_ && !package_.empty()) request();
}

void PartPictureLabel::request() {
    ++generation_;
    ready_ = false;
    image_ = QImage();
    setToolTip(QString());
    if (package_.empty() || !s_) {
        clear();
        hide();
        return;
    }
    show();
    const double dpr = devicePixelRatioF();
    const Key key{package_, row_, currentTheme() == Theme::Dark, int(std::lround(dpr * 100))};
    if (const auto it = cache().find(key); it != cache().end()) {
        image_ = it->second.image;
        setPixmap(QPixmap::fromImage(image_));
        setToolTip(it->second.error);
        ready_ = true;
        emit pictureReady();
        return;
    }
    QPixmap blank(QSize(LIB_PICTURE_PX, LIB_PICTURE_PX) * dpr);
    blank.setDevicePixelRatio(dpr);
    blank.fill(palette().color(QPalette::Window));
    setPixmap(blank);
    auto job = api_library::partsOf(*s_).libraryPartPictureJob(package_, row_);
    if (!job) {
        Cached c{renderPartPicture(api::PartPicture{{}, {}, job.error().code}, LIB_PICTURE_PX, dpr), errorText(job.error())};
        cache()[key] = c;
        image_ = c.image;
        setPixmap(QPixmap::fromImage(image_));
        setToolTip(c.error);
        ready_ = true;
        emit pictureReady();
        return;
    }
    QPointer<PartPictureLabel> self(this);
    const quint64 gen = generation_;
    const PictureColors colors = pictureColors();
    runPictureJob([self, gen, key, dpr, colors, f = std::move(*job)] {
        const api::PartPicture m = f();
        QImage im = renderPartPicture(m, LIB_PICTURE_PX, dpr, colors);
        const std::string code = m.error;
        QMetaObject::invokeMethod(
            qApp,
            [self, gen, key, im, code] {
                const QString err = code.empty() ? QString() : errorText(Error(code));
                cache()[key] = Cached{im, err};
                if (!self || self->generation_ != gen) return;
                self->image_ = im;
                self->setPixmap(QPixmap::fromImage(im));
                self->setToolTip(err);
                self->ready_ = true;
                emit self->pictureReady();
            },
            Qt::QueuedConnection);
    });
}

QImage renderPartPicture(const api::PartPicture& m, int px, double dpr) { return renderPartPicture(m, px, dpr, pictureColors()); }

PartPictureView::PartPictureView(QWidget* parent) : QLabel(parent) {}
PartPictureView::~PartPictureView() = default;

PartPictureView* createPartPictureView(const QString& name, QWidget* parent) { return new PartPictureLabel(name, parent); }

}
