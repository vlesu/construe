// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "freeform/internal.h"

#include "base_ids/ids.h"

#include <algorithm>
#include <cmath>
#include <deque>

namespace construe::freeform {

bool IdLess::operator()(const std::string& a, const std::string& b) const {
    if (isNumberedId(a) && isNumberedId(b) && a[0] == b[0]) return compareIds(a, b) < 0;
    return a < b;
}

Edge edgeOf(const std::string& a, const std::string& b) { return IdLess()(a, b) ? Edge{a, b} : Edge{b, a}; }

const std::array<int, 4>& sideCorners(int s) {
    static const std::array<std::array<int, 4>, 6> sides = {{{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}}};
    return sides[size_t(s)];
}

namespace {

Error badCage(const std::string& kind) { return Error("FREEFORM_BAD_CAGE").with("kind", kind); }

std::array<std::string, 4> sortedSide(std::array<std::string, 4> s) {
    std::sort(s.begin(), s.end(), IdLess());
    return s;
}

using SideIndex = std::map<std::array<std::string, 4>, std::vector<std::pair<std::string, int>>>;

SideIndex sideIndex(const Cage& cage) {
    SideIndex idx;
    for (const auto& [cid, c] : cage.cells)
        for (int s = 0; s < 6; ++s) {
            std::array<std::string, 4> q;
            for (int k = 0; k < 4; ++k) q[size_t(k)] = c[size_t(sideCorners(s)[size_t(k)])];
            idx[sortedSide(q)].push_back({cid, s});
        }
    return idx;
}

double tetVolume(const Point3& a, const Point3& b, const Point3& c, const Point3& d) { return (b - a).cross(c - a).dot(d - a) / 6.0; }

}

std::vector<Side> outerSides(const Cage& cage) {
    const SideIndex idx = sideIndex(cage);
    std::vector<Side> out;
    for (const auto& [cid, c] : cage.cells)
        for (int s = 0; s < 6; ++s) {
            std::array<std::string, 4> q;
            for (int k = 0; k < 4; ++k) q[size_t(k)] = c[size_t(sideCorners(s)[size_t(k)])];
            if (idx.at(sortedSide(q)).size() != 1) continue;
            out.push_back({cid + "/" + std::to_string(s), cid, s, q});
        }
    return out;
}

Status validateCage(const Cage& cage) {
    if (cage.cells.empty()) return badCage("empty");
    for (const auto& [cid, c] : cage.cells) {
        std::set<std::string> u(c.begin(), c.end());
        bool ok = u.size() == 8;
        for (const auto& n : c) ok = ok && cage.nodes.count(n);
        if (!ok) return badCage("nodes").with("cell", cid);
    }
    const SideIndex idx = sideIndex(cage);
    for (const auto& [q, cells] : idx)
        if (cells.size() >= 3) return badCage("shared").with("cell", cells[2].first);
    std::map<std::string, std::vector<std::string>, IdLess> adj;
    for (const auto& [q, cells] : idx)
        if (cells.size() == 2) adj[cells[0].first].push_back(cells[1].first), adj[cells[1].first].push_back(cells[0].first);
    std::set<std::string> seen{cage.cells.begin()->first};
    std::deque<std::string> dq{cage.cells.begin()->first};
    while (!dq.empty()) {
        const std::string x = dq.front();
        dq.pop_front();
        for (const auto& y : adj[x])
            if (seen.insert(y).second) dq.push_back(y);
    }
    for (const auto& [cid, c] : cage.cells)
        if (!seen.count(cid)) return badCage("disconnected").with("cell", cid);
    const auto sides = outerSides(cage);
    std::map<Edge, std::vector<size_t>> edgeSides;
    for (size_t i = 0; i < sides.size(); ++i)
        for (int k = 0; k < 4; ++k) edgeSides[edgeOf(sides[i].nodes[size_t(k)], sides[i].nodes[size_t((k + 1) % 4)])].push_back(i);
    for (const auto& [e, ss] : edgeSides)
        if (ss.size() != 2) return badCage("edge").with("nodes", std::vector<std::string>{e.first, e.second});
    std::map<std::string, std::vector<size_t>, IdLess> nodeSides;
    for (size_t i = 0; i < sides.size(); ++i)
        for (const auto& n : sides[i].nodes) nodeSides[n].push_back(i);
    for (const auto& [n, ss] : nodeSides) {
        std::set<size_t> reached{ss.front()};
        std::deque<size_t> q{ss.front()};
        while (!q.empty()) {
            const size_t a = q.front();
            q.pop_front();
            for (int k = 0; k < 4; ++k) {
                const auto& x = sides[a].nodes[size_t(k)];
                const auto& y = sides[a].nodes[size_t((k + 1) % 4)];
                if (x != n && y != n) continue;
                for (size_t b : edgeSides[edgeOf(x, y)])
                    if (reached.insert(b).second) q.push_back(b);
            }
        }
        if (reached.size() != ss.size()) return badCage("vertex").with("node", n);
    }
    if (!sides.empty()) {
        std::set<size_t> reached{0};
        std::deque<size_t> q{0};
        while (!q.empty()) {
            const size_t a = q.front();
            q.pop_front();
            for (int k = 0; k < 4; ++k)
                for (size_t b : edgeSides[edgeOf(sides[a].nodes[size_t(k)], sides[a].nodes[size_t((k + 1) % 4)])])
                    if (reached.insert(b).second) q.push_back(b);
        }
        if (reached.size() != sides.size()) return badCage("cavity");
    }
    return okStatus();
}

Result<Cage> boxCage(const Point3& origin, const Vec3& x, const Vec3& y, double a, double b, double c, int nx, int ny, int nz) {
    if (!(a > 0) || !(b > 0) || !(c > 0)) return Error("API_INVALID_ARGUMENT").with("name", std::string("size"));
    for (int n : {nx, ny, nz})
        if (n < 1 || n > FREEFORM_MAX_DIVISIONS) return Error("API_INVALID_ARGUMENT").with("name", std::string("divisions")).with("actual", double(n));
    if (long(nx) * ny * nz > FREEFORM_MAX_CELLS) return Error("FREEFORM_TOO_MANY_CELLS").with("max", double(FREEFORM_MAX_CELLS));
    const Vec3 z = x.cross(y).normalized();
    Cage cage;
    auto nid = [&](int i, int j, int k) { return "n" + std::to_string(1 + i + (nx + 1) * (j + (ny + 1) * k)); };
    for (int k = 0; k <= nz; ++k)
        for (int j = 0; j <= ny; ++j)
            for (int i = 0; i <= nx; ++i)
                cage.nodes[nid(i, j, k)] = origin + (a * i / nx) * x + (b * j / ny) * y + (c * k / nz) * z;
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i)
                cage.cells["c" + std::to_string(1 + i + nx * (j + ny * k))] = {nid(i, j, k), nid(i + 1, j, k), nid(i + 1, j + 1, k), nid(i, j + 1, k),
                                                                               nid(i, j, k + 1), nid(i + 1, j, k + 1), nid(i + 1, j + 1, k + 1),
                                                                               nid(i, j + 1, k + 1)};
    return cage;
}

