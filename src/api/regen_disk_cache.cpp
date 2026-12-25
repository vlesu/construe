// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/regen_disk_cache_internal.h"

#include "base_util/base64.h"

#include "api/model_lookup.h"
#include "regen/module_key.h"
#include "regen_assembly/module_key.h"
#include "base_util/files.h"
#include "base_ids/hash.h"
#include "base_error/log.h"
#include "io_mesh/atomic_file.h"
#include "io_mesh/body_mesh.h"
#include "io_mesh/mesh_files.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_error/cancel.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/operation_params.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/public_constants.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "base_json/json.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "regen/frame_profile.h"
#include "sketch/sketch.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "sketch/formula_curve.h"
#include "solutions/solutions.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_identity.h"
#include "kernel/kernel_info.h"
#include "version/version.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

namespace construe::api {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view MAGIC = "CONSTRUE-REGEN-CACHE\n";
constexpr size_t HEADER = MAGIC.size() + 4 + 8 + 8 + 8;

std::string canonicalText(doc::Document d) {
    d.savedBy().reset();
    d.geometryCache().reset();
    d.activeElement().clear();
    return doc::serialize(d);
}

void put(std::string& b, uint64_t v, int n) {
    for (int i = 0; i < n; ++i) b.push_back(char((v >> (8 * i)) & 0xFF));
}
uint64_t get(const std::string& b, size_t pos, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; ++i) v |= uint64_t(uint8_t(b[pos + size_t(i)])) << (8 * i);
    return v;
}

}

std::string documentCacheKeyText(const kernel::Kernel& k, const doc::Document& d, const regen::LinkMap& links,
                                 const std::string& selfPath) {
    const auto info = kernel::identity(k).info();
    std::string bytes = "construe-regen-cache";
    auto field = [&](const std::string& s) {
        bytes += '\x1F';
        bytes += s;
    };
    field(std::to_string(REGEN_DISK_CACHE_FORMAT));
    field(regen::codeKeys() + " regen_assembly " + regen_assembly::moduleKey());
    field(std::to_string(kernel::KERNEL_CONTRACT_VERSION));
    field(info.name + "/" + info.version);
    field(construe::version::number());
    field(canonicalText(d));
    const std::string dir = regen::parentDir(selfPath);
    for (const auto& [abs, ld] : links) {
        if (isFolderLink(abs)) continue;
        std::string rel = abs;
        if (!dir.empty() && !doc::isLibraryRef(abs)) {
            if (const std::string r = relativeU8(abs, dir); !r.empty()) rel = r;
        } else if (const size_t sep = abs.find(doc::LIBRARY_KEY_OWNER_SEPARATOR); !dir.empty() && sep != std::string::npos) {
            if (const std::string r = relativeU8(abs.substr(sep + 1), dir); !r.empty()) rel = abs.substr(0, sep + 1) + r;
        }
        field(rel + "=" + (ld.doc ? canonicalText(*static_cast<const doc::Document*>(ld.doc))
                                  : "E:" + (ld.error ? ld.error->code : std::string())));
    }
    return bytes;
}

uint64_t documentCacheKey(const kernel::Kernel& k, const doc::Document& d, const regen::LinkMap& links,
                          const std::string& selfPath) {
    return hash64(documentCacheKeyText(k, d, links, selfPath));
}

std::string cacheFilePath(const std::string& dir, uint64_t key) {
    static const char* hex = "0123456789abcdef";
    std::string name(16, '0');
    for (int i = 15; i >= 0; --i, key >>= 4) name[size_t(i)] = hex[key & 0xF];
    return u8str(u8path(dir) / u8path(name + ".ccache"));
}

std::string encodeCacheFile(uint64_t key, const std::string& payload) {
    std::string b(MAGIC);
    put(b, REGEN_DISK_CACHE_FORMAT, 4);
    put(b, key, 8);
    put(b, payload.size(), 8);
    put(b, hash64(payload), 8);
    b += payload;
    return b;
}

