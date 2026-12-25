// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_appearance/appearance.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api_appearance::AppearanceSource> {
    static constexpr const char* title = "api_appearance::AppearanceSource";
    static constexpr auto list = std::make_tuple(field("level", &construe::api_appearance::AppearanceSource::level), field("appearance", &construe::api_appearance::AppearanceSource::appearance));
};
template <>
struct Fields<construe::api_appearance::AppearanceTarget> {
    static constexpr const char* title = "api_appearance::AppearanceTarget";
    static constexpr auto list = std::make_tuple(field("element", &construe::api_appearance::AppearanceTarget::element), field("body", &construe::api_appearance::AppearanceTarget::body), field("face", &construe::api_appearance::AppearanceTarget::face), field("instance", &construe::api_appearance::AppearanceTarget::instance), field("path", &construe::api_appearance::AppearanceTarget::path));
};
template <>
struct Fields<construe::api_appearance::PaletteEntry> {
    static constexpr const char* title = "api_appearance::PaletteEntry";
    static constexpr auto list = std::make_tuple(field("appearance", &construe::api_appearance::PaletteEntry::appearance), field("places", &construe::api_appearance::PaletteEntry::places));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_appearance;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "appearance";
    t.commands.push_back({"appearance.addImage", false, {param<std::string>("bytes", true), param<std::string>("mime", true), param<std::string>("name", true), param<std::string>("source", true), param<std::string>("license", true), param<std::string>("role", true)}, resultSchema<Result<std::string>>(),
                          "`addImage(bytes, mime, name, source, license, role)` — Картинка текстуры в сеанс (appearance.md §4): `mime` — `image/png`, `role` — `color`, `normal`, `roughness`, `gloss` (переводится в шероховатость); результат — `id` (хеш данных; та же картинка — тот же `id`); в документ попадает с видом, который на неё ссылается; документ не меняется, шага отмены нет Ошибки: `APPEARANCE_IMAGE_FORMAT`, `APPEARANCE_IMAGE_LIMIT`, `API_INVALID_ARGUMENT` (`name: \"mime\"`, `\"role\"`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_appearance::Appearance(s).addImage(arg<std::string>(p, "bytes"), arg<std::string>(p, "mime"), arg<std::string>(p, "name"), arg<std::string>(p, "source"), arg<std::string>(p, "license"), arg<std::string>(p, "role"))); }, false});
    t.commands.push_back({"appearance.setAppearance", false, {param<::construe::api_appearance::AppearanceTarget>("target", true), param<::construe::Json>("appearance", true)}, resultSchema<::construe::Status>(),
                          "`setAppearance(target, appearance)` — Вид отображения (appearance.md §8): `target` — `{element}` (деталь, тело — активный элемент или любой элемент-деталь документа), `{element, body}`, `{element, face}`, `{instance}` (экземпляр активной сборки), `{path}` (экземпляр подсборки, путь из активной сборки, ≥ 2); `appearance` — Appearance (без `projection` — начальная привязка api.md §3 по виду библиотеки или `box`; `projection` без `origin` — начальная привязка своего `kind` и `scale` с переданными `rotation`, `offset`), нет — снять вид уровня; картинки вида из сеанса — в `images`; без изменений — ничего; шаг `undo.appearance` Ошибки: `APPEARANCE_BAD_TARGET` (`name` — поле цели), `DOC_SCHEMA` (вид не по схеме, путь поля), `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_appearance::Appearance(s).setAppearance(arg<::construe::api_appearance::AppearanceTarget>(p, "target"), arg<::construe::Json>(p, "appearance"))); }, false});
    t.commands.push_back({"appearance.replaceAppearance", false, {param<::construe::Json>("oldAppearance", true), param<::construe::Json>("newAppearance", true)}, resultSchema<::construe::Status>(),
                          "`replaceAppearance(oldAppearance, newAppearance)` — Заменить вид везде (appearance.md §8): каждое место документа с видом, равным `oldAppearance`, получает `newAppearance` (привязка места сохраняется, если у `newAppearance` её нет); мест нет — ничего; один шаг `undo.appearanceReplace` Ошибки: `DOC_SCHEMA`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_appearance::Appearance(s).replaceAppearance(arg<::construe::Json>(p, "oldAppearance"), arg<::construe::Json>(p, "newAppearance"))); }, false});
    t.commands.push_back({"appearance.documentAppearances", true, {}, resultSchema<std::vector<::construe::api_appearance::PaletteEntry>>(),
                          "`documentAppearances()` — Палитра «в этом документе» (appearance.md §8): различные виды документа в порядке первого появления, у каждого — число мест",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_appearance::Appearance(s).documentAppearances()); }, false});
    t.commands.push_back({"appearance.appearanceSource", true, {param<::construe::api_appearance::AppearanceTarget>("target", true)}, resultSchema<Result<::construe::api_appearance::AppearanceSource>>(),
                          "`appearanceSource(target)` — Откуда вид (appearance.md §6, §8): `{level, appearance}`, `level` — `instance`, `face`, `body`, `part`, `material`, `default`; цель — как у `setAppearance`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_appearance::Appearance(s).appearanceSource(arg<::construe::api_appearance::AppearanceTarget>(p, "target"))); }, false});
    t.commands.push_back({"appearance.appearanceWarnings", true, {}, resultSchema<std::vector<::construe::Error>>(),
                          "`appearanceWarnings()` — Warnings of the document's appearances: APPEARANCE_LIBRARY_CHANGED (id, version) once per library entry, APPEARANCE_IMAGE_FORMAT (detail) once per picture.",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_appearance::Appearance(s).appearanceWarnings()); }, false});
    t.excluded.push_back({"appearance.appearanceLibrary", "helper"});
    t.excluded.push_back({"appearance.resolvedAppearances", "in-process"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("appearance"); }
} registration;

}
