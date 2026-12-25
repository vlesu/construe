// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_drawing/presentation.h"

namespace construe::api::catalog {

template <>
struct EnumNames<construe::font::DrawingStandard> {
    static constexpr const char* title = "font::DrawingStandard";
    static constexpr std::array<std::pair<construe::font::DrawingStandard, const char*>, 2> list{{{construe::font::DrawingStandard::Gost, "Gost"}, {construe::font::DrawingStandard::Iso, "Iso"}}};
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_drawing;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "presentation";
    t.commands.push_back({"presentation.setCutPlanNameTemplate", false, {param<std::string>("t", true)}, resultSchema<void>(),
                          "`setCutPlanNameTemplate(t)` — Name template of a new cut plan: \"{name}\" — the name of the first target; the client passes it in the interface language.",
                          [](api::Session& s, const Json& p) -> Result<Json> { api_drawing::Presentation(s).setCutPlanNameTemplate(arg<std::string>(p, "t")); return Json(nullptr); }, false});
    t.commands.push_back({"presentation.setDrawingNameTemplate", false, {param<std::string>("t", true)}, resultSchema<void>(),
                          "`setDrawingNameTemplate(t)` — Шаблон имени чертежа, названного по первому виду (drawing_annotate.md §2.6): `{name}` — имя модели; клиент передаёт его на языке интерфейса; не команда документа — без undo и ревизии",
                          [](api::Session& s, const Json& p) -> Result<Json> { api_drawing::Presentation(s).setDrawingNameTemplate(arg<std::string>(p, "t")); return Json(nullptr); }, false});
    t.commands.push_back({"presentation.setCutLabelFormat", false, {param<std::string>("withMaterial", true), param<std::string>("withoutMaterial", true), param<std::string>("decimalSeparator", true)}, resultSchema<void>(),
                          "`setCutLabelFormat(withMaterial, withoutMaterial, decimalSeparator)` — Формат подписи деталей плана реза на языке интерфейса (drawing_cut.md §2.7): шаблоны с `{material}` и `{thickness}` (с материалом и без) и десятичный разделитель; не команда документа — без undo и ревизии",
                          [](api::Session& s, const Json& p) -> Result<Json> { api_drawing::Presentation(s).setCutLabelFormat(arg<std::string>(p, "withMaterial"), arg<std::string>(p, "withoutMaterial"), arg<std::string>(p, "decimalSeparator")); return Json(nullptr); }, false});
    t.commands.push_back({"presentation.viewModelStateNow", true, {param<std::string>("file", true), param<std::string>("element", true), param<bool>("exploded", true)}, resultSchema<Result<::construe::regen::StatePtr>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_drawing::Presentation(s).viewModelStateNow(arg<std::string>(p, "file"), arg<std::string>(p, "element"), arg<bool>(p, "exploded"))); }, false});
    t.commands.push_back({"presentation.drawingProjectionStats", true, {}, resultSchema<std::map<std::string, int>>(),
                          "`drawingProjectionStats()` — `map<string, int>`: `projections`, `sections`, `bodyProjections` — завершённые вызовы ядра для видов чертежей с начала сеанса (core-api.md §5.4 «Счётчики»)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_drawing::Presentation(s).drawingProjectionStats()); }, false});
    t.commands.push_back({"presentation.fonts", true, {}, resultSchema<std::vector<std::string>>(),
                          "`fonts()` — Имена файлов шрифтов библиотеки (`font.availableFonts`, font.md §2) — для списка шрифтов надписи",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_drawing::Presentation(s).fonts()); }, false});
    t.commands.push_back({"presentation.defaultFont", true, {}, resultSchema<std::string>(),
                          "`defaultFont()` — Шрифт надписи по умолчанию с учётом предпочтения и без него (font.md §2)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_drawing::Presentation(s).defaultFont()); }, false});
    t.commands.push_back({"presentation.defaultDrawingFont", true, {param<::construe::font::DrawingStandard>("s", true)}, resultSchema<std::string>(),
                          "`defaultDrawingFont(s)` — Шрифт надписей чертежа по стандарту `Gost`/`Iso` (font.md §2а)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_drawing::Presentation(s).defaultDrawingFont(arg<::construe::font::DrawingStandard>(p, "s"))); }, false});
    t.commands.push_back({"presentation.undimensionedComputations", true, {}, resultSchema<int>(),
                          "`undimensionedComputations()` — Computations of undimensioned / unplacedMarks not taken from the cache (for tests).",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_drawing::Presentation(s).undimensionedComputations()); }, false});
    t.commands.push_back({"presentation.sheetCompositions", true, {}, resultSchema<int>(),
                          "`sheetCompositions()` — Compositions of a drawing sheet by sheetGraphics since the session start: a repeated query of the same state does not compose again.",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_drawing::Presentation(s).sheetCompositions()); }, false});
    t.commands.push_back({"presentation.drawingModelBuilds", true, {}, resultSchema<long long>(),
                          "`drawingModelBuilds()` — View models of drawings computed anew by the published regenerations since the session start «Повторное использование моделей видов»): a change of the drawing alone does not add to it.",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_drawing::Presentation(s).drawingModelBuilds()); }, false});
    t.excluded.push_back({"presentation.builtinDefaultFont", "helper"});
    t.excluded.push_back({"presentation.defaultConstructionLine", "helper"});
    t.excluded.push_back({"presentation.defaultFontDirectories", "helper"});
    t.excluded.push_back({"presentation.prepareViewPlane", "in-process"});
    t.excluded.push_back({"presentation.presentationGeneration", "in-process"});
    t.excluded.push_back({"presentation.projectionMemoForTests", "test"});
    t.excluded.push_back({"presentation.setDecimalSeparator", "in-process"});
    t.excluded.push_back({"presentation.setDrawingComputeHookForTest", "test"});
    t.excluded.push_back({"presentation.setFontDirectories", "in-process"});
    t.excluded.push_back({"presentation.setPreferredDrawingFont", "in-process"});
    t.excluded.push_back({"presentation.setPreferredFont", "in-process"});
    t.excluded.push_back({"presentation.setProjectionByBodiesForTest", "test"});
    t.excluded.push_back({"presentation.sheetTextFrame", "helper"});
    t.excluded.push_back({"presentation.textOutline", "helper"});
    t.excluded.push_back({"presentation.wavyPrimitive", "helper"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("presentation"); }
} registration;

}
