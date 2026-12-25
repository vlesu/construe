// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "rec/rec_internal.h"

#include "base_geom/spline.h"
#include "base_util/files.h"
#include "base_util/strings.h"
#include "font/font.h"

#include <Eigen/Cholesky>

#include <algorithm>
#include <cctype>
#include <complex>
#include <functional>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <limits>
#include <optional>

namespace construe::rec::detail {

namespace {

using C2 = kernel::Curve2::Kind;
using Cplx = std::complex<double>;

struct Loop {
    std::vector<Point2> pts;
    Point2 centroid = Point2::Zero();
    double area = 0;
    double length = 0;
    double inertia = 0;
};

void finish(Loop& l) {
    double a = 0, cx = 0, cy = 0;
    const size_t n = l.pts.size();
    for (size_t i = 0; i < n; ++i) {
        const Point2& p = l.pts[i];
        const Point2& q = l.pts[(i + 1) % n];
        const double c = p.x() * q.y() - q.x() * p.y();
        a += c;
        cx += (p.x() + q.x()) * c;
        cy += (p.y() + q.y()) * c;
    }
    a /= 2;
    if (std::abs(a) > 1e-300) l.centroid = Point2(cx / (6 * a), cy / (6 * a));
    l.area = std::abs(a);
    l.length = 0;
    double j = 0;
    for (size_t i = 0; i < n; ++i) {
        const double len = (l.pts[(i + 1) % n] - l.pts[i]).norm();
        l.length += len;
        j += (l.pts[i] - l.centroid).squaredNorm() * len;
    }
    l.inertia = l.length > 0 ? j / l.length : 0;
}

void arcSamples(const Point2& c, const Point2& a, const Point2& b, double step, bool full, std::vector<Point2>& out) {
    const double r = (a - c).norm();
    const double t0 = std::atan2(a.y() - c.y(), a.x() - c.x());
    double t1 = std::atan2(b.y() - c.y(), b.x() - c.x());
    if (full) t1 = t0 + 2 * PI;
    while (t1 <= t0) t1 += 2 * PI;
    const int n = std::max(4, int(std::ceil(r * (t1 - t0) / std::max(step, 1e-9))));
    for (int i = 0; i <= n; ++i) {
        const double t = t0 + (t1 - t0) * i / n;
        out.push_back(c + r * Point2(std::cos(t), std::sin(t)));
    }
}
void lineSamples(const Point2& a, const Point2& b, double step, std::vector<Point2>& out) {
    const int n = std::max(1, int(std::ceil((b - a).norm() / std::max(step, 1e-9))));
    for (int i = 0; i <= n; ++i) out.push_back(a + (b - a) * (double(i) / n));
}

void splineSamples(const spline::Curve& c, double step, std::vector<Point2>& out) {
    const spline::Flat f = spline::expand(c);
    const std::vector<double> ts = spline::flattenParams(f, std::max(step, 1e-9) / 10);
    out.push_back(spline::eval(f, ts.front()));
    for (size_t i = 1; i < ts.size(); ++i) {
        const Point2 a = spline::eval(f, ts[i - 1]), b = spline::eval(f, ts[i]);
        const int n = std::max(1, int(std::ceil((b - a).norm() / std::max(step, 1e-9))));
        for (int j = 1; j <= n; ++j) out.push_back(spline::eval(f, ts[i - 1] + (ts[i] - ts[i - 1]) * j / n));
    }
}

struct Piece {
    std::vector<Point2> pts;
};

bool chain(std::vector<Piece> pieces, double tol, std::vector<Loop>& loops) {
    const double cell = tol > 0 ? tol : 1e-12;
    auto key = [&](const Point2& p) { return std::pair<long long, long long>(std::llround(std::floor(p.x() / cell)), std::llround(std::floor(p.y() / cell))); };
    std::map<std::pair<long long, long long>, std::vector<size_t>> grid;
    for (size_t j = 0; j < pieces.size(); ++j) {
        if (pieces[j].pts.empty()) continue;
        grid[key(pieces[j].pts.front())].push_back(j);
        if (key(pieces[j].pts.back()) != key(pieces[j].pts.front())) grid[key(pieces[j].pts.back())].push_back(j);
    }
    std::vector<bool> used(pieces.size(), false);
    auto next = [&](const Point2& q, bool& reversed) -> size_t {
        size_t best = SIZE_MAX;
        const auto k = key(q);
        for (long long dx = -1; dx <= 1; ++dx)
            for (long long dy = -1; dy <= 1; ++dy) {
                auto it = grid.find({k.first + dx, k.second + dy});
                if (it == grid.end()) continue;
                for (size_t j : it->second) {
                    if (used[j] || j >= best) continue;
                    const auto& p = pieces[j].pts;
                    if ((p.front() - q).norm() <= tol || (p.back() - q).norm() <= tol) best = j;
                }
            }
        if (best != SIZE_MAX) reversed = !((pieces[best].pts.front() - q).norm() <= tol);
        return best;
    };
    for (size_t i = 0; i < pieces.size(); ++i) {
        if (used[i]) continue;
        used[i] = true;
        Loop l;
        l.pts = pieces[i].pts;
        const Point2 start = l.pts.front();
        for (int guard = 0; guard < int(pieces.size()) + 1; ++guard) {
            if ((l.pts.back() - start).norm() <= tol && l.pts.size() > 2) break;
            bool rev = false;
            const size_t j = next(l.pts.back(), rev);
            if (j == SIZE_MAX) return false;
            const auto& p = pieces[j].pts;
            if (!rev) l.pts.insert(l.pts.end(), p.begin() + 1, p.end());
            else l.pts.insert(l.pts.end(), p.rbegin() + 1, p.rend());
            used[j] = true;
        }
        if ((l.pts.back() - start).norm() > tol) return false;
        l.pts.pop_back();
        finish(l);
        loops.push_back(std::move(l));
    }
    return true;
}

std::vector<Loop> planLoops(const std::vector<kernel::Curve2>& curves, double step, double tol) {
    std::vector<Piece> pieces;
    std::vector<Loop> loops;
    for (const auto& c : curves) {
        Piece p;
        if (c.kind == C2::Line) lineSamples(c.p1, c.p2, step, p.pts);
        else if (c.kind == C2::Arc) arcSamples(c.center, c.start, c.end, step, false, p.pts);
        else if (c.kind == C2::Spline) splineSamples(c.spline, step, p.pts);
        else if (c.kind == C2::Circle) {
            Loop l;
            arcSamples(c.center, c.center + Point2(c.radius, 0), c.center + Point2(c.radius, 0), step, true, l.pts);
            l.pts.pop_back();
            finish(l);
            loops.push_back(std::move(l));
            continue;
        } else {
            continue;
        }
        pieces.push_back(std::move(p));
    }
    if (!chain(std::move(pieces), tol, loops)) return {};
    return loops;
}

std::vector<Loop> fontLoops(const font::Layout& lay, double step) {
    std::vector<Loop> out;
    for (const auto& contour : lay.contours) {
        std::vector<Piece> pieces;
        for (const auto& c : contour) {
            Piece p;
            if (c.kind == font::Curve2::Kind::Line) lineSamples(c.a, c.b, step, p.pts);
            else arcSamples(c.center, c.a, c.b, step, false, p.pts);
            pieces.push_back(std::move(p));
        }
        std::vector<Loop> ls;
        if (!chain(std::move(pieces), 1e-7, ls)) continue;
        for (auto& l : ls)
            if (l.area > 0) out.push_back(std::move(l));
    }
    return out;
}

double directed(const std::vector<Point2>& a, const std::vector<Point2>& b) {
    double worst = 0;
    const size_t n = b.size();
    for (const auto& p : a) {
        double best = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < n; ++i) {
            const Point2& q0 = b[i];
            const Point2& q1 = b[(i + 1) % n];
            const Vec2 d = q1 - q0;
            const double l2 = d.squaredNorm();
            const double t = l2 > 0 ? std::clamp((p - q0).dot(d) / l2, 0.0, 1.0) : 0.0;
            best = std::min(best, (p - (q0 + t * d)).squaredNorm());
        }
        worst = std::max(worst, best);
    }
    return std::sqrt(worst);
}

struct Glyph {
    std::string utf8;
    std::vector<Point2> centroids;
    std::vector<double> areas, lengths, inertias;
    double advance = 0;
};

std::vector<uint32_t> candidateCodepoints() {
    std::vector<uint32_t> out;
    for (uint32_t c = '0'; c <= '9'; ++c) out.push_back(c);
    for (uint32_t c = 0x410; c <= 0x42F; ++c) out.push_back(c);
    out.push_back(0x401);
    for (uint32_t c = 0x430; c <= 0x44F; ++c) out.push_back(c);
    out.push_back(0x451);
    for (uint32_t c = 'A'; c <= 'Z'; ++c) out.push_back(c);
    for (uint32_t c = 'a'; c <= 'z'; ++c) out.push_back(c);
    for (uint32_t c = 0x21; c <= 0x7E; ++c)
        if (!std::isalnum(int(c))) out.push_back(c);
    for (uint32_t c : {0x2116u, 0xB0u, 0xD8u, 0xB1u}) out.push_back(c);
    return out;
}
bool isLatinLetter(uint32_t c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }
bool isCyrillicLetter(uint32_t c) { return (c >= 0x400 && c <= 0x4FF); }

struct FontGlyphs {
    std::string name;
    font::FontPtr font;
    std::vector<Glyph> glyphs;
    std::vector<uint32_t> cps;
    double space = -1;
    double cap = 1;
    std::vector<std::vector<size_t>> twins;
};

std::optional<FontGlyphs> fontGlyphs(const std::string& name) {
    auto f = font::loadFont(name);
    if (!f) return std::nullopt;
    FontGlyphs fg;
    fg.name = name;
    fg.font = *f;
    const double cap = font::capHeight(**f);
    if (!(cap > 0)) return std::nullopt;
    fg.cap = cap;
    if (auto sp = font::advanceWidth(**f, ' ')) fg.space = *sp / cap;
    for (uint32_t cp : candidateCodepoints()) {
        const auto adv = font::advanceWidth(**f, cp);
        if (!adv) continue;
        const auto lay = font::layoutText(**f, utf8Of(cp), 1.0, Point2::Zero(), 0);
        if (lay.contours.empty()) continue;
        Glyph g;
        g.utf8 = utf8Of(cp);
        g.advance = *adv / cap;
        for (const auto& l : fontLoops(lay, 0.02)) {
            g.centroids.push_back(l.centroid);
            g.areas.push_back(l.area);
            g.lengths.push_back(l.length);
            g.inertias.push_back(l.inertia);
        }
        if (g.centroids.empty()) continue;
        fg.glyphs.push_back(std::move(g));
        fg.cps.push_back(cp);
    }
    fg.twins.assign(fg.glyphs.size(), {});
    for (size_t i = 0; i < fg.glyphs.size(); ++i)
        for (size_t j = 0; j < fg.glyphs.size(); ++j) {
            const Glyph &a = fg.glyphs[i], &b = fg.glyphs[j];
            if (i == j || a.centroids.size() != b.centroids.size() || std::abs(a.advance - b.advance) > 1e-9) continue;
            bool same = true;
            for (size_t k = 0; k < a.centroids.size() && same; ++k)
                same = (a.centroids[k] - b.centroids[k]).norm() <= 1e-9 && std::abs(a.areas[k] - b.areas[k]) <= 1e-9;
            if (same) fg.twins[i].push_back(j);
        }
    return fg;
}

std::string lowerAscii(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> candidateFonts() {
    std::vector<std::string> names = font::availableFonts();
    std::set<std::string> seen;
    for (const auto& n : names) seen.insert(lowerAscii(n));
    std::vector<std::string> extra;
    for (const auto& dir : font::fontDirectories()) {
        std::error_code ec;
        for (const auto& e : std::filesystem::directory_iterator(u8path(dir), ec)) {
            if (!e.is_regular_file(ec)) continue;
            const std::string name = u8str(e.path().filename());
            const std::string low = lowerAscii(name);
            if (low.size() < 4 || (low.substr(low.size() - 4) != ".ttf" && low.substr(low.size() - 4) != ".otf")) continue;
            if (font::isExcludedFont(name) || !seen.insert(low).second) continue;
            extra.push_back(name);
        }
    }
    std::sort(extra.begin(), extra.end());
    names.insert(names.end(), extra.begin(), extra.end());
    return names;
}

const std::vector<FontGlyphs>& productFonts() {
    static std::mutex m;
    static std::map<std::string, std::optional<FontGlyphs>> byName;
    static std::map<std::vector<std::string>, std::vector<FontGlyphs>> byList;
    const auto names = candidateFonts();
    std::lock_guard lock(m);
    if (auto it = byList.find(names); it != byList.end()) return it->second;
    std::vector<FontGlyphs> out;
    for (const auto& n : names) {
        auto it = byName.find(n);
        if (it == byName.end()) it = byName.emplace(n, fontGlyphs(n)).first;
        if (it->second) out.push_back(*it->second);
    }
    return byList.emplace(names, std::move(out)).first->second;
}

struct Sim {
    Cplx a{1, 0}, t{0, 0};
    Point2 apply(const Point2& p) const {
        const Cplx z = a * Cplx(p.x(), p.y()) + t;
        return Point2(z.real(), z.imag());
    }
};
Sim procrustes(const std::vector<std::pair<Point2, Point2>>& pairs) {
    Cplx mu(0, 0), mo(0, 0);
    for (const auto& [u, o] : pairs) mu += Cplx(u.x(), u.y()), mo += Cplx(o.x(), o.y());
    mu /= double(pairs.size()), mo /= double(pairs.size());
    Cplx num(0, 0);
    double den = 0;
    for (const auto& [u, o] : pairs) {
        const Cplx du = Cplx(u.x(), u.y()) - mu, dw = Cplx(o.x(), o.y()) - mo;
        num += dw * std::conj(du);
        den += std::norm(du);
    }
    Sim s;
    if (den > 0) s.a = num / den;
    s.t = mo - s.a * mu;
    return s;
}

struct Candidate {
    std::string text;
    Sim sim;
};

std::optional<Candidate> readText(const FontGlyphs& fg, const std::vector<Loop>& loops, Sim sim, bool kern = false) {
    std::vector<uint32_t> prev;
    auto kernOf = [&](const std::vector<uint32_t>& right) {
        if (!kern) return 0.0;
        for (uint32_t l : prev)
            for (uint32_t r : right)
                if (const double x = font::kerning(*fg.font, l, r) / fg.cap; x != 0) return x;
        return 0.0;
    };
    auto withTwins = [&](size_t gi) {
        std::vector<uint32_t> cps{fg.cps[gi]};
        for (size_t j : fg.twins[gi]) cps.push_back(fg.cps[j]);
        return cps;
    };
    std::vector<bool> used(loops.size(), false);
    size_t left = loops.size();
    std::vector<std::pair<Point2, Point2>> pairs;
    std::vector<std::vector<size_t>> alternatives;
    double pen = 0;
    int spaces = 0;
    std::string text;
    const double h0 = std::abs(sim.a);
    while (left > 0) {
        const double h = std::abs(sim.a);
        if (!(h > 0) || h > 100 * h0 || h < h0 / 100) return std::nullopt;
        struct Cand {
            size_t gi;
            std::vector<size_t> m;
            double err;
        };
        std::vector<Cand> cands;
        for (size_t gi = 0; gi < fg.glyphs.size(); ++gi) {
            const Glyph& g = fg.glyphs[gi];
            std::vector<size_t> m;
            std::vector<bool> taken = used;
            bool ok = true;
            double err = 0;
            const double off = pen + kernOf(withTwins(gi));
            for (size_t k = 0; k < g.centroids.size() && ok; ++k) {
                const Point2 pred = sim.apply(g.centroids[k] + Point2(off, 0));
                const double area = g.areas[k] * h * h, len = g.lengths[k] * h, in = g.inertias[k] * h * h;
                size_t pick = SIZE_MAX;
                double bd = std::numeric_limits<double>::infinity();
                for (size_t j = 0; j < loops.size(); ++j) {
                    if (taken[j]) continue;
                    const double dd = (loops[j].centroid - pred).norm() / h;
                    const double ea = std::abs(loops[j].area / area - 1), el = std::abs(loops[j].length / len - 1),
                                 ei = std::abs(loops[j].inertia / in - 1);
                    if (dd > TEXT_MATCH_REL || ea > TEXT_AREA_REL || el > TEXT_AREA_REL || ei > TEXT_AREA_REL) continue;
                    const double e = dd + ea + el + ei;
                    if (e < bd) bd = e, pick = j;
                }
                if (pick == SIZE_MAX) ok = false;
                else taken[pick] = true, m.push_back(pick), err += bd;
            }
            if (ok) cands.push_back({gi, m, err / double(g.centroids.size())});
        }
        std::optional<Cand> chosen;
        while (!cands.empty() && !chosen) {
            double minErr = std::numeric_limits<double>::infinity();
            for (const auto& c : cands) minErr = std::min(minErr, c.err);
            size_t pickIdx = SIZE_MAX;
            for (size_t i = 0; i < cands.size(); ++i) {
                if (cands[i].err > minErr + TEXT_ERR_TIE) continue;
                if (pickIdx == SIZE_MAX || cands[i].m.size() > cands[pickIdx].m.size() ||
                    (cands[i].m.size() == cands[pickIdx].m.size() && cands[i].err < cands[pickIdx].err - 1e-9))
                    pickIdx = i;
            }
            const Cand c = cands[pickIdx];
            cands.erase(cands.begin() + long(pickIdx));
            std::vector<std::pair<Point2, Point2>> trial = pairs;
            const Glyph& g = fg.glyphs[c.gi];
            const double off = pen + kernOf(withTwins(c.gi));
            for (size_t k = 0; k < g.centroids.size(); ++k) trial.push_back({g.centroids[k] + Point2(off, 0), loops[c.m[k]].centroid});
            const Sim ts = trial.size() >= 2 ? procrustes(trial) : sim;
            bool behind = false;
            for (size_t j = 0; j < loops.size() && !behind; ++j) {
                if (used[j] || std::find(c.m.begin(), c.m.end(), j) != c.m.end()) continue;
                const Cplx z = (Cplx(loops[j].centroid.x(), loops[j].centroid.y()) - ts.t) / ts.a;
                behind = z.real() < off;
            }
            if (behind) continue;
            chosen = c;
            pairs = trial;
            sim = ts;
            std::vector<size_t> alt = {c.gi};
            for (const auto& o : cands)
                if (o.m == c.m && std::abs(o.err - c.err) <= 1e-9) alt.push_back(o.gi);
            alternatives.push_back(alt);
        }
        if (!chosen) {
            if (fg.space <= 0 || ++spaces > TEXT_MAX_SPACES) return std::nullopt;
            pen += fg.space + kernOf({' '});
            prev = {' '};
            text += ' ';
            continue;
        }
        spaces = 0;
        const Glyph& g = fg.glyphs[chosen->gi];
        for (size_t j : chosen->m) used[j] = true, --left;
        text += g.utf8;
        pen += kernOf(withTwins(chosen->gi)) + g.advance;
        prev = withTwins(chosen->gi);
    }
    bool onlyLatin = false, onlyCyr = false;
    for (const auto& alt : alternatives) {
        bool lat = false, cyr = false;
        for (size_t gi : alt) lat = lat || isLatinLetter(fg.cps[gi]), cyr = cyr || isCyrillicLetter(fg.cps[gi]);
        onlyLatin = onlyLatin || (lat && !cyr);
        onlyCyr = onlyCyr || (cyr && !lat);
    }
    if (onlyLatin && !onlyCyr) {
        std::string t;
        size_t ai = 0;
        for (size_t i = 0; i < text.size();) {
            if (text[i] == ' ') {
                t += ' ';
                ++i;
                continue;
            }
            const auto& alt = alternatives[ai++];
            size_t pick = alt[0];
            for (size_t gi : alt)
                if (isLatinLetter(fg.cps[gi])) {
                    pick = gi;
                    break;
                }
            t += fg.glyphs[pick].utf8;
            i += fg.glyphs[alt[0]].utf8.size();
        }
        text = t;
    }
    return Candidate{text, sim};
}

}

static std::optional<Op::Text> fitLine(const std::vector<kernel::Curve2>& curves) {
    if (curves.empty()) return std::nullopt;
    Eigen::AlignedBox2d box;
    for (const auto& c : curves) {
        for (const Point2& p : {c.p1, c.p2, c.start, c.end}) box.extend(p);
        for (const Point2& p : c.spline.poles) box.extend(p);
    }
    const double diag = box.diagonal().norm();
    if (!(diag > 0)) return std::nullopt;
    const std::vector<Loop> loops = planLoops(curves, diag / 400, REC_LIN_TOL * 100);
    if (int(loops.size()) < TEXT_MIN_LOOPS) return std::nullopt;
    Point2 mean = Point2::Zero();
    size_t np = 0;
    for (const auto& l : loops)
        for (const auto& p : l.pts) mean += p, ++np;
    mean /= double(np);
    double sxx = 0, syy = 0, sxy = 0;
    for (const auto& l : loops)
        for (const auto& p : l.pts) {
            const Point2 d = p - mean;
            sxx += d.x() * d.x(), syy += d.y() * d.y(), sxy += d.x() * d.y();
        }
    const double theta = 0.5 * std::atan2(2 * sxy, sxx - syy);
    auto deviation = [&](const FontGlyphs& fg, const std::string& text, double h, const Point2& anchor, double ang,
                         double tol, bool kern) -> std::optional<double> {
        font::LayoutOptions lo;
        lo.kerning = kern;
        const auto lay = font::layoutText(*fg.font, text, h, anchor, ang, {}, {}, lo);
        const auto rendered = fontLoops(lay, h / 100);
        if (rendered.size() != loops.size()) return std::nullopt;
        std::vector<Loop> dense = planLoops(curves, h / 100, REC_LIN_TOL * 100);
        double dev = 0;
        std::vector<bool> taken(dense.size(), false);
        for (const auto& r : rendered) {
            size_t pick = SIZE_MAX;
            double bd = std::numeric_limits<double>::infinity();
            for (size_t j = 0; j < dense.size(); ++j)
                if (!taken[j] && (dense[j].centroid - r.centroid).norm() < bd) bd = (dense[j].centroid - r.centroid).norm(), pick = j;
            if (pick == SIZE_MAX) return std::nullopt;
            taken[pick] = true;
            dev = std::max({dev, directed(r.pts, dense[pick].pts), directed(dense[pick].pts, r.pts)});
            if (dev > tol) return std::nullopt;
        }
        return dev;
    };
    struct Best {
        Op::Text t;
        double dev = std::numeric_limits<double>::infinity();
    };
    std::optional<Best> best;
    for (const bool kern : {false, true})
    for (const FontGlyphs& fg : productFonts()) {
        if (best) break;
        for (double th : {theta, theta + PI}) {
            const Cplx rot = std::polar(1.0, th);
            size_t first = 0;
            double minX = std::numeric_limits<double>::infinity();
            for (size_t j = 0; j < loops.size(); ++j) {
                const double x = (std::conj(rot) * Cplx(loops[j].centroid.x(), loops[j].centroid.y())).real();
                if (x < minX) minX = x, first = j;
            }
            std::optional<Candidate> found;
            for (const Glyph& g : fg.glyphs) {
                for (size_t k = 0; k < g.centroids.size() && !found; ++k) {
                    const Loop& o = loops[first];
                    const double s = std::sqrt(o.area / g.areas[k]);
                    if (std::abs((o.length * o.length / o.area) / (g.lengths[k] * g.lengths[k] / g.areas[k]) - 1) > TEXT_AREA_REL) continue;
                    if (std::abs((o.inertia / o.area) / (g.inertias[k] / g.areas[k]) - 1) > TEXT_AREA_REL) continue;
                    Sim sim;
                    sim.a = s * rot;
                    const Cplx gc(g.centroids[k].x(), g.centroids[k].y());
                    sim.t = Cplx(loops[first].centroid.x(), loops[first].centroid.y()) - sim.a * gc;
                    auto c = readText(fg, loops, sim, kern);
                    if (!c) continue;
                    const double h = std::abs(c->sim.a);
                    const double ang = std::arg(c->sim.a);
                    const Point2 anchor(c->sim.t.real(), c->sim.t.imag());
                    const double tol = std::max(TEXT_FIT_TOL_REL * h, TEXT_FIT_TOL_MIN);
                    auto dev = deviation(fg, c->text, h, anchor, ang, tol, kern);
                    if (!dev) continue;
                    found = c;
                    if (!best || *dev < best->dev) {
                        Best b;
                        b.t.text = c->text;
                        b.t.font = fg.name;
                        b.t.height = h;
                        b.t.anchor = anchor;
                        b.t.angle = ang;
                        b.t.kerning = kern;
                        b.dev = *dev;
                        best = b;
                    }
                }
                if (found) break;
            }
            if (found) break;
        }
        if (best) break;
    }
    if (!best) return std::nullopt;
    Op::Text t = best->t;
    const FontGlyphs* fg = nullptr;
    for (const auto& f : productFonts())
        if (f.name == t.font) fg = &f;
    const double tol = std::max(TEXT_FIT_TOL_REL * t.height, TEXT_FIT_TOL_MIN);
    const double snap = tol * TEXT_SNAP_REL;
    Op::Text r = t;
    r.height = roundValue(t.height, snap);
    r.anchor = Point2(roundValue(t.anchor.x(), snap), roundValue(t.anchor.y(), snap));
    const double extent = std::max(t.height, (box.max() - box.min()).norm());
    r.angle = roundValue(t.angle * 180 / PI, snap / extent * 180 / PI) * PI / 180;
    if (fg && deviation(*fg, r.text, r.height, r.anchor, r.angle, tol, t.kerning)) return r;
    r.anchor = t.anchor, r.angle = t.angle;
    if (fg && deviation(*fg, r.text, r.height, r.anchor, r.angle, tol, t.kerning)) return r;
    return t;
}

namespace {

std::optional<double> layoutDeviation(const std::vector<kernel::Curve2>& curves, const FontGlyphs& fg, const std::string& text, double h,
                                      const Point2& anchor, double ang, double tol, bool kern = false) {
    font::LayoutOptions lo;
    lo.kerning = kern;
    const auto lay = font::layoutText(*fg.font, text, h, anchor, ang, {}, {}, lo);
    const auto rendered = fontLoops(lay, h / 100);
    std::vector<Loop> dense = planLoops(curves, h / 100, REC_LIN_TOL * 100);
    if (rendered.size() != dense.size()) return std::nullopt;
    double dev = 0;
    std::vector<bool> taken(dense.size(), false);
    for (const auto& r : rendered) {
        size_t pick = SIZE_MAX;
        double bd = std::numeric_limits<double>::infinity();
        for (size_t j = 0; j < dense.size(); ++j)
            if (!taken[j] && (dense[j].centroid - r.centroid).norm() < bd) bd = (dense[j].centroid - r.centroid).norm(), pick = j;
        if (pick == SIZE_MAX) return std::nullopt;
        taken[pick] = true;
        dev = std::max({dev, directed(r.pts, dense[pick].pts), directed(dense[pick].pts, r.pts)});
        if (dev > tol) return std::nullopt;
    }
    return dev;
}

std::vector<std::vector<kernel::Curve2>> splitRows(const std::vector<kernel::Curve2>& curves, double th, size_t k) {
    const size_t n = curves.size();
    std::vector<size_t> parent(n);
    for (size_t i = 0; i < n; ++i) parent[i] = i;
    std::function<size_t(size_t)> find = [&](size_t x) { return parent[x] == x ? x : parent[x] = find(parent[x]); };
    {
        const double tol = REC_LIN_TOL * 100;
        auto key = [&](const Point2& p) { return std::pair<long long, long long>(std::llround(std::floor(p.x() / tol)), std::llround(std::floor(p.y() / tol))); };
        std::map<std::pair<long long, long long>, std::vector<std::pair<size_t, Point2>>> grid;
        for (size_t i = 0; i < n; ++i)
            for (const auto& p : curveEnds(curves[i])) grid[key(p)].push_back({i, p});
        for (const auto& [cellKey, ends] : grid)
            for (const auto& [i, p] : ends)
                for (long long dx = -1; dx <= 1; ++dx)
                    for (long long dy = -1; dy <= 1; ++dy) {
                        auto it = grid.find({cellKey.first + dx, cellKey.second + dy});
                        if (it == grid.end()) continue;
                        for (const auto& [j, q] : it->second)
                            if (j != i && (p - q).norm() <= tol) parent[find(i)] = find(j);
                    }
    }
    const Point2 up(-std::sin(th), std::cos(th));
    struct Comp {
        std::vector<size_t> curves;
        double lo = std::numeric_limits<double>::infinity(), hi = -std::numeric_limits<double>::infinity();
        double mid() const { return (lo + hi) / 2; }
    };
    std::map<size_t, Comp> comps;
    for (size_t i = 0; i < n; ++i) {
        Comp& c = comps[find(i)];
        c.curves.push_back(i);
        const auto& k = curves[i];
        std::vector<Point2> pts = curveEnds(k);
        if (k.kind == kernel::Curve2::Kind::Circle || k.kind == kernel::Curve2::Kind::Arc)
            pts.push_back(k.center + k.radius * up), pts.push_back(k.center - k.radius * up);
        for (const auto& q : k.spline.poles) pts.push_back(q);
        for (const auto& q : pts) c.lo = std::min(c.lo, q.dot(up)), c.hi = std::max(c.hi, q.dot(up));
    }
    std::vector<Comp> cs;
    double extent = 0;
    for (auto& [r, c] : comps) cs.push_back(c), extent = std::max(extent, c.hi - c.lo);
    std::vector<std::vector<kernel::Curve2>> rows;
    std::sort(cs.begin(), cs.end(), [](const Comp& a, const Comp& b) { return a.mid() > b.mid(); });
    if (k >= 2) {
        const size_t m = cs.size();
        if (k > m) return {};
        std::vector<double> s1(m + 1, 0), s2(m + 1, 0);
        for (size_t i = 0; i < m; ++i) s1[i + 1] = s1[i] + cs[i].mid(), s2[i + 1] = s2[i] + cs[i].mid() * cs[i].mid();
        auto sse = [&](size_t a, size_t b) {
            const double sum = s1[b] - s1[a];
            return std::max(0.0, s2[b] - s2[a] - sum * sum / double(b - a));
        };
        const double inf = std::numeric_limits<double>::infinity();
        std::vector<std::vector<double>> cost(k + 1, std::vector<double>(m + 1, inf));
        std::vector<std::vector<size_t>> from(k + 1, std::vector<size_t>(m + 1, 0));
        cost[0][0] = 0;
        for (size_t j = 1; j <= k; ++j)
            for (size_t i = j; i <= m; ++i)
                for (size_t a = j - 1; a < i; ++a)
                    if (cost[j - 1][a] + sse(a, i) < cost[j][i]) cost[j][i] = cost[j - 1][a] + sse(a, i), from[j][i] = a;
        std::vector<size_t> cuts(k + 1, m);
        for (size_t j = k; j >= 1; --j) cuts[j - 1] = from[j][cuts[j]];
        for (size_t j = 0; j < k; ++j) {
            rows.emplace_back();
            for (size_t i = cuts[j]; i < cuts[j + 1]; ++i)
                for (size_t q : cs[i].curves) rows.back().push_back(curves[q]);
        }
        return rows;
    }
    for (size_t i = 0; i < cs.size(); ++i) {
        if (i == 0 || cs[i - 1].mid() - cs[i].mid() > TEXT_ROW_GAP_REL * extent) rows.emplace_back();
        for (size_t q : cs[i].curves) rows.back().push_back(curves[q]);
    }
    return rows;
}

}

namespace {

std::vector<double> rowDirections(const std::vector<kernel::Curve2>& curves, double& extentAll) {
    Eigen::AlignedBox2d box;
    Point2 mean = Point2::Zero();
    std::vector<Point2> pts;
    for (const auto& c : curves)
        for (const auto& p : curveEnds(c)) pts.push_back(p);
    if (pts.size() < 2) return {};
    for (const auto& p : pts) mean += p, box.extend(p);
    mean /= double(pts.size());
    extentAll = box.diagonal().norm();
    double sxx = 0, syy = 0, sxy = 0;
    for (const auto& p : pts) {
        const Point2 d = p - mean;
        sxx += d.x() * d.x(), syy += d.y() * d.y(), sxy += d.x() * d.y();
    }
    const double theta = 0.5 * std::atan2(2 * sxy, sxx - syy);
    double longest = 0, along = theta;
    for (const auto& c : curves)
        if (c.kind == kernel::Curve2::Kind::Line && (c.p2 - c.p1).norm() > longest)
            longest = (c.p2 - c.p1).norm(), along = std::atan2(c.p2.y() - c.p1.y(), c.p2.x() - c.p1.x());
    std::vector<double> dirs;
    for (double th : {theta, theta + PI / 2, along, along + PI / 2}) {
        bool seen = false;
        for (double d : dirs) seen = seen || std::abs(std::remainder(th - d, PI)) < 1e-3;
        if (!seen) dirs.push_back(th);
    }
    return dirs;
}

std::vector<Op::Text> readSplit(const std::vector<std::vector<kernel::Curve2>>& rows);

std::vector<Op::Text> readRows(const std::vector<kernel::Curve2>& curves, double th) {
    const auto rows = splitRows(curves, th, 0);
    auto fits = readSplit(rows);
    if (!fits.empty()) return fits;
    for (size_t k = 2; k <= TEXT_ROWS_MAX; ++k) {
        const auto rk = splitRows(curves, th, k);
        if (rk.size() != k) break;
        if (curves.size() < k * size_t(TEXT_MIN_LOOPS)) break;
        bool same = rk.size() == rows.size();
        for (size_t i = 0; same && i < rows.size(); ++i) same = rows[i].size() == rk[i].size();
        if (same) continue;
        fits = readSplit(rk);
        if (!fits.empty()) return fits;
    }
    return {};
}

std::vector<Op::Text> readSplit(const std::vector<std::vector<kernel::Curve2>>& rows) {
    if (rows.size() < 2) return {};
    std::vector<Op::Text> fits;
    for (const auto& r : rows) {
        auto t = fitLine(r);
        if (!t) return {};
        const FontGlyphs* fg = nullptr;
        for (const auto& x : productFonts())
            if (x.name == t->font) fg = &x;
        Op::Text f = *t;
        while (fg && fg->space > 0 && !f.text.empty() && f.text.front() == ' ') {
            f.text.erase(0, 1);
            f.anchor += fg->space * f.height * Point2(std::cos(f.angle), std::sin(f.angle));
        }
        if (f.text == t->text || !fg) {
            fits.push_back(*t);
            continue;
        }
        const double tol = std::max(TEXT_FIT_TOL_REL * f.height, TEXT_FIT_TOL_MIN);
        Eigen::AlignedBox2d box;
        for (const auto& c : r)
            for (const auto& p : curveEnds(c)) box.extend(p);
        const double snap = tol * TEXT_SNAP_REL, extent = std::max(f.height, box.diagonal().norm());
        const double rounded = roundValue(f.angle * 180 / PI, snap / extent * 180 / PI) * PI / 180;
        const Point2 roundedAnchor(roundValue(f.anchor.x(), snap), roundValue(f.anchor.y(), snap));
        std::optional<Op::Text> picked;
        for (const Point2& at : {roundedAnchor, f.anchor})
            for (double ang : {rounded, f.angle})
                if (!picked && layoutDeviation(r, *fg, f.text, f.height, at, ang, tol, f.kerning)) {
                    picked = f;
                    picked->anchor = at;
                    picked->angle = ang;
                }
        fits.push_back(picked ? *picked : *t);
    }
    return fits;
}

}

std::vector<Op::Text> fitTextRows(const std::vector<kernel::Curve2>& curves) {
    double extentAll = 0;
    for (double th : rowDirections(curves, extentAll)) {
        auto fits = readRows(curves, th);
        if (fits.empty()) continue;
        const Point2 dir(std::cos(fits[0].angle), std::sin(fits[0].angle)), up(-dir.y(), dir.x());
        std::stable_sort(fits.begin(), fits.end(), [&](const Op::Text& a, const Op::Text& b) { return a.anchor.dot(up) > b.anchor.dot(up); });
        return fits;
    }
    return {};
}

std::optional<Op::Text> fitText(const std::vector<kernel::Curve2>& curves) {
    if (auto t = fitLine(curves)) return t;
    double extentAll = 0;
    for (double th : rowDirections(curves, extentAll)) {
        std::vector<Op::Text> fits = readRows(curves, th);
        if (fits.empty()) continue;
        const Op::Text& f0 = fits[0];
        const double h = f0.height;
        const double tol = std::max(TEXT_FIT_TOL_REL * h, TEXT_FIT_TOL_MIN);
        const Point2 dir(std::cos(f0.angle), std::sin(f0.angle)), up(-dir.y(), dir.x());
        bool ok = true;
        for (const auto& f : fits) {
            ok = ok && f.font == f0.font && f.kerning == f0.kerning && std::abs(f.height - h) <= tol;
            ok = ok && std::abs(std::remainder(f.angle - f0.angle, 2 * PI)) * std::max(h, extentAll) <= tol * 10;
        }
        if (!ok) continue;
        std::vector<size_t> order(fits.size());
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return fits[a].anchor.dot(up) > fits[b].anchor.dot(up); });
        const Op::Text& top = fits[order[0]];
        const double step = font::TEXT_LINE_SPACING * h;
        std::string text = top.text;
        long prevLine = 0;
        for (size_t q = 1; q < order.size() && ok; ++q) {
            const Op::Text& f = fits[order[q]];
            const Point2 d = f.anchor - top.anchor;
            const double lines = -d.dot(up) / step;
            const long k = std::lround(lines);
            ok = k > prevLine && std::abs(lines - double(k)) * step <= tol * 10 && std::abs(d.dot(dir)) <= tol * 10;
            for (long e = prevLine; e < k; ++e) text += '\n';
            text += f.text;
            prevLine = k;
        }
        if (!ok) continue;
        for (const auto& fg : productFonts()) {
            if (fg.name != top.font) continue;
            const double snap = tol * TEXT_SNAP_REL, extent = std::max(h, extentAll);
            const double rounded = roundValue(top.angle * 180 / PI, snap / extent * 180 / PI) * PI / 180;
            const Point2 roundedAnchor(roundValue(top.anchor.x(), snap), roundValue(top.anchor.y(), snap));
            for (const Point2& at : {roundedAnchor, top.anchor})
                for (double ang : {rounded, top.angle})
                    if (layoutDeviation(curves, fg, text, top.height, at, ang, tol, top.kerning)) {
                        Op::Text r = top;
                        r.text = text;
                        r.anchor = at;
                        r.angle = ang;
                        return r;
                    }
        }
    }
    return std::nullopt;
}

