// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/connection_scheme.h"

#include "api/core.h"
#include "app_widgets/messages.h"
#include "app_view/part_picture_view.h"
#include "app_widgets/theme.h"
#include "api_library/parts.h"
#include "solutions/solutions.h"

#include <QApplication>
#include <QHelpEvent>
#include <QPainter>
#include <QPointer>
#include <QToolTip>

#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <thread>

namespace construe::app {

namespace {

std::string schemeRole(const std::string& kind) {
    if (kind == "washer" || kind == "tabWasher") return "washer";
    if (kind == "springWasher") return "springWasher";
    if (kind == "nut" || kind == "castleNut" || kind == "roundNut") return "nut";
    if (kind == "splitPin") return "splitPin";
    return "fastener";
}

std::string schemePackage(const api::Json& part, const library::Catalog& catalog, const solutions::Definition* def) {
    const std::string lib = part.value("library", std::string());
    if (!lib.empty() && catalog.find(lib)) return lib;
    const std::string table = part.value("table", std::string());
    if (table.rfind("lib:", 0) == 0) return table.substr(4);
    if (def)
        if (const auto* t = def->table(table); t && !t->library.empty()) return t->library;
    return lib;
}

}

std::vector<SchemePart> connectionSchemeParts(const api::Json& report, const library::Catalog& catalog, const solutions::Definition* def,
                                              const std::function<QString(const std::string&)>& titles) {
    struct Item {
        SchemePart p;
        std::array<double, 3> y{}, t{};
    };
    std::vector<Item> items;
    std::set<std::string> seen;
    if (!report.is_object() || !report.contains("parts")) return {};
    for (const auto& j : report["parts"]) {
        const std::string out = j.value("output", std::string());
        if (!seen.insert(out).second) continue;
        Item it;
        it.p.output = out;
        it.p.package = schemePackage(j, catalog, def);
        it.p.row = j.value("row", std::string());
        const auto* c = catalog.find(it.p.package);
        it.p.role = schemeRole(c ? c->package.description.kind : std::string());
        const std::string title = j.value("title", std::string());
        const std::string designation = j.value("designation", std::string());
        it.p.label = (titles ? titles(title) : QString::fromStdString(title)) + ": " +
                     QString::fromStdString(designation.empty() ? it.p.row : designation);
        const auto& w = j["world"];
        if (w.is_array() && w.size() == 12) {
            it.y = {w[1].get<double>(), w[4].get<double>(), w[7].get<double>()};
            it.t = {w[9].get<double>(), w[10].get<double>(), w[11].get<double>()};
        }
        items.push_back(std::move(it));
    }
    if (items.empty()) return {};
    size_t f = 0;
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].p.role == "fastener") {
            f = i;
            break;
        }
    const auto a = items[f].y;
    auto dot = [](const std::array<double, 3>& u, const std::array<double, 3>& v) { return u[0] * v[0] + u[1] * v[1] + u[2] * v[2]; };
    std::vector<SchemePart> head, nut;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i == f) continue;
        auto& it = items[i];
        const std::array<double, 3> d{it.t[0] - items[f].t[0], it.t[1] - items[f].t[1], it.t[2] - items[f].t[2]};
        it.p.depth = -dot(d, a);
        const double along = dot(it.y, a);
        const bool nutSide = along < -0.5 || (std::abs(along) <= 0.5 && it.p.depth > 0);
        it.p.side = nutSide ? "nut" : "head";
        (nutSide ? nut : head).push_back(it.p);
    }
    auto byDepth = [](const SchemePart& x, const SchemePart& y) { return x.depth < y.depth; };
    std::stable_sort(head.begin(), head.end(), byDepth);
    std::stable_sort(nut.begin(), nut.end(), byDepth);
    std::vector<SchemePart> out;
    items[f].p.side = "head";
    out.push_back(items[f].p);
    out.insert(out.end(), head.begin(), head.end());
    if (report.contains("pack") && report["pack"].is_array() && !report["pack"].empty()) {
        SchemePart pack;
        pack.role = "pack";
        pack.label = text("ui.solution.schemePack");
        const double face = head.empty() ? 0 : std::max(0.0, head.back().depth);
        pack.depth = nut.empty() ? 0 : nut.front().depth - face;
        out.push_back(pack);
    }
    out.insert(out.end(), nut.begin(), nut.end());
    return out;
}