Point3 reflect(const Mirror& m, const Point3& p) { return p - 2.0 * (p - m.point).dot(m.normal) * m.normal; }

namespace {

Point3 projectOn(const Mirror& m, const Point3& p) { return p - (p - m.point).dot(m.normal) * m.normal; }

const std::string& image(const Mirror& m, const std::string& n) {
    auto it = m.pairs.find(n);
    return it == m.pairs.end() ? n : it->second;
}

std::map<std::string, std::vector<int>, IdLess> orbitPaths(const std::vector<Mirror>& mirrors, const std::string& node) {
    std::map<std::string, std::vector<int>, IdLess> out{{node, {}}};
    std::deque<std::string> q{node};
    while (!q.empty()) {
        const std::string x = q.front();
        q.pop_front();
        for (size_t i = 0; i < mirrors.size(); ++i) {
            const std::string& y = image(mirrors[i], x);
            if (out.count(y)) continue;
            auto path = out[x];
            path.push_back(int(i));
            out[y] = path;
            q.push_back(y);
        }
    }
    return out;
}

Point3 along(const std::vector<Mirror>& mirrors, const std::vector<int>& path, Point3 p) {
    for (int i : path) p = reflect(mirrors[size_t(i)], p);
    return p;
}

double minEdge(const Cage& cage) {
    double m = std::numeric_limits<double>::infinity();
    for (const auto& s : outerSides(cage))
        for (int k = 0; k < 4; ++k) m = std::min(m, (cage.nodes.at(s.nodes[size_t(k)]) - cage.nodes.at(s.nodes[size_t((k + 1) % 4)])).norm());
    return std::isfinite(m) ? m : 1.0;
}

std::string cellImage(const Cage& cage, const Mirror& m, const std::array<std::string, 8>& c) {
    std::set<std::string> img;
    for (const auto& n : c) img.insert(image(m, n));
    for (const auto& [cid, d] : cage.cells)
        if (std::set<std::string>(d.begin(), d.end()) == img) return cid;
    return {};
}

}

