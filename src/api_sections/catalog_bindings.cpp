// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_sections/sections.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::Plane> {
    static constexpr const char* title = "Plane";
    static constexpr auto list = std::make_tuple(field("origin", &construe::Plane::origin), field("x", &construe::Plane::x), field("y", &construe::Plane::y), field("normal", &construe::Plane::normal));
};
template <>
struct Fields<construe::api_sections::SectionInfo> {
    static constexpr const char* title = "api_sections::SectionInfo";
    static constexpr auto list = std::make_tuple(field("id", &construe::api_sections::SectionInfo::id), field("name", &construe::api_sections::SectionInfo::name), field("def", &construe::api_sections::SectionInfo::def), field("hidden", &construe::api_sections::SectionInfo::hidden), field("error", &construe::api_sections::SectionInfo::error));
};
template <>
struct Fields<construe::exchange::BodyMesh> {
    static constexpr const char* title = "exchange::BodyMesh";
    static constexpr auto list = std::make_tuple(field("bodyId", &construe::exchange::BodyMesh::bodyId), field("positions", &construe::exchange::BodyMesh::positions), field("normals", &construe::exchange::BodyMesh::normals), field("triangles", &construe::exchange::BodyMesh::triangles), field("faceRanges", &construe::exchange::BodyMesh::faceRanges), field("edges", &construe::exchange::BodyMesh::edges), field("vertices", &construe::exchange::BodyMesh::vertices), field("failedFaces", &construe::exchange::BodyMesh::failedFaces), field("chordTol", &construe::exchange::BodyMesh::chordTol));
};
template <>
struct Fields<construe::exchange::EdgePolylines> {
    static constexpr const char* title = "exchange::EdgePolylines";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::EdgePolylines::name), field("polylines", &construe::exchange::EdgePolylines::polylines));
};
template <>
struct Fields<construe::exchange::FaceRange> {
    static constexpr const char* title = "exchange::FaceRange";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::FaceRange::name), field("firstTriangle", &construe::exchange::FaceRange::firstTriangle), field("count", &construe::exchange::FaceRange::count));
};
template <>
struct Fields<construe::exchange::VertexPos> {
    static constexpr const char* title = "exchange::VertexPos";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::VertexPos::name), field("position", &construe::exchange::VertexPos::position));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_sections;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "sections";
    t.commands.push_back({"sections.addSection", false, {param<::construe::Json>("def", true), param<std::optional<std::string>>("name", false), param<std::vector<::construe::Json>>("aux", false)}, resultSchema<Result<std::string>>(),
                          "`addSection(def, name?, aux?) -> FeatureId` — Вход по правилам выше → разрез добавлен в конец `sections`: ID из счётчика `feature`, имя — `name` (без краевых пробелов, непустое) или по умолчанию (doc.md §2.12); шаг `undo.addSection` (`params.name`); `aux` — принадлежащие плоскости разреза (ниже) Ошибки: `API_NOT_PART`, `API_INVALID_DEFINITION`, `API_NOT_FOUND`, `DOC_BAD_REF_KIND`, `EXPR_SYNTAX`, `API_INVALID_NAME`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).addSection(arg<::construe::Json>(p, "def"), (p.contains("name") ? arg<std::optional<std::string>>(p, "name") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("aux") ? arg<std::vector<::construe::Json>>(p, "aux") : []() -> std::vector<::construe::Json> { return {}; }()))); }, false});
    t.commands.push_back({"sections.updateSection", false, {param<std::string>("id", true), param<::construe::Json>("def", true), param<std::vector<::construe::Json>>("aux", false)}, resultSchema<::construe::Status>(),
                          "`updateSection(id, def, aux?)` — Разрез существует → поля (кроме `id`, `name`) заменены; без изменений — ничего не происходит; иначе шаг `undo.editSection`; принадлежащие плоскости — ниже Ошибки: Как у `addSection`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).updateSection(arg<std::string>(p, "id"), arg<::construe::Json>(p, "def"), (p.contains("aux") ? arg<std::vector<::construe::Json>>(p, "aux") : []() -> std::vector<::construe::Json> { return {}; }()))); }, false});
    t.commands.push_back({"sections.deleteSection", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`deleteSection(id)` — → удалён вместе с принадлежащими ему плоскостями, на которые больше никто не ссылается (ниже); шаг `undo.deleteSection` Ошибки: `API_NOT_FOUND`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).deleteSection(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"sections.renameSection", false, {param<std::string>("id", true), param<std::string>("name", true)}, resultSchema<::construe::Status>(),
                          "`renameSection(id, name)` — `name` непусто после удаления краевых пробелов → имя заменено; шаг `undo.renameSection` Ошибки: `API_NOT_FOUND`, `API_INVALID_NAME`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).renameSection(arg<std::string>(p, "id"), arg<std::string>(p, "name"))); }, false});
    t.commands.push_back({"sections.setSectionHidden", false, {param<std::string>("id", true), param<bool>("hidden", true)}, resultSchema<::construe::Status>(),
                          "`setSectionHidden(id, hidden)` — → `hidden` записан (`false` — поле удалено); без изменений — ничего; шаг `undo.sectionVisibility` Ошибки: `API_NOT_FOUND`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).setSectionHidden(arg<std::string>(p, "id"), arg<bool>(p, "hidden"))); }, false});
    t.commands.push_back({"sections.sections", true, {}, resultSchema<std::vector<::construe::api_sections::SectionInfo>>(),
                          "`sections()` — Разрезы активного элемента в порядке документа: `{id, name, def: SectionDef, status}`; `status` — по состоянию `final` (sections.md §5): `\"ok\"`, `\"hidden\"` или `Error`",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_sections::Sections(s).sections()); }, false});
    t.commands.push_back({"sections.sectionStatus", true, {param<::construe::Json>("def", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<std::optional<::construe::Error>>>(),
                          "`sectionStatus(def, ref)` — Статус разреза `def` (не обязательно из документа) в состоянии (sections.md §5) — для панели разреза Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).sectionStatus(arg<::construe::Json>(p, "def"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"sections.sectionPlane", true, {param<::construe::Json>("def", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<::construe::Plane>>(),
                          "`sectionPlane(def, ref)` — Плоскость разреза плоскостью после смещения и обращения (sections.md §3.1 пп. 1–3; нормаль — в отрезаемую сторону) — для манипулятора смещения панели; разрез по эскизу или ошибка разрешения — ошибка статуса (§5 sections.md) Ошибки: `API_STATE_UNAVAILABLE`, `SECTION_*`, `EXPR_*`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).sectionPlane(arg<::construe::Json>(p, "def"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"sections.cutAwayBySections", true, {param<std::vector<::construe::Json>>("defs", true), param<::construe::Point3>("p", true), param<std::string>("face", true)}, resultSchema<bool>(),
                          "`cutAwayBySections(defs, p, face) -> bool` — Точка активного элемента отрезана показанными разрезами `defs` — правило pmi.md §2.5 п. 2 (видимость обозначения в 3D-виде)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).cutAwayBySections(arg<std::vector<::construe::Json>>(p, "defs"), arg<::construe::Point3>(p, "p"), arg<std::string>(p, "face"))); }, false});
    t.commands.push_back({"sections.sectionTessellation", false, {param<std::string>("bodyId", true), param<::construe::api::StateRef>("ref", true), param<::construe::kernel::TessParams>("params", true), param<std::vector<::construe::Json>>("defs", true), param<double>("acceptChordTol", false)}, resultSchema<Result<::construe::exchange::BodyMesh>>(),
                          "`sectionTessellation(bodyId, ref, params, defs: list<SectionDef>, acceptChordTol?)` — Сетка тела, разрезанного разрезами `defs` (клиент передаёт включённые разрезы документа, в панели — с редактируемым), sections.md §4: `BodyMesh` (api_geometry.md §5.2) с пустыми именами граней сечения и рёбер контура; тело отрезано полностью — `BodyMesh` без граней; `defs` без действующих разрезов — как `tessellation`; разрезы с ошибкой пропускаются Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`, `KERNEL_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sections::Sections(s).sectionTessellation(arg<std::string>(p, "bodyId"), arg<::construe::api::StateRef>(p, "ref"), arg<::construe::kernel::TessParams>(p, "params"), arg<std::vector<::construe::Json>>(p, "defs"), (p.contains("acceptChordTol") ? arg<double>(p, "acceptChordTol") : []() -> double { return 0; }()))); }, false});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("sections"); }
} registration;

}
