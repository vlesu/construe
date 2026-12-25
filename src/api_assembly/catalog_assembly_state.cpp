// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_assembly/assembly_state_area.h"

namespace construe::api::catalog {

template <>
struct Codec<construe::regen::AssemblyState> : AssemblyStateCodec<construe::regen::AssemblyState> {};
template <>
struct Fields<construe::api::InstanceInfo> {
    static constexpr const char* title = "api::InstanceInfo";
    static constexpr auto list = std::make_tuple(field("name", &construe::api::InstanceInfo::name), field("designation", &construe::api::InstanceInfo::designation), field("material", &construe::api::InstanceInfo::material), field("library", &construe::api::InstanceInfo::library), field("libraryStandard", &construe::api::InstanceInfo::libraryStandard), field("volume", &construe::api::InstanceInfo::volume), field("mass", &construe::api::InstanceInfo::mass));
};
template <>
struct Fields<construe::doc::LibraryPart> {
    static constexpr const char* title = "doc::LibraryPart";
    static constexpr auto list = std::make_tuple(field("id", &construe::doc::LibraryPart::id), field("package", &construe::doc::LibraryPart::package), field("fingerprint", &construe::doc::LibraryPart::fingerprint), field("version", &construe::doc::LibraryPart::version), field("title", &construe::doc::LibraryPart::title), field("standard", &construe::doc::LibraryPart::standard), field("designation", &construe::doc::LibraryPart::designation), field("designations", &construe::doc::LibraryPart::designations), field("titles", &construe::doc::LibraryPart::titles), field("sizesTable", &construe::doc::LibraryPart::sizesTable), field("kind", &construe::doc::LibraryPart::kind), field("profile", &construe::doc::LibraryPart::profile), field("noSection", &construe::doc::LibraryPart::noSection), field("kit", &construe::doc::LibraryPart::kit), field("placeDiameter", &construe::doc::LibraryPart::placeDiameter), field("document", &construe::doc::LibraryPart::document));
};
template <>
struct Fields<construe::doc::LibraryPart::Designation> {
    static constexpr const char* title = "doc::LibraryPart::Designation";
    static constexpr auto list = std::make_tuple(field("standard", &construe::doc::LibraryPart::Designation::standard), field("designation", &construe::doc::LibraryPart::Designation::designation), field("rows", &construe::doc::LibraryPart::Designation::rows));
};
template <>
struct Fields<construe::doc::LibraryPart::PlaceDiameter> {
    static constexpr const char* title = "doc::LibraryPart::PlaceDiameter";
    static constexpr auto list = std::make_tuple(field("variable", &construe::doc::LibraryPart::PlaceDiameter::variable), field("min", &construe::doc::LibraryPart::PlaceDiameter::min), field("max", &construe::doc::LibraryPart::PlaceDiameter::max));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_assembly;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "assemblyState";
    t.commands.push_back({"assemblyState.updateMate", false, {param<std::string>("id", true), param<::construe::Json>("def", true)}, resultSchema<::construe::Status>(),
                          "`updateMate(id, def)` — `def` — часть полей `{type, refs, refModes, value, flip, nonParallel, contact, side, noRotation, gearKind, starts}` (другие ключи — `API_INVALID_DEFINITION`; без `side` в `def` прежняя сторона σ сохраняется, пока тип, ссылки, чтения, `nonParallel` и `contact` прежние, иначе — заново по текущему положению; тип не `distance`/`tangent` отбрасывает `nonParallel` и `side`, не `tangent` — `contact`; `flip: true` у пары со стороной — `side = −σ`, у `distance` плоскость–плоскость — с поворотом, assembly.md §7.4в); `noRotation`: без него в `def` прежнее сохраняется, пока итоговый тип — `concentric`; правка с тем же типом и теми же ссылками (`refs` в `def`, равные прежним, их не меняют) сохраняет `rotationAngle` (если `noRotation` было и осталось) и ветвь `angleBranch` (новое значение угла — та же ветвь), иначе они вычисляются, как у `addMate`; `previewMate` — так же; каждое заменяет поле сопряжения, `null` удаляет; если итоговый тип — не `distance`/`angle`/`gear` или тип" " сменился на не-`gear` и `def` не содержит `value`, прежнее `value` отбрасывается; `gearKind` без него в `def` сохраняется, пока тип — `gear`, `starts` — пока вид `\"worm\"`; `pitchCenter` сохраняется, пока тип — `gear`; `refModes`: без него в `def` прежние чтения сохраняются, пока ссылки те же (`refs` в `def`, равные прежним, — как у панели, — их не меняют) и итоговый тип — `coincident`/`distance`; другие ссылки без `refModes` — чтение нового сопряжения (`mateDefaultRefModes`), тип без настройки — обе `\"axis\"`; итог проверяется как `addMate` (правка типа, объектов, значения); `flip: true` — «Развернуть» (как у `addMate`), `false` — ничего; у `lock` `relative` вычисляется заново, если тип стал `lock` или изменены `refs`, иначе сохраняется; у `gear` `angles` — так же; имя сохраняется; шаг `undo.editMate` Ошибки: Как у `addMate`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::AssemblyStateArea(s).updateMate(arg<std::string>(p, "id"), arg<::construe::Json>(p, "def"))); }, false});
    t.commands.push_back({"assemblyState.updateWeld", false, {param<std::string>("id", true), param<::construe::Json>("def", true)}, resultSchema<::construe::Status>(),
                          "`updateWeld(id, def)` — `def` — часть полей записи (кроме `id`, `name`; другие ключи — `API_INVALID_DEFINITION`): каждое заменяет поле шва, `null` удаляет; `false` у полей «только `true`» — удаляет; итог проверяется как `addWeld`; имя сохраняется; без изменений — ничего; шаг `undo.editWeld` Ошибки: `API_NOT_FOUND`, как у `addWeld`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::AssemblyStateArea(s).updateWeld(arg<std::string>(p, "id"), arg<::construe::Json>(p, "def"))); }, false});
    t.commands.push_back({"assemblyState.assembly", true, {}, resultSchema<::construe::regen::AssemblyPtr>(),
                          "`assembly()` — `AssemblyState` последнего результата (regen_assembly.md §2), если активный элемент — сборка; иначе ничего",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_assembly::AssemblyStateArea(s).assembly()); }, false});
    t.commands.push_back({"assemblyState.assemblyVirtual", true, {}, resultSchema<::construe::regen::StatePtr>(),
                          "`assemblyVirtual()` — The virtual state of the published assembly (its reference geometry and sketches); null — as assembly.",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_assembly::AssemblyStateArea(s).assemblyVirtual()); }, false});
    t.commands.push_back({"assemblyState.instanceLibraryPart", true, {param<std::string>("id", true)}, resultSchema<const ::construe::doc::LibraryPart *>(),
                          "`instanceLibraryPart(id)` — Копия пакета экземпляра верхнего уровня активной сборки или «нет»",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::AssemblyStateArea(s).instanceLibraryPart(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"assemblyState.instanceInfo", true, {param<std::string>("path", true)}, resultSchema<Result<::construe::api::InstanceInfo>>(),
                          "`instanceInfo(path)` — Наименование, обозначение (у экземпляра верхнего уровня — с подстановкой значений его переменных, expr.md §5а.1), материал, объём, масса экземпляра (regen_assembly.md §7а) Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::AssemblyStateArea(s).instanceInfo(arg<std::string>(p, "path"))); }, false});
    t.excluded.push_back({"assemblyState.motionOf", "helper"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("assemblyState"); }
} registration;

}
