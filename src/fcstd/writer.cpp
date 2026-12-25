// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/writer.h"

#include "io_mesh/zip.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

namespace construe::fcstd::write {

std::string num(double v) {
    if (!std::isfinite(v)) v = 0;
    char buf[400];
    auto r = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::fixed, 16);
    std::string s(buf, r.ptr);
    if (s[0] == '-' && s.find_first_not_of("-0.") == std::string::npos) s.erase(0, 1);
    return s;
}

std::string attr(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (unsigned char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break;
            case '\n': o += "&#10;"; break;
            case '\r': o += "&#13;"; break;
            case '\t': o += "&#9;"; break;
            default:
                if (c < 0x20) continue;
                o += char(c);
        }
    }
    return o;
}

namespace {

const std::string IND = "                    ";

}

Prop dynamic(Prop p, const std::string& group) {
    p.group = group;
    return p;
}

Prop string(const std::string& name, const std::string& value, const std::string& type) {
    return {name, type, IND + "<String value=\"" + attr(value) + "\"/>\n"};
}

Prop boolean(const std::string& name, bool value) {
    return {name, "App::PropertyBool", IND + "<Bool value=\"" + (value ? "true" : "false") + "\"/>\n"};
}

Prop integer(const std::string& name, long long value, const std::string& type) {
    return {name, type, IND + "<Integer value=\"" + std::to_string(value) + "\"/>\n"};
}

Prop real(const std::string& name, double value, const std::string& type) {
    return {name, type, IND + "<Float value=\"" + num(value) + "\"/>\n"};
}

Prop enumeration(const std::string& name, int index, const std::vector<std::string>& items) {
    std::string x = IND + "<Integer value=\"" + std::to_string(index) + "\"" + (items.empty() ? "" : " CustomEnum=\"true\"") + "/>\n";
    if (!items.empty()) {
        x += IND + "<CustomEnumList count=\"" + std::to_string(items.size()) + "\">\n";
        for (const auto& i : items) x += IND + "    <Enum value=\"" + attr(i) + "\"/>\n";
        x += IND + "</CustomEnumList>\n";
    }
    return {name, "App::PropertyEnumeration", x};
}

Prop link(const std::string& name, const std::string& object, const std::string& type) {
    return {name, type, IND + "<Link value=\"" + attr(object) + "\"/>\n"};
}

Prop linkList(const std::string& name, const std::vector<std::string>& objects, const std::string& type) {
    std::string x = IND + "<LinkList count=\"" + std::to_string(objects.size()) + "\">\n";
    for (const auto& o : objects) x += IND + "    <Link value=\"" + attr(o) + "\"/>\n";
    x += IND + "</LinkList>\n";
    return {name, type, x};
}

Prop linkSub(const std::string& name, const std::string& object, const std::vector<std::string>& subs) {
    std::string x = IND + "<LinkSub value=\"" + attr(object) + "\" count=\"" + std::to_string(subs.size()) + "\">\n";
    for (const auto& s : subs)
        x += IND + "    <Sub value=\"" + attr(s) + "\"" + (s.rfind(";", 0) == 0 ? " shadow=\"" + attr(s) + "\"" : std::string()) + "/>\n";
    x += IND + "</LinkSub>\n";
    return {name, "App::PropertyLinkSub", x};
}

Prop linkSubList(const std::string& name, const std::vector<std::pair<std::string, std::string>>& items) {
    std::vector<LinkSubItem> list;
    for (const auto& [o, s] : items) list.push_back({o, s, {}});
    return linkSubItems(name, list);
}

Prop linkSubItems(const std::string& name, const std::vector<LinkSubItem>& items) {
    std::string x = IND + "<LinkSubList count=\"" + std::to_string(items.size()) + "\">\n";
    for (const auto& i : items)
        x += IND + "    <Link obj=\"" + attr(i.object) + "\" sub=\"" + attr(i.sub) + "\"" +
             (i.shadow.empty() ? std::string() : " shadow=\"" + attr(i.shadow) + "\"") + "/>\n";
    x += IND + "</LinkSubList>\n";
    return {name, "App::PropertyLinkSubList", x};
}

namespace {
const std::string TAG_OPEN = "{{tag:";
const std::string TAG_CLOSE = "}}";
}

