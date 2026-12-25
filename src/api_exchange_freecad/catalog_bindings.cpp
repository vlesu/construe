// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_exchange_freecad/freecad.h"

namespace construe::api::catalog {

template <>
struct EnumNames<construe::exchange::ReportKind> {
    static constexpr const char* title = "exchange::ReportKind";
    static constexpr std::array<std::pair<construe::exchange::ReportKind, const char*>, 4> list{{{construe::exchange::ReportKind::Transferred, "Transferred"}, {construe::exchange::ReportKind::Approximate, "Approximate"}, {construe::exchange::ReportKind::BaseBody, "BaseBody"}, {construe::exchange::ReportKind::Skipped, "Skipped"}}};
};
template <>
struct Fields<construe::api::ElementSummary> {
    static constexpr const char* title = "api::ElementSummary";
    static constexpr auto list = std::make_tuple(field("id", &construe::api::ElementSummary::id), field("name", &construe::api::ElementSummary::name), field("kind", &construe::api::ElementSummary::kind));
};
template <>
struct Fields<construe::api_exchange_freecad::FcstdInsert> {
    static constexpr const char* title = "api_exchange_freecad::FcstdInsert";
    static constexpr auto list = std::make_tuple(field("element", &construe::api_exchange_freecad::FcstdInsert::element), field("instance", &construe::api_exchange_freecad::FcstdInsert::instance), field("entries", &construe::api_exchange_freecad::FcstdInsert::entries));
};
template <>
struct Fields<construe::api_exchange_freecad::FcstdLinkedFile> {
    static constexpr const char* title = "api_exchange_freecad::FcstdLinkedFile";
    static constexpr auto list = std::make_tuple(field("file", &construe::api_exchange_freecad::FcstdLinkedFile::file), field("path", &construe::api_exchange_freecad::FcstdLinkedFile::path), field("exists", &construe::api_exchange_freecad::FcstdLinkedFile::exists));
};
template <>
struct Fields<construe::api_exchange_freecad::FcstdOpenOptions> {
    static constexpr const char* title = "api_exchange_freecad::FcstdOpenOptions";
    static constexpr auto list = std::make_tuple(field("linked", &construe::api_exchange_freecad::FcstdOpenOptions::linked));
};
template <>
struct Fields<construe::api_exchange_freecad::FcstdReport> {
    static constexpr const char* title = "api_exchange_freecad::FcstdReport";
    static constexpr auto list = std::make_tuple(field("entries", &construe::api_exchange_freecad::FcstdReport::entries));
};
template <>
struct Fields<construe::exchange::ReportEntry> {
    static constexpr const char* title = "exchange::ReportEntry";
    static constexpr auto list = std::make_tuple(field("object", &construe::exchange::ReportEntry::object), field("label", &construe::exchange::ReportEntry::label), field("type", &construe::exchange::ReportEntry::type), field("kind", &construe::exchange::ReportEntry::kind), field("reasons", &construe::exchange::ReportEntry::reasons), field("feature", &construe::exchange::ReportEntry::feature));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_exchange_freecad;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "exchange";
    t.commands.push_back({"exchange.openFcstd", false, {param<std::string>("path", true), param<::construe::api_exchange_freecad::FcstdOpenOptions>("options", false)}, resultSchema<Result<::construe::api_exchange_freecad::FcstdReport>>(),
                          "`openFcstd(path, options?)` — Opening a.FCStd as a new unsaved document (a set — written next to the files, the main one opened).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_freecad::Freecad(s).openFcstd(arg<std::string>(p, "path"), (p.contains("options") ? arg<::construe::api_exchange_freecad::FcstdOpenOptions>(p, "options") : []() -> ::construe::api_exchange_freecad::FcstdOpenOptions { return {}; }()))); }, false});
    t.commands.push_back({"exchange.fcstdLinkedFiles", true, {param<std::string>("path", true)}, resultSchema<Result<std::vector<::construe::api_exchange_freecad::FcstdLinkedFile>>>(),
                          "`fcstdLinkedFiles(path)` — Files the assemblies of a.FCStd link to, depth-first without repeats.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_freecad::Freecad(s).fcstdLinkedFiles(arg<std::string>(p, "path"))); }, false});
    t.commands.push_back({"exchange.exportFcstd", false, {param<std::string>("path", true), param<std::optional<std::string>>("element", false)}, resultSchema<Result<::construe::api_exchange_freecad::FcstdReport>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_freecad::Freecad(s).exportFcstd(arg<std::string>(p, "path"), (p.contains("element") ? arg<std::optional<std::string>>(p, "element") : []() -> std::optional<std::string> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"exchange.fcstdElements", true, {param<std::string>("path", true)}, resultSchema<Result<std::vector<::construe::api::ElementSummary>>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_freecad::Freecad(s).fcstdElements(arg<std::string>(p, "path"))); }, false});
    t.commands.push_back({"exchange.insertFromFcstd", false, {param<std::string>("path", true), param<std::string>("element", true), param<std::optional<std::array<double, 3>>>("position", false)}, resultSchema<Result<::construe::api_exchange_freecad::FcstdInsert>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_freecad::Freecad(s).insertFromFcstd(arg<std::string>(p, "path"), arg<std::string>(p, "element"), (p.contains("position") ? arg<std::optional<std::array<double, 3>>>(p, "position") : []() -> std::optional<std::array<double, 3>> { return std::nullopt; }()))); }, false});
    t.excluded.push_back({"exchange.applyExportFcstd", "prepared"});
    t.excluded.push_back({"exchange.applyOpenFcstd", "prepared"});
    t.excluded.push_back({"exchange.prepareExportFcstd", "prepared"});
    t.excluded.push_back({"exchange.prepareOpenFcstd", "callback"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerThemePart(spec(), "api_exchange_freecad"); }
    ~Registration() { api_catalog::unregisterThemePart("exchange", "api_exchange_freecad"); }
} registration;

}
