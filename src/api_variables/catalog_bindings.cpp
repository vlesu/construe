// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_variables/variables.h"
#include "doc/model.h"

namespace construe::api::catalog {

template <>
struct EnumNames<construe::api::ExpressionName::Kind> {
    static constexpr const char* title = "api::ExpressionName::Kind";
    static constexpr std::array<std::pair<construe::api::ExpressionName::Kind, const char*>, 3> list{{{construe::api::ExpressionName::Kind::Variable, "Variable"}, {construe::api::ExpressionName::Kind::Function, "Function"}, {construe::api::ExpressionName::Kind::Builtin, "Builtin"}}};
};
template <>
struct EnumNames<construe::expr::AngleUnit> {
    static constexpr const char* title = "expr::AngleUnit";
    static constexpr std::array<std::pair<construe::expr::AngleUnit, const char*>, 2> list{{{construe::expr::AngleUnit::deg, "deg"}, {construe::expr::AngleUnit::rad, "rad"}}};
};
template <>
struct EnumNames<construe::expr::LengthUnit> {
    static constexpr const char* title = "expr::LengthUnit";
    static constexpr std::array<std::pair<construe::expr::LengthUnit, const char*>, 5> list{{{construe::expr::LengthUnit::mm, "mm"}, {construe::expr::LengthUnit::cm, "cm"}, {construe::expr::LengthUnit::m, "m"}, {construe::expr::LengthUnit::in, "in"}, {construe::expr::LengthUnit::ft, "ft"}}};
};
template <>
struct EnumNames<construe::expr::VarType> {
    static constexpr const char* title = "expr::VarType";
    static constexpr std::array<std::pair<construe::expr::VarType, const char*>, 4> list{{{construe::expr::VarType::Float, "Float"}, {construe::expr::VarType::Int, "Int"}, {construe::expr::VarType::String, "String"}, {construe::expr::VarType::List, "List"}}};
};
template <>
struct Fields<construe::api::ExpressionCheck> {
    static constexpr const char* title = "api::ExpressionCheck";
    static constexpr auto list = std::make_tuple(field("value", &construe::api::ExpressionCheck::value), field("valueInDocUnits", &construe::api::ExpressionCheck::valueInDocUnits), field("dim", &construe::api::ExpressionCheck::dim));
};
template <>
struct Fields<construe::api::ExpressionName> {
    static constexpr const char* title = "api::ExpressionName";
    static constexpr auto list = std::make_tuple(field("name", &construe::api::ExpressionName::name), field("kind", &construe::api::ExpressionName::kind), field("params", &construe::api::ExpressionName::params));
};
template <>
struct Fields<construe::api::InstanceVariables> {
    static constexpr const char* title = "api::InstanceVariables";
    static constexpr auto list = std::make_tuple(field("qualifier", &construe::api::InstanceVariables::qualifier), field("variables", &construe::api::InstanceVariables::variables), field("tables", &construe::api::InstanceVariables::tables), field("variantRows", &construe::api::InstanceVariables::variantRows), field("overrides", &construe::api::InstanceVariables::overrides), field("standard", &construe::api::InstanceVariables::standard));
};
template <>
struct Fields<construe::api::ParsedVariantTable> {
    static constexpr const char* title = "api::ParsedVariantTable";
    static constexpr auto list = std::make_tuple(field("columns", &construe::api::ParsedVariantTable::columns), field("variants", &construe::api::ParsedVariantTable::variants));
};
template <>
struct Fields<construe::api::VariantTableDef> {
    static constexpr const char* title = "api::VariantTableDef";
    static constexpr auto list = std::make_tuple(field("name", &construe::api::VariantTableDef::name), field("columns", &construe::api::VariantTableDef::columns), field("variants", &construe::api::VariantTableDef::variants), field("active", &construe::api::VariantTableDef::active));
};
template <>
struct Fields<construe::doc::Instance> {
    static constexpr const char* title = "doc::Instance";
    static constexpr auto list = std::make_tuple(prop<construe::doc::Instance>("id", [](auto& r) -> auto& { return r.id(); }), prop<construe::doc::Instance>("name", [](auto& r) -> auto& { return r.name(); }), prop<construe::doc::Instance>("refElement", [](auto& r) -> auto& { return r.refElement(); }), prop<construe::doc::Instance>("refFile", [](auto& r) -> auto& { return r.refFile(); }), prop<construe::doc::Instance>("position", [](auto& r) -> auto& { return r.position(); }), prop<construe::doc::Instance>("rotation", [](auto& r) -> auto& { return r.rotation(); }), prop<construe::doc::Instance>("fixed", [](auto& r) -> auto& { return r.fixed(); }), prop<construe::doc::Instance>("suppressed", [](auto& r) -> auto& { return r.suppressed(); }), prop<construe::doc::Instance>("hidden", [](auto& r) -> auto& { return r.hidden(); }), prop<construe::doc::Instance>("transparent", [](auto& r) -> auto& { return r.transparent(); }), prop<construe::doc::Instance>("color", [](auto& r) -> auto& { return r.color(); }), prop<construe::doc::Instance>("appearance", [](auto& r) -> auto& { return r.appearance(); }), prop<construe::doc::Instance>("variantRows", [](auto& r) -> auto& { return r.variantRows(); }), prop<construe::doc::Instance>("overrides", [](auto& r) -> auto& { return r.overrides(); }), prop<construe::doc::Instance>("libraryStandard", [](auto& r) -> auto& { return r.libraryStandard(); }), prop<construe::doc::Instance>("followCuts", [](auto& r) -> auto& { return r.followCuts(); }), prop<construe::doc::Instance>("cutPlaces", [](auto& r) -> auto& { return r.cutPlaces(); }), prop<construe::doc::Instance>("form", [](auto& r) -> auto& { return r.form(); }), prop<construe::doc::Instance>("flexible", [](auto& r) -> auto& { return r.flexible(); }));
};
template <>
struct Fields<construe::doc::Instance::FormPlacement> {
    static constexpr const char* title = "doc::Instance::FormPlacement";
    static constexpr auto list = std::make_tuple(field("path", &construe::doc::Instance::FormPlacement::path), field("position", &construe::doc::Instance::FormPlacement::position), field("rotation", &construe::doc::Instance::FormPlacement::rotation));
};
template <>
struct Fields<construe::doc::InstanceOverride> {
    static constexpr const char* title = "doc::InstanceOverride";
    static constexpr auto list = std::make_tuple(field("variable", &construe::doc::InstanceOverride::variable), field("expr", &construe::doc::InstanceOverride::expr));
};
template <>
struct Fields<construe::doc::InstanceVariantRow> {
    static constexpr const char* title = "doc::InstanceVariantRow";
    static constexpr auto list = std::make_tuple(field("table", &construe::doc::InstanceVariantRow::table), field("row", &construe::doc::InstanceVariantRow::row), field("variable", &construe::doc::InstanceVariantRow::variable));
};
template <>
struct Fields<construe::doc::Variable> {
    static constexpr const char* title = "doc::Variable";
    static constexpr auto list = std::make_tuple(field("id", &construe::doc::Variable::id), field("name", &construe::doc::Variable::name), field("type", &construe::doc::Variable::type), field("expr", &construe::doc::Variable::expr), field("values", &construe::doc::Variable::values), field("comment", &construe::doc::Variable::comment), field("textValues", &construe::doc::Variable::textValues), field("params", &construe::doc::Variable::params));
};
template <>
struct Fields<construe::doc::VariantRow> {
    static constexpr const char* title = "doc::VariantRow";
    static constexpr auto list = std::make_tuple(field("name", &construe::doc::VariantRow::name), field("values", &construe::doc::VariantRow::values));
};
template <>
struct Fields<construe::doc::VariantTable> {
    static constexpr const char* title = "doc::VariantTable";
    static constexpr auto list = std::make_tuple(field("id", &construe::doc::VariantTable::id), field("name", &construe::doc::VariantTable::name), field("columns", &construe::doc::VariantTable::columns), field("variants", &construe::doc::VariantTable::variants), field("active", &construe::doc::VariantTable::active));
};
template <>
struct Fields<construe::expr::Dim> {
    static constexpr const char* title = "expr::Dim";
    static constexpr auto list = std::make_tuple(field("L", &construe::expr::Dim::L), field("A", &construe::expr::Dim::A), field("M", &construe::expr::Dim::M), field("T", &construe::expr::Dim::T));
};
template <>
struct Fields<construe::expr::DocumentUnits> {
    static constexpr const char* title = "expr::DocumentUnits";
    static constexpr auto list = std::make_tuple(field("length", &construe::expr::DocumentUnits::length), field("angle", &construe::expr::DocumentUnits::angle));
};
template <>
struct Fields<construe::expr::Quantity> {
    static constexpr const char* title = "expr::Quantity";
    static constexpr auto list = std::make_tuple(field("value", &construe::expr::Quantity::value), field("dim", &construe::expr::Quantity::dim));
};
template <>
struct Fields<construe::expr::UserFunction> {
    static constexpr const char* title = "expr::UserFunction";
    static constexpr auto list = std::make_tuple(field("name", &construe::expr::UserFunction::name), field("params", &construe::expr::UserFunction::params));
};
template <>
struct Fields<construe::expr::VariableEntry> {
    static constexpr const char* title = "expr::VariableEntry";
    static constexpr auto list = std::make_tuple(field("id", &construe::expr::VariableEntry::id), field("name", &construe::expr::VariableEntry::name), field("type", &construe::expr::VariableEntry::type), field("value", &construe::expr::VariableEntry::value), field("text", &construe::expr::VariableEntry::text), field("textList", &construe::expr::VariableEntry::textList), field("function", &construe::expr::VariableEntry::function));
};
template <>
struct Fields<construe::expr::VariableTable> {
    static constexpr const char* title = "expr::VariableTable";
    static constexpr auto list = std::make_tuple(field("entries", &construe::expr::VariableTable::entries));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_variables;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "variables";
    t.commands.push_back({"variables.setUnits", false, {param<std::string>("lengthUnit", true), param<std::string>("angleUnit", true)}, resultSchema<::construe::Status>(),
                          "`setUnits(lengthUnit, angleUnit)` — Document units: lengthUnit and angleUnit — names of expr::parseLengthUnit and expr::parseAngleUnit. Unitless numbers of every length and angle field of every element are converted so that the model does not change; dimensionless and free fields are kept. Errors: API_INVALID_ARGUMENT (name \"units.length\" or \"units.angle\"). Undo step undo.setUnits.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).setUnits(arg<std::string>(p, "lengthUnit"), arg<std::string>(p, "angleUnit"))); }, false});
    t.commands.push_back({"variables.addVariable", false, {param<std::string>("name", true), param<std::string>("expression", true), param<std::optional<std::string>>("comment", false), param<std::string>("type", false), param<std::vector<std::string>>("values", false)}, resultSchema<Result<std::string>>(),
                          "`addVariable(name, expression, comment?, type?, values?) -> VariableId` — `name` соответствует грамматике имени (doc.md §2.3), не зарезервировано, уникально → переменная в конце списка; эскизы — api_sketch.md §4.6 Ошибки: `API_INVALID_NAME`, `EXPR_RESERVED_NAME`, `DOC_DUPLICATE_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).addVariable(arg<std::string>(p, "name"), arg<std::string>(p, "expression"), (p.contains("comment") ? arg<std::optional<std::string>>(p, "comment") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("type") ? arg<std::string>(p, "type") : []() -> std::string { return "float"; }()), (p.contains("values") ? arg<std::vector<std::string>>(p, "values") : []() -> std::vector<std::string> { return {}; }()))); }, false});
    t.commands.push_back({"variables.updateVariable", false, {param<std::string>("id", true), param<std::optional<std::string>>("name", false), param<std::optional<std::string>>("expression", false), param<std::optional<std::optional<std::string>>>("comment", false)}, resultSchema<::construe::Status>(),
                          "`updateVariable(id, name?, expression?, comment?)` — Переменная существует; новое имя — как выше (прежнее имя не проверяется) → поля заменены; новое имя переименовывает так же, как `renameVariableEverywhere` (ниже): в той же ревизии каждая ссылка на прежнее имя заменена новым — переименование никогда не ломает ссылок; эскизы — api_sketch.md §4.6. Почему: два пути переименования — одно правило Ошибки: `API_NOT_FOUND`, `API_INVALID_NAME`, `EXPR_RESERVED_NAME`, `DOC_DUPLICATE_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).updateVariable(arg<std::string>(p, "id"), (p.contains("name") ? arg<std::optional<std::string>>(p, "name") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("expression") ? arg<std::optional<std::string>>(p, "expression") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("comment") ? arg<std::optional<std::optional<std::string>>>(p, "comment") : []() -> std::optional<std::optional<std::string>> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"variables.renameVariableEverywhere", false, {param<std::string>("id", true), param<std::string>("name", true)}, resultSchema<::construe::Status>(),
                          "`renameVariableEverywhere(id, name)` — Как `updateVariable` с новым именем (те же проверки имени и то же переписывание ссылок; то же имя — успех без изменений): в той же ревизии каждая ссылка на прежнее имя заменена новым — `expr.renameReference` (по дереву разбора: только идентификатор целиком) во всех выражениях документа — обход `doc.visitExpressions` (doc.md §2.11а: переменные, кроме `string` и перечней строк, и пункты `list`; тело функции — кроме функций с параметром прежнего имени; ячейки таблиц вариантов, кроме столбцов `string`-переменных; выражения фич всех элементов — размеры эскизов, параметры фич; смещения разрезов; значения сопряжений; катеты и прерывистость швов; формулы экземпляров; параметры массивов экземпляров); шаг `undo.updateVariable`; эскизы — api_sketch.md §4.6 Ошибки: `API_NOT_FOUND`, `API_INVALID_NAME`, `EXPR_RESERVED_NAME`, `DOC_DUPLICATE_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).renameVariableEverywhere(arg<std::string>(p, "id"), arg<std::string>(p, "name"))); }, false});
    t.commands.push_back({"variables.deleteVariable", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`deleteVariable(id)` — Переменная существует → удалена; ссылки на неё получат `EXPR_UNKNOWN_NAME` при вычислении; эскизы — api_sketch.md §4.6; в той же ревизии у экземпляров всех сборок документа, вставляющих объект этого же документа (`ref.file` пуст), снимаются формулы `overrides` с `variable` = `id` — экземпляр берёт выражения переменных своего объекта (экземпляры связанных файлов и копий библиотеки ссылаются на переменные своих документов — не меняются; формулы других переменных — не меняются); отмена одним шагом возвращает переменную и формулы. Почему: висящая формула остановила бы экземпляр ошибкой `ASM_VARIABLE_NOT_FOUND` Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).deleteVariable(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"variables.deleteVariables", false, {param<std::vector<std::string>>("ids", true)}, resultSchema<::construe::Status>(),
                          "`deleteVariables(ids)` — Несколько переменных — одним шагом отмены «Удаление переменных» (`undo.deleteVariables`, без `params.name`), каждая — как `deleteVariable` (со столбцом таблицы вариантов, пересборка групп эскизов — один раз); повтор ID не ошибка; один ID — ровно `deleteVariable` Ошибки: `API_NOT_FOUND` — какого-либо ID нет (ничего не удалено); `API_INVALID_ARGUMENT` (`name: \"ids\"`) — список пуст",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).deleteVariables(arg<std::vector<std::string>>(p, "ids"))); }, false});
    t.commands.push_back({"variables.setVariableType", false, {param<std::string>("id", true), param<std::string>("type", true), param<std::vector<std::string>>("values", false), param<bool>("textValues", false)}, resultSchema<::construe::Status>(),
                          "`setVariableType(id, type, values?, textValues = false)` — `type` ∈ {`float`, `int`, `string`, `list`} (иначе `API_INVALID_ARGUMENT` `name: \"type\"`); у `list` `values` — непустой список непустых строк без повторов, у остальных типов `values` не передаётся (иначе `API_INVALID_ARGUMENT` `name: \"values\"`) → поля записаны (у не-`list` перечень удалён); `textValues` — перечень строк (`valueType`; только у `list`, иначе `API_INVALID_ARGUMENT` `name: \"textValues\"`); у функции (`params`) тип — только `float` (`API_INVALID_ARGUMENT` `name: \"type\"`); если у `list` текущее `expr` не из перечня — `expr` = `values[0]`; шаг `undo.updateVariable` Ошибки: `API_NOT_FOUND`, `API_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).setVariableType(arg<std::string>(p, "id"), arg<std::string>(p, "type"), (p.contains("values") ? arg<std::vector<std::string>>(p, "values") : []() -> std::vector<std::string> { return {}; }()), (p.contains("textValues") ? arg<bool>(p, "textValues") : []() -> bool { return false; }()))); }, false});
    t.commands.push_back({"variables.setVariableParams", false, {param<std::string>("id", true), param<std::vector<std::string>>("params", true)}, resultSchema<::construe::Status>(),
                          "`setVariableParams(id, params)` — `params` — идентификаторы без повторов, не равные имени переменной (иначе `API_INVALID_NAME` с `name` = параметр), не зарезервированные (`EXPR_RESERVED_NAME`); непустой — только у `float` (`API_INVALID_ARGUMENT` `name: \"params\"`) → `params` записаны: переменная — функция `name(params…)` с телом `expr` (expr.md §5в), пустой — снова обычная переменная; те же — без изменений; шаг `undo.updateVariable`. Переименование функции — `updateVariable`/`renameVariableEverywhere`: вызовы `f(…)` — ссылки и переименовываются; тело функции с параметром прежнего имени переменной не меняется Ошибки: `API_NOT_FOUND`, `API_INVALID_NAME`, `EXPR_RESERVED_NAME`, `API_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).setVariableParams(arg<std::string>(p, "id"), arg<std::vector<std::string>>(p, "params"))); }, false});
    t.commands.push_back({"variables.addVariantTable", false, {param<::construe::api::VariantTableDef>("def", true)}, resultSchema<Result<std::string>>(),
                          "`addVariantTable(def) -> TableId` — `def` — непустое (не задано — имя по умолчанию, doc.md §2.12); `columns` — непустой список ID существующих переменных без повторов, не столбцы других таблиц; `variants` — `[{name, values}]` ≥ 1, имена непустые и уникальные, ячеек по числу столбцов; `active` — имя строки (нет — первая) → таблица в конце `variantTables`, ID из счётчика `table`; итоговый документ проходит проверку `doc::validate`; шаг `undo.addVariantTable` Ошибки: `API_NOT_FOUND` — нет переменной-столбца; `DOC_BAD_REF_KIND` (`id` — столбец, `expected: \"distinct\"`) — повтор столбца или столбец другой таблицы; `API_INVALID_ARGUMENT` (`def` — `def`, `columns`, `variants` или `active`) — пустое имя таблицы, нет столбцов, нет строк, пустое имя строки или число ячеек ≠ числу столбцов, нет строки `active`; `DOC_DUPLICATE_NAME` (`def` — повторённое) — повтор имени строки",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).addVariantTable(arg<::construe::api::VariantTableDef>(p, "def"))); }, false});
    t.commands.push_back({"variables.updateVariantTable", false, {param<std::string>("id", true), param<::construe::api::VariantTableDef>("def", true)}, resultSchema<::construe::Status>(),
                          "`updateVariantTable(id, def)` — `def` — часть полей `{name, columns, variants, active}` → поля заменены; итог проверяется как `addVariantTable`; если `active` не задан и прежней активной строки больше нет — активна первая; ссылки экземпляров `variantRows` не переписываются (замена набора строк, не переименование — для него `renameVariantRow`); шаг `undo.updateVariantTable` Ошибки: `API_NOT_FOUND` (нет таблицы), остальные — как у `addVariantTable`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).updateVariantTable(arg<std::string>(p, "id"), arg<::construe::api::VariantTableDef>(p, "def"))); }, false});
    t.commands.push_back({"variables.setActiveVariant", false, {param<std::string>("id", true), param<std::string>("row", true)}, resultSchema<::construe::Status>(),
                          "`setActiveVariant(id, row)` — Строка существует → `active` = `row`; та же — без изменений; шаг `undo.setActiveVariant` Ошибки: `API_NOT_FOUND` (нет таблицы или строки)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).setActiveVariant(arg<std::string>(p, "id"), arg<std::string>(p, "row"))); }, false});
    t.commands.push_back({"variables.renameVariantRow", false, {param<std::string>("id", true), param<std::string>("row", true), param<std::string>("name", true)}, resultSchema<::construe::Status>(),
                          "`renameVariantRow(id, row, name)` — Таблица `id` и её строка `row` существуют; `name` — непустое (иначе `API_INVALID_ARGUMENT`, `name: \"name\"`), не имя другой строки этой таблицы (иначе `DOC_DUPLICATE_NAME`); то же имя — успех без изменений и без шага → `variants[…].name` = `name`; если строка была активной — `active` = `name`; в той же ревизии у каждого экземпляра всех сборок этого документа, вставляющего объект этого же документа (`ref.file` пуст), запись `variantRows` с `table` = `id` и `row` = `row` получает `row` = `name` (экземпляры связанных файлов и копий библиотеки ссылаются на таблицы своих документов — не меняются; записи других таблиц и других строк — не меняются); шаг `undo.updateVariantTable` — отмена одним шагом возвращает имя, `active` и ссылки экземпляров (doc.md §2.11а) Ошибки: `API_NOT_FOUND` (нет таблицы или строки `row`), `API_INVALID_ARGUMENT`, `DOC_DUPLICATE_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).renameVariantRow(arg<std::string>(p, "id"), arg<std::string>(p, "row"), arg<std::string>(p, "name"))); }, false});
    t.commands.push_back({"variables.deleteVariantTable", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`deleteVariantTable(id)` — → таблица удалена (переменные остаются со своими `expr`); выбор её строк `variantRows` у экземпляров, вставляющих объект этого документа, снят в том же шаге — экземпляр берёт выражения переменных (экземпляры других файлов — другой документ); шаг `undo.deleteVariantTable`. Почему: висящий выбор строки остановил бы экземпляр ошибкой `ASM_VARIANT_NOT_FOUND` Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).deleteVariantTable(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"variables.variantTableText", true, {param<std::string>("id", true), param<char>("delimiter", false)}, resultSchema<Result<std::string>>(),
                          "`variantTableText(id, delimiter = \",\")` — Таблица в текстовом виде (§4.3а); заголовок столбца — имя переменной; нет таблицы — `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).variantTableText(arg<std::string>(p, "id"), (p.contains("delimiter") ? arg<char>(p, "delimiter") : []() -> char { return ','; }()))); }, false});
    t.commands.push_back({"variables.parseVariantTableText", true, {param<std::string>("text", true)}, resultSchema<Result<::construe::api::ParsedVariantTable>>(),
                          "`parseVariantTableText(text) -> {columns: list<VariableId>, variants}` — Разбор текста (§4.3а) и сопоставление заголовков с переменными документа по имени; неизвестное имя — `API_NOT_FOUND` (`name`, `line` = 1, `column` — номер поля заголовка, с 1); ошибки разбора — §4.3а",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).parseVariantTableText(arg<std::string>(p, "text"))); }, false});
    t.commands.push_back({"variables.setInstanceVariables", false, {param<std::string>("id", true), param<std::optional<std::vector<::construe::doc::InstanceVariantRow>>>("variantRows", false), param<std::optional<std::vector<::construe::doc::InstanceOverride>>>("overrides", false)}, resultSchema<::construe::Status>(),
                          "`setInstanceVariables(id, variantRows?, overrides?)` — Экземпляр верхнего уровня активной сборки; каждое переданное поле заменяет поле экземпляра (пустой массив — удалить); таблицы, строки и переменные проверяются в документе вставленного объекта (этот или связанный файл) → поля записаны; без изменений — ничего; шаг `undo.instanceVariables`. `variantRows`: таблица и строка существуют (иначе `API_NOT_FOUND`), таблица — не больше одного раза (иначе `API_INVALID_ARGUMENT` `name: \"variantRows\"`); у копии библиотечной детали строка таблицы типоразмеров — из строк стандарта обозначения экземпляра (library.md §7; иначе `API_INVALID_ARGUMENT` `name: \"row\"`). `overrides`: переменная существует (иначе `API_NOT_FOUND`), выражение непустое и переменная — не больше одного раза (иначе `API_INVALID_ARGUMENT` `name: \"overrides\"`); у копии библиотечной детали новая формула для столбца таблицы типоразмеров — `API_LIBRARY_STANDARD_VARIABLE` (`name` — имя переменной; уже записанная в экземпляре формула ос" "таётся допустимой; library.md §6.8) Ошибки: `API_DRAG_ACTIVE`, `API_NOT_ASSEMBLY`, `API_NOT_FOUND`, `API_INVALID_ARGUMENT`, `API_LIBRARY_STANDARD_VARIABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).setInstanceVariables(arg<std::string>(p, "id"), (p.contains("variantRows") ? arg<std::optional<std::vector<::construe::doc::InstanceVariantRow>>>(p, "variantRows") : []() -> std::optional<std::vector<::construe::doc::InstanceVariantRow>> { return std::nullopt; }()), (p.contains("overrides") ? arg<std::optional<std::vector<::construe::doc::InstanceOverride>>>(p, "overrides") : []() -> std::optional<std::vector<::construe::doc::InstanceOverride>> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"variables.instanceVariables", true, {param<std::string>("id", true)}, resultSchema<Result<::construe::api::InstanceVariables>>(),
                          "`instanceVariables(id) -> {qualifier, variables, tables, variantRows, overrides, standard}` — Для экземпляра верхнего уровня активной сборки: квалификатор (assembly.md §2а), переменные документа вставленного объекта (`id`, `name`, `type`, `values`, `comment`, выражение по умолчанию) и его таблицы вариантов; `variantRows`, `overrides` — выборы строк и формулы экземпляра; `standard` — ID переменных, заданных стандартом (столбцы таблицы типоразмеров копии библиотечной детали, library.md §6.3; у остальных вставок пусто) — им формула экземпляра не задаётся; значения — в `variableValues()` под именами `Q.v`. Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND` (нет экземпляра или вставленного объекта)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).instanceVariables(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"variables.standardVariables", true, {param<::construe::doc::Instance>("in", true)}, resultSchema<std::set<std::string>>(),
                          "`standardVariables(in)` — Variable IDs of the inserted object that an instance formula may not override: the columns of the sizes table of a library copy; another instance — none.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).standardVariables(arg<::construe::doc::Instance>(p, "in"))); }, false});
    t.commands.push_back({"variables.checkExpression", true, {param<std::string>("text", true), param<std::optional<::construe::expr::Dim>>("expected", false)}, resultSchema<Result<::construe::api::ExpressionCheck>>(),
                          "`checkExpression(text, expected?: Dim \\| Any)` — Значение во внутренних единицах и в единицах документа или ошибка `EXPR_*` с `position` — по переменным текущей ревизии (expr.md §2.3, §6 `evaluateField`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).checkExpression(arg<std::string>(p, "text"), (p.contains("expected") ? arg<std::optional<::construe::expr::Dim>>(p, "expected") : []() -> std::optional<::construe::expr::Dim> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"variables.expressionNames", true, {}, resultSchema<std::vector<::construe::api::ExpressionName>>(),
                          "`expressionNames()` — Имена, которые принимает поле выражения сейчас (то же окружение, что у `checkExpression`): переменные документа и экземпляров полными именами (`plate1.t`, expr.md §5б), имена размеров эскиза (core-api.md §5г), пользовательские функции с параметрами (core-api.md §5в), затем встроенные функции expr.md §3.2 (`expr::builtinFunctionNames`, в порядке таблицы функций); список `{name, kind: variable | function | builtin, params}`, внутри вида — по имени, без повторов (имя переменной, совпавшее со встроенной функцией, — один раз, как переменная)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_variables::Variables(s).expressionNames()); }, false});
    t.commands.push_back({"variables.units", true, {}, resultSchema<::construe::expr::DocumentUnits>(),
                          "`units()` — Единицы документа текущей ревизии (`DocumentUnits`, expr.md)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_variables::Variables(s).units()); }, false});
    t.commands.push_back({"variables.variableValues", true, {}, resultSchema<::construe::expr::VariableTable>(),
                          "`variableValues()` — Таблица переменных документа с переменными экземпляров (assembly.md §2а)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_variables::Variables(s).variableValues()); }, false});
    t.commands.push_back({"variables.variableReferenceCount", true, {param<std::string>("variableId", true)}, resultSchema<int>(),
                          "`variableReferenceCount(variableId)` — Число полей-выражений документа — те же поля, что переписывает `renameVariableEverywhere` (обход `doc.visitExpressions`, doc.md §2.11а; простое `v` и полное `Q.v` — как переписывание), — которые переименование изменило бы (`expr.renameReference`: идентификатор целиком), плюс формулы `overrides` экземпляров с этой переменной, которые снимает `deleteVariable`; её собственное выражение не считается; неизвестный ID — 0",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).variableReferenceCount(arg<std::string>(p, "variableId"))); }, false});
    t.commands.push_back({"variables.variantTableReferenceCount", true, {param<std::string>("tableId", true)}, resultSchema<int>(),
                          "`variantTableReferenceCount(tableId)` — Число выборов строк `variantRows` этой таблицы у экземпляров, вставляющих объект этого документа, — те, что снимает `deleteVariantTable` (§4.3); неизвестный ID — 0",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_variables::Variables(s).variantTableReferenceCount(arg<std::string>(p, "tableId"))); }, false});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("variables"); }
} registration;

}
