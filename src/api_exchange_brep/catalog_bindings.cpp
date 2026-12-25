// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_exchange_brep/brep.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api_exchange_brep::HealImportResult> {
    static constexpr const char* title = "api_exchange_brep::HealImportResult";
    static constexpr auto list = std::make_tuple(field("healed", &construe::api_exchange_brep::HealImportResult::healed), field("toleranceBefore", &construe::api_exchange_brep::HealImportResult::toleranceBefore), field("toleranceAfter", &construe::api_exchange_brep::HealImportResult::toleranceAfter));
};
template <>
struct Fields<construe::api_exchange_brep::IgesExportOptions> {
    static constexpr const char* title = "api_exchange_brep::IgesExportOptions";
    static constexpr auto list = std::make_tuple(field("element", &construe::api_exchange_brep::IgesExportOptions::element), field("items", &construe::api_exchange_brep::IgesExportOptions::items), field("csys", &construe::api_exchange_brep::IgesExportOptions::csys), field("instances", &construe::api_exchange_brep::IgesExportOptions::instances), field("fasteners", &construe::api_exchange_brep::IgesExportOptions::fasteners), field("frames", &construe::api_exchange_brep::IgesExportOptions::frames));
};
template <>
struct Fields<construe::api_exchange_brep::ModelDefect> {
    static constexpr const char* title = "api_exchange_brep::ModelDefect";
    static constexpr auto list = std::make_tuple(field("body", &construe::api_exchange_brep::ModelDefect::body), field("kind", &construe::api_exchange_brep::ModelDefect::kind), field("at", &construe::api_exchange_brep::ModelDefect::at), field("faces", &construe::api_exchange_brep::ModelDefect::faces), field("error", &construe::api_exchange_brep::ModelDefect::error));
};
template <>
struct Fields<construe::api_exchange_brep::StepImportOptions> {
    static constexpr const char* title = "api_exchange_brep::StepImportOptions";
    static constexpr auto list = std::make_tuple(field("healTolerance", &construe::api_exchange_brep::StepImportOptions::healTolerance), field("dedupe", &construe::api_exchange_brep::StepImportOptions::dedupe), field("nameByFile", &construe::api_exchange_brep::StepImportOptions::nameByFile), field("singlePart", &construe::api_exchange_brep::StepImportOptions::singlePart), field("library", &construe::api_exchange_brep::StepImportOptions::library), field("libraryStandards", &construe::api_exchange_brep::StepImportOptions::libraryStandards));
};
template <>
struct Fields<construe::library::StandardFilter> {
    static constexpr const char* title = "library::StandardFilter";
    static constexpr auto list = std::make_tuple(field("gost", &construe::library::StandardFilter::gost), field("iso", &construe::library::StandardFilter::iso), field("din", &construe::library::StandardFilter::din), field("ansi", &construe::library::StandardFilter::ansi), field("jis", &construe::library::StandardFilter::jis), field("gb", &construe::library::StandardFilter::gb), field("bs", &construe::library::StandardFilter::bs));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_exchange_brep;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "exchange";
    t.commands.push_back({"exchange.exportStep", false, {param<std::string>("path", true), param<std::optional<std::string>>("element", false), param<std::string>("csys", false)}, resultSchema<Result<::construe::api::ExportId>>(),
                          "`exportStep(path, element?, csys?) -> ExportId` — Асинхронно, как api_exchange_mesh.md §4.7 (снимок ревизии, `onExportFinished`); `element` — объект документа (по умолчанию активный), нет — `API_NOT_FOUND`; `csys` — ID фичи `csys` этого объекта (нет — `API_NOT_FOUND`, синхронно): корень модели — в координатах системы (api_exchange_mesh.md §4.7к п. 6). Модель `kernel.writeStep` (kernel.md §3.16):",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_brep::Brep(s).exportStep(arg<std::string>(p, "path"), (p.contains("element") ? arg<std::optional<std::string>>(p, "element") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("csys") ? arg<std::string>(p, "csys") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"exchange.exportIges", false, {param<std::string>("path", true), param<::construe::api_exchange_brep::IgesExportOptions>("options", true)}, resultSchema<Result<::construe::api::ExportId>>(),
                          "`exportIges(path, options)` — IGES export: as exportStep with options.element, options.csys, the chosen bodies or top-level instances (options.items; empty — all) and the «Contents» of an assembly. Errors: as exportStep; a repeated item — EXPORT_INVALID_OPTIONS (name \"items\"); an unknown item — API_NOT_FOUND in the job.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_brep::Brep(s).exportIges(arg<std::string>(p, "path"), arg<::construe::api_exchange_brep::IgesExportOptions>(p, "options"))); }, false});
    t.commands.push_back({"exchange.exportStepAsShown", false, {param<std::string>("path", true), param<std::optional<std::string>>("element", false), param<std::string>("csys", false)}, resultSchema<Result<::construe::api::ExportId>>(),
                          "`exportStepAsShown(path, element?, csys?)` — То же, что `exportStep` и `exportIges` (ниже), с вхождениями сборки «как показано»: положения вхождений — по мировому положению записей без снятия смещения разноса (api_exchange_mesh.md §4.7к п. 1); у детали — без отличий; ошибки и поток — их.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_brep::Brep(s).exportStepAsShown(arg<std::string>(p, "path"), (p.contains("element") ? arg<std::optional<std::string>>(p, "element") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("csys") ? arg<std::string>(p, "csys") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"exchange.exportIgesAsShown", false, {param<std::string>("path", true), param<::construe::api_exchange_brep::IgesExportOptions>("options", true)}, resultSchema<Result<::construe::api::ExportId>>(),
                          "`exportIgesAsShown(path, options)` — То же, что `exportStep` и `exportIges` (ниже), с вхождениями сборки «как показано»: положения вхождений — по мировому положению записей без снятия смещения разноса (api_exchange_mesh.md §4.7к п. 1); у детали — без отличий; ошибки и поток — их.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_brep::Brep(s).exportIgesAsShown(arg<std::string>(p, "path"), arg<::construe::api_exchange_brep::IgesExportOptions>(p, "options"))); }, false});
    t.commands.push_back({"exchange.importStep", false, {param<std::string>("path", true), param<::construe::api_exchange_brep::StepImportOptions>("options", false)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`importStep(path, options?: {healTolerance: number = 0, dedupe: bool = false, nameByFile: bool = false, singlePart: bool = false, library: bool = false, libraryStandards: StandardFilter = ГОСТ и ИСО}, report?) -> list<ElementId>` — Синхронная команда, один шаг `undo.importStep` (`params.name` — имя корневого объекта): `kernel.readStep`; вхождения одного изделия файла (одна ссылка структуры сборки) — экземпляры одного объекта всегда. Дедупликация (`dedupe`; приложение включает её всегда, app_service.md §10.7): изделия-детали (с формой) по порядку группируются `rec.groupCongruent` по прочитанным формам (rec.md §5.7) среди изделий с равным цветом и равным набором цветов граней (мультимножество); изделие, совпавшее с более ранним представителем `j` перемещением `M` (форма изделия = `M`(форма `j`)), объекта не даёт, а его вхождения становятся экземплярами объекта `j` с положением `C∘M` (`C` — положение вхождения; имя экземпляра — имя вхождения, пустое — по умолчанию по имени объекта `j`); в" " отчёт лечения оно не попадает. Корневое изделие не заменяется. Стандартные детали (`library`; приложение включает всегда): изделие-деталь сборки файла, совпавшее по форме с типоразмером болта, винта, гайки, шайбы или подшипника библиотеки, объекта не даёт, его вхождения — экземпляры копии пакета (library.md §6.9: только по форме, сначала пакеты систем `libraryStandards`; сравнение — на подготовке `prepareImportStep`); в отчёте `libraryInstances` — число таких экземпляров. Изделия файла по порядку превращаются в объекты, добавляемые в конец `elements`:",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_brep::Brep(s).importStep(arg<std::string>(p, "path"), (p.contains("options") ? arg<::construe::api_exchange_brep::StepImportOptions>(p, "options") : []() -> ::construe::api_exchange_brep::StepImportOptions { return {}; }()))); }, false});
    t.commands.push_back({"exchange.checkModel", false, {}, resultSchema<Result<std::vector<::construe::api_exchange_brep::ModelDefect>>>(),
                          "`checkModel() -> list<ModelDefect>` — Проверка модели пользователем: активный объект — деталь или тело (иначе `API_NOT_PART`); над телами итогового состояния (синхронно, как экспорт по текущей ревизии) — анализ дефектов формы ядра `analyzeShape` (kernel.md §3.37), в том числе самопересечений, а у тела, валидность которого (§3.10 там же) нарушена без названного анализом дефекта, — дефект `invalid`. Это отдельная проверка: перестроение и операции её не выполняют и результат не меняют. Пустой список — дефектов нет. `ModelDefect`: `body` — ID тела, `kind` — вид дефекта (`selfIntersection`, `type`, `face`, `smallEdge`, `tolerance`, `continuity`, `analysis`, `invalid`), `at` — точка места (мм, координаты модели), `faces` — устойчивые имена граней места (regen/naming.md), `error` — понятная ошибка `MODEL_DEFECT` (`detail` — вид, `body`, `x`, `y`, `z`; место — первая грань места, `name`/`ids`, base.md §5; тексты — errors-texts.md). Порядок — по телам, внутри тела — порядок `analyzeShape`. Ошиб" "ки: `API_NOT_PART`, `API_STATE_UNAVAILABLE` (итогового состояния нет).",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_exchange_brep::Brep(s).checkModel()); }, false});
    t.commands.push_back({"exchange.healImport", false, {param<std::string>("feature", true)}, resultSchema<Result<::construe::api_exchange_brep::HealImportResult>>(),
                          "`healImport(feature) -> HealImportResult { healed, toleranceBefore, toleranceAfter }` — Лечение тела фичи импорта отдельной командой пользователя (не внутри операций): `feature` — фича `import` активной детали или тела (нет такой — `API_NOT_FOUND`; другая фича — `API_INVALID_ARGUMENT`, `name: \"feature\"`). Тело фичи (`brep`) лечится `healShape` (kernel.md §3.24) с допуском `2·max(собственный допуск тела, KERNEL_MAX_ENTITY_TOL)`, как операнд булевой операции (§9.6 там же); вылечено и число граней то же (грань `i` лечёного тела — грань `i` входа: имена и ссылки на грани сохраняются) — `brep` фичи заменяется лечёным телом, один шаг undo `undo.healImport` (`params.name` — имя фичи), `healed = true`. Иначе (лечить нечего, лечение не удалось или изменило топологию, дефект не лечится — например, самопересечение) — документ не меняется, шага undo нет, `healed = false`. `toleranceBefore` и `toleranceAfter` — наибольший собственный допуск сущностей тела до и после (мм). Ошибки: `API_NOT_PART`, `A" "PI_DRAG_ACTIVE`, `API_NOT_FOUND`, `API_INVALID_ARGUMENT`.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_exchange_brep::Brep(s).healImport(arg<std::string>(p, "feature"))); }, false});
    t.excluded.push_back({"exchange.applyImportStep", "prepared"});
    t.excluded.push_back({"exchange.prepareImportStep", "prepared"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerThemePart(spec(), "api_exchange_brep"); }
    ~Registration() { api_catalog::unregisterThemePart("exchange", "api_exchange_brep"); }
} registration;

}