std::string tagToken(const std::string& object) { return TAG_OPEN + object + TAG_CLOSE; }

std::string resolveTags(const std::string& xml, const std::vector<Object>& objects) {
    if (xml.find(TAG_OPEN) == std::string::npos) return xml;
    std::map<std::string, size_t> id;
    for (size_t i = 0; i < objects.size(); ++i) id[objects[i].name] = i + 1;
    std::string out;
    size_t at = 0;
    for (size_t a = xml.find(TAG_OPEN); a != std::string::npos; a = xml.find(TAG_OPEN, at)) {
        const size_t b = xml.find(TAG_CLOSE, a + TAG_OPEN.size());
        if (b == std::string::npos) break;
        out.append(xml, at, a - at);
        auto it = id.find(xml.substr(a + TAG_OPEN.size(), b - a - TAG_OPEN.size()));
        char buf[32];
        std::snprintf(buf, sizeof buf, "%zx", it == id.end() ? size_t(0) : it->second);
        out += buf;
        at = b + TAG_CLOSE.size();
    }
    out.append(xml, at, std::string::npos);
    return out;
}

Placement frame(const Point3& origin, const Vec3& x, const Vec3& y) {
    Eigen::Matrix3d R;
    R.col(0) = x.normalized();
    R.col(1) = y.normalized();
    R.col(2) = R.col(0).cross(R.col(1));
    Placement p;
    p.base = origin;
    p.rotation = Eigen::Quaterniond(R).normalized();
    const auto& q = p.rotation.coeffs();
    bool flip = q.w() < 0;
    if (std::abs(q.w()) < 1e-15) {
        for (int i = 0; i < 3; ++i)
            if (std::abs(q[i]) > 1e-15) {
                flip = q[i] < 0;
                break;
            }
    }
    if (flip) p.rotation.coeffs() = -p.rotation.coeffs();
    return p;
}

Prop placement(const std::string& name, const Placement& p, const std::string& type) {
    const auto& q = p.rotation;
    double angle = 2 * std::acos(std::clamp(q.w(), -1.0, 1.0));
    Vec3 axis(q.x(), q.y(), q.z());
    if (axis.norm() < 1e-15) axis = Vec3::UnitZ(), angle = 0;
    else axis.normalize();
    std::string x = IND + "<PropertyPlacement Px=\"" + num(p.base.x()) + "\" Py=\"" + num(p.base.y()) + "\" Pz=\"" + num(p.base.z()) +
                    "\" Q0=\"" + num(q.x()) + "\" Q1=\"" + num(q.y()) + "\" Q2=\"" + num(q.z()) + "\" Q3=\"" + num(q.w()) +
                    "\" A=\"" + num(angle) + "\" Ox=\"" + num(axis.x()) + "\" Oy=\"" + num(axis.y()) + "\" Oz=\"" + num(axis.z()) + "\"/>\n";
    return {name, type, x};
}

Prop vector(const std::string& name, const Vec3& v) {
    return {name, "App::PropertyVector",
            IND + "<PropertyVector valueX=\"" + num(v.x()) + "\" valueY=\"" + num(v.y()) + "\" valueZ=\"" + num(v.z()) + "\"/>\n"};
}

Prop shape(const std::string& name, const std::string& file) {
    return {name, "Part::PropertyPartShape", IND + "<Part file=\"" + attr(file) + "\"/>\n"};
}

Prop expressions(const std::vector<std::pair<std::string, std::string>>& items) {
    std::string x = IND + "<ExpressionEngine count=\"" + std::to_string(items.size()) + "\">\n";
    for (const auto& [p, e] : items) x += IND + "    <Expression path=\"" + attr(p) + "\" expression=\"" + attr(e) + "\"/>\n";
    x += IND + "</ExpressionEngine>\n";
    return {"ExpressionEngine", "App::PropertyExpressionEngine", x};
}

Prop cells(const std::vector<Cell>& list) {
    std::string x = IND + "<Cells Count=\"" + std::to_string(list.size()) + "\" xlink=\"1\">\n";
    x += IND + "    <XLinks count=\"0\">\n" + IND + "    </XLinks>\n";
    for (const auto& c : list) {
        x += IND + "    <Cell address=\"" + attr(c.address) + "\" content=\"" + attr(c.content) + "\"";
        if (!c.alias.empty()) x += " alias=\"" + attr(c.alias) + "\"";
        x += " />\n";
    }
    x += IND + "</Cells>\n";
    return {"cells", "Spreadsheet::PropertySheet", x};
}