namespace {

using ModelKey = std::pair<std::string, std::string>;
std::map<ModelKey, std::shared_ptr<const api::PartPicture>>& models() {
    static std::map<ModelKey, std::shared_ptr<const api::PartPicture>> m;
    return m;
}
std::set<ModelKey>& building() {
    static std::set<ModelKey> b;
    return b;
}

struct Box {
    double x0 = 0, x1 = 0, y0 = 0, y1 = 0, z0 = 0, z1 = 0;
};
Box boxOf(const api::PartPicture& m) {
    Box b{1e300, -1e300, 1e300, -1e300, 1e300, -1e300};
    for (const auto& t : m.triangles)
        for (int v = 0; v < 3; ++v) {
            const double x = t[size_t(v) * 3], y = t[size_t(v) * 3 + 1], z = t[size_t(v) * 3 + 2];
            b.x0 = std::min(b.x0, x), b.x1 = std::max(b.x1, x);
            b.y0 = std::min(b.y0, y), b.y1 = std::max(b.y1, y);
            b.z0 = std::min(b.z0, z), b.z1 = std::max(b.z1, z);
        }
    if (m.triangles.empty()) b = {-5, 5, -1, 1, -5, 5};
    return b;
}

constexpr double SCHEME_GAP_PX = 6;
constexpr double SCHEME_MARGIN_PX = 4;
constexpr double PACK_HEIGHT = 1.3;

}

std::shared_ptr<const api::PartPicture> cachedPartModel(const std::string& package, const std::string& row) {
    const auto it = models().find({package, row});
    return it == models().end() ? nullptr : it->second;
}

ConnectionScheme::~ConnectionScheme() { waitPictureJobs(); }

