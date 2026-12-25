// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_geom/math.h"
#include "fcstd/fcstd_export.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::fcstd::write {

CONSTRUE_FCSTD_API std::string num(double v);
CONSTRUE_FCSTD_API std::string attr(const std::string& s);

struct Prop {
    std::string name, type, xml;
    std::string group;
};
CONSTRUE_FCSTD_API Prop dynamic(Prop p, const std::string& group);

CONSTRUE_FCSTD_API Prop string(const std::string& name, const std::string& value, const std::string& type = "App::PropertyString");
CONSTRUE_FCSTD_API Prop boolean(const std::string& name, bool value);
CONSTRUE_FCSTD_API Prop integer(const std::string& name, long long value, const std::string& type = "App::PropertyInteger");
CONSTRUE_FCSTD_API Prop real(const std::string& name, double value, const std::string& type = "App::PropertyFloat");
CONSTRUE_FCSTD_API Prop enumeration(const std::string& name, int index, const std::vector<std::string>& items = {});
CONSTRUE_FCSTD_API Prop link(const std::string& name, const std::string& object, const std::string& type = "App::PropertyLink");
CONSTRUE_FCSTD_API Prop linkList(const std::string& name, const std::vector<std::string>& objects, const std::string& type = "App::PropertyLinkList");
CONSTRUE_FCSTD_API Prop linkSub(const std::string& name, const std::string& object, const std::vector<std::string>& subs);
CONSTRUE_FCSTD_API Prop linkSubList(const std::string& name, const std::vector<std::pair<std::string, std::string>>& items);
struct LinkSubItem {
    std::string object, sub, shadow;
};
CONSTRUE_FCSTD_API Prop linkSubItems(const std::string& name, const std::vector<LinkSubItem>& items);
CONSTRUE_FCSTD_API std::string tagToken(const std::string& object);

struct Placement {
    Vec3 base = Vec3::Zero();
    Quat rotation = Quat::Identity();
};
CONSTRUE_FCSTD_API Placement frame(const Point3& origin, const Vec3& x, const Vec3& y);
CONSTRUE_FCSTD_API Prop placement(const std::string& name, const Placement& p, const std::string& type = "App::PropertyPlacement");
CONSTRUE_FCSTD_API Prop vector(const std::string& name, const Vec3& v);
CONSTRUE_FCSTD_API Prop shape(const std::string& name, const std::string& file);
CONSTRUE_FCSTD_API Prop expressions(const std::vector<std::pair<std::string, std::string>>& items);
struct Cell {
    std::string address, content, alias;
};
CONSTRUE_FCSTD_API Prop cells(const std::vector<Cell>& list);
CONSTRUE_FCSTD_API Prop raw(const std::string& name, const std::string& type, const std::string& xml);
CONSTRUE_FCSTD_API Prop floatList(const std::string& name, const std::string& file);
CONSTRUE_FCSTD_API std::string floatListBytes(const std::vector<double>& values);

struct Object {
    std::string name, type;
    std::vector<std::string> extensions;
    std::vector<Prop> props;
    bool visible = false;
    std::vector<uint32_t> colors;
    std::optional<uint32_t> linkColor;
};

struct CONSTRUE_FCSTD_API Names {
    std::map<std::string, int> used;
    std::string take(const std::string& base);
    bool taken(const std::string& name) const;
};

CONSTRUE_FCSTD_API std::string resolveTags(const std::string& xml, const std::vector<Object>& objects);
CONSTRUE_FCSTD_API std::string documentXml(const std::string& label, const std::vector<Object>& objects);
CONSTRUE_FCSTD_API std::string guiDocumentXml(const std::vector<Object>& objects);
CONSTRUE_FCSTD_API std::string container(const std::vector<Object>& objects, const std::string& label, const std::map<std::string, std::string>& parts);

}