namespace {

Result<std::string> decodeRecordsOnly(uint64_t key, const std::string& bytes) {
    auto bad = [](const char* why) { return Error("REGEN_CACHE_INVALID").with("detail", std::string(why)); };
    if (bytes.size() < HEADER || bytes.compare(0, MAGIC.size(), MAGIC) != 0) return bad("header");
    size_t pos = MAGIC.size();
    if (get(bytes, pos, 4) != REGEN_DISK_CACHE_FORMAT) return bad("format version");
    pos += 4;
    if (get(bytes, pos, 8) != key) return bad("foreign key");
    pos += 8;
    const uint64_t len = get(bytes, pos, 8);
    pos += 8;
    const uint64_t h = get(bytes, pos, 8);
    pos += 8;
    if (len != bytes.size() - HEADER) return bad("length");
    std::string payload = bytes.substr(HEADER);
    if (hash64(payload) != h) return bad("hash");
    return payload;
}

}

Result<std::string> decodeCacheFile(uint64_t key, const std::string& bytes) {
    auto c = decodeCacheContainer(key, bytes);
    if (!c) return c.error();
    return std::move(c->first);
}

std::string encodeCacheContainer(uint64_t key, const std::string& records, const CacheSections& sections) {
    std::string payload;
    put(payload, records.size(), 8);
    payload += records;
    put(payload, sections.size(), 4);
    for (const auto& [name, bytes] : sections) {
        put(payload, name.size(), 4);
        payload += name;
        put(payload, bytes.size(), 8);
        payload += bytes;
    }
    std::string b(MAGIC);
    put(b, GEOMETRY_CACHE_SECTIONS_FORMAT, 4);
    put(b, key, 8);
    put(b, payload.size(), 8);
    put(b, hash64(payload), 8);
    b += payload;
    return b;
}

Result<std::pair<std::string, CacheSections>> decodeCacheContainer(uint64_t key, const std::string& bytes) {
    auto bad = [](const char* why) { return Error("REGEN_CACHE_INVALID").with("detail", std::string(why)); };
    if (bytes.size() < HEADER || bytes.compare(0, MAGIC.size(), MAGIC) != 0) return bad("header");
    const uint64_t format = get(bytes, MAGIC.size(), 4);
    if (format == REGEN_DISK_CACHE_FORMAT) {
        auto records = decodeRecordsOnly(key, bytes);
        if (!records) return records.error();
        return std::make_pair(std::move(*records), CacheSections{});
    }
    if (format != GEOMETRY_CACHE_SECTIONS_FORMAT) return bad("format version");
    size_t pos = MAGIC.size() + 4;
    if (get(bytes, pos, 8) != key) return bad("foreign key");
    pos += 8;
    const uint64_t len = get(bytes, pos, 8);
    pos += 8;
    const uint64_t h = get(bytes, pos, 8);
    pos += 8;
    if (len != bytes.size() - HEADER) return bad("length");
    const std::string payload = bytes.substr(HEADER);
    if (hash64(payload) != h) return bad("hash");
    size_t at = 0;
    auto need = [&](uint64_t n) { return n <= payload.size() - at; };
    if (!need(8)) return bad("sections");
    const uint64_t rl = get(payload, at, 8);
    at += 8;
    if (!need(rl)) return bad("sections");
    std::string records = payload.substr(at, size_t(rl));
    at += size_t(rl);
    if (!need(4)) return bad("sections");
    const uint64_t n = get(payload, at, 4);
    at += 4;
    CacheSections sections;
    for (uint64_t i = 0; i < n; ++i) {
        if (!need(4)) return bad("sections");
        const uint64_t nl = get(payload, at, 4);
        at += 4;
        if (!need(nl)) return bad("sections");
        std::string name = payload.substr(at, size_t(nl));
        at += size_t(nl);
        if (!need(8)) return bad("sections");
        const uint64_t bl = get(payload, at, 8);
        at += 8;
        if (!need(bl)) return bad("sections");
        sections.emplace_back(std::move(name), payload.substr(at, size_t(bl)));
        at += size_t(bl);
    }
    if (at != payload.size()) return bad("sections");
    return std::make_pair(std::move(records), std::move(sections));
}