std::vector<std::string> orbit(const std::vector<Mirror>& mirrors, const std::string& node) {
    std::vector<std::string> out;
    for (const auto& [n, p] : orbitPaths(mirrors, node)) out.push_back(n);
    return out;
}

std::vector<int> stabilizer(const std::vector<Mirror>& mirrors, const std::string& node) {
    std::vector<int> out;
    for (size_t i = 0; i < mirrors.size(); ++i)
        if (!mirrors[i].pairs.count(node)) out.push_back(int(i));
    return out;
}

Status checkPlanes(const std::vector<Mirror>& mirrors) {
    if (mirrors.size() > 3) return Error("FREEFORM_SYMMETRY_PLANES").with("index", 3.0);
    for (size_t i = 0; i < mirrors.size(); ++i)
        for (size_t j = 0; j < i; ++j)
            if (std::abs(mirrors[i].normal.dot(mirrors[j].normal)) > std::sin(FREEFORM_PLANE_ANGLE_TOL))
                return Error("FREEFORM_SYMMETRY_PLANES").with("index", double(i));
    return okStatus();
}

Cage symmetrize(const Cage& cage, const std::vector<Mirror>& mirrors) {
    Cage out = cage;
    std::set<std::string> done;
    for (const auto& [n, p] : cage.nodes) {
        if (done.count(n)) continue;
        const auto paths = orbitPaths(mirrors, n);
        Point3 s = p;
        for (int i : stabilizer(mirrors, n)) s = projectOn(mirrors[size_t(i)], s);
        for (const auto& [m, path] : paths) {
            out.nodes[m] = along(mirrors, path, s);
            done.insert(m);
        }
    }
    return out;
}

Result<std::pair<Cage, Mirror>> enableSymmetry(const Cage& cage, const std::vector<Mirror>& others, const Point3& point,
                                               const Vec3& normal) {
    Mirror m;
    m.point = point;
    m.normal = normal.normalized();
    auto all = others;
    all.push_back(m);
    if (auto st = checkPlanes(all); !st) return st.error();
    const double tol = 0.25 * minEdge(cage);
    for (const auto& [n, p] : cage.nodes) {
        if (std::abs((p - m.point).dot(m.normal)) <= tol) continue;
        const Point3 r = reflect(m, p);
        std::string best;
        double bd = tol;
        for (const auto& [k, q] : cage.nodes)
            if (const double d = (q - r).norm(); d <= bd) bd = d, best = k;
        if (best.empty() || std::abs((cage.nodes.at(best) - m.point).dot(m.normal)) <= tol)
            return Error("FREEFORM_NOT_SYMMETRIC").with("node", n);
        m.pairs[n] = best;
    }
    for (const auto& [a, b] : m.pairs)
        if (!m.pairs.count(b) || m.pairs.at(b) != a) return Error("FREEFORM_NOT_SYMMETRIC").with("node", a);
    for (const auto& [cid, c] : cage.cells)
        if (cellImage(cage, m, c).empty()) return Error("FREEFORM_NOT_SYMMETRIC").with("cell", cid);
    all.back() = m;
    return std::pair<Cage, Mirror>{symmetrize(cage, all), m};
}

namespace {

std::map<std::string, std::pair<std::string, Point3>, IdLess> leaders(const std::vector<Mirror>& mirrors,
                                                                      const std::map<std::string, Point3, IdLess>& moves) {
    std::map<std::string, std::pair<std::string, Point3>, IdLess> out;
    for (const auto& [n, p] : moves) {
        const auto paths = orbitPaths(mirrors, n);
        const std::string sample = paths.begin()->first;
        if (!out.count(sample)) out[sample] = {n, p};
    }
    return out;
}

}

