// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.
#include "io_mesh/mesh_export.h"

#include "base_util/number_format.h"
#include "io_mesh/mesh_appearance.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

namespace construe::exchange {

namespace {

std::array<float, 3> placed(const ExportMesh& e, size_t i) {
    const auto& R = e.rotation;
    const auto& t = e.translation;
    const double x = e.mesh.positions[3 * i], y = e.mesh.positions[3 * i + 1], z = e.mesh.positions[3 * i + 2];
    return {float(R[0] * x + R[1] * y + R[2] * z + t[0]), float(R[3] * x + R[4] * y + R[5] * z + t[1]),
            float(R[6] * x + R[7] * y + R[8] * z + t[2])};
}

std::array<float, 3> unitNormal(const BodyMesh& m, size_t i, const std::array<double, 9>* R) {
    double x = i * 3 + 2 < m.normals.size() ? m.normals[3 * i] : 0, y = i * 3 + 2 < m.normals.size() ? m.normals[3 * i + 1] : 0,
           z = i * 3 + 2 < m.normals.size() ? m.normals[3 * i + 2] : 0;
    if (R) {
        const auto& r = *R;
        const double a = r[0] * x + r[1] * y + r[2] * z, b = r[3] * x + r[4] * y + r[5] * z, c = r[6] * x + r[7] * y + r[8] * z;
        x = a, y = b, z = c;
    }
    const double n = std::sqrt(x * x + y * y + z * z);
    if (!(n > 0)) return {0, 0, 1};
    return {float(x / n), float(y / n), float(z / n)};
}

std::vector<std::string> triangleColors(const ExportMesh& e) {
    std::vector<std::string> out(e.mesh.triangles.size() / 3, e.color.value_or(std::string()));
    for (const auto& fr : e.mesh.faceRanges)
        if (auto it = e.faceColors.find(fr.name); it != e.faceColors.end())
            for (uint32_t t = fr.firstTriangle; t < fr.firstTriangle + fr.count && t < out.size(); ++t) out[t] = it->second;
    return out;
}

bool collapsed(const BodyMesh& m, size_t t) {
    return collapsedTriangle(&m.positions[3 * size_t(m.triangles[3 * t])], &m.positions[3 * size_t(m.triangles[3 * t + 1])],
                             &m.positions[3 * size_t(m.triangles[3 * t + 2])]);
}

std::array<double, 3> channels(const std::string& hex) {
    unsigned r = 0, g = 0, b = 0;
    std::sscanf(hex.c_str(), "#%02x%02x%02x", &r, &g, &b);
    return {r / 255.0, g / 255.0, b / 255.0};
}

std::string materialName(const std::string& hex) { return "c_" + hex.substr(hex.empty() ? 0 : 1); }

std::string objName(const std::string& s) {
    std::string out;
    for (unsigned char c : s) out.push_back(c < 0x20 || c == 0x7F ? '_' : char(c));
    return out.empty() ? std::string("_") : out;
}

std::string jsonString(const std::string& s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') out += '\\', out += char(c);
        else if (c < 0x20) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\u%04x", unsigned(c));
            out += buf;
        } else out += char(c);
    }
    return out + "\"";
}

double linear(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }

void putBytes(std::string& s, const void* p, size_t n) { s.append(static_cast<const char*>(p), n); }

}