Result<std::string> encodeEmbeddedCache(const kernel::Kernel& k, uint64_t key, const regen::CacheEntries& entries,
                                        const CacheSections& sections) {
    auto payload = regen::writeCacheEntries(k, entries);
    if (!payload) return payload.error();
    return base64Encode(encodeCacheContainer(key, *payload, sections));
}

Result<CacheContent> decodeEmbeddedCache(const kernel::Kernel& k, const std::string& base64, uint64_t key) {
    const auto bytes = base64Decode(base64);
    if (!bytes) return Error("REGEN_CACHE_INVALID").with("detail", std::string("base64"));
    auto c = decodeCacheContainer(key, *bytes);
    if (!c) return c.error();
    auto entries = regen::readCacheEntries(k, c->first);
    if (!entries) return entries.error();
    return CacheContent{std::move(*entries), std::move(c->second)};
}

std::optional<CacheContent> loadCacheFile(const kernel::Kernel& k, const std::string& dir, uint64_t key) {
    if (dir.empty()) return std::nullopt;
    const std::string path = cacheFilePath(dir, key);
    std::error_code ec;
    if (!fs::is_regular_file(u8path(path), ec)) return std::nullopt;
    auto ignore = [&](const std::string& why) -> std::optional<CacheContent> {
        log::warn("regen cache ignored: " + path + ": " + why);
        return std::nullopt;
    };
    std::ifstream f(u8path(path), std::ios::binary);
    if (!f) return ignore("cannot open");
    std::stringstream ss;
    ss << f.rdbuf();
    if (f.bad()) return ignore("read failed");
    f.close();
    auto payload = decodeCacheContainer(key, ss.str());
    if (!payload) return ignore(*payload.error().stringParam("detail"));
    auto entries = regen::readCacheEntries(k, payload->first);
    if (!entries) {
        const std::string* d = entries.error().stringParam("detail");
        return ignore(entries.error().code + (d ? ": " + *d : std::string()));
    }
    fs::last_write_time(u8path(path), fs::file_time_type::clock::now(), ec);
    return CacheContent{std::move(*entries), std::move(payload->second)};
}

void storeCacheFile(const kernel::Kernel& k, const std::string& dir, uint64_t key, const regen::CacheEntries& entries,
                    const CacheSections& sections, uint64_t maxBytes) {
    if (dir.empty()) return;
    const std::string path = cacheFilePath(dir, key);
    auto payload = regen::writeCacheEntries(k, entries);
    if (!payload) {
        log::warn("regen cache not written: " + path + ": " + payload.error().code);
        return;
    }
    std::error_code ec;
    fs::create_directories(u8path(dir), ec);
    if (auto s = exchange::writeFileAtomic(path, encodeCacheContainer(key, *payload, sections)); !s) {
        log::warn("regen cache not written: " + path + ": " + s.error().code);
        return;
    }
    struct F {
        fs::path p;
        uint64_t size;
        fs::file_time_type t;
    };
    std::vector<F> files;
    uint64_t total = 0;
    const fs::path self = u8path(path);
    for (fs::directory_iterator it(u8path(dir), ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->path().extension() != ".ccache") continue;
        const uint64_t sz = it->file_size(ec);
        total += sz;
        if (it->path() != self) files.push_back({it->path(), sz, it->last_write_time(ec)});
    }
    std::sort(files.begin(), files.end(), [](const F& a, const F& b) { return a.t < b.t; });
    for (const auto& f : files) {
        if (total <= maxBytes) break;
        if (fs::remove(f.p, ec)) total -= f.size;
        else log::warn("regen cache: cannot remove " + u8str(f.p));
    }
}

uint32_t regenDiskCacheFormat() { return REGEN_DISK_CACHE_FORMAT; }

}
