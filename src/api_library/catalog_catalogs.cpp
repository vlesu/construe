// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_library/catalogs.h"
#include "solutions/solutions.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::doc::VariantRow> {
    static constexpr const char* title = "doc::VariantRow";
    static constexpr auto list = std::make_tuple(field("name", &construe::doc::VariantRow::name), field("values", &construe::doc::VariantRow::values));
};
template <>
struct Fields<construe::library::Attachment> {
    static constexpr const char* title = "library::Attachment";
    static constexpr auto list = std::make_tuple(field("name", &construe::library::Attachment::name), field("kind", &construe::library::Attachment::kind), field("ref", &construe::library::Attachment::ref), field("flip", &construe::library::Attachment::flip), field("label", &construe::library::Attachment::label), field("mate", &construe::library::Attachment::mate), field("optional", &construe::library::Attachment::optional), field("autoRule", &construe::library::Attachment::autoRule), field("matchDiameter", &construe::library::Attachment::matchDiameter), field("diameterKey", &construe::library::Attachment::diameterKey), field("diameter", &construe::library::Attachment::diameter), field("rangeMin", &construe::library::Attachment::rangeMin), field("rangeMax", &construe::library::Attachment::rangeMax), field("offset", &construe::library::Attachment::offset));
};
template <>
struct Fields<construe::library::Catalog> {
    static constexpr const char* title = "library::Catalog";
    static constexpr auto list = std::make_tuple(field("items", &construe::library::Catalog::items), field("problems", &construe::library::Catalog::problems));
};
template <>
struct Fields<construe::library::CatalogItem> {
    static constexpr const char* title = "library::CatalogItem";
    static constexpr auto list = std::make_tuple(field("package", &construe::library::CatalogItem::package), field("folder", &construe::library::CatalogItem::folder), field("shadowedBy", &construe::library::CatalogItem::shadowedBy), field("designations", &construe::library::CatalogItem::designations));
};
template <>
struct Fields<construe::library::Cut> {
    static constexpr const char* title = "library::Cut";
    static constexpr auto list = std::make_tuple(field("name", &construe::library::Cut::name), field("title", &construe::library::Cut::title), field("attachment", &construe::library::Cut::attachment), field("revolve", &construe::library::Cut::revolve), field("through", &construe::library::Cut::through), field("box", &construe::library::Cut::box), field("disc", &construe::library::Cut::disc), field("prism", &construe::library::Cut::prism), field("patternCount", &construe::library::Cut::patternCount), field("patternAngle", &construe::library::Cut::patternAngle), field("atPlace", &construe::library::Cut::atPlace));
};
template <>
struct Fields<construe::library::Cut::Disc> {
    static constexpr const char* title = "library::Cut::Disc";
    static constexpr auto list = std::make_tuple(field("center", &construe::library::Cut::Disc::center), field("radius", &construe::library::Cut::Disc::radius), field("width", &construe::library::Cut::Disc::width), field("axis", &construe::library::Cut::Disc::axis));
};
template <>
struct Fields<construe::library::Cut::Prism> {
    static constexpr const char* title = "library::Cut::Prism";
    static constexpr auto list = std::make_tuple(field("profile", &construe::library::Cut::Prism::profile), field("z", &construe::library::Cut::Prism::z));
};
template <>
struct Fields<construe::library::Description> {
    static constexpr const char* title = "library::Description";
    static constexpr auto list = std::make_tuple(field("id", &construe::library::Description::id), field("title", &construe::library::Description::title), field("description", &construe::library::Description::description), field("section", &construe::library::Description::section), field("standards", &construe::library::Description::standards), field("equivalents", &construe::library::Description::equivalents), field("icon", &construe::library::Description::icon), field("templateFile", &construe::library::Description::templateFile), field("element", &construe::library::Description::element), field("sizesFile", &construe::library::Description::sizesFile), field("keyVariables", &construe::library::Description::keyVariables), field("defaultSize", &construe::library::Description::defaultSize), field("designation", &construe::library::Description::designation), field("isoAnalog", &construe::library::Description::isoAnalog), field("kind", &construe::library::Description::kind), field("source", &construe::library::Description::source), field("attachments", &construe::library::Description::attachments), field("cuts", &construe::library::Description::cuts), field("profile", &construe::library::Description::profile), field("options", &construe::library::Description::options), field("kit", &construe::library::Description::kit), field("version", &construe::library::Description::version));
};
template <>
struct Fields<construe::library::Option> {
    static constexpr const char* title = "library::Option";
    static constexpr auto list = std::make_tuple(field("variable", &construe::library::Option::variable), field("title", &construe::library::Option::title), field("values", &construe::library::Option::values));
};
template <>
struct Fields<construe::library::Option::Value> {
    static constexpr const char* title = "library::Option::Value";
    static constexpr auto list = std::make_tuple(field("value", &construe::library::Option::Value::value), field("label", &construe::library::Option::Value::label), field("when", &construe::library::Option::Value::when));
};
template <>
struct Fields<construe::library::Package> {
    static constexpr const char* title = "library::Package";
    static constexpr auto list = std::make_tuple(field("dir", &construe::library::Package::dir), field("description", &construe::library::Package::description), field("templateDoc", &construe::library::Package::templateDoc), field("element", &construe::library::Package::element), field("sizes", &construe::library::Package::sizes), field("standardTables", &construe::library::Package::standardTables), field("fingerprint", &construe::library::Package::fingerprint), field("iconPath", &construe::library::Package::iconPath));
};
template <>
struct Fields<construe::library::Package::StandardTable> {
    static constexpr const char* title = "library::Package::StandardTable";
    static constexpr auto list = std::make_tuple(field("standard", &construe::library::Package::StandardTable::standard), field("sizes", &construe::library::Package::StandardTable::sizes));
};
template <>
struct Fields<construe::library::SizeRow> {
    static constexpr const char* title = "library::SizeRow";
    static constexpr auto list = std::make_tuple(field("name", &construe::library::SizeRow::name), field("values", &construe::library::SizeRow::values));
};
template <>
struct Fields<construe::library::Sizes> {
    static constexpr const char* title = "library::Sizes";
    static constexpr auto list = std::make_tuple(field("columns", &construe::library::Sizes::columns), field("rows", &construe::library::Sizes::rows));
};
template <>
struct Fields<construe::library::Source> {
    static constexpr const char* title = "library::Source";
    static constexpr auto list = std::make_tuple(field("standard", &construe::library::Source::standard), field("table", &construe::library::Source::table), field("note", &construe::library::Source::note));
};
template <>
struct Fields<construe::library::StandardRef> {
    static constexpr const char* title = "library::StandardRef";
    static constexpr auto list = std::make_tuple(field("code", &construe::library::StandardRef::code), field("year", &construe::library::StandardRef::year), field("designation", &construe::library::StandardRef::designation), field("degree", &construe::library::StandardRef::degree), field("sizes", &construe::library::StandardRef::sizes));
};
template <>
struct Fields<construe::solutions::Catalog> {
    static constexpr const char* title = "solutions::Catalog";
    static constexpr auto list = std::make_tuple(field("items", &construe::solutions::Catalog::items), field("problems", &construe::solutions::Catalog::problems));
};
template <>
struct Fields<construe::solutions::CatalogItem> {
    static constexpr const char* title = "solutions::CatalogItem";
    static constexpr auto list = std::make_tuple(field("solution", &construe::solutions::CatalogItem::solution), field("folder", &construe::solutions::CatalogItem::folder), field("shadowedBy", &construe::solutions::CatalogItem::shadowedBy));
};
template <>
struct Fields<construe::solutions::DataTable> {
    static constexpr const char* title = "solutions::DataTable";
    static constexpr auto list = std::make_tuple(field("columns", &construe::solutions::DataTable::columns), field("rows", &construe::solutions::DataTable::rows));
};
template <>
struct Fields<construe::solutions::Solution> {
    static constexpr const char* title = "solutions::Solution";
    static constexpr auto list = std::make_tuple(field("dir", &construe::solutions::Solution::dir), field("definition", &construe::solutions::Solution::definition), field("files", &construe::solutions::Solution::files), field("fingerprint", &construe::solutions::Solution::fingerprint));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_library;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "catalogs";
    t.commands.push_back({"catalogs.setLibraryDirectories", false, {param<std::vector<std::string>>("dirs", true)}, resultSchema<void>(),
                          "`setLibraryDirectories(dirs)` — `dirs` — папки по убыванию приоритета (клиент: пользовательская, общие, системные — library.md §4) → каталог перестроен",
                          [](api::Session& s, const Json& p) -> Result<Json> { api_library::Catalogs(s).setLibraryDirectories(arg<std::vector<std::string>>(p, "dirs")); return Json(nullptr); }, false});
    t.commands.push_back({"catalogs.libraryDirectories", true, {}, resultSchema<std::vector<std::string>>(),
                          "`libraryDirectories()` — Папки, заданные последним `setLibraryDirectories` (в том же порядке; до вызова — пусто)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_library::Catalogs(s).libraryDirectories()); }, false});
    t.commands.push_back({"catalogs.defaultLibraryDirectories", true, {}, resultSchema<std::vector<std::string>>(),
                          "`defaultLibraryDirectories()` — Системные папки (library.md §4 п. 3)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_library::Catalogs(s).defaultLibraryDirectories()); }, false});
    t.commands.push_back({"catalogs.refreshLibrary", false, {}, resultSchema<void>(),
                          "`refreshLibrary()` — → каталог перестроен обходом тех же папок (появились, изменились, исчезли пакеты); каталог решений и словарь переводов текущего языка перечитываются теми же папками",
                          [](api::Session& s, const Json& ) -> Result<Json> { api_library::Catalogs(s).refreshLibrary(); return Json(nullptr); }, false});
    t.commands.push_back({"catalogs.libraryCatalog", true, {}, resultSchema<std::shared_ptr<const ::construe::library::Catalog>>(),
                          "`libraryCatalog()` — Каталог (library.md §4): элементы (пакет — описание, шаблон, таблица типоразмеров, отпечаток, значок; папка библиотеки; `shadowedBy`; обозначения строк) и проблемы обхода",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_library::Catalogs(s).libraryCatalog()); }, false});
    t.commands.push_back({"catalogs.solutionCatalog", true, {}, resultSchema<std::shared_ptr<const ::construe::solutions::Catalog>>(),
                          "`solutionCatalog()` — Каталог решений: пакеты (описание, свои таблицы, отпечаток), папка, `shadowedBy`; проблемы обхода",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_library::Catalogs(s).solutionCatalog()); }, false});
    t.commands.push_back({"catalogs.setLibraryLanguage", false, {param<std::string>("language", true)}, resultSchema<void>(),
                          "`setLibraryLanguage(language)` — Язык текстов библиотеки (library.md §17): словарь `language` загружается из папок библиотеки (`loadTranslations`, §17.1); пустая строка — `ru` (исходные тексты, без перевода). Имена новых объектов из текстов пакетов (экземпляры, соединения, вырезы элемента) — на этом языке; сохранённые имена не меняются",
                          [](api::Session& s, const Json& p) -> Result<Json> { api_library::Catalogs(s).setLibraryLanguage(arg<std::string>(p, "language")); return Json(nullptr); }, false});
    t.commands.push_back({"catalogs.libraryLanguage", true, {}, resultSchema<std::string>(),
                          "`libraryLanguage()` — Язык словаря, заданный `setLibraryLanguage` (по умолчанию `ru`)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_library::Catalogs(s).libraryLanguage()); }, false});
    t.commands.push_back({"catalogs.libraryText", true, {param<std::string>("text", true)}, resultSchema<std::string>(),
                          "`libraryText(text)` — Перевод текста пакета на язык словаря (`translate`, library.md §17.2); перевода нет или язык `ru` — сам `text`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Catalogs(s).libraryText(arg<std::string>(p, "text"))); }, false});
    t.commands.push_back({"catalogs.libraryStandardText", true, {param<std::string>("code", true)}, resultSchema<std::string>(),
                          "`libraryStandardText(code)` — Обозначение стандарта для показа на языке словаря (`standardText`, library.md §17.2)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Catalogs(s).libraryStandardText(arg<std::string>(p, "code"))); }, false});
    t.commands.push_back({"catalogs.splineTeeth", true, {param<double>("D", true), param<double>("m", true)}, resultSchema<std::vector<int>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Catalogs(s).splineTeeth(arg<double>(p, "D"), arg<double>(p, "m"))); }, false});
    t.commands.push_back({"catalogs.materialList", true, {param<std::string>("query", false), param<size_t>("offset", false), param<size_t>("limit", false)}, resultSchema<::construe::Json>(),
                          "`materialList(query?, offset?, limit?) -> {total, offset, units, items}` — Библиотека материалов программы для агента частями: записи, у которых наименование или стандарт содержит `query` (без учёта регистра и разделителей, кириллица и похожая латиница — одно; пусто — все), в порядке библиотеки, с `offset` по `limit` (0 или больше 20 — 20); `total` — число найденных; запись — `{id, name, standard, density, youngModulus, poisson, yieldStrength, tensileStrength, hatch}`: `id` — ID для `setPartMaterial`, `name` — наименование, `standard` — стандарт марки (`\"\"` — нет), `density` — плотность, кг/м³, `youngModulus` — модуль упругости, МПа, `poisson` — коэффициент Пуассона (0 ≤ ν < 0,5), `yieldStrength` — предел текучести, МПа (`null` — нет), `tensileStrength` — предел прочности, МПа, `hatch` — вид штриховки в сечениях (`metal`, `nonmetal`, `wood`, `stone`, `glass`, `liquid`, `ceramic`, `concrete`, `ground`, `mesh`, `backfill`; нет в записи — `metal`); у пластмасс с усадкой в записи — `shrink" "age` `{min, max, source}` (усадка при литье, %, и стандарт с таблицей, regen.md «Библиотека материалов»); `units` — единицы полей `{density: \"kg/m3\", youngModulus: \"MPa\", yieldStrength: \"MPa\", tensileStrength: \"MPa\"}`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Catalogs(s).materialList((p.contains("query") ? arg<std::string>(p, "query") : []() -> std::string { return {}; }()), (p.contains("offset") ? arg<size_t>(p, "offset") : []() -> size_t { return 0; }()), (p.contains("limit") ? arg<size_t>(p, "limit") : []() -> size_t { return 0; }()))); }, false});
    t.commands.push_back({"catalogs.setPartMaterial", false, {param<std::string>("element", true), param<std::string>("materialId", true)}, resultSchema<::construe::Status>(),
                          "`setPartMaterial(element, materialId)` — `element` — `id` элемента активного документа; `materialId` — `id` записи библиотеки материалов программы (`materialList`) → поле `material` элемента — копия записи без полей `standard`, `analogs` и `approximate` (`documentMaterial`), как выбор материала из списка панели свойств: масса и центр масс детали считаются по её плотности; тот же материал — ничего не происходит, иначе один шаг отмены `undo.elementProperties` Ошибки: `API_NOT_FOUND` (`id` — нет элемента или записи материала)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Catalogs(s).setPartMaterial(arg<std::string>(p, "element"), arg<std::string>(p, "materialId"))); }, false});
    t.commands.push_back({"catalogs.sheetBendDefaults", true, {param<std::string>("materialId", true), param<double>("thickness", true)}, resultSchema<::construe::Json>(),
                          "`sheetBendDefaults(materialId, thickness) -> {radius, kFactor}` — Параметры гибки по умолчанию (regen.md §5): `materialId` — `id` материала (пусто — нет)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Catalogs(s).sheetBendDefaults(arg<std::string>(p, "materialId"), arg<double>(p, "thickness"))); }, false});
    t.commands.push_back({"catalogs.partStockInfo", true, {param<std::string>("element", true)}, resultSchema<Result<::construe::Json>>(),
                          "`partStockInfo(element) -> {designation, thickness?, inStock}` — Обозначение заготовки листовой детали активного документа по её сортаменту, материалу и толщине итогового состояния (regen.md §5): `designation` — `sheetStockDesignation` (пусто — нет), `thickness` — `T` (нет состояния листа — нет поля), `inStock` — толщина из сортамента Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Catalogs(s).partStockInfo(arg<std::string>(p, "element"))); }, false});
    t.excluded.push_back({"catalogs.documentMaterial", "helper"});
    t.excluded.push_back({"catalogs.fillLibraryTitles", "in-process"});
    t.excluded.push_back({"catalogs.holeTables", "helper"});
    t.excluded.push_back({"catalogs.librarySectionWithKey", "helper"});
    t.excluded.push_back({"catalogs.materialLibrary", "helper"});
    t.excluded.push_back({"catalogs.sheetStock", "helper"});
    t.excluded.push_back({"catalogs.splineSizeInTable", "helper"});
    t.excluded.push_back({"catalogs.splineTables", "helper"});
    t.excluded.push_back({"catalogs.syncLibraryCuts", "callback"});
    t.excluded.push_back({"catalogs.threadTables", "helper"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("catalogs"); }
} registration;

}
