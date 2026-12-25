// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_cam/cam.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api_cam::CamCheck> {
    static constexpr const char* title = "api_cam::CamCheck";
    static constexpr auto list = std::make_tuple(field("directions", &construe::api_cam::CamCheck::directions), field("remarks", &construe::api_cam::CamCheck::remarks), field("warningFaces", &construe::api_cam::CamCheck::warningFaces), field("badFaces", &construe::api_cam::CamCheck::badFaces));
};
template <>
struct Fields<construe::api_cam::CamCollision> {
    static constexpr const char* title = "api_cam::CamCollision";
    static constexpr auto list = std::make_tuple(field("setup", &construe::api_cam::CamCollision::setup), field("operation", &construe::api_cam::CamCollision::operation), field("kind", &construe::api_cam::CamCollision::kind), field("at", &construe::api_cam::CamCollision::at));
};
template <>
struct Fields<construe::api_cam::CamLibraryItem> {
    static constexpr const char* title = "api_cam::CamLibraryItem";
    static constexpr auto list = std::make_tuple(field("id", &construe::api_cam::CamLibraryItem::id), field("name", &construe::api_cam::CamLibraryItem::name), field("kind", &construe::api_cam::CamLibraryItem::kind), field("user", &construe::api_cam::CamLibraryItem::user));
};
template <>
struct Fields<construe::api_cam::CamPath> {
    static constexpr const char* title = "api_cam::CamPath";
    static constexpr auto list = std::make_tuple(field("setup", &construe::api_cam::CamPath::setup), field("operation", &construe::api_cam::CamPath::operation), field("name", &construe::api_cam::CamPath::name), field("points", &construe::api_cam::CamPath::points), field("rapid", &construe::api_cam::CamPath::rapid), field("length", &construe::api_cam::CamPath::length), field("time", &construe::api_cam::CamPath::time), field("warnings", &construe::api_cam::CamPath::warnings), field("error", &construe::api_cam::CamPath::error));
};
template <>
struct Fields<construe::api_cam::CamPaths> {
    static constexpr const char* title = "api_cam::CamPaths";
    static constexpr auto list = std::make_tuple(field("ready", &construe::api_cam::CamPaths::ready), field("operations", &construe::api_cam::CamPaths::operations));
};
template <>
struct Fields<construe::api_cam::CamRemark> {
    static constexpr const char* title = "api_cam::CamRemark";
    static constexpr auto list = std::make_tuple(field("code", &construe::api_cam::CamRemark::code), field("severity", &construe::api_cam::CamRemark::severity), field("values", &construe::api_cam::CamRemark::values), field("faces", &construe::api_cam::CamRemark::faces));
};
template <>
struct Fields<construe::api_cam::CamSimulation> {
    static constexpr const char* title = "api_cam::CamSimulation";
    static constexpr auto list = std::make_tuple(field("segments", &construe::api_cam::CamSimulation::segments), field("total", &construe::api_cam::CamSimulation::total), field("setup", &construe::api_cam::CamSimulation::setup), field("operation", &construe::api_cam::CamSimulation::operation), field("tool", &construe::api_cam::CamSimulation::tool), field("collisions", &construe::api_cam::CamSimulation::collisions), field("maxUndercut", &construe::api_cam::CamSimulation::maxUndercut), field("maxGouge", &construe::api_cam::CamSimulation::maxGouge), field("undercutAt", &construe::api_cam::CamSimulation::undercutAt), field("gougeAt", &construe::api_cam::CamSimulation::gougeAt), field("vertices", &construe::api_cam::CamSimulation::vertices), field("colors", &construe::api_cam::CamSimulation::colors), field("triangles", &construe::api_cam::CamSimulation::triangles), field("volume", &construe::api_cam::CamSimulation::volume), field("partVolume", &construe::api_cam::CamSimulation::partVolume));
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
using namespace construe::api_cam;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "cam";
    t.commands.push_back({"cam.addMachining", false, {param<std::string>("part", true), param<std::string>("machine", false)}, resultSchema<Result<std::string>>(),
                          "`addMachining(part, machine?) -> ElementId` — `part` — деталь или тело документа; `machine` — станок библиотек (нет — первый встроенный фрезерный) → новый элемент «Обработка» с записью новой обработки (cam.md §2), имя по умолчанию, в конце, активен; шаг `undo.addMachining` Ошибки: `API_NOT_FOUND`, `API_NOT_PART`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).addMachining(arg<std::string>(p, "part"), (p.contains("machine") ? arg<std::string>(p, "machine") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"cam.machining", true, {param<std::string>("id", true)}, resultSchema<Result<::construe::Json>>(),
                          "`machining(id)` — Запись обработки Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).machining(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"cam.setMachining", false, {param<std::string>("id", true), param<::construe::Json>("record", true)}, resultSchema<::construe::Status>(),
                          "`setMachining(id, record)` — Запись проверяется схемой и правилами документа (doc.md §2.4з) → заменена; без изменений — ничего; шаг `undo.editMachining` Ошибки: `API_NOT_FOUND`, `API_INVALID_DEFINITION`, `DOC_SCHEMA`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).setMachining(arg<std::string>(p, "id"), arg<::construe::Json>(p, "record"))); }, false});
    t.commands.push_back({"cam.setMachine", false, {param<std::string>("id", true), param<std::string>("machine", true)}, resultSchema<::construe::Status>(),
                          "`setMachine(id, machine)` — `machine` — станок библиотек → запись станка заменена его копией, пост — пост станка; без изменений — ничего; шаг `undo.editMachining` Ошибки: `API_NOT_FOUND`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).setMachine(arg<std::string>(p, "id"), arg<std::string>(p, "machine"))); }, false});
    t.commands.push_back({"cam.addTool", false, {param<std::string>("id", true), param<std::string>("tool", true)}, resultSchema<Result<std::string>>(),
                          "`addTool(id, tool) -> string` — `tool` — инструмент библиотек → копия в `tools` со следующим номером, `id` копии — id библиотеки, при повторе с суффиксом `-<N>`; шаг `undo.editMachining` Ошибки: `API_NOT_FOUND`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).addTool(arg<std::string>(p, "id"), arg<std::string>(p, "tool"))); }, false});
    t.commands.push_back({"cam.check", false, {param<std::string>("id", true), param<std::vector<std::string>>("directions", false)}, resultSchema<Result<::construe::api_cam::CamCheck>>(),
                          "`check(id, directions?)` — Проверка технологичности (cam.md §1): токарный станок — вокруг Z; фрезерный — по `directions`, нет — по осям установок с операциями, нет и их — выбранные; инструменты обработки, нет — библиотек; замечания с гранями стабильными именами, грани с предупреждением и с ошибкой Ошибки: `API_NOT_FOUND`, `API_NOT_PART`, `API_STATE_UNAVAILABLE`, ошибки ядра",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).check(arg<std::string>(p, "id"), (p.contains("directions") ? arg<std::vector<std::string>>(p, "directions") : []() -> std::vector<std::string> { return {}; }()))); }, false});
    t.commands.push_back({"cam.suggest", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`suggest(id)` — Деталь посчитана → установки и инструменты заменены предложением (cam.md §8.2): токарный станок — вокруг Z; фрезерный — направления по cam.md §1.2 с радиусом наименьшей концевой фрезы библиотек, инструмент — встроенный и пользователя; ссылки — стабильными именами; шаг `undo.suggestMachining` Ошибки: `API_NOT_FOUND`, `API_NOT_PART`, `API_STATE_UNAVAILABLE`, `API_DRAG_ACTIVE`, ошибки ядра",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).suggest(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"cam.paths", false, {param<std::string>("id", true)}, resultSchema<Result<::construe::api_cam::CamPaths>>(),
                          "`paths(id)` — Траектории всех установок текущей ревизии, посчитанные сейчас, `ready` Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`, `CAM_STOCK`, ошибки ядра",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).paths(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"cam.requestPaths", false, {param<std::string>("id", true)}, resultSchema<Result<::construe::api_cam::CamPaths>>(),
                          "`requestPaths(id)` — Готовые траектории текущей ревизии (как `paths`); иначе запущено фоновое задание (`runInBackground`, если его нет) и ответ — последние готовые траектории обработки с `ready = false`; запрос другой ревизии отменяет незавершённое задание Ошибки: Как `paths`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).requestPaths(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"cam.cancelPaths", false, {}, resultSchema<void>(),
                          "`cancelPaths()` — Фоновое задание траекторий отменено; нет — ничего",
                          [](api::Session& s, const Json& ) -> Result<Json> { api_cam::Cam(s).cancelPaths(); return Json(nullptr); }, false});
    t.commands.push_back({"cam.simulate", false, {param<std::string>("id", true), param<int>("limit", false), param<double>("step", false), param<double>("tolerance", false)}, resultSchema<Result<::construe::api_cam::CamSimulation>>(),
                          "`simulate(id, limit?, step?, tolerance?)` — Симуляция установок (cam.md §10) по траекториям текущей ревизии: `limit` отрезков (≤ 0 — все), шаг сетки (нет — 0,5 мм) и допуск (нет — 0,05 мм) Ошибки: Как `paths`, `API_INVALID_ARGUMENT` (`step`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).simulate(arg<std::string>(p, "id"), (p.contains("limit") ? arg<int>(p, "limit") : []() -> int { return 0; }()), (p.contains("step") ? arg<double>(p, "step") : []() -> double { return 0.5; }()), (p.contains("tolerance") ? arg<double>(p, "tolerance") : []() -> double { return 0.05; }()))); }, false});
    t.commands.push_back({"cam.program", false, {param<std::string>("id", true), param<int>("setup", true), param<std::string>("post", false), param<::construe::Json>("params", false)}, resultSchema<Result<std::string>>(),
                          "`program(id, setup, post?, params?)` — Текст программы установки с индексом `setup` постом `post` (нет — поста обработки) с параметрами (нет — обработки), cam.md §9.2 Ошибки: Как `paths`, `API_INVALID_ARGUMENT` (`setup`), `CAM_POST`, `CAM_EMPTY_PROGRAM`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).program(arg<std::string>(p, "id"), arg<int>(p, "setup"), (p.contains("post") ? arg<std::string>(p, "post") : []() -> std::string { return {}; }()), (p.contains("params") ? arg<::construe::Json>(p, "params") : []() -> ::construe::Json { return Json(); }()))); }, false});
    t.commands.push_back({"cam.exportPrograms", false, {param<std::string>("id", true), param<std::string>("dir", true), param<std::string>("post", false)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`exportPrograms(id, dir, post?) -> string[]` — `dir` — папка вывода (`outputPath`) → программа каждой установки по порядку записана в «<имя элемента> <N>.nc»; пути Ошибки: Как `program`, `API_NO_PATH`, `IO_WRITE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).exportPrograms(arg<std::string>(p, "id"), arg<std::string>(p, "dir"), (p.contains("post") ? arg<std::string>(p, "post") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"cam.exportSetupSheet", false, {param<std::string>("id", true), param<std::string>("path", true), param<std::string>("language", false), param<std::string>("png", false)}, resultSchema<::construe::Status>(),
                          "`exportSetupSheet(id, path, language?, png?)` — → карта наладки (cam.md §9.3) записана в `path`; `language` — `ru` (нет) или `en`; `png` — снимок вида Base64 Ошибки: Как `paths`, `API_NO_PATH`, `IO_WRITE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).exportSetupSheet(arg<std::string>(p, "id"), arg<std::string>(p, "path"), (p.contains("language") ? arg<std::string>(p, "language") : []() -> std::string { return "ru"; }()), (p.contains("png") ? arg<std::string>(p, "png") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"cam.partMesh", false, {param<std::string>("id", true), param<double>("chordTol", false)}, resultSchema<Result<::construe::exchange::BodyMesh>>(),
                          "`partMesh(id, chordTol?)` — Сетка показа тела детали обработки с именами граней, хорда `chordTol` (нет — 0,1 мм), угол 0,3 рад: вид элемента «Обработка» показывает деталь Ошибки: `API_NOT_FOUND`, `API_NOT_PART`, `API_STATE_UNAVAILABLE`, `KERNEL_INVALID_ARGUMENT`, ошибки ядра",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).partMesh(arg<std::string>(p, "id"), (p.contains("chordTol") ? arg<double>(p, "chordTol") : []() -> double { return 0.1; }()))); }, false});
    t.commands.push_back({"cam.machines", true, {}, resultSchema<std::vector<::construe::api_cam::CamLibraryItem>>(),
                          "`machines()` — Элементы библиотек: встроенные, затем пользователя",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_cam::Cam(s).machines()); }, false});
    t.commands.push_back({"cam.tools", true, {}, resultSchema<std::vector<::construe::api_cam::CamLibraryItem>>(),
                          "",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_cam::Cam(s).tools()); }, false});
    t.commands.push_back({"cam.posts", true, {}, resultSchema<std::vector<::construe::api_cam::CamLibraryItem>>(),
                          "",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_cam::Cam(s).posts()); }, false});
    t.commands.push_back({"cam.setUserLibrary", false, {param<std::string>("dir", true)}, resultSchema<::construe::Status>(),
                          "`setUserLibrary(dir)` — `dir` — папка библиотеки пользователя (cam.md §4.3), пусто — нет → прочитана сейчас Ошибки: `CAM_LIBRARY`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).setUserLibrary(arg<std::string>(p, "dir"))); }, false});
    t.commands.push_back({"cam.saveToUserLibrary", false, {param<::construe::Json>("item", true)}, resultSchema<::construe::Status>(),
                          "`saveToUserLibrary(item)` — Папка задана; `item` — станок (`kind` вида станка) или инструмент → записан в библиотеку пользователя вместо записи с тем же `id` Ошибки: `API_INVALID_ARGUMENT` (`library`), `CAM_RECORD`, `CAM_LIBRARY`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_cam::Cam(s).saveToUserLibrary(arg<::construe::Json>(p, "item"))); }, false});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("cam"); }
} registration;

}