Result<Cage> moveNodes(const Cage& cage, const std::vector<Mirror>& mirrors, const std::map<std::string, Point3, IdLess>& moves) {
    for (const auto& [n, p] : moves)
        if (!cage.nodes.count(n)) return Error("API_NOT_FOUND").with("id", n);
    Cage out = cage;
    for (const auto& [sample, mv] : leaders(mirrors, moves)) {
        const auto& [node, target] = mv;
        Point3 p = target;
        const auto stab = stabilizer(mirrors, node);
        for (int i : stab) p = projectOn(mirrors[size_t(i)], p);
        const Point3 old = cage.nodes.at(node);
        for (size_t i = 0; i < mirrors.size(); ++i) {
            if (std::find(stab.begin(), stab.end(), int(i)) != stab.end()) continue;
            const double d0 = (old - mirrors[i].point).dot(mirrors[i].normal), d1 = (p - mirrors[i].point).dot(mirrors[i].normal);
            if (std::abs(d1) <= FREEFORM_SYMMETRY_TOL || (d0 > 0) != (d1 > 0))
                return Error("FREEFORM_SYMMETRY_CROSS").with("node", node).with("plane", double(i));
        }
        const auto paths = orbitPaths(mirrors, node);
        for (const auto& [m, path] : paths) out.nodes[m] = along(mirrors, path, p);
    }
    return out;
}

Cage previewMoves(const Cage& cage, const std::vector<Mirror>& mirrors, const std::map<std::string, Point3, IdLess>& moves) {
    Cage out = cage;
    for (const auto& [sample, mv] : leaders(mirrors, moves)) {
        const auto& [node, target] = mv;
        if (!cage.nodes.count(node)) continue;
        Point3 p = target;
        const auto stab = stabilizer(mirrors, node);
        for (int i : stab) p = projectOn(mirrors[size_t(i)], p);
        const Point3 old = cage.nodes.at(node);
        for (size_t i = 0; i < mirrors.size(); ++i) {
            if (std::find(stab.begin(), stab.end(), int(i)) != stab.end()) continue;
            const double d0 = (old - mirrors[i].point).dot(mirrors[i].normal), d1 = (p - mirrors[i].point).dot(mirrors[i].normal);
            if (std::abs(d1) <= FREEFORM_SYMMETRY_TOL || (d0 > 0) != (d1 > 0))
                p += ((d0 > 0 ? 1.0 : -1.0) * FREEFORM_SYMMETRY_TOL - d1) * mirrors[i].normal;
        }
        for (const auto& [m, path] : orbitPaths(mirrors, node)) out.nodes[m] = along(mirrors, path, p);
    }
    return out;
}

Result<AddCellResult> addCell(const Cage& cage, const std::vector<Mirror>& mirrors, const std::map<std::string, std::string>& faceNames,
                              const std::string& side, double depth, int next) {
    if (!(depth > 0)) return Error("API_INVALID_ARGUMENT").with("name", std::string("depth")).with("actual", depth);
    const auto sides = outerSides(cage);
    auto it = std::find_if(sides.begin(), sides.end(), [&](const Side& s) { return s.key == side; });
    if (it == sides.end()) return Error("API_NOT_FOUND").with("id", side);
    if (int(cage.cells.size()) + int(std::pow(2, mirrors.size())) > FREEFORM_MAX_CELLS)
        return Error("FREEFORM_TOO_MANY_CELLS").with("max", double(FREEFORM_MAX_CELLS));
    AddCellResult r{cage, mirrors, faceNames, {}, next};
    std::vector<std::pair<Side, std::vector<int>>> orbitSides{{*it, {}}};
    {
        std::set<std::array<std::string, 4>> seen{sortedSide(it->nodes)};
        for (size_t k = 0; k < orbitSides.size(); ++k)
            for (size_t i = 0; i < mirrors.size(); ++i) {
                std::array<std::string, 4> img;
                for (int c = 0; c < 4; ++c) img[size_t(c)] = image(mirrors[i], orbitSides[k].first.nodes[size_t(c)]);
                if (!seen.insert(sortedSide(img)).second) continue;
                auto jt = std::find_if(sides.begin(), sides.end(), [&](const Side& s) { return sortedSide(s.nodes) == sortedSide(img); });
                if (jt == sides.end()) return Error("FREEFORM_NOT_SYMMETRIC").with("cell", it->cell);
                auto path = orbitSides[k].second;
                path.push_back(int(i));
                orbitSides.push_back({*jt, path});
            }
    }
    const auto& sn = it->nodes;
    const Point3 &a = cage.nodes.at(sn[0]), &b = cage.nodes.at(sn[1]), &c = cage.nodes.at(sn[2]), &d = cage.nodes.at(sn[3]);
    Vec3 normal = (b - a).cross(c - a) + (c - a).cross(d - a);
    if (normal.norm() < 1e-12) return Error("FREEFORM_BAD_CAGE").with("kind", std::string("side"));
    normal.normalize();
    std::map<std::string, std::string, IdLess> fresh;
    auto newNode = [&](const std::string& old, const Point3& pos) {
        const std::string id = "n" + std::to_string(r.next++);
        r.cage.nodes[id] = pos;
        fresh[old] = id;
        return id;
    };
    for (const auto& [s, path] : orbitSides) {
        std::array<std::string, 8> cell;
        for (int k = 0; k < 4; ++k) {
            const std::string& old = s.nodes[size_t(k)];
            cell[size_t(k)] = old;
            if (!fresh.count(old)) {
                Point3 pos;
                if (path.empty()) {
                    pos = cage.nodes.at(old) + depth * normal;
                    for (int i : stabilizer(mirrors, old)) pos = projectOn(mirrors[size_t(i)], pos);
                } else {
                    std::string src = old;
                    for (auto pit = path.rbegin(); pit != path.rend(); ++pit) src = image(mirrors[size_t(*pit)], src);
                    pos = fresh.count(src) ? along(mirrors, path, r.cage.nodes.at(fresh.at(src))) : cage.nodes.at(old) + depth * normal;
                }
                newNode(old, pos);
            }
            cell[size_t(k + 4)] = fresh.at(old);
        }
        const std::string cid = "c" + std::to_string(r.next++);
        r.cage.cells[cid] = cell;
        r.newCells.push_back(cid);
        auto fn = r.faceNames.find(s.key);
        r.faceNames[cid + "/1"] = fn == r.faceNames.end() ? s.key : fn->second;
        if (fn != r.faceNames.end()) r.faceNames.erase(s.key);
    }
    for (size_t i = 0; i < r.mirrors.size(); ++i)
        for (const auto& [old, nw] : fresh) {
            const std::string& o2 = image(mirrors[i], old);
            if (o2 != old && fresh.count(o2)) r.mirrors[i].pairs[nw] = fresh.at(o2);
        }
    r.cage = symmetrize(r.cage, r.mirrors);
    if (auto st = validateCage(r.cage); !st) return st.error();
    return r;
}