Prop raw(const std::string& name, const std::string& type, const std::string& xml) { return {name, type, xml}; }

Prop floatList(const std::string& name, const std::string& file) {
    return {name, "App::PropertyFloatList", IND + "<FloatList file=\"" + attr(file) + "\"/>\n"};
}

std::string floatListBytes(const std::vector<double>& values) {
    std::string out;
    auto put = [&](uint64_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) out += char((v >> (8 * i)) & 0xFF);
    };
    put(values.size(), 4);
    for (double d : values) {
        uint64_t bits = 0;
        std::memcpy(&bits, &d, sizeof bits);
        put(bits, 8);
    }
    return out;
}

bool Names::taken(const std::string& name) const { return used.count(name) > 0; }

std::string Names::take(const std::string& base) {
    if (!used.count(base)) {
        used[base] = 1;
        return base;
    }
    for (int n = 1;; ++n) {
        std::string s = std::to_string(n);
        while (s.size() < 3) s = "0" + s;
        if (!used.count(base + s)) {
            used[base + s] = 1;
            return base + s;
        }
    }
}

namespace {

const char* PROGRAM_VERSION = "1.1R0 (construe)";

}

std::string documentXml(const std::string& label, const std::vector<Object>& objects) {
    std::string x = "<?xml version='1.0' encoding='utf-8'?>\n";
    x += "<!--\n FreeCAD Document, see https://www.freecad.org for more information...\n-->\n";
    x += std::string("<Document SchemaVersion=\"4\" ProgramVersion=\"") + PROGRAM_VERSION + "\" FileVersion=\"1\">\n";
    x += "    <Properties Count=\"3\" TransientCount=\"0\">\n";
    x += "        <Property name=\"CreatedBy\" type=\"App::PropertyString\">\n            <String value=\"construe\"/>\n        </Property>\n";
    x += "        <Property name=\"Label\" type=\"App::PropertyString\">\n            <String value=\"" + attr(label) + "\"/>\n        </Property>\n";
    x += "        <Property name=\"UseHasher\" type=\"App::PropertyBool\">\n            <Bool value=\"false\"/>\n        </Property>\n";
    x += "    </Properties>\n";
    x += "    <Objects Count=\"" + std::to_string(objects.size()) + "\">\n";
    for (size_t i = 0; i < objects.size(); ++i)
        x += "        <Object type=\"" + attr(objects[i].type) + "\" name=\"" + attr(objects[i].name) + "\" id=\"" +
             std::to_string(i + 1) + "\" />\n";
    x += "    </Objects>\n";
    x += "    <ObjectData Count=\"" + std::to_string(objects.size()) + "\">\n";
    for (const auto& o : objects) {
        x += "        <Object name=\"" + attr(o.name) + "\"" + (o.extensions.empty() ? "" : " Extensions=\"True\"") + ">\n";
        if (!o.extensions.empty()) {
            x += "            <Extensions Count=\"" + std::to_string(o.extensions.size()) + "\">\n";
            for (const auto& e : o.extensions) {
                const size_t c = e.rfind(':');
                const std::string en = c == std::string::npos ? e : e.substr(c + 1);
                x += "                <Extension type=\"" + attr(e) + "\" name=\"" + attr(en) + "\">\n                </Extension>\n";
            }
            x += "            </Extensions>\n";
        }
        std::vector<Prop> props = o.props;
        props.push_back(boolean("Visibility", o.visible));
        x += "            <Properties Count=\"" + std::to_string(props.size()) + "\" TransientCount=\"0\">\n";
        for (const auto& p : props) {
            x += "                <Property name=\"" + attr(p.name) + "\" type=\"" + attr(p.type) + "\"" +
                 (p.group.empty() ? std::string() : " group=\"" + attr(p.group) + "\" doc=\"\" attr=\"0\" ro=\"0\" hide=\"0\"") + ">\n";
            x += p.xml;
            x += "                </Property>\n";
        }
        x += "            </Properties>\n";
        x += "        </Object>\n";
    }
    x += "    </ObjectData>\n";
    x += "</Document>\n";
    return resolveTags(x, objects);
}