bool curvedLettering(const std::vector<kernel::Curve2>& curves) {
    const size_t n = curves.size();
    std::vector<size_t> parent(n);
    for (size_t i = 0; i < n; ++i) parent[i] = i;
    std::function<size_t(size_t)> find = [&](size_t x) { return parent[x] == x ? x : parent[x] = find(parent[x]); };
    {
        const double tol = REC_LIN_TOL * 100;
        auto key = [&](const Point2& p) { return std::pair<long long, long long>(std::llround(std::floor(p.x() / tol)), std::llround(std::floor(p.y() / tol))); };
        std::map<std::pair<long long, long long>, std::vector<std::pair<size_t, Point2>>> grid;
        for (size_t i = 0; i < n; ++i)
            for (const auto& p : curveEnds(curves[i])) grid[key(p)].push_back({i, p});
        for (const auto& [cellKey, ends] : grid)
            for (const auto& [i, p] : ends)
                for (long long dx = -1; dx <= 1; ++dx)
                    for (long long dy = -1; dy <= 1; ++dy) {
                        auto it = grid.find({cellKey.first + dx, cellKey.second + dy});
                        if (it == grid.end()) continue;
                        for (const auto& [j, q] : it->second)
                            if (j != i && (p - q).norm() <= tol) parent[find(i)] = find(j);
                    }
    }
    std::map<size_t, Eigen::AlignedBox2d> boxes;
    for (size_t i = 0; i < n; ++i) {
        auto& b = boxes[find(i)];
        const auto& c = curves[i];
        for (const auto& p : curveEnds(c)) b.extend(p);
        if (c.kind == kernel::Curve2::Kind::Circle) b.extend(c.center - Point2(c.radius, c.radius)), b.extend(c.center + Point2(c.radius, c.radius));
        for (const auto& q : c.spline.poles) b.extend(q);
    }
    std::vector<Point2> centers;
    std::vector<double> sizes;
    for (const auto& [r, b] : boxes) {
        bool inner = false;
        for (const auto& [r2, b2] : boxes) inner = inner || (r2 != r && b2.contains(b) && b2.volume() > b.volume());
        if (inner) continue;
        centers.push_back(b.center());
        sizes.push_back(b.diagonal().norm());
    }
    if (int(centers.size()) < TEXT_MIN_LOOPS + 1) return false;
    std::sort(sizes.begin(), sizes.end());
    const double size = sizes[sizes.size() / 2];
    Point2 mean = Point2::Zero();
    for (const auto& c : centers) mean += c;
    mean /= double(centers.size());
    double sxx = 0, syy = 0, sxy = 0;
    for (const auto& c : centers) {
        const Point2 d = c - mean;
        sxx += d.x() * d.x(), syy += d.y() * d.y(), sxy += d.x() * d.y();
    }
    const double th = 0.5 * std::atan2(2 * sxy, sxx - syy);
    const Point2 nrm(-std::sin(th), std::cos(th));
    double lineDev = 0;
    for (const auto& c : centers) lineDev = std::max(lineDev, std::abs((c - mean).dot(nrm)));
    if (lineDev <= TEXT_CURVED_LINE_REL * size) return false;
    Eigen::Matrix3d A = Eigen::Matrix3d::Zero();
    Eigen::Vector3d rhs = Eigen::Vector3d::Zero();
    for (const auto& c : centers) {
        const Point2 d = c - mean;
        const Eigen::Vector3d row(d.x(), d.y(), 1);
        A += row * row.transpose();
        rhs -= row * d.squaredNorm();
    }
    const Eigen::Vector3d x = A.ldlt().solve(rhs);
    const Point2 o(-x(0) / 2, -x(1) / 2);
    const double R2 = o.squaredNorm() - x(2);
    if (!(R2 > 0)) return false;
    const double R = std::sqrt(R2);
    double circleDev = 0;
    for (const auto& c : centers) circleDev = std::max(circleDev, std::abs((c - mean - o).norm() - R));
    return circleDev <= TEXT_CURVED_CIRCLE_REL * size;
}

}
