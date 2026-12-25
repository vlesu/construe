// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_solutions/commands.h"
#include "doc/model.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api::SolutionPlan> {
    static constexpr const char* title = "api::SolutionPlan";
    static constexpr auto list = std::make_tuple(field("report", &construe::api::SolutionPlan::report), field("error", &construe::api::SolutionPlan::error), field("warnings", &construe::api::SolutionPlan::warnings), field("options", &construe::api::SolutionPlan::options), field("suitable", &construe::api::SolutionPlan::suitable), field("unchecked", &construe::api::SolutionPlan::unchecked), field("values", &construe::api::SolutionPlan::values), field("reasons", &construe::api::SolutionPlan::reasons), field("packEndRequired", &construe::api::SolutionPlan::packEndRequired));
};
template <>
struct Fields<construe::api::SolutionRecordingOf> {
    static constexpr const char* title = "api::SolutionRecordingOf";
    static constexpr auto list = std::make_tuple(field("recording", &construe::api::SolutionRecordingOf::recording), field("dir", &construe::api::SolutionRecordingOf::dir));
};
template <>
struct Fields<construe::doc::VariantRow> {
    static constexpr const char* title = "doc::VariantRow";
    static constexpr auto list = std::make_tuple(field("name", &construe::doc::VariantRow::name), field("values", &construe::doc::VariantRow::values));
};
template <>
struct Fields<construe::solutions::ChoiceDef> {
    static constexpr const char* title = "solutions::ChoiceDef";
    static constexpr auto list = std::make_tuple(field("id", &construe::solutions::ChoiceDef::id), field("title", &construe::solutions::ChoiceDef::title), field("type", &construe::solutions::ChoiceDef::type), field("options", &construe::solutions::ChoiceDef::options), field("labels", &construe::solutions::ChoiceDef::labels), field("fromTable", &construe::solutions::ChoiceDef::fromTable), field("fromColumn", &construe::solutions::ChoiceDef::fromColumn), field("label", &construe::solutions::ChoiceDef::label), field("defaultValue", &construe::solutions::ChoiceDef::defaultValue), field("variants", &construe::solutions::ChoiceDef::variants), field("autoChoice", &construe::solutions::ChoiceDef::autoChoice), field("autoRow", &construe::solutions::ChoiceDef::autoRow), field("query", &construe::solutions::ChoiceDef::query), field("optionQueries", &construe::solutions::ChoiceDef::optionQueries));
};
template <>
struct Fields<construe::solutions::ChoiceDef::Query> {
    static constexpr const char* title = "solutions::ChoiceDef::Query";
    static constexpr auto list = std::make_tuple(field("kinds", &construe::solutions::ChoiceDef::Query::kinds), field("columns", &construe::solutions::ChoiceDef::Query::columns), field("when", &construe::solutions::ChoiceDef::Query::when));
};
template <>
struct Fields<construe::solutions::DataTable> {
    static constexpr const char* title = "solutions::DataTable";
    static constexpr auto list = std::make_tuple(field("columns", &construe::solutions::DataTable::columns), field("rows", &construe::solutions::DataTable::rows));
};
template <>
struct Fields<construe::solutions::InputDef> {
    static constexpr const char* title = "solutions::InputDef";
    static constexpr auto list = std::make_tuple(field("id", &construe::solutions::InputDef::id), field("type", &construe::solutions::InputDef::type), field("title", &construe::solutions::InputDef::title), field("face", &construe::solutions::InputDef::face), field("optional", &construe::solutions::InputDef::optional));
};
template <>
struct Fields<construe::solutions::RecordedOutput> {
    static constexpr const char* title = "solutions::RecordedOutput";
    static constexpr auto list = std::make_tuple(field("kind", &construe::solutions::RecordedOutput::kind), field("title", &construe::solutions::RecordedOutput::title), field("parts", &construe::solutions::RecordedOutput::parts), field("tool", &construe::solutions::RecordedOutput::tool), field("geometry", &construe::solutions::RecordedOutput::geometry), field("table", &construe::solutions::RecordedOutput::table), field("row", &construe::solutions::RecordedOutput::row), field("z", &construe::solutions::RecordedOutput::z), field("direction", &construe::solutions::RecordedOutput::direction), field("when", &construe::solutions::RecordedOutput::when), field("threadD", &construe::solutions::RecordedOutput::threadD), field("threadPitch", &construe::solutions::RecordedOutput::threadPitch), field("threadLength", &construe::solutions::RecordedOutput::threadLength), field("fit", &construe::solutions::RecordedOutput::fit), field("x", &construe::solutions::RecordedOutput::x), field("y", &construe::solutions::RecordedOutput::y), field("axis", &construe::solutions::RecordedOutput::axis), field("zFrom", &construe::solutions::RecordedOutput::zFrom), field("zTo", &construe::solutions::RecordedOutput::zTo), field("twist", &construe::solutions::RecordedOutput::twist), field("patternCount", &construe::solutions::RecordedOutput::patternCount), field("patternAngle", &construe::solutions::RecordedOutput::patternAngle));
};
template <>
struct Fields<construe::solutions::RecordedRule> {
    static constexpr const char* title = "solutions::RecordedRule";
    static constexpr auto list = std::make_tuple(field("kind", &construe::solutions::RecordedRule::kind), field("name", &construe::solutions::RecordedRule::name), field("expr", &construe::solutions::RecordedRule::expr), field("table", &construe::solutions::RecordedRule::table), field("column", &construe::solutions::RecordedRule::column), field("op", &construe::solutions::RecordedRule::op), field("order", &construe::solutions::RecordedRule::order), field("where", &construe::solutions::RecordedRule::where), field("orderColumn", &construe::solutions::RecordedRule::orderColumn), field("when", &construe::solutions::RecordedRule::when), field("nearest", &construe::solutions::RecordedRule::nearest));
};
template <>
struct Fields<construe::solutions::RecordedWhen> {
    static constexpr const char* title = "solutions::RecordedWhen";
    static constexpr auto list = std::make_tuple(field("choice", &construe::solutions::RecordedWhen::choice), field("op", &construe::solutions::RecordedWhen::op), field("value", &construe::solutions::RecordedWhen::value));
};
template <>
struct Fields<construe::solutions::RecordedWhere> {
    static constexpr const char* title = "solutions::RecordedWhere";
    static constexpr auto list = std::make_tuple(field("column", &construe::solutions::RecordedWhere::column), field("op", &construe::solutions::RecordedWhere::op), field("expr", &construe::solutions::RecordedWhere::expr));
};
template <>
struct Fields<construe::solutions::Recording> {
    static constexpr const char* title = "solutions::Recording";
    static constexpr auto list = std::make_tuple(field("id", &construe::solutions::Recording::id), field("title", &construe::solutions::Recording::title), field("description", &construe::solutions::Recording::description), field("section", &construe::solutions::Recording::section), field("inputs", &construe::solutions::Recording::inputs), field("packEnd", &construe::solutions::Recording::packEnd), field("probe", &construe::solutions::Recording::probe), field("choices", &construe::solutions::Recording::choices), field("tables", &construe::solutions::Recording::tables), field("csv", &construe::solutions::Recording::csv), field("rules", &construe::solutions::Recording::rules), field("outputs", &construe::solutions::Recording::outputs));
};
template <>
struct Fields<construe::solutions::TableDef> {
    static constexpr const char* title = "solutions::TableDef";
    static constexpr auto list = std::make_tuple(field("id", &construe::solutions::TableDef::id), field("title", &construe::solutions::TableDef::title), field("library", &construe::solutions::TableDef::library), field("file", &construe::solutions::TableDef::file), field("builtin", &construe::solutions::TableDef::builtin));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_solutions;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "solutions";
    t.commands.push_back({"solutions.solutionPlan", true, {param<std::string>("source", true), param<::construe::Json>("inputs", true), param<::construe::Json>("choices", true), param<bool>("withOptions", false), param<bool>("lazy", false)}, resultSchema<Result<::construe::api::SolutionPlan>>(),
                          "`solutionPlan(source, inputs, choices, withOptions?, lazy?) -> {report, error?, options, suitable, reasons, values}` — Без изменения документа (solutions.md §8): `source` — `id` решения каталога (новое соединение: состояние сборки — итоговое, таблицы — каталог) или ID соединения активной сборки (правка: состояние перед фичей, таблицы — копии документа); `report` — отчёт §7.7 без `changed`; `error` — первая ошибка плана; `values` — действующие значения выборов; `options` — по выбору (кроме `length`) пары (значение, подпись) всех предлагаемых вариантов (у выбора-запроса — найденные в каталоге по виду, solutions.md §3.4а); `suitable` — значения подходящих; `reasons` — по выбору: вариант → ошибка плана с ним (или предупреждение `SOL_NEAREST_ROW`), почему он не подходит. Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND`, `API_INVALID_ARGUMENT`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).solutionPlan(arg<std::string>(p, "source"), arg<::construe::Json>(p, "inputs"), arg<::construe::Json>(p, "choices"), (p.contains("withOptions") ? arg<bool>(p, "withOptions") : []() -> bool { return true; }()), (p.contains("lazy") ? arg<bool>(p, "lazy") : []() -> bool { return false; }()))); }, false});
    t.commands.push_back({"solutions.solutionChoicesAfter", true, {param<std::string>("source", true), param<::construe::Json>("choices", true), param<std::string>("changed", true)}, resultSchema<Result<::construe::Json>>(),
                          "`solutionChoicesAfter(source, choices, changed) -> choices` — Без изменения документа: выборы после смены выбора `changed` — выборы размера из его таблицы сохраняют текущее значение, если оно есть, иначе — к ближайшему доступному (solutions.md §8 «Тип детали»); `source` — как у `solutionPlan` Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND`, `API_INVALID_ARGUMENT` (`choices`, `changed`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).solutionChoicesAfter(arg<std::string>(p, "source"), arg<::construe::Json>(p, "choices"), arg<std::string>(p, "changed"))); }, false});
    t.commands.push_back({"solutions.solutionDraftPlan", true, {param<::construe::Json>("definition", true), param<::construe::Json>("inputs", true), param<::construe::Json>("choices", true), param<std::map<std::string, ::construe::solutions::DataTable>>("tables", false)}, resultSchema<Result<::construe::api::SolutionPlan>>(),
                          "`solutionDraftPlan(definition, inputs, choices, tables?) -> {report, error?, values}` — План описания, которого нет в каталоге (запись решения, solutions.md §8а.4), над итоговым состоянием активной сборки; поля — как у `solutionPlan` без `options`, `suitable`. Ошибки: `API_NOT_ASSEMBLY`, `API_INVALID_ARGUMENT` (`definition` — не объект, `inputs`, `choices`), ошибки проверки описания (`checkDefinition`, solutions.md §3.5), `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).solutionDraftPlan(arg<::construe::Json>(p, "definition"), arg<::construe::Json>(p, "inputs"), arg<::construe::Json>(p, "choices"), (p.contains("tables") ? arg<std::map<std::string, ::construe::solutions::DataTable>>(p, "tables") : []() -> std::map<std::string, ::construe::solutions::DataTable> { return {}; }()))); }, false});
    t.commands.push_back({"solutions.saveSolution", false, {param<std::string>("parent", true), param<std::string>("folder", true), param<::construe::Json>("definition", true), param<std::map<std::string, std::string>>("files", false), param<bool>("replace", false)}, resultSchema<Result<std::string>>(),
                          "`saveSolution(parent, folder, definition, files?, replace?) -> dir` — `definition` — описание решения (solutions.md §3.1; из записи — §8а.2) → пакет записан в `parent/folder` и проверен (solutions.md §8а.3), каталог решений перестроен; документ не меняется Ошибки: `API_INVALID_ARGUMENT` (`parent`, `folder`), `LIB_FOLDER_EXISTS`, `IO_WRITE`, ошибки проверки пакета (solutions.md §3.5)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).saveSolution(arg<std::string>(p, "parent"), arg<std::string>(p, "folder"), arg<::construe::Json>(p, "definition"), (p.contains("files") ? arg<std::map<std::string, std::string>>(p, "files") : []() -> std::map<std::string, std::string> { return {}; }()), (p.contains("replace") ? arg<bool>(p, "replace") : []() -> bool { return false; }()))); }, false});
    t.commands.push_back({"solutions.solutionRecording", true, {param<std::string>("packageId", true)}, resultSchema<Result<::construe::api::SolutionRecordingOf>>(),
                          "`solutionRecording(packageId)` — A saved solution of the catalog as a recording and its package folder (query). Errors: API_NOT_FOUND — no such solution, SOL_RECORD_UNSUPPORTED — the description is beyond the recording.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).solutionRecording(arg<std::string>(p, "packageId"))); }, false});
    t.commands.push_back({"solutions.applySolution", false, {param<std::string>("packageId", true), param<::construe::Json>("inputs", true), param<::construe::Json>("choices", true), param<std::string>("cut", false)}, resultSchema<Result<std::string>>(),
                          "`applySolution(packageId, inputs, choices, cut?) -> FeatureId` — Активный элемент — сборка; `cut` — `\"assembly\"` (по умолчанию) или `\"parts\"` (иное — `API_INVALID_ARGUMENT`, `name: \"cut\"`; solutions.md §7.10); `packageId` — `id` действующего решения каталога; `inputs`, `choices` — объекты (doc.md §2.10н) → в документе копия решения и копии пакетов библиотеки тех его таблиц `library`, которые читает план над итоговым состоянием (только используемые, найденные в каталоге; уже есть — не дублируются, solutions.md §5.2), в активной сборке на позиции вставки (§4.4; маркер отката не в конце — встаёт после последней вставленной фичи, как у `addFeature`) фича `connection` с именем `title` + N; шаг `undo.applySolution` (`params.name`). Точки болтов (solutions.md §7.12): значение входа-точки рамки — список точек `[[x, y, z], …]` (≥ 1, координаты сборки) — перед соединением на позиции вставки создаётся эскиз сборки на грани рамки (`plane: {face}`, система координат — sketch.md §6 по итоговому сост" "оянию) с этими точками как отдельными сущностями `point` (ID из счётчика), имя по умолчанию; вход соединения — `{\"sketch\": <ID эскиза>}`; тот же шаг undo. При заданной оси (вход оси рамки или `axes`) список не превращается в эскиз — берётся его первая точка. Правка (`updateSolution`) встраивает недостающие копии пакетов, которые читает план с новыми выборами. Ошибки плана (вход не задан, нет строки) команду не отклоняют — это ошибки фичи; исключение — вариант выбора-запроса, который не предлагается при остальных выборах (`SOL_CHOICE_VALUE`, solutions.md §3.4а): команда (и `updateSolution`) отклоняется с этой ошибкой Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND`, `API_INVALID_ARGUMENT` (`inputs`, `choices`), `API_INVALID_DEFINITION`, `SOL_CHOICE_VALUE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).applySolution(arg<std::string>(p, "packageId"), arg<::construe::Json>(p, "inputs"), arg<::construe::Json>(p, "choices"), (p.contains("cut") ? arg<std::string>(p, "cut") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"solutions.applySolutionAxes", false, {param<std::string>("packageId", true), param<::construe::Json>("inputs", true), param<std::vector<std::string>>("axes", true), param<::construe::Json>("choices", true), param<std::string>("cut", false), param<bool>("withPoints", false), param<::construe::Json>("points", false)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`applySolutionAxes(packageId, inputs, axes, choices, cut?, withPoints?, points?) -> [FeatureId]` — Как `applySolution`, но одно соединение на все оси `axes` (ссылки цилиндрических граней сборки, solutions.md §7.11): вход оси рамки решения (`frame.axis`) — одна ось — её ссылка, две и более — список осей (болт на каждой оси, пакет и длина — свои); остальные входы, выборы и `cut` — общие; таблицы библиотеки — по планам всех осей; один шаг `undo.applySolution`; пустой `axes` — как `applySolution`. `withPoints` (`true`; solutions.md §7.12а): при оси (`axes` или вход оси рамки) список точек входа-точки рамки не сокращается до первой точки, а становится эскизом точек, как у `applySolution`, рядом с осями — одно соединение с болтом на каждой оси и в каждой точке; таблицы — по планам всех позиций; без `withPoints` список сокращается до первой точки. Вход-точка — эскиз `{\"sketch\": id}` вместе с осью передаётся как есть (то же сочетание). `points` (список `[[x, y, z], …]`, по умолчанию пуст; solu" "tions.md §7.12а «Точки-места при эскизе и при правке») — точки щелчка, которые тоже места: при входе-точке — эскизе дописываются в него, иначе становятся новым эскизом точек; тот же шаг undo. Ответ — `[ID соединения]` Ошибки: Как у `applySolution`; `API_INVALID_ARGUMENT` (`axes`) — у решения нет входа оси рамки",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).applySolutionAxes(arg<std::string>(p, "packageId"), arg<::construe::Json>(p, "inputs"), arg<std::vector<std::string>>(p, "axes"), arg<::construe::Json>(p, "choices"), (p.contains("cut") ? arg<std::string>(p, "cut") : []() -> std::string { return {}; }()), (p.contains("withPoints") ? arg<bool>(p, "withPoints") : []() -> bool { return false; }()), (p.contains("points") ? arg<::construe::Json>(p, "points") : []() -> ::construe::Json { return Json(); }()))); }, false});
    t.commands.push_back({"solutions.solutionPositions", true, {param<std::string>("source", true), param<::construe::Json>("inputs", true), param<::construe::Json>("points", false)}, resultSchema<Result<std::vector<::construe::Json>>>(),
                          "`solutionPositions(source, inputs, points?) -> [inputs]` — Без изменения документа: входы каждой позиции соединения (solutions.md §7.11, §7.12, §7.12а) над состоянием, как у `solutionPlan` (`source` — решение каталога или соединение); вход оси рамки — ссылка или список, вход-точка — точка, список точек или эскиз; `points` — точки щелчка, которые тоже места (после точек эскиза); позиции — оси, затем точки эскиза, затем `points`, совпадающие места — одна позиция (§7.12а «Одно место — один крепёж»); точка входа-точки без осей, эскиза и `points` — одна позиция, мест нет — одна позиция со входами как есть. Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND`, `API_INVALID_ARGUMENT`, `API_STATE_UNAVAILABLE`, ошибки точек эскиза (`REGEN_INPUT_ERROR`, `SOL_NO_POINTS`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).solutionPositions(arg<std::string>(p, "source"), arg<::construe::Json>(p, "inputs"), (p.contains("points") ? arg<::construe::Json>(p, "points") : []() -> ::construe::Json { return Json(); }()))); }, false});
    t.commands.push_back({"solutions.setConnectionEditing", false, {param<std::optional<std::string>>("featureId", false)}, resultSchema<::construe::Status>(),
                          "`setConnectionEditing(featureId?)` — Правка соединения: `featureId` — соединение активной сборки (иначе `API_NOT_FOUND`) → пока признак стоит, регенерация считает активную сборку откаченной к этому соединению (маркер отката — сразу перед ним, если прежний маркер не раньше): крепёж и вырезы этого соединения и следующих фич сборки не вычисляются, принадлежащие им фичи деталей в режиме «в деталях» подавлены, грани именуются как в состоянии на входе соединения — так в виде выбираются грани под крепежом и разрешаются его входы; документ, undo и ревизия не меняются, синхронизация принадлежащих фич по опубликованному результату (п. 5б ниже) не выполняется; без `featureId` — признак снят (перерегенерация). Признак снимается сам при любой смене ревизии (команда, undo/redo, новый документ, смена активного элемента); текущий признак — `connectionEditing() -> FeatureId?` Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).setConnectionEditing((p.contains("featureId") ? arg<std::optional<std::string>>(p, "featureId") : []() -> std::optional<std::string> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"solutions.connectionEditing", true, {}, resultSchema<std::optional<std::string>>(),
                          "`connectionEditing()` — The connection under editing (query); nullopt — none.",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_solutions::Solutions(s).connectionEditing()); }, false});
    t.commands.push_back({"solutions.updateSolution", false, {param<std::string>("featureId", true), param<::construe::Json>("inputs", false), param<::construe::Json>("choices", false), param<std::optional<std::string>>("cut", false)}, resultSchema<::construe::Status>(),
                          "`updateSolution(featureId, inputs?, choices?, cut?)` — `featureId` — соединение активного элемента → `inputs`, `choices` сливаются с прежними: названный ключ заменяет значение, `null` удаляет ключ, нет параметра (или `null`) — прежние значения (как `updateWeld`); не объект и не `null` — `API_INVALID_ARGUMENT` (`name` — параметр); `cut` задан — режим заменён; шаг `undo.updateSolution`. Почему: смена одного выбора не требует заново собирать все входы Ошибки: `API_NOT_FOUND`, `API_INVALID_ARGUMENT`, `API_INVALID_DEFINITION`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).updateSolution(arg<std::string>(p, "featureId"), (p.contains("inputs") ? arg<::construe::Json>(p, "inputs") : []() -> ::construe::Json { return Json(); }()), (p.contains("choices") ? arg<::construe::Json>(p, "choices") : []() -> ::construe::Json { return Json(); }()), (p.contains("cut") ? arg<std::optional<std::string>>(p, "cut") : []() -> std::optional<std::string> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"solutions.updateSolutionAxes", false, {param<std::string>("featureId", true), param<::construe::Json>("inputs", false), param<std::vector<std::string>>("axes", false), param<::construe::Json>("choices", false), param<std::optional<std::string>>("cut", false), param<::construe::Json>("points", false)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`updateSolutionAxes(featureId, inputs?, axes?, choices?, cut?, points?) -> [FeatureId]` — Правка с осями (solutions.md §7.11): вход оси рамки `featureId` получает все оси `axes` (одна — её ссылка, несколько — список), дальше — как `updateSolution` (`inputs` и `choices` сливаются с прежними) (один шаг `undo.updateSolution`); пустой `axes` — вход как в `inputs`. `points` — как у `applySolutionAxes`; новый эскиз точек встаёт непосредственно перед соединением (solutions.md §7.12а). Ответ — `[feature]` Ошибки: Как у `updateSolution`; `API_INVALID_ARGUMENT` (`axes`) — у решения нет входа оси рамки",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).updateSolutionAxes(arg<std::string>(p, "featureId"), (p.contains("inputs") ? arg<::construe::Json>(p, "inputs") : []() -> ::construe::Json { return Json(); }()), (p.contains("axes") ? arg<std::vector<std::string>>(p, "axes") : []() -> std::vector<std::string> { return {}; }()), (p.contains("choices") ? arg<::construe::Json>(p, "choices") : []() -> ::construe::Json { return Json(); }()), (p.contains("cut") ? arg<std::optional<std::string>>(p, "cut") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("points") ? arg<::construe::Json>(p, "points") : []() -> ::construe::Json { return Json(); }()))); }, false});
    t.commands.push_back({"solutions.connectionReport", true, {param<std::string>("featureId", true)}, resultSchema<std::optional<::construe::Json>>(),
                          "`connectionReport(featureId)` — Отчёт соединения (solutions.md §7.7) в итоговом состоянии активной сборки или «нет» (соединение с ошибкой, подавлено, откачено)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_solutions::Solutions(s).connectionReport(arg<std::string>(p, "featureId"))); }, false});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("solutions"); }
} registration;

}