std::string materialListBytes(const std::vector<uint32_t>& colors) {
    std::string b;
    auto u32 = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i) b.push_back(char((v >> (8 * i)) & 0xff));
    };
    auto f32 = [&](float f) {
        uint32_t v;
        std::memcpy(&v, &f, 4);
        u32(v);
    };
    u32(uint32_t(colors.size()));
    for (uint32_t rgb : colors) {
        u32(0x555555ffu), u32((rgb << 8) | 0xffu), u32(0x888888ffu), u32(0x000000ffu);
        f32(0.9f), f32(0.0f);
    }
    for (size_t i = 0; i < colors.size(); ++i) u32(0), u32(0), u32(0);
    return b;
}

std::string appearanceFile(size_t i) { return "ShapeAppearance" + (i == 0 ? std::string() : std::to_string(i)); }

std::string guiDocumentXml(const std::vector<Object>& objects) {
    std::string x = "<?xml version='1.0' encoding='utf-8'?>\n";
    x += "<Document SchemaVersion=\"1\">\n";
    x += "    <ViewProviderData Count=\"" + std::to_string(objects.size()) + "\">\n";
    size_t colored = 0;
    for (const auto& o : objects) {
        x += "        <ViewProvider name=\"" + attr(o.name) + "\">\n";
        const int count = 1 + (o.colors.empty() ? 0 : 1) + (o.linkColor ? 2 : 0);
        x += "            <Properties Count=\"" + std::to_string(count) + "\" TransientCount=\"0\">\n";
        if (o.linkColor) {
            x += "                <Property name=\"OverrideMaterial\" type=\"App::PropertyBool\">\n";
            x += "                    <Bool value=\"true\"/>\n";
            x += "                </Property>\n";
            x += "                <Property name=\"ShapeMaterial\" type=\"App::PropertyMaterial\">\n";
            x += "                    <PropertyMaterial ambientColor=\"" + std::to_string(0x555555ffu) + "\" diffuseColor=\"" +
                 std::to_string((*o.linkColor << 8) | 0xffu) + "\" specularColor=\"" + std::to_string(0x888888ffu) +
                 "\" emissiveColor=\"" + std::to_string(0x000000ffu) +
                 "\" shininess=\"0.9000000000000000\" transparency=\"0.0000000000000000\" image=\"\" imagePath=\"\" uuid=\"\"/>\n";
            x += "                </Property>\n";
        }
        if (!o.colors.empty()) {
            x += "                <Property name=\"ShapeAppearance\" type=\"App::PropertyMaterialList\">\n";
            x += "                    <MaterialList file=\"" + appearanceFile(colored++) + "\" version=\"3\"/>\n";
            x += "                </Property>\n";
        }
        x += "                <Property name=\"Visibility\" type=\"App::PropertyBool\">\n";
        x += std::string("                    <Bool value=\"") + (o.visible ? "true" : "false") + "\"/>\n";
        x += "                </Property>\n";
        x += "            </Properties>\n";
        x += "        </ViewProvider>\n";
    }
    x += "    </ViewProviderData>\n";
    x += "    <Camera settings=\"\"/>\n";
    x += "</Document>\n";
    return x;
}

std::string container(const std::vector<Object>& objects, const std::string& label, const std::map<std::string, std::string>& parts) {
    std::vector<std::pair<std::string, std::string>> list;
    list.push_back({"Document.xml", documentXml(label, objects)});
    list.push_back({"GuiDocument.xml", guiDocumentXml(objects)});
    std::set<std::string> done;
    for (const auto& o : objects)
        for (const auto& p : o.props)
            for (size_t a = p.xml.find("file=\""); a != std::string::npos; a = p.xml.find("file=\"", a + 6)) {
                const size_t b = p.xml.find('"', a + 6);
                const std::string file = p.xml.substr(a + 6, b - a - 6);
                auto it = parts.find(file);
                if (it == parts.end() || !done.insert(file).second) continue;
                list.push_back({file, it->second});
            }
    size_t colored = 0;
    for (const auto& o : objects)
        if (!o.colors.empty()) list.push_back({appearanceFile(colored++), materialListBytes(o.colors)});
    return exchange::zipStored(list);
}

}
