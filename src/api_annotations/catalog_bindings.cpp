// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_annotations/annotations.h"
#include "sketch/data.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api_annotations::AnnotationInfo> {
    static constexpr const char* title = "api_annotations::AnnotationInfo";
    static constexpr auto list = std::make_tuple(field("id", &construe::api_annotations::AnnotationInfo::id), field("def", &construe::api_annotations::AnnotationInfo::def), field("error", &construe::api_annotations::AnnotationInfo::error), field("bodyId", &construe::api_annotations::AnnotationInfo::bodyId), field("face", &construe::api_annotations::AnnotationInfo::face), field("anchor", &construe::api_annotations::AnnotationInfo::anchor), field("normal", &construe::api_annotations::AnnotationInfo::normal), field("nominal", &construe::api_annotations::AnnotationInfo::nominal), field("upper", &construe::api_annotations::AnnotationInfo::upper), field("lower", &construe::api_annotations::AnnotationInfo::lower), field("angular", &construe::api_annotations::AnnotationInfo::angular), field("moreFaces", &construe::api_annotations::AnnotationInfo::moreFaces), field("moreAnchors", &construe::api_annotations::AnnotationInfo::moreAnchors), field("moreBodies", &construe::api_annotations::AnnotationInfo::moreBodies), field("move", &construe::api_annotations::AnnotationInfo::move), field("partShown", &construe::api_annotations::AnnotationInfo::partShown));
};
template <>
struct Fields<construe::api_annotations::NestedAnnotation> {
    static constexpr const char* title = "api_annotations::NestedAnnotation";
    static constexpr auto list = std::make_tuple(field("info", &construe::api_annotations::NestedAnnotation::info), field("source", &construe::api_annotations::NestedAnnotation::source), field("instance", &construe::api_annotations::NestedAnnotation::instance));
};
template <>
struct Fields<construe::pmi::Deviations> {
    static constexpr const char* title = "pmi::Deviations";
    static constexpr auto list = std::make_tuple(field("upper", &construe::pmi::Deviations::upper), field("lower", &construe::pmi::Deviations::lower));
};
template <>
struct Fields<construe::regen::Motion3> {
    static constexpr const char* title = "regen::Motion3";
    static constexpr auto list = std::make_tuple(field("R", &construe::regen::Motion3::R), field("t", &construe::regen::Motion3::t));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_annotations;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "annotations";
    t.commands.push_back({"annotations.addAnnotation", false, {param<::construe::Json>("def", true)}, resultSchema<Result<std::string>>(),
                          "`addAnnotation(def) -> AnnotationId` — → обозначение в конце `annotations`: ID из счётчика `annotation`; шаг `undo.addAnnotation` Ошибки: `API_NOT_PART`, `API_INVALID_DEFINITION`, `API_NOT_FOUND`, `API_NOT_SKETCH`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_annotations::Annotations(s).addAnnotation(arg<::construe::Json>(p, "def"))); }, false});
    t.commands.push_back({"annotations.updateAnnotation", false, {param<std::string>("id", true), param<::construe::Json>("def", true)}, resultSchema<::construe::Status>(),
                          "`updateAnnotation(id, def)` — Обозначение есть, `def.type` = прежнему (иначе `API_INVALID_DEFINITION`, `path` = `/type`) → все поля, кроме `id`, заменены полями `def`; без изменений — ничего не происходит; шаг `undo.editAnnotation` Ошибки: Как у `addAnnotation`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_annotations::Annotations(s).updateAnnotation(arg<std::string>(p, "id"), arg<::construe::Json>(p, "def"))); }, false});
    t.commands.push_back({"annotations.deleteAnnotation", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`deleteAnnotation(id)` — → удалено; шаг `undo.deleteAnnotation` Ошибки: `API_NOT_PART`, `API_NOT_FOUND`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_annotations::Annotations(s).deleteAnnotation(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"annotations.annotations", true, {param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<std::vector<::construe::api_annotations::AnnotationInfo>>>(),
                          "`annotations(ref)` — Обозначения активного элемента в порядке документа (элемент не деталь, не тело и не сборка — пусто; у сборки `ref` не действует — разрешение в виртуальном состоянии сборки regen_assembly.md §7б, координаты — сборки, `bodyId` — тело экземпляра «<путь>/body:…»; в разнесённом виде — `anchor` и `normal` перенесены смещением экземпляра грани при разносе `AssemblyState.explodedMoveOf(bodyId)`, оно же — в `move`, `def` — без изменений, в собранных координатах; вне разноса `move` — тождественное): `AnnotationInfo` (ниже); правила — pmi.md §2, §4.4. Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_annotations::Annotations(s).annotations(arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"annotations.nestedAnnotations", true, {}, resultSchema<Result<std::vector<::construe::api_annotations::NestedAnnotation>>>(),
                          "`nestedAnnotations()` — Обозначения элементов, вставленных в активную сборку, по правилу вложенности (regen_assembly.md «Объекты сборки и правило вложенности»): по порядку записей `AssemblyState.instances` (обход, родитель раньше детей) у каждой записи вида `assembly` — обозначения её элемента-сборки (`source` = `assembly`), у вида `part` — собственные обозначения её детали (`source` = `part`), из документа элемента (элемент связанного файла — документ этого файла из связей сеанса; не загружен — нет); записи скрытые, подавленные и с ошибкой (с учётом объемлющих) — без обозначений. `NestedAnnotation`: `instance` — путь записи; `info` — как у `annotations` сборки (то же разрешение в виртуальном состоянии активной сборки и разнесённый вид), кроме: `id` = «<путь записи>/<ID записи>», `def` — запись как в её документе, грани (`face`, `faces`) разрешаются по именам «<путь записи>/<имя>», буквы баз — среди обозначений того же элемента, допуск размера эскиза — по эскизу этого элемента без прое" "кций, `partShown` — истина. Не сборка — пусто Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_annotations::Annotations(s).nestedAnnotations()); }, false});
    t.commands.push_back({"annotations.fitDeviations", true, {param<std::string>("field", true), param<double>("nominal", true)}, resultSchema<Result<::construe::pmi::Deviations>>(),
                          "`fitDeviations(field, nominal)` — Предельные отклонения поля допуска при номинале (`pmi.fieldDeviations`, pmi.md §4.3) — для предпросмотра в панелях; не зависит от сеанса Ошибки: `PMI_FIELD_SYNTAX`, `PMI_SIZE_RANGE`, `PMI_FIELD_UNDEFINED`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_annotations::Annotations(s).fitDeviations(arg<std::string>(p, "field"), arg<double>(p, "nominal"))); }, false});
    t.commands.push_back({"annotations.generalToleranceNote", true, {param<std::string>("linearCls", true), param<std::string>("geometricCls", true)}, resultSchema<std::string>(),
                          "`generalToleranceNote(linearCls, geometricCls)` — Текст пункта технических требований об общих допусках (pmi.md §4.6, §2.1б); не зависит от сеанса",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_annotations::Annotations(s).generalToleranceNote(arg<std::string>(p, "linearCls"), arg<std::string>(p, "geometricCls"))); }, false});
    t.commands.push_back({"annotations.standardFields", true, {param<bool>("hole", true)}, resultSchema<std::vector<std::string>>(),
                          "`standardFields(hole) -> list<string>` — Стандартные поля списка полей допуска — отверстия или вала, частые первыми (pmi.md §4.3а)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_annotations::Annotations(s).standardFields(arg<bool>(p, "hole"))); }, false});
    t.excluded.push_back({"annotations.angleClassDeviations", "helper"});
    t.excluded.push_back({"annotations.angleSideLength", "helper"});
    t.excluded.push_back({"annotations.angleText", "helper"});
    t.excluded.push_back({"annotations.angularDimension", "helper"});
    t.excluded.push_back({"annotations.annotationInTree", "helper"});
    t.excluded.push_back({"annotations.parseTolerance", "helper"});
    t.excluded.push_back({"annotations.sketchAngleDeviations", "helper"});
    t.excluded.push_back({"annotations.toleranceLabel", "helper"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("annotations"); }
} registration;

}
