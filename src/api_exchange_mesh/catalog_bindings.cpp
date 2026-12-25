// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_exchange_mesh/mesh.h"

namespace construe::api::catalog {

template <>
struct EnumNames<construe::exchange::MeshFileFormat> {
    static constexpr const char* title = "exchange::MeshFileFormat";
    static constexpr std::array<std::pair<construe::exchange::MeshFileFormat, const char*>, 4> list{{{construe::exchange::MeshFileFormat::Stl, "Stl"}, {construe::exchange::MeshFileFormat::ThreeMf, "ThreeMf"}, {construe::exchange::MeshFileFormat::Obj, "Obj"}, {construe::exchange::MeshFileFormat::Gltf, "Gltf"}}};
};
template <>
struct EnumNames<construe::exchange::ReportKind> {
    static constexpr const char* title = "exchange::ReportKind";
    static constexpr std::array<std::pair<construe::exchange::ReportKind, const char*>, 4> list{{{construe::exchange::ReportKind::Transferred, "Transferred"}, {construe::exchange::ReportKind::Approximate, "Approximate"}, {construe::exchange::ReportKind::BaseBody, "BaseBody"}, {construe::exchange::ReportKind::Skipped, "Skipped"}}};
};
template <>
struct EnumNames<construe::exchange::StlFormat> {
    static constexpr const char* title = "exchange::StlFormat";
    static constexpr std::array<std::pair<construe::exchange::StlFormat, const char*>, 2> list{{{construe::exchange::StlFormat::Binary, "Binary"}, {construe::exchange::StlFormat::Ascii, "Ascii"}}};
};
template <>
struct EnumNames<construe::printprep::Change::Kind> {
    static constexpr const char* title = "printprep::Change::Kind";
    static constexpr std::array<std::pair<construe::printprep::Change::Kind, const char*>, 5> list{{{construe::printprep::Change::Kind::Fit, "Fit"}, {construe::printprep::Change::Kind::Thread, "Thread"}, {construe::printprep::Change::Kind::Flat, "Flat"}, {construe::printprep::Change::Kind::Hole, "Hole"}, {construe::printprep::Change::Kind::Gear, "Gear"}}};
};
template <>
struct Fields<construe::api_exchange_mesh::MeshExportOptions> {
    static constexpr const char* title = "api_exchange_mesh::MeshExportOptions";
    static constexpr auto list = std::make_tuple(field("fileFormat", &construe::api_exchange_mesh::MeshExportOptions::fileFormat), field("stlFormat", &construe::api_exchange_mesh::MeshExportOptions::stlFormat), field("chordalDeviation", &construe::api_exchange_mesh::MeshExportOptions::chordalDeviation), field("angularDeviation", &construe::api_exchange_mesh::MeshExportOptions::angularDeviation), field("element", &construe::api_exchange_mesh::MeshExportOptions::element), field("items", &construe::api_exchange_mesh::MeshExportOptions::items), field("perPart", &construe::api_exchange_mesh::MeshExportOptions::perPart), field("print", &construe::api_exchange_mesh::MeshExportOptions::print), field("csys", &construe::api_exchange_mesh::MeshExportOptions::csys), field("faces", &construe::api_exchange_mesh::MeshExportOptions::faces), field("assembly", &construe::api_exchange_mesh::MeshExportOptions::assembly), field("instances", &construe::api_exchange_mesh::MeshExportOptions::instances), field("fasteners", &construe::api_exchange_mesh::MeshExportOptions::fasteners), field("frames", &construe::api_exchange_mesh::MeshExportOptions::frames));
};
template <>
struct Fields<construe::api_exchange_mesh::MeshImportReport> {
    static constexpr const char* title = "api_exchange_mesh::MeshImportReport";
    static constexpr auto list = std::make_tuple(field("bodies", &construe::api_exchange_mesh::MeshImportReport::bodies), field("assembly", &construe::api_exchange_mesh::MeshImportReport::assembly));
};
template <>
struct Fields<construe::api_exchange_mesh::MeshImportReport::Body> {
    static constexpr const char* title = "api_exchange_mesh::MeshImportReport::Body";
    static constexpr auto list = std::make_tuple(field("element", &construe::api_exchange_mesh::MeshImportReport::Body::element), field("fitted", &construe::api_exchange_mesh::MeshImportReport::Body::fitted), field("faces", &construe::api_exchange_mesh::MeshImportReport::Body::faces), field("triangles", &construe::api_exchange_mesh::MeshImportReport::Body::triangles), field("meshFaces", &construe::api_exchange_mesh::MeshImportReport::Body::meshFaces), field("reason", &construe::api_exchange_mesh::MeshImportReport::Body::reason));
};
template <>
struct Fields<construe::api_exchange_mesh::PrintReport> {
    static constexpr const char* title = "api_exchange_mesh::PrintReport";
    static constexpr auto list = std::make_tuple(field("name", &construe::api_exchange_mesh::PrintReport::name), field("changes", &construe::api_exchange_mesh::PrintReport::changes), field("warnings", &construe::api_exchange_mesh::PrintReport::warnings));
};
template <>
struct Fields<construe::exchange::MeshCheck> {
    static constexpr const char* title = "exchange::MeshCheck";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::MeshCheck::name), field("triangles", &construe::exchange::MeshCheck::triangles), field("openEdges", &construe::exchange::MeshCheck::openEdges), field("flippedEdges", &construe::exchange::MeshCheck::flippedEdges), field("nonManifoldEdges", &construe::exchange::MeshCheck::nonManifoldEdges), field("degenerate", &construe::exchange::MeshCheck::degenerate));
};
template <>
struct Fields<construe::exchange::ReportEntry> {
    static constexpr const char* title = "exchange::ReportEntry";
    static constexpr auto list = std::make_tuple(field("object", &construe::exchange::ReportEntry::object), field("label", &construe::exchange::ReportEntry::label), field("type", &construe::exchange::ReportEntry::type), field("kind", &construe::exchange::ReportEntry::kind), field("reasons", &construe::exchange::ReportEntry::reasons), field("feature", &construe::exchange::ReportEntry::feature));
};
template <>
struct Fields<construe::exchange::StlOptions> {
    static constexpr const char* title = "exchange::StlOptions";
    static constexpr auto list = std::make_tuple(field("format", &construe::exchange::StlOptions::format), field("chordalDeviation", &construe::exchange::StlOptions::chordalDeviation), field("angularDeviation", &construe::exchange::StlOptions::angularDeviation), field("allBodies", &construe::exchange::StlOptions::allBodies), field("bodies", &construe::exchange::StlOptions::bodies));
};
template <>
struct Fields<construe::printprep::Change> {
    static constexpr const char* title = "printprep::Change";
    static constexpr auto list = std::make_tuple(field("kind", &construe::printprep::Change::kind), field("id", &construe::printprep::Change::id), field("hole", &construe::printprep::Change::hole), field("nominal", &construe::printprep::Change::nominal), field("diameters", &construe::printprep::Change::diameters));
};
template <>
struct Fields<construe::printprep::Options> {
    static constexpr const char* title = "printprep::Options";
    static constexpr auto list = std::make_tuple(field("clearance", &construe::printprep::Options::clearance), field("externalThreadField", &construe::printprep::Options::externalThreadField), field("internalThreadField", &construe::printprep::Options::internalThreadField), field("printDirection", &construe::printprep::Options::printDirection), field("gearOffset", &construe::printprep::Options::gearOffset));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_exchange_mesh;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "exchange";
    t.commands.push_back({"exchange.exportStl", false, {param<std::string>("path", true), param<::construe::exchange::StlOptions>("options", true)}, resultSchema<Result<::construe::api::ExportId>>(),
                          "`exportStl(path, options) -> ExportId` — Экспорт тел активной детали; возвращает сразу, UI-поток не блокируется.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).exportStl(arg<std::string>(p, "path"), arg<::construe::exchange::StlOptions>(p, "options"))); }, false});
    t.commands.push_back({"exchange.exportMeshes", false, {param<std::string>("path", true), param<::construe::api_exchange_mesh::MeshExportOptions>("options", true)}, resultSchema<Result<::construe::api::ExportId>>(),
                          "`exportMeshes(path, options) -> ExportId` — Как `exportStl` (§4.7: сразу возвращается, задание рабочего потока над снимком текущей ревизии, событие `onExportFinished`). `options` (`MeshExportOptions`):",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).exportMeshes(arg<std::string>(p, "path"), arg<::construe::api_exchange_mesh::MeshExportOptions>(p, "options"))); }, false});
    t.commands.push_back({"exchange.exportMeshesAsShown", false, {param<std::string>("path", true), param<::construe::api_exchange_mesh::MeshExportOptions>("options", true)}, resultSchema<Result<::construe::api::ExportId>>(),
                          "`exportMeshesAsShown(path, options) -> ExportId` — То же, что `exportMeshes`, с деталями сборки «как показано» (в разнесённом виде — разнесёнными, §4.7к п. 1); ошибки и поток — как у `exportMeshes`.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).exportMeshesAsShown(arg<std::string>(p, "path"), arg<::construe::api_exchange_mesh::MeshExportOptions>(p, "options"))); }, false});
    t.commands.push_back({"exchange.meshReport", false, {param<::construe::api_exchange_mesh::MeshExportOptions>("options", true)}, resultSchema<Result<std::vector<::construe::exchange::MeshCheck>>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).meshReport(arg<::construe::api_exchange_mesh::MeshExportOptions>(p, "options"))); }, false});
    t.commands.push_back({"exchange.printReport", false, {param<::construe::api_exchange_mesh::MeshExportOptions>("options", true)}, resultSchema<Result<std::vector<::construe::api_exchange_mesh::PrintReport>>>(),
                          "`printReport(options)` — The print preparation of the meshes of `options` (options.print; nothing — the default options): per (part state, body) pair in the order of the meshes — the changes and the warnings, synchronously, without writing. Errors: those of meshReport, PRINT_* and kernel codes of the preparation. Owner thread.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).printReport(arg<::construe::api_exchange_mesh::MeshExportOptions>(p, "options"))); }, false});
    t.commands.push_back({"exchange.stlDefaultTolerances", true, {}, resultSchema<::construe::kernel::TessParams>(),
                          "`stlDefaultTolerances()` — Параметры тесселяции экспорта по умолчанию (`io.tessParams` без явных значений по габариту всех тел состояния `final`, io_mesh.md §3)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).stlDefaultTolerances()); }, false});
    t.commands.push_back({"exchange.importMesh", false, {param<std::string>("path", true)}, resultSchema<Result<::construe::api_exchange_mesh::MeshImportReport>>(),
                          "`importMesh(path) -> MeshImportReport` — Синхронная команда, один шаг `undo.importMesh` (`params.name` — имя первого созданного тела): 1. `io.readMeshFile(path)` (io_mesh.md §4б): нет файла — `IO_READ`; не сетка — `IMPORT_MESH_FORMAT`. 2. Каждая сетка файла по порядку — части `meshfit.splitParts` (meshfit.md §4.0б: немногообразная сетка делится по рёбрам трёх и более треугольников на оболочки) → оболочки по порядку, вложенные — по `meshfit.nestShells` (§4.0в): оболочка-полость не даёт тела, она — полость тела своей внешней оболочки; за оболочками сетки — её незамкнутые части (листы) по порядку: каждый — тело из поверхностей (п. 3а). Лист, который ядро не строит, и сетка без частей пропускаются; если тел нет — первая ошибка: лист не построен — `IMPORT_MESH_NOT_CLOSED` (`open` = 1, `nonManifold` = 0, `file` — имя файла), иначе `IMPORT_MESH_FORMAT` (`detail` = `\"empty\"`). 2а. Од" "инаковые оболочки (экспорт сборки → импорт без дублей): оболочка `i` по порядку сравнивается с представителями уже найденных групп по порядку (оболочка с полостями и лист — всегда новый представитель и сами никому не равны); равна представителю `j`, если у них равны число вершин и список треугольников (номера вершин по порядку — так у экземпляров одной детали, записанных одной программой: STL, 3MF с несколькими `item` одного объекта, OBJ), а вершины совпадают жёстким перемещением `M = (R, t)` — собственное вращение и перенос по методу Кабша (наименьшие квадраты по парам вершин с равными номерами) — с отклонением каждой вершины `|R·a + t − b|` не больше `IMPORT_MESH_DUP_TOL` = 1e-3 мм (выше округления float32 файлов); зеркальная копия не равна. Иначе — новый представитель. Тело (п. 3) создаётся только для представителя (распознавание — один раз на группу). Если хоть одна оболочка равна более ранней, после тел создаётся элемент `assembly` с именем — имя файла без расширения (уникальное, " "`uniqueElementName`): экземпляр на каждую оболочку по порядку — тело её группы с положением `M` (у представителя — тождественное), имя «<имя тела> <N>» (N — номер с 1 в группе), первый — `fixed`; активной становится сборка, её ID — в ответе `assembly`. Нет равных — только тела (`assembly` пусто). 2б. Стандартные детали. Каждый представитель без полостей, кроме листа, по порядку сравнивается со строками каталога библиотеки (library.md §6.9 п. 7, «По сетке»; сначала пакеты включённых систем стандартов, по умолчанию — ГОСТ и ISO); каталога нет — не сравнивается. Совпал со строкой — тела для его группы нет: каждая её оболочка — экземпляр копии пакета этой строки (`library.embed`, обозначения по языку — как при вставке, `refFile` — ссылка на копию, `variantRows` — строка) в сборке п. 2а с положением «тело строки на представителе, затем представитель на оболочке», имя «<имя элемента пакета> <N>» (N — номер с 1 среди экземпляров с этим именем). Сборка создаётся и тогда, когда равных оболочек нет, но узнана хоть одна; все " "оболочки узнаны — тел нет, активна сборка. Порядок экземпляров — порядок оболочек, первый — `fixed`. Почему: экспорт сборки с крепежом и подшипниками в STL или 3MF теряет происхождение деталей, а по форме они узнаются той же строкой, что и при импорте STEP. 3. Каждая оболочка-представитель (п. 2а), не узнанная по п. 2б, — элемент `body` в конце `elements` (doc.md §2.4в), как у `importStep` (api_exchange_brep.md §4.7б): форма — `meshfit.buildSolid` (тело из распознанных поверхностей; не дольше `MESHFIT_TIME_LIMIT` на оболочку — meshfit.md §4.10, иначе ошибка `MESHFIT_TIMEOUT`); его ошибка — `kernel.solidFromMesh` из треугольников оболочки (многогранное тело; ошибка ядра — `KERNEL_IMPORT_FAILED`). У оболочки с полостями каждая полость строится так же, тело — внешнее без полостей `meshfit.cutCavities` (ошибка вычитания — `KERNEL_IMPORT_FAILED`); в отчёте тела `triangles` — треугольники всех его оболочек, `meshFaces` — сумма, `fitted` — все распознаны. Имя — имя объекта 3MF или solid ASCII" " STL; пустое — имя файла без расширения, при нескольких оболочках с суффиксом « N» (номер оболочки с 1); имя уникально среди элементов документа, как у `importStep` (doc.md §2.12а `uniqueElementName`); фича `import` (`brep`, `source` — имя файла). Активным становится первое тело (при сборке п. 2а — сборка). 3а. Лист (незамкнутая часть сетки, meshfit.md §4.0б) — элемент `body` так же, как оболочка п. 3, но форма — `meshfit.buildSheet`: тело из поверхностей (оболочка без объёма из треугольников листа), записанное в `brep` фичи `import`, как незамкнутые поверхности `importStep` (api_exchange_brep.md §4.7б, doc.md §2.10к); в массу и объём детали оно не входит. Распознавания поверхностей у листа нет: в отчёте `fitted = false`, `reason` = `MESHFIT_NOT_CLOSED`, `faces` — граней тела, `triangles` — треугольников листа, `meshFaces` = 0. Почему: незамкнутая сетка (обшивка, поверхность из сканера) — тот же вид тела, что незамкнутые поверхности STEP и IGES, а ошибка теряла её целиком; код причины " "в отчёте отличает лист от многогранного тела без нового поля. Ответ — `MeshImportReport { bodies: list<{ element, fitted: bool, faces, triangles, meshFaces, reason }>, assembly }` в порядке создания (`assembly` — сборка п. 2а или пусто): `fitted` — тело из поверхностей, `faces` — граней тела, `triangles` — треугольников оболочки, `meshFaces` — граней-сеток смешанного тела (участки свободной формы, оставленные треугольниками, meshfit.md §4.4 п. 8; 0 — все поверхности распознаны или тело многогранное), `reason` — код ошибки распознавания при `fitted = false`. Ошибки до чтения файла: `API_DRAG_ACTIVE`, затем `API_SKETCH_OPEN` (`id` — эскиз); при ошибке документ не меняется. Восстановление истории тела — `reconstructBody` (api.md §4.7г).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).importMesh(arg<std::string>(p, "path"))); }, false});
    t.commands.push_back({"exchange.cancelExport", false, {param<::construe::api::ExportId>("id", true)}, resultSchema<::construe::Status>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).cancelExport(arg<::construe::api::ExportId>(p, "id"))); }, false});
    t.commands.push_back({"exchange.exportReport", true, {param<::construe::api::ExportId>("id", true)}, resultSchema<std::optional<::construe::exchange::Report>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).exportReport(arg<::construe::api::ExportId>(p, "id"))); }, false});
    t.commands.push_back({"exchange.exportFileName", true, {param<std::string>("element", true), param<std::string>("sheet", false)}, resultSchema<std::string>(),
                          "`exportFileName(element, sheet = \"\") -> string` — Имя файла по умолчанию объекта `element` (пусто — активного) и листа `sheet` его чертежа: «<обозначение> <наименование>» (без обозначения — наименование; обозначение — действующее, с подстановкой переменных документа элемента, drawing_annotate.md §5.6а), символы `\\ / : * ? \" < > |` и управляющие заменены на `_`, пробелы по краям обрезаны; пустое — `export`.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_mesh::Meshes(s).exportFileName(arg<std::string>(p, "element"), (p.contains("sheet") ? arg<std::string>(p, "sheet") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"exchange.syncBeforeExport", false, {}, resultSchema<void>(),
                          "`syncBeforeExport()` — Before a two-step export, in the owner thread: the sync point Export, linked files read.",
                          [](api::Session& s, const Json& ) -> Result<Json> { api_exchange_mesh::Meshes(s).syncBeforeExport(); return Json(nullptr); }, false});
    t.excluded.push_back({"exchange.applyImportMesh", "prepared"});
    t.excluded.push_back({"exchange.prepareImportMesh", "callback"});
    t.excluded.push_back({"exchange.setExportAfterRunHookForTest", "test"});
    t.excluded.push_back({"exchange.setExportHoldForTest", "test"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerThemePart(spec(), "api_exchange_mesh"); }
    ~Registration() { api_catalog::unregisterThemePart("exchange", "api_exchange_mesh"); }
} registration;

}