ConnectionScheme::ConnectionScheme(api::Session& s, QWidget* parent) : QWidget(parent), s_(s) {
    setObjectName("solScheme");
    setFixedHeight(SCHEME_PX);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void ConnectionScheme::setParts(std::vector<SchemePart> parts) {
    parts_ = std::move(parts);
    grey_ = false;
    request();
    update();
}

void ConnectionScheme::setInvalid() {
    grey_ = !parts_.empty();
    update();
}

void ConnectionScheme::clear() {
    parts_.clear();
    grey_ = false;
    ++generation_;
    update();
}

bool ConnectionScheme::ready() const {
    for (const auto& p : parts_)
        if (p.role != "pack" && !cachedPartModel(p.package, p.row)) return false;
    return true;
}

void ConnectionScheme::request() {
    ++generation_;
    std::vector<std::pair<ModelKey, std::function<api::PartPicture()>>> jobs;
    for (const auto& p : parts_) {
        if (p.role == "pack") continue;
        const ModelKey key{p.package, p.row};
        if (models().count(key) || building().count(key)) continue;
        auto job = api_library::partsOf(s_).libraryPartPictureJob(p.package, p.row);
        if (!job) {
            models()[key] = std::make_shared<api::PartPicture>(api::PartPicture{{}, {}, job.error().code});
            continue;
        }
        building().insert(key);
        jobs.push_back({key, std::move(*job)});
    }
    if (jobs.empty()) {
        if (ready()) emit schemeReady();
        return;
    }
    QPointer<ConnectionScheme> self(this);
    runPictureJob([self, jobs = std::move(jobs)] {
        for (const auto& [key, f] : jobs) {
            auto m = std::make_shared<const api::PartPicture>(f());
            QMetaObject::invokeMethod(qApp, [self, key, m] {
                models()[key] = m;
                building().erase(key);
                if (!self) return;
                self->update();
                if (self->ready()) emit self->schemeReady();
            });
        }
    });
}

std::vector<ConnectionScheme::Laid> ConnectionScheme::layout() const {
    std::vector<Laid> out;
    if (parts_.empty() || !ready()) return out;
    struct Size {
        double w = 0, up = 0, down = 0;
    };
    std::vector<Size> sizes;
    const auto fastener = cachedPartModel(parts_.front().package, parts_.front().row);
    const Box fb = boxOf(*fastener);
    sizes.push_back({fb.x1 - fb.x0, std::max(std::abs(fb.z0), std::abs(fb.z1)), std::max(std::abs(fb.z0), std::abs(fb.z1))});
    double highest = 0;
    for (const auto& p : parts_) {
        if (p.role == "pack") {
            sizes.push_back({});
            continue;
        }
        const Box b = boxOf(*cachedPartModel(p.package, p.row));
        sizes.push_back({b.y1 - b.y0, std::max(0.0, b.x1), std::max(0.0, -b.x0)});
        highest = std::max(highest, b.x1 - b.x0);
    }
    for (size_t i = 0; i < parts_.size(); ++i)
        if (parts_[i].role == "pack") {
            const double t = parts_[i].depth > 0 ? parts_[i].depth : std::max(1.0, -fb.y0 / 2);
            sizes[i + 1] = {t, highest * PACK_HEIGHT / 2, highest * PACK_HEIGHT / 2};
        }
    double sumW = 0, up = 0, down = 0;
    for (const auto& s : sizes) sumW += s.w, up = std::max(up, s.up), down = std::max(down, s.down);
    const double availW = width() - 2 * SCHEME_MARGIN_PX - SCHEME_GAP_PX * double(sizes.size() - 1);
    const double availH = height() - 2 * SCHEME_MARGIN_PX;
    if (sumW <= 0 || up + down <= 0 || availW <= 0) return out;
    const double k = std::min(availW / sumW, availH / (up + down));
    const double axisY = SCHEME_MARGIN_PX + (availH - (up + down) * k) / 2 + up * k;
    double x = SCHEME_MARGIN_PX;
    for (size_t i = 0; i < sizes.size(); ++i) {
        Laid l;
        l.part = i == 0 ? -1 : (parts_[i - 1].role == "pack" ? -2 : int(i - 1));
        l.label = i == 0 ? parts_.front().label : parts_[i - 1].label;
        l.rect = QRectF(x, axisY - sizes[i].up * k, sizes[i].w * k, (sizes[i].up + sizes[i].down) * k);
        out.push_back(l);
        x += sizes[i].w * k + SCHEME_GAP_PX;
    }
    return out;
}

std::vector<std::pair<QString, QRectF>> ConnectionScheme::items() const {
    std::vector<std::pair<QString, QRectF>> out;
    for (const auto& l : layout()) out.push_back({l.label, l.rect});
    return out;
}

void ConnectionScheme::paintEvent(QPaintEvent*) {
    const auto laid = layout();
    if (laid.empty()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QColor ink = COLOR_ICON.color;
    if (grey_) ink.setAlpha(102);
    const QColor solid = COLOR_ICON_SOLID.color;
    const double lx = 0.4, ly = 0.7, lz = 1.0, ln = std::sqrt(lx * lx + ly * ly + lz * lz);
    for (const auto& l : laid) {
        if (l.part == -2) {
            p.setPen(QPen(ink, 1));
            p.setBrush(QBrush(ink, Qt::BDiagPattern));
            p.drawRect(l.rect);
            continue;
        }
        const SchemePart& sp = l.part == -1 ? parts_.front() : parts_[size_t(l.part)];
        const auto m = cachedPartModel(sp.package, sp.row);
        const Box b = boxOf(*m);
        if (m->triangles.empty()) {
            p.setPen(QPen(ink, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(l.rect);
            continue;
        }
        const bool top = l.part == -1;
        const double sign = sp.side == "nut" ? 1 : -1;
        const double k = top ? l.rect.width() / std::max(1e-9, b.x1 - b.x0) : l.rect.width() / std::max(1e-9, b.y1 - b.y0);
        const double u0 = top ? b.x0 : (sign > 0 ? b.y0 : -b.y1);
        const double axisY = top ? l.rect.top() + std::max(std::abs(b.z0), std::abs(b.z1)) * k : l.rect.top() + std::max(0.0, b.x1) * k;
        struct Tri {
            double depth;
            QPolygonF poly;
            double shade;
        };
        std::vector<Tri> tris;
        tris.reserve(m->triangles.size());
        for (const auto& t : m->triangles) {
            Tri tr;
            QPolygonF poly;
            double depth = 0;
            for (int v = 0; v < 3; ++v) {
                const double x = t[size_t(v) * 3], y = t[size_t(v) * 3 + 1], z = t[size_t(v) * 3 + 2];
                const double u = top ? x : sign * y, w = top ? z : x;
                poly << QPointF(l.rect.left() + (u - u0) * k, axisY - w * k);
                depth += top ? y : z;
            }
            const double ax = t[3] - t[0], ay = t[4] - t[1], az = t[5] - t[2], bx = t[6] - t[0], by = t[7] - t[1], bz = t[8] - t[2];
            double nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
            const double nn = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (nn <= 0) continue;
            nx /= nn, ny /= nn, nz /= nn;
            tr.depth = depth / 3;
            tr.poly = poly;
            tr.shade = 0.6 + 0.55 * std::abs((top ? nx * lx + nz * ly + ny * lz : sign * ny * lx + nx * ly + nz * lz) / ln);
            tris.push_back(std::move(tr));
        }
        std::sort(tris.begin(), tris.end(), [](const Tri& x, const Tri& y) { return x.depth < y.depth; });
        for (const auto& tr : tris) {
            QColor c = grey_ ? ink
                             : QColor::fromRgbF(std::min(1.0, solid.redF() * tr.shade), std::min(1.0, solid.greenF() * tr.shade),
                                                std::min(1.0, solid.blueF() * tr.shade));
            p.setBrush(c);
            p.setPen(QPen(c, 0.6));
            p.drawPolygon(tr.poly);
        }
    }
}

bool ConnectionScheme::event(QEvent* e) {
    if (e->type() == QEvent::ToolTip) {
        auto* he = static_cast<QHelpEvent*>(e);
        for (const auto& l : layout())
            if (l.rect.adjusted(-SCHEME_GAP_PX / 2, -SCHEME_MARGIN_PX, SCHEME_GAP_PX / 2, SCHEME_MARGIN_PX).contains(he->pos())) {
                QToolTip::showText(he->globalPos(), l.label, this);
                return true;
            }
        QToolTip::hideText();
        e->ignore();
        return true;
    }
    return QWidget::event(e);
}

}
