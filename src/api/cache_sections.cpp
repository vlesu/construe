// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session_state.h"

#include "base_error/log.h"
#include "base_ids/hash.h"

#include <bit>
#include <cmath>
#include <mutex>

namespace construe::api {

namespace {

constexpr const char* MESHES_SECTION = "meshes";
constexpr uint32_t MESHES_SECTION_FORMAT = 1;

std::mutex& cacheHooksMutex() {
    static std::mutex mu;
    return mu;
}
std::vector<ThemeCacheHooks>& cacheHooksList() {
    static std::vector<ThemeCacheHooks> list;
    return list;
}
std::vector<ThemeCacheHooks> themeCacheHooks() {
    std::lock_guard lk(cacheHooksMutex());
    return cacheHooksList();
}

}

void registerThemeCacheHooks(ThemeCacheHooks hooks) {
    std::lock_guard lk(cacheHooksMutex());
    for (auto& h : cacheHooksList())
        if (h.theme == hooks.theme) {
            h = std::move(hooks);
            return;
        }
    cacheHooksList().push_back(std::move(hooks));
}

void unregisterThemeCacheHooks(const std::string& theme) {
    std::lock_guard lk(cacheHooksMutex());
    std::erase_if(cacheHooksList(), [&](const ThemeCacheHooks& h) { return h.theme == theme; });
}

void CacheBytesOut::u8(uint8_t v) { b_.push_back(char(v)); }
void CacheBytesOut::u32(uint32_t v) {
    for (int i = 0; i < 4; ++i) b_.push_back(char((v >> (8 * i)) & 0xFF));
}
void CacheBytesOut::u64(uint64_t v) {
    for (int i = 0; i < 8; ++i) b_.push_back(char((v >> (8 * i)) & 0xFF));
}
void CacheBytesOut::f64(double v) { u64(std::bit_cast<uint64_t>(v)); }
void CacheBytesOut::str(const std::string& v) {
    u32(uint32_t(v.size()));
    b_ += v;
}

void CacheBytesOut::mesh(const exchange::BodyMesh& m) {
    auto floats = [&](const std::vector<float>& v) {
        u32(uint32_t(v.size()));
        for (float f : v) u32(std::bit_cast<uint32_t>(f));
    };
    str(m.bodyId);
    floats(m.positions);
    floats(m.normals);
    u32(uint32_t(m.triangles.size()));
    for (uint32_t t : m.triangles) u32(t);
    u32(uint32_t(m.faceRanges.size()));
    for (const auto& f : m.faceRanges) str(f.name), u32(f.firstTriangle), u32(f.count);
    u32(uint32_t(m.edges.size()));
    for (const auto& e : m.edges) {
        str(e.name);
        u32(uint32_t(e.polylines.size()));
        for (const auto& p : e.polylines) floats(p);
    }
    u32(uint32_t(m.vertices.size()));
    for (const auto& v : m.vertices) {
        str(v.name);
        for (float f : v.position) u32(std::bit_cast<uint32_t>(f));
    }
    u32(uint32_t(m.failedFaces.size()));
    for (const auto& f : m.failedFaces) str(f);
    f64(m.chordTol);
}

void CacheBytesOut::projection(const kernel::HlrProjection& p) {
    auto curves = [&](const std::vector<kernel::ViewCurve>& cs) {
        u32(uint32_t(cs.size()));
        for (const auto& c : cs) {
            u8(uint8_t(c.kind));
            f64(c.p1.x()), f64(c.p1.y()), f64(c.p2.x()), f64(c.p2.y());
            f64(c.center.x()), f64(c.center.y()), f64(c.radius), f64(c.start), f64(c.end);
            u32(uint32_t(c.points.size()));
            for (const auto& q : c.points) f64(q.x()), f64(q.y());
        }
    };
    curves(p.visible);
    curves(p.hidden);
    curves(p.visibleSmooth);
    curves(p.hiddenSmooth);
    u32(uint32_t(p.warnings.size()));
    for (const auto& e : p.warnings) {
        str(e.code);
        u32(uint32_t(e.params.size()));
        for (const auto& [k, v] : e.params) {
            str(k);
            u8(uint8_t(v.index()));
            if (const auto* s = std::get_if<std::string>(&v)) str(*s);
            else if (const auto* d = std::get_if<double>(&v)) f64(*d);
            else {
                const auto& l = std::get<std::vector<std::string>>(v);
                u32(uint32_t(l.size()));
                for (const auto& x : l) str(x);
            }
        }
        u8(e.path ? 1 : 0);
        if (e.path) str(*e.path);
    }
}

bool CacheBytesIn::take(size_t n) {
    if (failed_ || n > b_.size() - at_) {
        failed_ = true;
        return false;
    }
    return true;
}
uint8_t CacheBytesIn::u8() {
    if (!take(1)) return 0;
    return uint8_t(b_[at_++]);
}
uint32_t CacheBytesIn::u32() {
    if (!take(4)) return 0;
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= uint32_t(uint8_t(b_[at_ + size_t(i)])) << (8 * i);
    at_ += 4;
    return v;
}
uint64_t CacheBytesIn::u64() {
    if (!take(8)) return 0;
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= uint64_t(uint8_t(b_[at_ + size_t(i)])) << (8 * i);
    at_ += 8;
    return v;
}
double CacheBytesIn::f64() { return std::bit_cast<double>(u64()); }
std::string CacheBytesIn::str() {
    const uint32_t n = u32();
    if (!take(n)) return {};
    std::string s = b_.substr(at_, n);
    at_ += n;
    return s;
}

exchange::BodyMesh CacheBytesIn::mesh() {
    exchange::BodyMesh m;
    auto count = [&](size_t itemBytes) -> uint32_t {
        const uint32_t n = u32();
        if (!take(size_t(n) * itemBytes)) return 0;
        return n;
    };
    auto floats = [&](std::vector<float>& v) {
        const uint32_t n = count(4);
        v.resize(n);
        for (auto& f : v) f = std::bit_cast<float>(u32());
    };
    m.bodyId = str();
    floats(m.positions);
    floats(m.normals);
    m.triangles.resize(count(4));
    for (auto& t : m.triangles) t = u32();
    m.faceRanges.resize(count(12));
    for (auto& f : m.faceRanges) f.name = str(), f.firstTriangle = u32(), f.count = u32();
    m.edges.resize(count(8));
    for (auto& e : m.edges) {
        e.name = str();
        e.polylines.resize(count(4));
        for (auto& p : e.polylines) floats(p);
    }
    m.vertices.resize(count(16));
    for (auto& v : m.vertices) {
        v.name = str();
        for (float& f : v.position) f = std::bit_cast<float>(u32());
    }
    m.failedFaces.resize(count(4));
    for (auto& f : m.failedFaces) f = str();
    m.chordTol = f64();
    return m;
}

kernel::HlrProjection CacheBytesIn::projection() {
    kernel::HlrProjection p;
    auto curves = [&](std::vector<kernel::ViewCurve>& cs) {
        const uint32_t n = u32();
        if (!take(size_t(n) * 77)) return;
        cs.resize(n);
        for (auto& c : cs) {
            const uint8_t kind = u8();
            if (kind > uint8_t(kernel::ViewCurve::Kind::Polyline)) failed_ = true;
            c.kind = kernel::ViewCurve::Kind(kind);
            c.p1 = Point2(f64(), 0), c.p1.y() = f64();
            c.p2 = Point2(f64(), 0), c.p2.y() = f64();
            c.center = Point2(f64(), 0), c.center.y() = f64();
            c.radius = f64(), c.start = f64(), c.end = f64();
            const uint32_t np = u32();
            if (!take(size_t(np) * 16)) return;
            c.points.resize(np);
            for (auto& q : c.points) q = Point2(f64(), 0), q.y() = f64();
        }
    };
    curves(p.visible);
    curves(p.hidden);
    curves(p.visibleSmooth);
    curves(p.hiddenSmooth);
    const uint32_t nw = u32();
    if (!take(size_t(nw) * 9)) return p;
    p.warnings.resize(nw);
    for (auto& e : p.warnings) {
        e.code = str();
        const uint32_t np = u32();
        for (uint32_t i = 0; i < np && !failed_; ++i) {
            std::string k = str();
            const uint8_t t = u8();
            if (t == 0) e.params[k] = str();
            else if (t == 1) e.params[k] = f64();
            else if (t == 2) {
                std::vector<std::string> l(u32());
                for (auto& x : l) x = str();
                e.params[k] = std::move(l);
            } else failed_ = true;
        }
        if (u8()) e.path = str();
    }
    return p;
}

std::optional<SessionState::StoredMeshKey> SessionState::storedMeshKey(const regen::PartState& st, size_t bodyIndex, double chord,
                                                                       double angle) const {
    const regen::Body& b = st.bodies.at(bodyIndex);
    const auto content = projCache_.bodyKey(k_, b.shape);
    if (!content) return std::nullopt;
    std::string names;
    const int bi = int(bodyIndex);
    for (const auto& f : st.names.faces)
        if (f.body == bi) names += "f" + std::to_string(f.face) + "=" + f.full + "\n";
    for (const auto& e : st.names.edges)
        if (e.body == bi) names += "e" + std::to_string(e.logical) + "=" + e.full + "\n";
    for (const auto& v : st.names.vertices)
        if (v.body == bi) names += "v" + std::to_string(v.vertex) + "=" + v.full + "\n";
    return StoredMeshKey{b.id, content->hash, content->size, hash64(names), chord, angle};
}

std::optional<exchange::BodyMesh> SessionState::storedMesh(const regen::StatePtr& st, const std::string& bodyId, double chord,
                                                           double angle) {
    {
        std::lock_guard lk(storedMu_);
        if (storedMeshes_.empty()) return std::nullopt;
    }
    if (!st) return std::nullopt;
    const auto it = std::find_if(st->bodies.begin(), st->bodies.end(), [&](const regen::Body& b) { return b.id == bodyId; });
    if (it == st->bodies.end()) return std::nullopt;
    const auto key = storedMeshKey(*st, size_t(it - st->bodies.begin()), chord, angle);
    if (!key) return std::nullopt;
    std::optional<exchange::BodyMesh> m;
    {
        std::lock_guard lk(storedMu_);
        const auto f = storedMeshes_.find(*key);
        if (f == storedMeshes_.end()) return std::nullopt;
        m = f->second;
    }
    tessCache_.put({st, bodyId, chord, angle}, *m);
    return m;
}

void SessionState::clearStoredMeshes() {
    std::lock_guard lk(storedMu_);
    storedMeshes_.clear();
}

CacheSections SessionState::cacheSections() {
    std::map<StoredMeshKey, exchange::BodyMesh> meshes;
    for (auto& [key, mesh] : tessCache_.entries()) {
        if (!key.state) continue;
        const auto it = std::find_if(key.state->bodies.begin(), key.state->bodies.end(), [&](const regen::Body& b) { return b.id == key.body; });
        if (it == key.state->bodies.end()) continue;
        if (auto k = storedMeshKey(*key.state, size_t(it - key.state->bodies.begin()), key.chord, key.angle)) meshes.emplace(*k, std::move(mesh));
    }
    {
        std::lock_guard lk(storedMu_);
        for (const auto& [k, m] : storedMeshes_) meshes.emplace(k, m);
    }
    CacheSections out;
    if (!meshes.empty()) {
        CacheBytesOut o;
        o.u32(MESHES_SECTION_FORMAT);
        o.u32(uint32_t(meshes.size()));
        for (const auto& [k, m] : meshes) {
            o.str(k.body), o.u64(k.hash), o.u64(k.size), o.u64(k.names), o.f64(k.chord), o.f64(k.angle);
            o.mesh(m);
        }
        out.emplace_back(MESHES_SECTION, o.bytes());
    }
    if (owner_)
        for (const auto& h : themeCacheHooks())
            if (h.write)
                if (std::string b = h.write(*owner_, k_); !b.empty()) out.emplace_back(h.theme, std::move(b));
    return out;
}

void SessionState::readCacheSections(const CacheSections& sections) {
    const auto hooks = themeCacheHooks();
    for (const auto& [name, bytes] : sections) {
        if (name == MESHES_SECTION) {
            CacheBytesIn in(bytes);
            if (in.u32() != MESHES_SECTION_FORMAT) {
                log::warn("geometry cache section ignored: meshes: format version");
                continue;
            }
            std::map<StoredMeshKey, exchange::BodyMesh> read;
            const uint32_t n = in.u32();
            for (uint32_t i = 0; i < n && !in.failed(); ++i) {
                StoredMeshKey k;
                k.body = in.str(), k.hash = in.u64(), k.size = in.u64(), k.names = in.u64(), k.chord = in.f64(), k.angle = in.f64();
                read.emplace(std::move(k), in.mesh());
            }
            if (!in.done()) {
                log::warn("geometry cache section ignored: meshes: invalid");
                continue;
            }
            std::lock_guard lk(storedMu_);
            storedMeshes_ = std::move(read);
            continue;
        }
        if (!owner_) continue;
        for (const auto& h : hooks)
            if (h.theme == name && h.read) h.read(*owner_, k_, bytes);
    }
}

}