ObjFiles objFiles(const std::vector<ExportMesh>& meshes, const std::string& mtlName) {
    std::vector<std::string> colors;
    std::vector<const appearance::Appearance*> looks;
    std::vector<const appearance::Looks*> looksOf;
    std::vector<std::string> lookKeys;
    std::vector<std::vector<std::string>> triColor;
    std::vector<std::vector<const appearance::Appearance*>> triLook;
    auto lookIndex = [&](const appearance::Appearance* a, const appearance::Looks* l) {
        const std::string key = appearance::canonical(*a);
        for (size_t i = 0; i < lookKeys.size(); ++i)
            if (lookKeys[i] == key) return i;
        lookKeys.push_back(key), looks.push_back(a), looksOf.push_back(l);
        return lookKeys.size() - 1;
    };
    for (const auto& e : meshes) {
        triColor.push_back(triangleColors(e));
        triLook.push_back(detail::triangleAppearances(e));
        if (!triLook.back().empty()) {
            for (size_t t = 0; t < triLook.back().size(); ++t) lookIndex(triLook.back()[t], e.looks.get());
            continue;
        }
        if (e.color && std::find(colors.begin(), colors.end(), *e.color) == colors.end()) colors.push_back(*e.color);
        for (const auto& c : triColor.back())
            if (!c.empty() && std::find(colors.begin(), colors.end(), c) == colors.end()) colors.push_back(c);
    }
    const bool anyMaterial = !colors.empty() || !lookKeys.empty();
    ObjFiles out;
    std::string& obj = out.obj;
    obj = "# construe OBJ\n";
    if (anyMaterial) obj += "mtllib " + mtlName + "\n";
    size_t base = 1, baseT = 1;
    std::string current;
    bool usesDefault = false;
    for (size_t mi = 0; mi < meshes.size(); ++mi) {
        const ExportMesh& e = meshes[mi];
        const BodyMesh& m = e.mesh;
        const size_t n = m.positions.size() / 3;
        obj += "o " + objName(e.name) + "\n";
        for (size_t i = 0; i < n; ++i) {
            const auto p = placed(e, i);
            obj += "v " + formatStlNumber(p[0]) + " " + formatStlNumber(p[1]) + " " + formatStlNumber(p[2]) + "\n";
        }
        for (size_t i = 0; i < n; ++i) {
            const auto v = unitNormal(m, i, &e.rotation);
            obj += "vn " + formatStlNumber(v[0]) + " " + formatStlNumber(v[1]) + " " + formatStlNumber(v[2]) + "\n";
        }
        const bool textured = detail::anyTextured(triLook[mi]);
        const detail::UvMesh uv = textured ? detail::uvMesh(e, triLook[mi]) : detail::UvMesh{};
        for (size_t i = 0; textured && i < uv.source.size(); ++i)
            obj += "vt " + significantDigits(uv.uv[2 * i], 9) + " " + significantDigits(uv.uv[2 * i + 1], 9) + "\n";
        for (size_t t = 0; t * 3 + 2 < m.triangles.size(); ++t) {
            if (collapsed(m, t)) continue;
            std::string mat;
            if (!triLook[mi].empty()) mat = "m_" + std::to_string(lookIndex(triLook[mi][t], e.looks.get()));
            else {
                const std::string& c = triColor[mi][t];
                mat = !c.empty() ? materialName(c) : anyMaterial ? std::string("default") : std::string();
            }
            if (mat != current) obj += "usemtl " + mat + "\n";
            current = mat;
            usesDefault = usesDefault || mat == "default";
            obj += "f";
            for (int k = 0; k < 3; ++k) {
                const std::string idx = std::to_string(base + m.triangles[3 * t + size_t(k)]);
                obj += " " + idx + "/" + (textured ? std::to_string(baseT + uv.triangles[3 * t + size_t(k)]) : std::string()) + "/" + idx;
            }
            obj += "\n";
        }
        base += n;
        baseT += uv.source.size();
    }
    if (anyMaterial) {
        std::string& mtl = out.mtl;
        mtl = "# construe MTL\n";
        for (const auto& c : colors) {
            const auto ch = channels(c);
            mtl += "newmtl " + materialName(c) + "\nKd " + significantDigits(ch[0], 6) + " " + significantDigits(ch[1], 6) + " " +
                   significantDigits(ch[2], 6) + "\n";
        }
        const std::string stem = mtlName.size() > 4 ? mtlName.substr(0, mtlName.size() - 4) : mtlName;
        auto picture = [&](const appearance::Looks* l, const std::string& ref) -> std::string {
            if (!l || ref.empty()) return {};
            std::string id = ref;
            std::replace(id.begin(), id.end(), ':', '_');
            const std::string name = stem + "_" + id + ".png";
            if (std::none_of(out.images.begin(), out.images.end(), [&](const auto& x) { return x.first == name; })) {
                std::string png = detail::picturePng(*l, ref);
                if (png.empty()) return {};
                out.images.emplace_back(name, std::move(png));
            }
            return name;
        };
        for (size_t i = 0; i < looks.size(); ++i) {
            const appearance::Appearance& a = *looks[i];
            mtl += "newmtl m_" + std::to_string(i) + "\nKd";
            for (int c = 0; c < 3; ++c) mtl += " " + significantDigits(a.baseColor[size_t(c)] / 255.0, 6);
            mtl += "\nKs";
            for (int c = 0; c < 3; ++c)
                mtl += " " + significantDigits(0.04 * (1 - a.metallic) + linear(a.baseColor[size_t(c)] / 255.0) * a.metallic, 6);
            mtl += "\nNs " + std::to_string(std::lround((1 - a.roughness) * (1 - a.roughness) * 1000)) + "\nd " + significantDigits(a.opacity, 6) +
                   "\nPr " + significantDigits(a.roughness, 6) + "\nPm " + significantDigits(a.metallic, 6) + "\n";
            if (const std::string f = picture(looksOf[i], a.baseTexture); !f.empty()) mtl += "map_Kd " + f + "\n";
            if (const std::string f = picture(looksOf[i], a.roughnessMap); !f.empty()) mtl += "map_Pr " + f + "\n";
            if (const std::string f = picture(looksOf[i], a.normalMap); !f.empty()) mtl += "norm " + f + "\n";
        }
        if (usesDefault) mtl += "newmtl default\nKd 0.8 0.8 0.8\n";
    }
    return out;
}

