// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "io_mesh/mesh_export.h"

#include "io_mesh/mesh_appearance.h"

#include "base_util/xml.h"
#include "base_util/number_format.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <tuple>

namespace construe::exchange {

namespace {

using VKey = std::array<uint32_t, 3>;
VKey keyOf(const float* p) {
    VKey k{};
    for (int i = 0; i < 3; ++i) {
        float f = p[i] == 0.0f ? 0.0f : p[i];
        std::memcpy(&k[size_t(i)], &f, 4);
    }
    return k;
}

struct Welded {
    std::vector<uint32_t> index;
    std::vector<const float*> points;
};

Welded weld(const BodyMesh& m) {
    Welded w;
    w.index.assign(m.positions.size() / 3, UINT32_MAX);
    std::map<VKey, uint32_t> seen;
    for (uint32_t vi : m.triangles) {
        if (w.index[vi] != UINT32_MAX) continue;
        const float* p = &m.positions[3 * size_t(vi)];
        auto [it, inserted] = seen.emplace(keyOf(p), uint32_t(w.points.size()));
        if (inserted) w.points.push_back(p);
        w.index[vi] = it->second;
    }
    return w;
}

double triArea(const float* a, const float* b, const float* c) {
    const Vec3 v0(a[0], a[1], a[2]), v1(b[0], b[1], b[2]), v2(c[0], c[1], c[2]);
    return (v1 - v0).cross(v2 - v0).norm() / 2;
}

BodyMesh moved(const ExportMesh& e) {
    BodyMesh m = e.mesh;
    const auto& R = e.rotation;
    const auto& t = e.translation;
    for (size_t i = 0; i + 2 < m.positions.size(); i += 3) {
        const double x = m.positions[i], y = m.positions[i + 1], z = m.positions[i + 2];
        m.positions[i] = float(R[0] * x + R[1] * y + R[2] * z + t[0]);
        m.positions[i + 1] = float(R[3] * x + R[4] * y + R[5] * z + t[1]);
        m.positions[i + 2] = float(R[6] * x + R[7] * y + R[8] * z + t[2]);
    }
    std::string id;
    for (unsigned char c : e.mesh.bodyId) id.push_back(c >= 0x21 && c <= 0x7E ? char(c) : '_');
    m.bodyId = id.empty() ? std::string("_") : id;
    return m;
}

std::string uuidOf(const std::string& key) {
    auto fnv = [](const std::string& s) {
        uint64_t h = 14695981039346656037ull;
        for (unsigned char c : s) h = (h ^ c) * 1099511628211ull;
        return h;
    };
    uint64_t hi = fnv(key), lo = fnv(key + "#");
    hi = (hi & ~0xF000ull) | 0x8000ull;
    lo = (lo & 0x3FFFFFFFFFFFFFFFull) | 0x8000000000000000ull;
    char b[40];
    std::snprintf(b, sizeof b, "%08x-%04x-%04x-%04x-%012llx", unsigned(hi >> 32), unsigned((hi >> 16) & 0xFFFF), unsigned(hi & 0xFFFF),
                  unsigned(lo >> 48), static_cast<unsigned long long>(lo & 0xFFFFFFFFFFFFull));
    return b;
}

std::string transform3mf(const ExportMesh& e) {
    const auto& R = e.rotation;
    const auto& t = e.translation;
    const std::array<double, 12> m{R[0], R[3], R[6], R[1], R[4], R[7], R[2], R[5], R[8], t[0], t[1], t[2]};
    std::string x;
    for (size_t i = 0; i < m.size(); ++i) x += (i ? " " : "") + roundTrip(m[i]);
    return x;
}

struct Model3mfLooks {
    std::vector<std::vector<const appearance::Appearance*>> perTriangle;
    std::vector<std::pair<std::string, const appearance::Looks*>> pictures;
    std::vector<std::pair<std::string, const appearance::Appearance*>> looks;
    bool any = false;
    int picture(const std::string& ref) const {
        for (size_t i = 0; i < pictures.size(); ++i)
            if (pictures[i].first == ref) return int(i);
        return -1;
    }
    int look(const appearance::Appearance* a) const {
        const std::string k = appearance::canonical(*a);
        for (size_t i = 0; i < looks.size(); ++i)
            if (looks[i].first == k) return int(i);
        return -1;
    }
};

Model3mfLooks model3mfLooks(const std::vector<ExportMesh>& meshes) {
    Model3mfLooks out;
    for (const auto& e : meshes) {
        out.perTriangle.push_back(detail::triangleAppearances(e));
        out.any = out.any || detail::anyBeyondColor(out.perTriangle.back());
    }
    if (!out.any) return out;
    for (size_t mi = 0; mi < meshes.size(); ++mi)
        for (const auto* a : out.perTriangle[mi]) {
            if (out.look(a) < 0) out.looks.emplace_back(appearance::canonical(*a), a);
            if (!a->baseTexture.empty() && out.picture(a->baseTexture) < 0 && meshes[mi].looks &&
                meshes[mi].looks->images.count(a->baseTexture) && meshes[mi].looks->images.at(a->baseTexture))
                out.pictures.emplace_back(a->baseTexture, meshes[mi].looks.get());
        }
    return out;
}

std::string texturePart(const std::string& ref) {
    std::string id = ref;
    std::replace(id.begin(), id.end(), ':', '_');
    return "3D/Textures/" + id + ".png";
}

std::string model3mf(const std::vector<ExportMesh>& meshes, const MeshFileOptions& options, const Model3mfLooks& L) {
    const bool assembly = options.assembly && !meshes.empty();
    auto uuid = [&](const std::string& key) { return assembly ? " p:UUID=\"" + uuidOf(key) + "\"" : std::string(); };
    std::vector<std::string> colors;
    auto colorIndex = [&](const std::string& c) {
        for (size_t i = 0; i < colors.size(); ++i)
            if (colors[i] == c) return int(i);
        colors.push_back(c);
        return int(colors.size() - 1);
    };
    for (size_t mi = 0; mi < meshes.size(); ++mi) {
        const ExportMesh& e = meshes[mi];
        if (L.any && !L.perTriangle[mi].empty()) continue;
        if (e.color) colorIndex(*e.color);
        for (const auto& fr : e.mesh.faceRanges)
            if (auto it = e.faceColors.find(fr.name); it != e.faceColors.end()) colorIndex(it->second);
    }
    std::string x = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>";
    x += "<model unit=\"millimeter\" xml:lang=\"en-US\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\"";
    if (L.any) x += " xmlns:m=\"http://schemas.microsoft.com/3dmanufacturing/material/2015/02\"";
    if (assembly) x += " xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\"";
    x += ">";
    x += "<metadata name=\"Application\">construe</metadata><resources>";
    if (!colors.empty()) {
        x += "<basematerials id=\"1\">";
        for (const auto& c : colors) x += "<base name=\"" + c + "\" displaycolor=\"" + c + "FF\"/>";
        x += "</basematerials>";
    }
    int nextId = colors.empty() ? 1 : 2;
    std::vector<int> pictureId, lookBase;
    for (const auto& [ref, looks] : L.pictures) {
        pictureId.push_back(nextId);
        x += "<m:texture2d id=\"" + std::to_string(nextId++) + "\" path=\"/" + texturePart(ref) +
             "\" contenttype=\"image/png\" tilestyleu=\"wrap\" tilestylev=\"wrap\"/>";
    }
    for (const auto& [key, a] : L.looks) {
        const std::string name = xml::escape(a->name.empty() ? appearance::hexColor(a->baseColor) : a->name);
        const int d = nextId++;
        x += "<m:pbmetallicdisplayproperties id=\"" + std::to_string(d) + "\"><m:pbmetallic name=\"" + name + "\" metallicness=\"" +
             significantDigits(a->metallic, 6) + "\" roughness=\"" + significantDigits(a->roughness, 6) + "\"/></m:pbmetallicdisplayproperties>";
        char alpha[3];
        std::snprintf(alpha, sizeof alpha, "%02X", unsigned(std::lround(std::clamp(a->opacity, 0.0, 1.0) * 255)));
        lookBase.push_back(nextId);
        x += "<basematerials id=\"" + std::to_string(nextId++) + "\" displaypropertiesid=\"" + std::to_string(d) + "\"><base name=\"" + name +
             "\" displaycolor=\"" + appearance::hexColor(a->baseColor) + alpha + "\"/></basematerials>";
    }
    std::vector<std::map<int, int>> groupOf(meshes.size());
    std::vector<detail::UvMesh> uvs(meshes.size());
    for (size_t mi = 0; L.any && mi < meshes.size(); ++mi) {
        const auto& per = L.perTriangle[mi];
        if (!detail::anyTextured(per)) continue;
        uvs[mi] = detail::uvMesh(meshes[mi], per);
        for (const auto* a : per) {
            const int pi = a->baseTexture.empty() ? -1 : L.picture(a->baseTexture);
            if (pi < 0 || groupOf[mi].count(pi)) continue;
            const int g = nextId++;
            groupOf[mi][pi] = g;
            x += "<m:texture2dgroup id=\"" + std::to_string(g) + "\" texid=\"" + std::to_string(pictureId[size_t(pi)]) + "\">";
            for (size_t k = 0; k < uvs[mi].source.size(); ++k)
                x += "<m:tex2coord u=\"" + significantDigits(uvs[mi].uv[2 * k], 9) + "\" v=\"" + significantDigits(uvs[mi].uv[2 * k + 1], 9) + "\"/>";
            x += "</m:texture2dgroup>";
        }
    }
    const int firstId = nextId;
    std::vector<int> objectOf(meshes.size(), 0);
    std::map<std::string, int> objectByContent;
    int objects = 0;
    for (size_t oi = 0; oi < meshes.size(); ++oi) {
        const ExportMesh& e = meshes[oi];
        const std::vector<const appearance::Appearance*> noLooks;
        const auto& per = L.any ? L.perTriangle[oi] : noLooks;
        std::string body;
        if (!per.empty()) body += " pid=\"" + std::to_string(lookBase[size_t(L.look(per.front()))]) + "\" pindex=\"0\"";
        else if (e.color) body += " pid=\"1\" pindex=\"" + std::to_string(colorIndex(*e.color)) + "\"";
        body += "><mesh><vertices>";
        const Welded w = weld(e.mesh);
        for (const float* p : w.points)
            body += "<vertex x=\"" + formatStlNumber(p[0]) + "\" y=\"" + formatStlNumber(p[1]) + "\" z=\"" + formatStlNumber(p[2]) + "\"/>";
        body += "</vertices><triangles>";
        std::vector<int> triColor(e.mesh.triangles.size() / 3, -1);
        for (const auto& fr : e.mesh.faceRanges)
            if (auto it = e.faceColors.find(fr.name); it != e.faceColors.end())
                for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count && t < triColor.size(); ++t) triColor[t] = colorIndex(it->second);
        for (size_t t = 0; t * 3 + 2 < e.mesh.triangles.size(); ++t) {
            if (collapsedTriangle(&e.mesh.positions[3 * size_t(e.mesh.triangles[3 * t])], &e.mesh.positions[3 * size_t(e.mesh.triangles[3 * t + 1])],
                                  &e.mesh.positions[3 * size_t(e.mesh.triangles[3 * t + 2])]))
                continue;
            body += "<triangle v1=\"" + std::to_string(w.index[e.mesh.triangles[3 * t]]) + "\" v2=\"" + std::to_string(w.index[e.mesh.triangles[3 * t + 1]]) +
                    "\" v3=\"" + std::to_string(w.index[e.mesh.triangles[3 * t + 2]]) + "\"";
            if (!per.empty()) {
                const appearance::Appearance* a = per[t];
                const int pi = a->baseTexture.empty() ? -1 : L.picture(a->baseTexture);
                if (pi >= 0 && groupOf[oi].count(pi)) {
                    const auto& tri = uvs[oi].triangles;
                    body += " pid=\"" + std::to_string(groupOf[oi].at(pi)) + "\" p1=\"" + std::to_string(tri[3 * t]) + "\" p2=\"" +
                            std::to_string(tri[3 * t + 1]) + "\" p3=\"" + std::to_string(tri[3 * t + 2]) + "\"";
                } else {
                    body += " pid=\"" + std::to_string(lookBase[size_t(L.look(a))]) + "\" p1=\"0\"";
                }
            } else if (triColor[t] >= 0) body += " pid=\"1\" p1=\"" + std::to_string(triColor[t]) + "\"";
            body += "/>";
        }
        body += "</triangles></mesh></object>";
        if (const auto it = objectByContent.find(body); it != objectByContent.end()) {
            objectOf[oi] = it->second;
            continue;
        }
        const int id = firstId + objects;
        x += "<object id=\"" + std::to_string(id) + "\" type=\"model\" name=\"" + xml::escape(e.name) + "\"" +
             uuid("object " + std::to_string(objects) + " " + e.name) + body;
        objectByContent.emplace(std::move(body), id);
        objectOf[oi] = id;
        ++objects;
    }
    if (assembly) {
        const int asmId = firstId + objects;
        x += "<object id=\"" + std::to_string(asmId) + "\" type=\"model\" name=\"" + xml::escape(options.assemblyName) + "\"" +
             uuid("assembly " + options.assemblyName) + "><components>";
        for (size_t oi = 0; oi < meshes.size(); ++oi)
            x += "<component objectid=\"" + std::to_string(objectOf[oi]) + "\"" + uuid("component " + std::to_string(oi) + " " + meshes[oi].name) +
                 " transform=\"" + transform3mf(meshes[oi]) + "\"/>";
        x += "</components></object></resources><build" + uuid("build " + options.assemblyName) + "><item objectid=\"" + std::to_string(asmId) + "\"" +
             uuid("item " + options.assemblyName) + " transform=\"1 0 0 0 1 0 0 0 1 0 0 0\"/></build></model>";
        return x;
    }
    x += "</resources><build>";
    for (size_t oi = 0; oi < meshes.size(); ++oi) x += "<item objectid=\"" + std::to_string(objectOf[oi]) + "\" transform=\"" + transform3mf(meshes[oi]) + "\"/>";
    x += "</build></model>";
    return x;
}

}