Result<RemoveCellResult> removeCell(const Cage& cage, const std::vector<Mirror>& mirrors,
                                    const std::map<std::string, std::string>& faceNames, const std::string& cell) {
    if (!cage.cells.count(cell)) return Error("API_NOT_FOUND").with("id", cell);
    std::set<std::string> drop{cell};
    for (bool grown = true; grown;) {
        grown = false;
        for (const auto& c : std::vector<std::string>(drop.begin(), drop.end()))
            for (const auto& m : mirrors) {
                const std::string img = cellImage(cage, m, cage.cells.at(c));
                if (!img.empty() && drop.insert(img).second) grown = true;
            }
    }
    RemoveCellResult r{cage, mirrors, faceNames, {}};
    for (const auto& c : drop) r.cage.cells.erase(c);
    if (r.cage.cells.empty()) return Error("FREEFORM_BAD_CAGE").with("kind", std::string("empty"));
    std::set<std::string> used;
    for (const auto& [cid, c] : r.cage.cells) used.insert(c.begin(), c.end());
    for (auto it = r.cage.nodes.begin(); it != r.cage.nodes.end();)
        if (!used.count(it->first)) r.removedNodes.push_back(it->first), it = r.cage.nodes.erase(it);
        else ++it;
    for (auto it = r.cage.creases.begin(); it != r.cage.creases.end();)
        it = used.count(it->first) && used.count(it->second) ? std::next(it) : r.cage.creases.erase(it);
    for (auto& m : r.mirrors)
        for (auto it = m.pairs.begin(); it != m.pairs.end();) it = used.count(it->first) ? std::next(it) : m.pairs.erase(it);
    for (auto it = r.faceNames.begin(); it != r.faceNames.end();)
        it = drop.count(it->first.substr(0, it->first.find('/'))) ? r.faceNames.erase(it) : std::next(it);
    if (auto st = validateCage(r.cage); !st) return st.error();
    return r;
}

std::vector<std::string> badCells(const Cage& cage) {
    static const int tets[5][4] = {{0, 1, 3, 4}, {1, 2, 3, 6}, {1, 4, 5, 6}, {3, 4, 6, 7}, {1, 3, 4, 6}};
    std::vector<std::string> out;
    for (const auto& [cid, c] : cage.cells) {
        bool ok = true;
        for (const auto& t : tets)
            ok = ok && tetVolume(cage.nodes.at(c[size_t(t[0])]), cage.nodes.at(c[size_t(t[1])]), cage.nodes.at(c[size_t(t[2])]),
                                 cage.nodes.at(c[size_t(t[3])])) > 0;
        if (!ok) out.push_back(cid);
    }
    return out;
}

}