std::pair<std::string, std::string> objBytes(const std::vector<ExportMesh>& meshes, const std::string& mtlName) {
    ObjFiles f = objFiles(meshes, mtlName);
    return {std::move(f.obj), std::move(f.mtl)};
}

std::string glbBytes(const std::vector<ExportMesh>& meshes) {
    struct Mat {
        std::string key;
        const appearance::Appearance* look = nullptr;
        const appearance::Looks* looks = nullptr;
    };
    std::vector<Mat> mats;
    auto material = [&](const std::string& c) -> int {
        if (c.empty()) return -1;
        for (size_t i = 0; i < mats.size(); ++i)
            if (mats[i].key == c && !mats[i].look) return int(i);
        mats.push_back({c, nullptr, nullptr});
        return int(mats.size()) - 1;
    };
    auto lookMaterial = [&](const appearance::Appearance* a, const appearance::Looks* looks) -> int {
        const std::string key = appearance::canonical(*a);
        for (size_t i = 0; i < mats.size(); ++i)
            if (mats[i].look && mats[i].key == key) return int(i);
        mats.push_back({key, a, looks});
        return int(mats.size()) - 1;
    };
    struct Prim {
        int material = -1;
        std::vector<uint32_t> indices;
    };
    struct GMesh {
        std::vector<float> positions, normals, uvs;
        std::vector<Prim> prims;
        bool operator==(const GMesh& o) const {
            if (positions != o.positions || normals != o.normals || uvs != o.uvs || prims.size() != o.prims.size()) return false;
            for (size_t i = 0; i < prims.size(); ++i)
                if (prims[i].material != o.prims[i].material || prims[i].indices != o.prims[i].indices) return false;
            return true;
        }
    };
    std::vector<GMesh> gmeshes;
    std::vector<int> meshOf;
    std::map<std::pair<uint32_t, size_t>, std::vector<int>> byKey;
    for (const auto& e : meshes) {
        const BodyMesh& m = e.mesh;
        GMesh g;
        const auto looks = detail::triangleAppearances(e);
        const bool textured = detail::anyTextured(looks);
        const detail::UvMesh uv = textured ? detail::uvMesh(e, looks) : detail::UvMesh{};
        const std::vector<uint32_t>& tris = textured ? uv.triangles : m.triangles;
        if (textured) {
            for (size_t i = 0; i < uv.source.size(); ++i) {
                const uint32_t sv = uv.source[i];
                g.positions.insert(g.positions.end(), m.positions.begin() + std::ptrdiff_t(3 * sv), m.positions.begin() + std::ptrdiff_t(3 * sv + 3));
                const auto v = unitNormal(m, sv, nullptr);
                g.normals.insert(g.normals.end(), v.begin(), v.end());
                g.uvs.push_back(float(uv.uv[2 * i]));
                g.uvs.push_back(float(1 - uv.uv[2 * i + 1]));
            }
        } else {
            g.positions = m.positions;
            const size_t n = m.positions.size() / 3;
            for (size_t i = 0; i < n; ++i) {
                const auto v = unitNormal(m, i, nullptr);
                g.normals.insert(g.normals.end(), v.begin(), v.end());
            }
        }
        const auto tc = triangleColors(e);
        for (size_t t = 0; t * 3 + 2 < m.triangles.size(); ++t) {
            if (collapsed(m, t)) continue;
            const int mat = !looks.empty() ? lookMaterial(looks[t], e.looks.get()) : material(tc[t]);
            auto it = std::find_if(g.prims.begin(), g.prims.end(), [&](const Prim& p) { return p.material == mat; });
            if (it == g.prims.end()) it = g.prims.insert(g.prims.end(), Prim{mat, {}});
            it->indices.insert(it->indices.end(), tris.begin() + std::ptrdiff_t(3 * t), tris.begin() + std::ptrdiff_t(3 * t + 3));
        }
        if (g.prims.empty()) {
            meshOf.push_back(-1);
            continue;
        }
        std::string raw(reinterpret_cast<const char*>(g.positions.data()), g.positions.size() * sizeof(float));
        const std::pair<uint32_t, size_t> key{crc32(raw), g.positions.size() * 31 + g.prims.size()};
        int found = -1;
        for (int c : byKey[key])
            if (gmeshes[size_t(c)] == g) found = c;
        if (found < 0) {
            found = int(gmeshes.size());
            byKey[key].push_back(found);
            gmeshes.push_back(std::move(g));
        }
        meshOf.push_back(found);
    }
    std::string bin, views, accessors, jmeshes;
    int nView = 0;
    auto addView = [&](const void* p, size_t bytes, int target) {
        const size_t off = bin.size();
        putBytes(bin, p, bytes);
        views += std::string(nView ? "," : "") + "{\"buffer\":0,\"byteOffset\":" + std::to_string(off) + ",\"byteLength\":" + std::to_string(bytes) +
                 ",\"target\":" + std::to_string(target) + "}";
        return nView++;
    };
    int nAcc = 0;
    auto addAccessor = [&](int view, int componentType, size_t count, const char* type, const std::string& extra) {
        accessors += std::string(nAcc ? "," : "") + "{\"bufferView\":" + std::to_string(view) + ",\"componentType\":" + std::to_string(componentType) +
                     ",\"count\":" + std::to_string(count) + ",\"type\":\"" + type + "\"" + extra + "}";
        return nAcc++;
    };
    for (size_t gi = 0; gi < gmeshes.size(); ++gi) {
        const GMesh& g = gmeshes[gi];
        const size_t n = g.positions.size() / 3;
        std::array<float, 3> lo{0, 0, 0}, hi{0, 0, 0};
        for (size_t i = 0; i < n; ++i)
            for (size_t k = 0; k < 3; ++k) {
                const float v = g.positions[3 * i + k];
                if (i == 0 || v < lo[k]) lo[k] = v;
                if (i == 0 || v > hi[k]) hi[k] = v;
            }
        auto vec = [](const std::array<float, 3>& a) {
            return "[" + formatStlNumber(a[0]) + "," + formatStlNumber(a[1]) + "," + formatStlNumber(a[2]) + "]";
        };
        const int pos = addAccessor(addView(g.positions.data(), g.positions.size() * 4, 34962), 5126, n, "VEC3",
                                    ",\"min\":" + vec(lo) + ",\"max\":" + vec(hi));
        const int nor = addAccessor(addView(g.normals.data(), g.normals.size() * 4, 34962), 5126, n, "VEC3", "");
        const int tex = g.uvs.empty() ? -1 : addAccessor(addView(g.uvs.data(), g.uvs.size() * 4, 34962), 5126, n, "VEC2", "");
        std::string prims;
        for (size_t pi = 0; pi < g.prims.size(); ++pi) {
            const Prim& p = g.prims[pi];
            const int idx = addAccessor(addView(p.indices.data(), p.indices.size() * 4, 34963), 5125, p.indices.size(), "SCALAR", "");
            prims += std::string(pi ? "," : "") + "{\"attributes\":{\"POSITION\":" + std::to_string(pos) + ",\"NORMAL\":" + std::to_string(nor) +
                     (tex >= 0 ? ",\"TEXCOORD_0\":" + std::to_string(tex) : std::string()) + "},\"indices\":" + std::to_string(idx) + (p.material >= 0 ? ",\"material\":" + std::to_string(p.material) : std::string()) +
                     ",\"mode\":4}";
        }
        jmeshes += std::string(gi ? "," : "") + "{\"primitives\":[" + prims + "]}";
    }
    std::string nodes = "{\"name\":\"construe\",\"rotation\":[-0.70710678118654757,0,0,0.70710678118654757],\"scale\":[0.001,0.001,0.001],\"children\":[";
    for (size_t i = 0; i < meshes.size(); ++i) nodes += (i ? "," : "") + std::to_string(i + 1);
    nodes += "]}";
    for (size_t i = 0; i < meshes.size(); ++i) {
        const auto& R = meshes[i].rotation;
        const auto& t = meshes[i].translation;
        nodes += ",{\"name\":" + jsonString(meshes[i].name);
        if (meshOf[i] >= 0) nodes += ",\"mesh\":" + std::to_string(meshOf[i]);
        const bool identity = R == std::array<double, 9>{1, 0, 0, 0, 1, 0, 0, 0, 1} && t == std::array<double, 3>{0, 0, 0};
        if (!identity) {
            const std::array<double, 16> mtx{R[0], R[3], R[6], 0, R[1], R[4], R[7], 0, R[2], R[5], R[8], 0, t[0], t[1], t[2], 1};
            nodes += ",\"matrix\":[";
            for (size_t k = 0; k < mtx.size(); ++k) nodes += (k ? "," : "") + roundTrip(mtx[k]);
            nodes += "]";
        }
        nodes += "}";
    }
    std::vector<std::string> images;
    std::map<std::string, int> textureOf;
    std::string jimages;
    auto texture = [&](const appearance::Looks* looks, const std::string& ref, bool metallicRoughness) -> int {
        if (!looks || ref.empty()) return -1;
        const std::string key = (metallicRoughness ? "mr:" : "im:") + ref;
        if (auto it = textureOf.find(key); it != textureOf.end()) return it->second;
        const std::string png = metallicRoughness ? detail::metallicRoughnessPng(*looks, ref) : detail::picturePng(*looks, ref);
        if (png.empty()) return textureOf[key] = -1;
        const size_t off = bin.size();
        putBytes(bin, png.data(), png.size());
        while (bin.size() % 4) bin += '\0';
        views += std::string(nView ? "," : "") + "{\"buffer\":0,\"byteOffset\":" + std::to_string(off) + ",\"byteLength\":" + std::to_string(png.size()) + "}";
        jimages += std::string(images.empty() ? "" : ",") + "{\"bufferView\":" + std::to_string(nView++) + ",\"mimeType\":\"image/png\"}";
        images.push_back(key);
        return textureOf[key] = int(images.size()) - 1;
    };
    std::string jmats;
    for (size_t i = 0; i < mats.size(); ++i) {
        if (!mats[i].look) {
            const auto ch = channels(mats[i].key);
            jmats += std::string(i ? "," : "") + "{\"name\":" + jsonString(mats[i].key) + ",\"pbrMetallicRoughness\":{\"baseColorFactor\":[" +
                     significantDigits(linear(ch[0]), 9) + "," + significantDigits(linear(ch[1]), 9) + "," + significantDigits(linear(ch[2]), 9) +
                     ",1],\"metallicFactor\":0,\"roughnessFactor\":0.5}}";
            continue;
        }
        const appearance::Appearance& a = *mats[i].look;
        const int base = texture(mats[i].looks, a.baseTexture, false);
        const int mr = texture(mats[i].looks, a.roughnessMap, true);
        const int nm = texture(mats[i].looks, a.normalMap, false);
        std::string m = "{\"name\":" + jsonString(a.name.empty() ? appearance::hexColor(a.baseColor) : a.name) + ",\"pbrMetallicRoughness\":{\"baseColorFactor\":[";
        for (int c = 0; c < 3; ++c) m += significantDigits(linear(a.baseColor[size_t(c)] / 255.0), 9) + ",";
        m += significantDigits(a.opacity, 9) + "]";
        if (base >= 0) m += ",\"baseColorTexture\":{\"index\":" + std::to_string(base) + "}";
        m += ",\"metallicFactor\":" + significantDigits(a.metallic, 9) + ",\"roughnessFactor\":" + significantDigits(a.roughness, 9);
        if (mr >= 0) m += ",\"metallicRoughnessTexture\":{\"index\":" + std::to_string(mr) + "}";
        m += "}";
        if (nm >= 0) m += ",\"normalTexture\":{\"index\":" + std::to_string(nm) + ",\"scale\":" + significantDigits(a.normalStrength.value_or(1.0), 9) + "}";
        if (a.opacity < 1) m += ",\"alphaMode\":\"BLEND\"";
        jmats += std::string(i ? "," : "") + m + "}";
    }
    std::string json = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"construe\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],\"nodes\":[" + nodes +
                       "]" +
                       (jmeshes.empty() ? std::string() : ",\"meshes\":[" + jmeshes + "]");
    if (!jmats.empty()) json += ",\"materials\":[" + jmats + "]";
    if (!images.empty()) {
        std::string jtex;
        for (size_t i = 0; i < images.size(); ++i) jtex += std::string(i ? "," : "") + "{\"sampler\":0,\"source\":" + std::to_string(i) + "}";
        json += ",\"textures\":[" + jtex + "],\"images\":[" + jimages + "],\"samplers\":[{\"wrapS\":10497,\"wrapT\":10497}]";
    }
    json += ",\"accessors\":[" + accessors + "],\"bufferViews\":[" + views + "],\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + "}]}";
    while (json.size() % 4) json += ' ';
    while (bin.size() % 4) bin += '\0';
    std::string out;
    put32(out, 0x46546C67u);
    put32(out, 2);
    put32(out, uint32_t(12 + 8 + json.size() + 8 + bin.size()));
    put32(out, uint32_t(json.size()));
    put32(out, 0x4E4F534Au);
    out += json;
    put32(out, uint32_t(bin.size()));
    put32(out, 0x004E4942u);
    out += bin;
    return out;
}

}