uint32_t crc32(const std::string& bytes) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : bytes) c = table[(c ^ b) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

std::string zipStored(const std::vector<std::pair<std::string, std::string>>& parts) {
    std::string out, central;
    for (const auto& [name, data] : parts) {
        const uint32_t offset = uint32_t(out.size()), crc = crc32(data), size = uint32_t(data.size());
        put32(out, 0x04034B50);
        put16(out, 20), put16(out, 0), put16(out, 0);
        put16(out, 0), put16(out, 0x0021);
        put32(out, crc), put32(out, size), put32(out, size);
        put16(out, uint32_t(name.size())), put16(out, 0);
        out += name;
        out += data;
        put32(central, 0x02014B50);
        put16(central, 20), put16(central, 20), put16(central, 0), put16(central, 0);
        put16(central, 0), put16(central, 0x0021);
        put32(central, crc), put32(central, size), put32(central, size);
        put16(central, uint32_t(name.size())), put16(central, 0), put16(central, 0);
        put16(central, 0), put16(central, 0), put32(central, 0), put32(central, offset);
        central += name;
    }
    const uint32_t cdOffset = uint32_t(out.size()), cdSize = uint32_t(central.size());
    out += central;
    put32(out, 0x06054B50);
    put16(out, 0), put16(out, 0), put16(out, uint32_t(parts.size())), put16(out, uint32_t(parts.size()));
    put32(out, cdSize), put32(out, cdOffset), put16(out, 0);
    return out;
}

std::vector<MeshCheck> checkMeshes(const std::vector<ExportMesh>& meshes) {
    std::vector<MeshCheck> out;
    for (const auto& e : meshes) {
        MeshCheck c;
        c.name = e.name;
        const BodyMesh& m = e.mesh;
        c.triangles = uint32_t(m.triangles.size() / 3);
        const Welded w = weld(m);
        std::map<std::pair<uint32_t, uint32_t>, std::pair<int, int>> edges;
        for (size_t t = 0; t * 3 + 2 < m.triangles.size(); ++t) {
            if (collapsedTriangle(&m.positions[3 * size_t(m.triangles[3 * t])], &m.positions[3 * size_t(m.triangles[3 * t + 1])],
                                  &m.positions[3 * size_t(m.triangles[3 * t + 2])])) {
                --c.triangles;
                continue;
            }
            const uint32_t v[3] = {w.index[m.triangles[3 * t]], w.index[m.triangles[3 * t + 1]], w.index[m.triangles[3 * t + 2]]};
            for (int k = 0; k < 3; ++k) {
                const uint32_t a = v[k], b = v[(k + 1) % 3];
                if (a == b) continue;
                auto& cnt = edges[{std::min(a, b), std::max(a, b)}];
                (a < b ? cnt.first : cnt.second)++;
            }
            const float* p[3] = {&m.positions[3 * size_t(m.triangles[3 * t])], &m.positions[3 * size_t(m.triangles[3 * t + 1])],
                                 &m.positions[3 * size_t(m.triangles[3 * t + 2])]};
            if (triArea(p[0], p[1], p[2]) < STL_DEGENERATE_AREA) ++c.degenerate;
        }
        for (const auto& [key, cnt] : edges) {
            const int total = cnt.first + cnt.second;
            if (total == 1) ++c.openEdges;
            else if (total == 2) c.flippedEdges += cnt.first != 1 ? 1 : 0;
            else ++c.nonManifoldEdges;
        }
        out.push_back(c);
    }
    return out;
}

Result<std::string> meshFileBytes(const std::vector<ExportMesh>& meshes, const MeshFileOptions& options) {
    if (meshes.empty()) return Error("EXPORT_NO_BODIES");
    if (options.fileFormat == MeshFileFormat::Obj) return objBytes(meshes, options.mtlName).first;
    if (options.fileFormat == MeshFileFormat::Gltf) return glbBytes(meshes);
    if (options.fileFormat == MeshFileFormat::Stl) {
        std::vector<BodyMesh> ms;
        for (const auto& e : meshes) ms.push_back(moved(e));
        return stlBytes(ms, options.stlFormat);
    }
    const Model3mfLooks looks = model3mfLooks(meshes);
    const std::string types =
        std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?><Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                    "<Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>") +
        (looks.pictures.empty() ? "" : "<Default Extension=\"png\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodeltexture\"/>") +
        "</Types>";
    const std::string rels =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/></Relationships>";
    std::vector<std::pair<std::string, std::string>> parts{{"[Content_Types].xml", types}, {"_rels/.rels", rels},
                                                           {"3D/3dmodel.model", model3mf(meshes, options, looks)}};
    if (!looks.pictures.empty()) {
        std::string mrels = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
        for (size_t i = 0; i < looks.pictures.size(); ++i)
            mrels += "<Relationship Target=\"/" + texturePart(looks.pictures[i].first) + "\" Id=\"tex" + std::to_string(i) +
                     "\" Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dtexture\"/>";
        mrels += "</Relationships>";
        for (const auto& [ref, l] : looks.pictures) parts.emplace_back(texturePart(ref), detail::picturePng(*l, ref));
        parts.emplace_back("3D/_rels/3dmodel.model.rels", mrels);
    }
    return zipStored(parts);
}

Status writeMeshFile(const std::string& path, const std::vector<ExportMesh>& meshes, const MeshFileOptions& options) {
    if (options.fileFormat == MeshFileFormat::Obj) {
        if (meshes.empty()) return Error("EXPORT_NO_BODIES");
        const auto p = std::filesystem::u8path(path);
        const auto stem = p.stem().u8string();
        const std::string mtl = std::string(stem.begin(), stem.end()) + ".mtl";
        ObjFiles f = objFiles(meshes, mtl);
        if (!f.mtl.empty()) {
            const auto lp = (p.parent_path() / std::filesystem::u8path(mtl)).u8string();
            if (auto s = writeFileAtomic(std::string(lp.begin(), lp.end()), f.mtl); !s) return s;
        }
        for (const auto& [name, png] : f.images) {
            const auto ip = (p.parent_path() / std::filesystem::u8path(name)).u8string();
            if (auto s = writeFileAtomic(std::string(ip.begin(), ip.end()), png); !s) return s;
        }
        return writeFileAtomic(path, f.obj);
    }
    auto bytes = meshFileBytes(meshes, options);
    if (!bytes) return bytes.error();
    return writeFileAtomic(path, *bytes);
}

}
