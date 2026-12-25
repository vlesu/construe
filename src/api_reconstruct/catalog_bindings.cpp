// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_reconstruct/reconstruction.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api::ReconstructOptions> {
    static constexpr const char* title = "api::ReconstructOptions";
    static constexpr auto list = std::make_tuple(field("roundTolerance", &construe::api::ReconstructOptions::roundTolerance), field("healTolerance", &construe::api::ReconstructOptions::healTolerance), field("replace", &construe::api::ReconstructOptions::replace), field("productSeconds", &construe::api::ReconstructOptions::productSeconds), field("bodySeconds", &construe::api::ReconstructOptions::bodySeconds), field("keepPartial", &construe::api::ReconstructOptions::keepPartial));
};
template <>
struct Fields<construe::api::ReconstructReport> {
    static constexpr const char* title = "api::ReconstructReport";
    static constexpr auto list = std::make_tuple(field("element", &construe::api::ReconstructReport::element), field("level", &construe::api::ReconstructReport::level), field("features", &construe::api::ReconstructReport::features), field("base", &construe::api::ReconstructReport::base), field("notes", &construe::api::ReconstructReport::notes), field("noteFaces", &construe::api::ReconstructReport::noteFaces), field("notePoints", &construe::api::ReconstructReport::notePoints), field("faces", &construe::api::ReconstructReport::faces), field("baseFaces", &construe::api::ReconstructReport::baseFaces), field("rounded", &construe::api::ReconstructReport::rounded), field("roundChanged", &construe::api::ReconstructReport::roundChanged), field("baseMatchesCore", &construe::api::ReconstructReport::baseMatchesCore), field("parts", &construe::api::ReconstructReport::parts), field("instances", &construe::api::ReconstructReport::instances), field("assembly", &construe::api::ReconstructReport::assembly), field("heal", &construe::api::ReconstructReport::heal), field("replaced", &construe::api::ReconstructReport::replaced), field("remapped", &construe::api::ReconstructReport::remapped), field("lostRefs", &construe::api::ReconstructReport::lostRefs), field("lostKinds", &construe::api::ReconstructReport::lostKinds));
};
template <>
struct Fields<construe::api::ReconstructReport::Heal> {
    static constexpr const char* title = "api::ReconstructReport::Heal";
    static constexpr auto list = std::make_tuple(field("healed", &construe::api::ReconstructReport::Heal::healed), field("toleranceBefore", &construe::api::ReconstructReport::Heal::toleranceBefore), field("toleranceAfter", &construe::api::ReconstructReport::Heal::toleranceAfter));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_reconstruct;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "reconstruct";
    t.commands.push_back({"reconstruct.reconstructBody", false, {param<std::string>("bodyElement", true), param<::construe::api::ReconstructOptions>("options", false)}, resultSchema<Result<::construe::api::ReconstructReport>>(),
                          "`reconstructBody(bodyElement: ElementId, options?: {roundTolerance: number = 0, healTolerance: number = 0, replace: bool = false, keepPartial: bool = false}) -> ReconstructReport` — Синхронная команда, один шаг `undo.reconstruct` (`params.name` — имя новой детали). `healTolerance` — допуск лечения формы тела перед распознаванием (мм; 0 — без лечения; как в `importStep`, core-api.md §4.7б; §1): тело, импортированное без лечения, восстанавливается так же, как при импорте с лечением; исходное тело не меняется. `roundTolerance` — допустимое округление значений размеров восстановленной детали (мм; углы — градусы; 0 — точные значения; §5.4). Распознавание — rec.md §4, построение — §5: форма тела (`kernel.shapeFromBrep` фичи `import`) → план → новая деталь во временном сеансе-копии (рабочий поток сеанса не участвует; команда ждёт регенерации копии) → проверка совпадения (§6) → новая деталь «<имя тела> (история)» вставляется сразу после тела и становится активной. Тело из нескольких solid'ов —" " деталь на каждую группу одинаковых solid'ов «<имя тела> (история, тело N)» по порядку сразу после тела и сборка «<имя тела> (история)» из них сразу после деталей (экземпляр на каждый solid в исходном положении), активна сборка (§5.6, §5.7). Исходный элемент не меняется. Эскизы детали образмериваются `sketchFullyDefine` (core-api.md §4.6.2): слабых размеров у них нет. Замещение (`replace`; приложение — при импорте с «распознать конструкцию», app-ux/files.md §10.7): удачное восстановление — уровень `full` (у нескольких solid'ов — у всех деталей) — заменяет тело: результат получает имя тела (у нескольких solid'ов — сборка; детали — «<имя тела> - тело N», правило уникальности §5.1), ставится на место тела, экземпляры сборок документа, ссылавшиеся на тело, ссылаются на результат, тело удаляется (если тело было активным — активен результат); неудачное (`partial`, `importOnly`) документ не меняет — шага отмены нет, `element` отчёта — тело, поле `replaced` = `false` (у замещения — `true`; без" " `replace` — `false`). С `replace` и `keepPartial` (команда «Распознать конструкцию», app-ux/assembly.md §8а) неудачное восстановление добавляется, как без `replace` (имена «… (история)», тело и ссылки на него не меняются); без `replace` `keepPartial` ничего не меняет. Замещение — один шаг отмены `undo.reconstruct`; кроме экземпляров на результат переводятся базовые виды чертежей документа, ссылавшиеся на тело.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_reconstruct::Reconstruction(s).reconstructBody(arg<std::string>(p, "bodyElement"), (p.contains("options") ? arg<::construe::api::ReconstructOptions>(p, "options") : []() -> ::construe::api::ReconstructOptions { return {}; }()))); }, false});
    t.excluded.push_back({"reconstruct.applyReconstruct", "prepared"});
    t.excluded.push_back({"reconstruct.prepareReconstruct", "prepared"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("reconstruct"); }
} registration;

}
