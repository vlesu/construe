// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_features/features.h"
#include "doc/model.h"

namespace construe::api::catalog {

template <>
struct Codec<construe::api::FeatureStatusInfo> : FeatureStatusCodec<construe::api::FeatureStatusInfo> {};
template <>
struct EnumNames<construe::api::SideMaterial> {
    static constexpr const char* title = "api::SideMaterial";
    static constexpr std::array<std::pair<construe::api::SideMaterial, const char*>, 3> list{{{construe::api::SideMaterial::None, "None"}, {construe::api::SideMaterial::Partial, "Partial"}, {construe::api::SideMaterial::Full, "Full"}}};
};
template <>
struct EnumNames<construe::doc::Rollback::Kind> {
    static constexpr const char* title = "doc::Rollback::Kind";
    static constexpr std::array<std::pair<construe::doc::Rollback::Kind, const char*>, 3> list{{{construe::doc::Rollback::Kind::End, "End"}, {construe::doc::Rollback::Kind::Start, "Start"}, {construe::doc::Rollback::Kind::After, "After"}}};
};
template <>
struct EnumNames<construe::sketch::SketchStatus> {
    static constexpr const char* title = "sketch::SketchStatus";
    static constexpr std::array<std::pair<construe::sketch::SketchStatus, const char*>, 6> list{{{construe::sketch::SketchStatus::UnderConstrained, "UnderConstrained"}, {construe::sketch::SketchStatus::FullyConstrained, "FullyConstrained"}, {construe::sketch::SketchStatus::OverConstrainedRedundant, "OverConstrainedRedundant"}, {construe::sketch::SketchStatus::Conflict, "Conflict"}, {construe::sketch::SketchStatus::NotConverged, "NotConverged"}, {construe::sketch::SketchStatus::Error, "Error"}}};
};
template <>
struct Fields<construe::api::AddedFeature> {
    static constexpr const char* title = "api::AddedFeature";
    static constexpr auto list = std::make_tuple(field("id", &construe::api::AddedFeature::id), field("ids", &construe::api::AddedFeature::ids));
};
template <>
struct Fields<construe::api::ErrorPlace> {
    static constexpr const char* title = "api::ErrorPlace";
    static constexpr auto list = std::make_tuple(field("input", &construe::api::ErrorPlace::input), field("sketch", &construe::api::ErrorPlace::sketch), field("tool", &construe::api::ErrorPlace::tool), field("toolFeature", &construe::api::ErrorPlace::toolFeature), field("definition", &construe::api::ErrorPlace::definition));
};
template <>
struct Fields<construe::api::LostReference> {
    static constexpr const char* title = "api::LostReference";
    static constexpr auto list = std::make_tuple(field("owner", &construe::api::LostReference::owner), field("feature", &construe::api::LostReference::feature), field("ref", &construe::api::LostReference::ref), field("paths", &construe::api::LostReference::paths), field("kind", &construe::api::LostReference::kind), field("ghost", &construe::api::LostReference::ghost));
};
template <>
struct Fields<construe::api::Rebind> {
    static constexpr const char* title = "api::Rebind";
    static constexpr auto list = std::make_tuple(field("path", &construe::api::Rebind::path), field("ref", &construe::api::Rebind::ref));
};
template <>
struct Fields<construe::api::RemappedReference> {
    static constexpr const char* title = "api::RemappedReference";
    static constexpr auto list = std::make_tuple(field("feature", &construe::api::RemappedReference::feature), field("ref", &construe::api::RemappedReference::ref), field("to", &construe::api::RemappedReference::to), field("paths", &construe::api::RemappedReference::paths), field("how", &construe::api::RemappedReference::how));
};
template <>
struct Fields<construe::api::Sketch3dPreview> {
    static constexpr const char* title = "api::Sketch3dPreview";
    static constexpr auto list = std::make_tuple(field("status", &construe::api::Sketch3dPreview::status), field("dof", &construe::api::Sketch3dPreview::dof), field("points", &construe::api::Sketch3dPreview::points));
};
template <>
struct Fields<construe::api::ThreadFit> {
    static constexpr const char* title = "api::ThreadFit";
    static constexpr auto list = std::make_tuple(field("diameter", &construe::api::ThreadFit::diameter), field("internal", &construe::api::ThreadFit::internal), field("taper", &construe::api::ThreadFit::taper), field("diameterMin", &construe::api::ThreadFit::diameterMin), field("options", &construe::api::ThreadFit::options), field("suggested", &construe::api::ThreadFit::suggested), field("nearest", &construe::api::ThreadFit::nearest));
};
template <>
struct Fields<construe::api::ThreadFitNearest> {
    static constexpr const char* title = "api::ThreadFitNearest";
    static constexpr auto list = std::make_tuple(field("designation", &construe::api::ThreadFitNearest::designation), field("d", &construe::api::ThreadFitNearest::d), field("pitch", &construe::api::ThreadFitNearest::pitch), field("tapMin", &construe::api::ThreadFitNearest::tapMin), field("tapMax", &construe::api::ThreadFitNearest::tapMax), field("nomMin", &construe::api::ThreadFitNearest::nomMin), field("nomMax", &construe::api::ThreadFitNearest::nomMax));
};
template <>
struct Fields<construe::api::ThreadFitOption> {
    static constexpr const char* title = "api::ThreadFitOption";
    static constexpr auto list = std::make_tuple(field("designation", &construe::api::ThreadFitOption::designation), field("system", &construe::api::ThreadFitOption::system), field("nominal", &construe::api::ThreadFitOption::nominal), field("tapDrill", &construe::api::ThreadFitOption::tapDrill));
};
template <>
struct Fields<construe::api_features::DraftFace> {
    static constexpr const char* title = "api_features::DraftFace";
    static constexpr auto list = std::make_tuple(field("name", &construe::api_features::DraftFace::name), field("cls", &construe::api_features::DraftFace::cls), field("minAngle", &construe::api_features::DraftFace::minAngle), field("maxAngle", &construe::api_features::DraftFace::maxAngle), field("undercut", &construe::api_features::DraftFace::undercut));
};
template <>
struct Fields<construe::api_features::DraftReport> {
    static constexpr const char* title = "api_features::DraftReport";
    static constexpr auto list = std::make_tuple(field("faces", &construe::api_features::DraftReport::faces), field("counts", &construe::api_features::DraftReport::counts), field("undercuts", &construe::api_features::DraftReport::undercuts));
};
template <>
struct Fields<construe::doc::Rollback> {
    static constexpr const char* title = "doc::Rollback";
    static constexpr auto list = std::make_tuple(field("kind", &construe::doc::Rollback::kind), field("feature", &construe::doc::Rollback::feature));
};
template <>
struct Fields<construe::exchange::BodyMesh> {
    static constexpr const char* title = "exchange::BodyMesh";
    static constexpr auto list = std::make_tuple(field("bodyId", &construe::exchange::BodyMesh::bodyId), field("positions", &construe::exchange::BodyMesh::positions), field("normals", &construe::exchange::BodyMesh::normals), field("triangles", &construe::exchange::BodyMesh::triangles), field("faceRanges", &construe::exchange::BodyMesh::faceRanges), field("edges", &construe::exchange::BodyMesh::edges), field("vertices", &construe::exchange::BodyMesh::vertices), field("failedFaces", &construe::exchange::BodyMesh::failedFaces), field("chordTol", &construe::exchange::BodyMesh::chordTol));
};
template <>
struct Fields<construe::exchange::EdgePolylines> {
    static constexpr const char* title = "exchange::EdgePolylines";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::EdgePolylines::name), field("polylines", &construe::exchange::EdgePolylines::polylines));
};
template <>
struct Fields<construe::exchange::FaceRange> {
    static constexpr const char* title = "exchange::FaceRange";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::FaceRange::name), field("firstTriangle", &construe::exchange::FaceRange::firstTriangle), field("count", &construe::exchange::FaceRange::count));
};
template <>
struct Fields<construe::exchange::VertexPos> {
    static constexpr const char* title = "exchange::VertexPos";
    static constexpr auto list = std::make_tuple(field("name", &construe::exchange::VertexPos::name), field("position", &construe::exchange::VertexPos::position));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_features;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "features";
    t.commands.push_back({"features.addFeature", false, {param<::construe::Json>("definition", true), param<std::vector<::construe::Json>>("aux", false)}, resultSchema<Result<std::string>>(),
                          "`addFeature(definition, aux?) -> FeatureId` — Определение по схеме; ссылки существуют и выше позиции вставки → фича вставлена сразу после rollback-маркера: `rollback = null` — в конец; `\"start\"` — в начало; ID фичи — после неё; если маркер был не в конце, `rollback` = ID новой фичи. Имя — api.md §2. Определение не объект или без строкового `type` — `API_INVALID_DEFINITION` (`detail: \"type required\"`). 3D-эскиз (`sketch3d`, doc.md §2.10ц): ID сущностей определения — временные, каждая получает ID из счётчика сущностей, ссылки сущностей и ограничений переименовываются; ограничения получают ID из счётчика ограничений; повтор ID сущности или ссылка на отсутствующую — `API_INVALID_DEFINITION`; в `updateFeature` ID сущностей и ограничений, которые есть в прежнем определении, сохраняются Ошибки: `API_INVALID_DEFINITION`, `API_NOT_FOUND`, `API_ORDER_VIOLATION`, `DOC_BAD_REF_KIND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).addFeature(arg<::construe::Json>(p, "definition"), (p.contains("aux") ? arg<std::vector<::construe::Json>>(p, "aux") : []() -> std::vector<::construe::Json> { return {}; }()))); }, false});
    t.commands.push_back({"features.updateFeature", false, {param<std::string>("id", true), param<::construe::Json>("definition", true), param<std::vector<::construe::Json>>("aux", false)}, resultSchema<::construe::Status>(),
                          "`updateFeature(id, definition, aux?)` — Фича существует; тип не меняется; ссылки — выше фичи → параметры заменены. Фича, у которой основа имени по умолчанию (doc.md §2.12) сменилась вместе с операцией — у типа с операцией переход между группами {`new`, `add`} и {`cut`, `intersect`} (`Выдавливание<N>` / `Вырез<N>`, `Вращение<N>` / `Вырез вращением<N>`, …; поле, которого нет в определении, — значение по умолчанию записи файла), а имя — имя по умолчанию прежней основы (N — целое без ведущих нулей, doc.md §2.6), получает имя по умолчанию новой основы, вычисленное без самой фичи; так же — отгиб ↔ подгиб (поле `hem`, `Отгиб<N>` / `Подгиб<N>`) и гиб ↔ подсечка (поле `jog`, `Гиб<N>` / `Подсечка<N>`); имя, изменённое пользователем, сохраняется. Для `sketch` меняется только `plane`; `entities`/`constraints` определения должны совпадать с текущими (правка содержимого — командами api_sketch.md §4.6; иначе `API_INVALID_DEFINITION`); смена типа — `API_INVALID_DEFINITION` (`detail: \"type cannot chang" "e\"`); эскизы — api_sketch.md §4.6 Ошибки: `API_NOT_FOUND`, `API_INVALID_DEFINITION`, `API_ORDER_VIOLATION`, `DOC_BAD_REF_KIND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).updateFeature(arg<std::string>(p, "id"), arg<::construe::Json>(p, "definition"), (p.contains("aux") ? arg<std::vector<::construe::Json>>(p, "aux") : []() -> std::vector<::construe::Json> { return {}; }()))); }, false});
    t.commands.push_back({"features.addFeatureIds", false, {param<::construe::Json>("definition", true), param<std::vector<::construe::Json>>("aux", false)}, resultSchema<Result<::construe::api::AddedFeature>>(),
                          "`addFeatureIds(definition, aux?) -> { id, ids }` — Как `addFeature` / `updateFeature` (тот же шаг отмены, те же ошибки); ответ — ещё соответствие `ids`: ID из определения `sketch3d` → ID в документе — сущности, ограничения с ID в определении, общие концы (`<ID кривой>.<поле>` — новая точка, `<ID кривой>.<поле>.coincident` — её совпадение, sketch.md §11.1); у прочих фич и у сохранённых ID `updateFeature` — нет записей. ID в определении агента — временные `t<N>`, как у `sketchAdd`. Почему: агент находит ID отрезков для рамы и ограничений из ответа, а не угадывает их",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).addFeatureIds(arg<::construe::Json>(p, "definition"), (p.contains("aux") ? arg<std::vector<::construe::Json>>(p, "aux") : []() -> std::vector<::construe::Json> { return {}; }()))); }, false});
    t.commands.push_back({"features.updateFeatureIds", false, {param<std::string>("id", true), param<::construe::Json>("definition", true), param<std::vector<::construe::Json>>("aux", false)}, resultSchema<Result<std::map<std::string, std::string>>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).updateFeatureIds(arg<std::string>(p, "id"), arg<::construe::Json>(p, "definition"), (p.contains("aux") ? arg<std::vector<::construe::Json>>(p, "aux") : []() -> std::vector<::construe::Json> { return {}; }()))); }, false});
    t.commands.push_back({"features.deleteFeature", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`deleteFeature(id)` — Фича существует → удалена; ссылающиеся фичи остаются и получают ошибки при регенерации; если `rollback` = `id` — маркер переходит на предыдущую фичу (или `\"start\"`); если удаляется открытый эскиз — контекст закрывается; удаление соединения, отверстия или шип-паза сборки удаляет в том же шаге и их принадлежащие вырезы деталей (solutions.md §7.10 п. 5а, regen_assembly.md §7г.6) Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).deleteFeature(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"features.rebindReferences", false, {param<std::string>("id", true), param<std::vector<::construe::api::Rebind>>("replacements", true)}, resultSchema<::construe::Status>(),
                          "`rebindReferences(id, replacements)` — `id` — фича активного элемента, объект активной сборки с записью `lostReferences` (сопряжение, шов, обозначение, массив экземпляров, разрез; сама сборка — разнесённый вид; regen.md §8а «Объекты сборки») или сам активный элемент — деталь или импортированное тело (его записи граней, api.md §8а «Цвет и вид грани»: `path` — `/faceColors/<i>/face` | `/faceAppearances/<i>/face` записи граней `lostReferences`, иначе `API_INVALID_ARGUMENT` `name: \"path\"`; `ref` — имя грани, иначе `name: \"ref\"`; запись получает новое имя, другая запись того же массива с этим именем удаляется, массивы упорядочиваются по имени; один шаг `undo.rebindReferences`, параметр `name` — имя элемента); у сопряжения и шва `path` — указатель в их записи (`mateToJson` без `id`, `name`, `suppressed`; запись шва без `id`, `name`), замена — как `updateMate`/`updateWeld` с изменёнными полями (их проверки) внутри группы `undo.rebindReferences`; у фичи: фича существует; `replacements` — списо" "к `{path, ref}`: `path` — JSON Pointer (RFC 6901) на строковое значение в определении фичи (`featureDefinition(id)`, без `id`, `name`, `suppressed`; не `/type`), `ref` — непустая строка; один `path` — не больше одного раза → эти строки заменены на `ref`, остальное определение не меняется; новое определение проходит те же проверки, что у `updateFeature` (схема, ссылки на фичи — выше), кроме запрета менять содержимое эскиза: у эскиза меняются только указанные строки (плоскость `plane.face`, `source` проецированных сущностей). Один шаг `undo.rebindReferences` (параметр `name` — имя фичи); пустой список — ничего, без шага. Проверка новой ссылки на разрешимость не делается: она разрешается регенерацией (regen.md §8а) Ошибки: `API_NOT_FOUND`, `API_INVALID_ARGUMENT` (`name: \"path\"` — не указатель, не строка, повтор, `/type`; `name: \"ref\"` — пустая), `API_INVALID_DEFINITION`, `API_OWNED_FEATURE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).rebindReferences(arg<std::string>(p, "id"), arg<std::vector<::construe::api::Rebind>>(p, "replacements"))); }, false});
    t.commands.push_back({"features.updateReferences", false, {param<std::vector<std::string>>("ids", true)}, resultSchema<Result<int>>(),
                          "`updateReferences(ids) -> int` — «Обновить привязки» (regen/naming.md §5.6): `ids` — фичи активной детали (пусто — все; активная сборка — `API_NOT_PART`); каждая фича `ids` существует. Для каждой фичи — все её записи `remappedReferences` заменяются на `to` по `paths` (как `rebindReferences`, те же проверки; замены вычисляются один раз до первой правки); один шаг `undo.updateReferences` на команду (ошибка любой замены — ничего не меняется); записей нет — ничего, без шага. Ответ — число заменённых записей (нет — 0). Подсказки новых имён пишутся по общему правилу записи подсказок (regen/naming.md §5.6) Ошибки: `API_NOT_PART`, `API_NOT_FOUND`, `API_OWNED_FEATURE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).updateReferences(arg<std::vector<std::string>>(p, "ids"))); }, false});
    t.commands.push_back({"features.renameFeature", false, {param<std::string>("id", true), param<std::string>("name", true)}, resultSchema<::construe::Status>(),
                          "`renameFeature(id, name)` — `name` непусто после удаления пробелов по краям → имя заменено (хранится без краевых пробелов); уникальность не требуется (doc.md §2.12). Это одно правило нового имени всех команд переименования объектов (фич, элементов, групп элементов, экземпляров, сопряжений, швов, разрезов, массивов экземпляров, листов, видов; `API_INVALID_NAME` с `name` — как передано); проверка идёт после поиска объекта (`API_NOT_FOUND` — раньше) Ошибки: `API_NOT_FOUND`, `API_INVALID_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).renameFeature(arg<std::string>(p, "id"), arg<std::string>(p, "name"))); }, false});
    t.commands.push_back({"features.detachOwnedFeature", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`detachOwnedFeature(id)` — «Detach from the connection»: an owned connectionCut of the active element gets owner.detached and becomes an ordinary feature (edits allowed, not materialized, not excluded); one undo step.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).detachOwnedFeature(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"features.setSuppressed", false, {param<std::string>("id", true), param<bool>("value", true)}, resultSchema<::construe::Status>(),
                          "`setSuppressed(id, value)` — Фича существует → флаг `suppressed`; гашение соединения, отверстия или шип-паза сборки в том же шаге приводит в соответствие их принадлежащие вырезы деталей (solutions.md §7.10 п. 5а) Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).setSuppressed(arg<std::string>(p, "id"), arg<bool>(p, "value"))); }, false});
    t.commands.push_back({"features.moveFeature", false, {param<std::string>("id", true), param<int>("newIndex", true)}, resultSchema<::construe::Status>(),
                          "`moveFeature(id, newIndex)` — То же, что `moveFeatures([id], newIndex)` Ошибки: Как у `moveFeatures`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).moveFeature(arg<std::string>(p, "id"), arg<int>(p, "newIndex"))); }, false});
    t.commands.push_back({"features.moveFeatures", false, {param<std::vector<std::string>>("ids", true), param<int>("newIndex", true)}, resultSchema<::construe::Status>(),
                          "`moveFeatures(ids, newIndex)` — `ids` непусто (иначе `API_INVALID_ARGUMENT` `name: \"ids\"`), без повторов (так же), все — фичи активного элемента; блок — `ids` вместе с их принадлежащими фичами и владельцами (ниже «Принадлежащие фичи»); фичи блока вынимаются из истории (сохраняя взаимный порядок истории, а не порядок `ids`) и вставляются подряд так, что первая оказывается на позиции `newIndex` получившегося списка, `0 ≤ newIndex ≤ n − Ошибки: Блок",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).moveFeatures(arg<std::vector<std::string>>(p, "ids"), arg<int>(p, "newIndex"))); }, false});
    t.commands.push_back({"features.setRollback", false, {param<::construe::doc::Rollback>("r", true)}, resultSchema<::construe::Status>(),
                          "`setRollback(r)` — Фича существует → значение `rollback` (doc.md §2.4); шаг `undo.setRollback` Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).setRollback(arg<::construe::doc::Rollback>(p, "r"))); }, false});
    t.commands.push_back({"features.setVisible", false, {param<std::vector<std::string>>("ids", true), param<bool>("shown", true)}, resultSchema<::construe::Status>(),
                          "`setVisible(ids, shown)` — Явная видимость в 3D-виде (doc.md §2.4ж `visibility`) объектов `ids` активного элемента: эскиз, 3D-эскиз, справочная плоскость, ось, точка или обозначение технических требований, кроме посадки (`roughness`, `geometric`, `datum`) → `visibility[id] = shown`; запись без шага undo, документ помечается изменённым (`ThemeHost::writeVisible`); ничего не изменилось — без записи. Чертёж и вычисление не меняются Ошибки: `API_INVALID_ARGUMENT` (`ids` пусто или объект другого вида, `id`), `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).setVisible(arg<std::vector<std::string>>(p, "ids"), arg<bool>(p, "shown"))); }, false});
    t.commands.push_back({"features.hideReferenceGeometry", false, {}, resultSchema<::construe::Status>(),
                          "`hideReferenceGeometry()` — «Скрыть всю справочную геометрию и эскизы»: каждому объекту активного элемента, которого касается `setVisible`, — `false`; запись как у `setVisible`",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_features::Features(s).hideReferenceGeometry()); }, false});
    t.commands.push_back({"features.createFolder", false, {param<std::vector<std::string>>("ids", true), param<std::string>("name", true)}, resultSchema<Result<std::string>>(),
                          "`createFolder(ids, name) -> FolderId` — Папка дерева (doc.md §2.4ж `folders`) из объектов `ids` активного элемента: фичи, у сборки ещё экземпляры, сопряжения, швы, массивы экземпляров; `ids` непусто и без повторов (`API_INVALID_ARGUMENT` `name: \"ids\"`), каждый — объект элемента (`API_NOT_FOUND`); у детали фичи — подряд в истории (иначе `API_FOLDER_ORDER`, `ids`), члены — в порядке истории; у сборки — в порядке `ids`; объект из другой папки переходит в новую (опустевшая папка удаляется); имя обрезается, пустое — `API_INVALID_NAME`; ID — `newFolderId`; шаг `undo.createFolder` Ошибки: `API_INVALID_ARGUMENT`, `API_NOT_FOUND`, `API_FOLDER_ORDER`, `API_INVALID_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).createFolder(arg<std::vector<std::string>>(p, "ids"), arg<std::string>(p, "name"))); }, false});
    t.commands.push_back({"features.renameFolder", false, {param<std::string>("id", true), param<std::string>("name", true)}, resultSchema<::construe::Status>(),
                          "`renameFolder(id, name)` — Папка существует → имя (обрезанное, пустое — `API_INVALID_NAME`); шаг `undo.renameFolder` Ошибки: `API_NOT_FOUND`, `API_INVALID_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).renameFolder(arg<std::string>(p, "id"), arg<std::string>(p, "name"))); }, false});
    t.commands.push_back({"features.setFolderMembers", false, {param<std::string>("id", true), param<std::vector<std::string>>("ids", true)}, resultSchema<::construe::Status>(),
                          "`setFolderMembers(id, ids)` — Перетаскивание в папку и из неё: члены папки `id` заменяются на `ids` по правилам `createFolder`; шаг `undo.setFolderMembers` Ошибки: Как у `createFolder`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).setFolderMembers(arg<std::string>(p, "id"), arg<std::vector<std::string>>(p, "ids"))); }, false});
    t.commands.push_back({"features.setFolderCollapsed", false, {param<std::string>("id", true), param<bool>("collapsed", true)}, resultSchema<::construe::Status>(),
                          "`setFolderCollapsed(id, collapsed)` — Папка свёрнута (`collapsed: true`) или развёрнута; запись без шага undo, документ помечается изменённым Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).setFolderCollapsed(arg<std::string>(p, "id"), arg<bool>(p, "collapsed"))); }, false});
    t.commands.push_back({"features.setFolderSuppressed", false, {param<std::string>("id", true), param<bool>("value", true)}, resultSchema<::construe::Status>(),
                          "`setFolderSuppressed(id, value)` — «Подавить папку»: каждой фиче папки (кроме принадлежащих, которые следуют за владельцем) — `suppressed = value`; один шаг `undo.setSuppressed`. Откат к папке — `setRollback` после её последней фичи Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).setFolderSuppressed(arg<std::string>(p, "id"), arg<bool>(p, "value"))); }, false});
    t.commands.push_back({"features.setSuppressedWithDependents", false, {param<std::vector<std::string>>("ids", true), param<bool>("value", true)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`setSuppressedWithDependents(ids, value) -> [featureId]` — «Подавить вместе с зависимыми» (`value: true`): фичи `ids` активного элемента и зависящие от них фичи — фичи из ответа `deletionDependents` (api_elements.md §4) по `ids` (транзитивно, без принадлежащих) — получают `suppressed: true` одним шагом `undo.setSuppressedWithDependents`; уже подавленная зависимая фича не меняется; каждая подавленная каскадом зависимая хранит в `suppressedBy` (doc.md §2.6) первую из `ids`, от которой она зависит; у самих `ids` поле снимается (подавлены пользователем). «Включить вместе с зависимыми» (`value: false`): `ids` и зависимые с `suppressedBy` из `ids` получают `suppressed: false`; зависимые, подавленные пользователем (без поля) или каскадом другой фичи, остаются подавленными. Принадлежащие фичи следуют за владельцем, вырезы соединений сборки приводятся в соответствие — как у `setSuppressed`. Ответ — изменённые зависимые (без `ids`) в порядке истории. Отмена возвращает все флаги одним шагом. `set" "Suppressed` и `setFolderSuppressed` снимают `suppressedBy` с фич, которые меняют. Почему: включение должно вернуть ровно то, что подавил каскад, и после перезагрузки документа Ошибки: `API_INVALID_ARGUMENT` (`name: \"ids\"` — пусто или повтор), `API_NOT_FOUND`, `API_OWNED_FEATURE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).setSuppressedWithDependents(arg<std::vector<std::string>>(p, "ids"), arg<bool>(p, "value"))); }, false});
    t.commands.push_back({"features.suppressionDependents", true, {param<std::vector<std::string>>("ids", true), param<bool>("value", true)}, resultSchema<std::vector<std::string>>(),
                          "`suppressionDependents(ids, value) -> [featureId]` — Зависимые фичи, которые изменит `setSuppressedWithDependents(ids, value)` (без `ids`), в порядке истории; пусто — пункт «Подавить вместе с зависимыми» / «Включить вместе с зависимыми» в дереве не показывается (app_features.md §4.5)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).suppressionDependents(arg<std::vector<std::string>>(p, "ids"), arg<bool>(p, "value"))); }, false});
    t.commands.push_back({"features.dissolveFolder", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`dissolveFolder(id)` — Папка удаляется, её члены остаются в дереве на своих местах; шаг `undo.dissolveFolder` Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).dissolveFolder(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"features.previewFeature", false, {param<::construe::Json>("definition", true), param<std::optional<std::string>>("editing", false), param<std::vector<::construe::Json>>("aux", false)}, resultSchema<Result<::construe::api::PreviewId>>(),
                          "`previewFeature(definition, editing?: featureId, aux?) -> PreviewId` — Вычисляет фичу в рабочем потоке; документ, undo и ревизия не меняются; новый вызов отменяет предыдущий предпросмотр; `aux` — принадлежащие фичи, как у `addFeature`/`updateFeature` (§4.4: вычисляются перед фичей); во время перетаскивания разрешён (api.md §4 «Общие правила») Ошибки: `API_NOT_PART`, `API_INVALID_DEFINITION`, `API_NOT_FOUND`, `API_ORDER_VIOLATION`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).previewFeature(arg<::construe::Json>(p, "definition"), (p.contains("editing") ? arg<std::optional<std::string>>(p, "editing") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("aux") ? arg<std::vector<::construe::Json>>(p, "aux") : []() -> std::vector<::construe::Json> { return {}; }()))); }, false});
    t.commands.push_back({"features.cancelPreview", false, {}, resultSchema<void>(),
                          "`cancelPreview()` — Отменить текущий предпросмотр; его состояния становятся недоступны",
                          [](api::Session& s, const Json& ) -> Result<Json> { api_features::Features(s).cancelPreview(); return Json(nullptr); }, false});
    t.commands.push_back({"features.sketch3dPreview", true, {param<::construe::api::PreviewId>("id", true)}, resultSchema<Result<::construe::api::Sketch3dPreview>>(),
                          "`sketch3dPreview(id) -> Sketch3dPreview` — Решение 3D-эскиза готового предпросмотра: статус и DOF решения (sketch.md §11.3), решённые точки по ID определения; ID сущностей определения `sketch3d` при предпросмотре заменяются документными, как в `addFeature`/`updateFeature`, ответ возвращает ID определения Ошибки: `API_NOT_FOUND`: другой, не готовый предпросмотр или не 3D-эскиз",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).sketch3dPreview(arg<::construe::api::PreviewId>(p, "id"))); }, false});
    t.commands.push_back({"features.setElastic", false, {param<::construe::Json>("elastic", true)}, resultSchema<::construe::Status>(),
                          "`setElastic(elastic)` — Упругий элемент активной детали (поле `elastic`): объект — задать, `null` — снять; документ читается заново по схеме; шаг `undo.setElastic` Ошибки: `API_NOT_PART`, `API_INVALID_DEFINITION`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).setElastic(arg<::construe::Json>(p, "elastic"))); }, false});
    t.commands.push_back({"features.makeElastic", false, {}, resultSchema<Result<::construe::Json>>(),
                          "`makeElastic() -> Json` — «Сделать упругим элементом»: первое винтовое протягивание круглого сечения даёт `d`, `D`, `n`, `L0` и переменную состояния `L` (шаг протягивания следует за ней); иначе — вид `table` без точек; поле в ответе; шаг `undo.makeElastic` Ошибки: `API_NOT_PART`, `API_INVALID_ARGUMENT` (`elastic` уже есть)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_features::Features(s).makeElastic()); }, false});
    t.commands.push_back({"features.createSpringPart", false, {param<::construe::Json>("variant", true), param<std::optional<std::array<double, 3>>>("position", false)}, resultSchema<Result<::construe::Json>>(),
                          "`createSpringPart(variant, position?) -> {element, instance?}` — Своя пружина по варианту подбора: новая деталь «Пружина N» с переменными пружины, моделью, материалом и полем `elastic`; в сборке — и её экземпляр; один шаг `undo.createSpringPart` Ошибки: `API_INVALID_ARGUMENT`, `API_NOT_PART`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).createSpringPart(arg<::construe::Json>(p, "variant"), (p.contains("position") ? arg<std::optional<std::array<double, 3>>>(p, "position") : []() -> std::optional<std::array<double, 3>> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"features.elasticResult", true, {}, resultSchema<Result<::construe::Json>>(),
                          "`elasticResult() -> Json` — Вычисленный упругий элемент активной детали в опубликованном результате: параметры, расчёт, рабочие точки, состояние, сообщения; нет — `null` Ошибки: `API_NOT_PART`",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_features::Features(s).elasticResult()); }, false});
    t.commands.push_back({"features.featureStatus", true, {param<std::string>("id", true)}, resultSchema<Result<::construe::api::FeatureStatusInfo>>(),
                          "`featureStatus(id)` — Статус и сообщения фичи активного элемента из последнего `PartResult`; `notEvaluated`, если результата нет или фичи в нём нет Ошибки: `API_NOT_FOUND` (фичи нет в активном элементе)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).featureStatus(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"features.draftAdjacentFaces", true, {param<::construe::Json>("neutral", true), param<std::vector<std::string>>("faces", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`draftAdjacentFaces(neutral, faces, ref)` — Грани, прилегающие к нейтральной плоскости уклона: «затравки» — грань `neutral.face` (если нейтраль — грань), плоские грани состояния `ref`, лежащие в нейтральной плоскости (нормаль параллельна, расстояние ≤ 1e-6 мм; плоскость — как у разреза, `sectionPlane` без смещения), и грани `faces`; результат — полные имена граней, имеющих общее ребро с затравкой (рёбра таблицы имён), кроме самих затравок и плоских граней, параллельных нейтральной плоскости; в порядке таблицы имён. Для кнопки «Выбрать все прилегающие грани» панели «Уклон» (app_features.md §5.3д) Ошибки: `API_STATE_UNAVAILABLE`, ошибки ссылки плоскости `SECTION_REF_NOT_FOUND`, `SECTION_BAD_REF`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).draftAdjacentFaces(arg<::construe::Json>(p, "neutral"), arg<std::vector<std::string>>(p, "faces"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"features.draftAnalysis", true, {param<::construe::Vec3>("direction", true), param<double>("minAngle", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<::construe::api_features::DraftReport>>(),
                          "`draftAnalysis(direction, minAngle, ref) -> DraftReport` — Анализ уклона тел активной детали в состоянии `ref` вдоль направления извлечения `direction` (вектор мира) с порогом `minAngle` (градусы, 0 ≤ … < 90) — режим вида, не фича: документ не меняется (mold.md §4.1): по каждой грани таблицы имён `{name, cls, minAngle, maxAngle, undercut}` — полное имя, класс (`positive` — уклон по направлению не меньше порога, `negative` — против, `needsDraft` — уклон меньше порога, `vertical` — вертикальная, `crossing` — нормаль меняет знак, грань пересекает разъём), наименьший и наибольший угол уклона, градусы, поднутрение (грань не видна ни по направлению, ни против него); `counts` — число граней по классам (все пять ключей), `undercuts` — полные имена поднутрений. Запрос Ошибки: `API_NOT_PART`, `API_INVALID_ARGUMENT` (`direction` — нулевой вектор, `minAngle` — вне диапазона), `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).draftAnalysis(arg<::construe::Vec3>(p, "direction"), arg<double>(p, "minAngle"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"features.errorPlace", true, {param<::construe::Error>("e", true), param<::construe::api::ErrorPlace>("place", true)}, resultSchema<std::vector<std::vector<::construe::Point3>>>(),
                          "`errorPlace(e, place)` — Место сообщения в 3D-виде (app_widgets.md §9.1а): ломаные в мировых координатах активного элемента (`list<list<Point3>>`; точка — ломаная из одной точки), по коду и параметрам `error` — таблица «Коды с геометрией» app-ux api.md §9.1а; `place = ErrorPlace { input: StateRef, sketch: ID фичи-эскиза, tool: StateRef?, definition: Json }` — входное состояние (имена рёбер), эскиз фичи (`SegmentId` и сущности; эскиз решается как в `sketchState`), состояние, тела которого — инструмент (`REGEN_NO_EFFECT`), определение фичи (эскизы, которые оно называет, и поле по пути сообщения без `ids`; `null` — нет, как у фичи-эскиза и команды). `errorPlaceOf(featureId)` строит `place` для фичи документа: `input` — `after` предыдущей фичи (первая — `initial`), `sketch` — сама фича-эскиз или `sketch` её определения, `tool` — `after(featureId)` (берётся `tools[featureId]`), `definition` — определение фичи (не эскиза) в каноническом виде; панель фичи передаёт редактируемое определение. Л" "оманая ребра — `curvePoints` с прогибом `ERROR_PLACE_DEFLECTION` = 0,05 мм; окружность и дуга эскиза — `ERROR_PLACE_ARC_STEPS` = 64 отрезка на полный оборот; эллипс и сплайн — 64 точки по параметру. Код без геометрии, неразрешённое имя, отсутствующая сущность, недоступное состояние — пустой список (не ошибка); чистое чтение",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).errorPlace(arg<::construe::Error>(p, "e"), arg<::construe::api::ErrorPlace>(p, "place"))); }, false});
    t.commands.push_back({"features.errorPlaceOf", true, {param<std::string>("featureId", true)}, resultSchema<::construe::api::ErrorPlace>(),
                          "`errorPlaceOf(featureId)` — The place lookup of a feature of the document: the state before it, its sketch, its tool.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).errorPlaceOf(arg<std::string>(p, "featureId"))); }, false});
    t.commands.push_back({"features.featureReferenced", true, {param<std::string>("featureId", true)}, resultSchema<bool>(),
                          "`featureReferenced(featureId)` — `true`, если на фичу активного элемента ссылается другая его фича — её ID входит в `featureDependencies` (doc.md §2.6) другой фичи (профиль, траектория и сечения, точки отверстия, профиль винтового протягивания, линия гиба…); нет такой фичи — `false`. Используется предвыбором эскиза над маркером (app_features.md §5.8)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).featureReferenced(arg<std::string>(p, "featureId"))); }, false});
    t.commands.push_back({"features.featureDefinition", true, {param<std::string>("featureId", true)}, resultSchema<Result<::construe::Json>>(),
                          "`featureDefinition(featureId)` — Определение фичи активного элемента в форме входа `addFeature`/`updateFeature` (JSON фичи без `id`, `name`, `suppressed`) Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).featureDefinition(arg<std::string>(p, "featureId"))); }, false});
    t.commands.push_back({"features.lostReferences", true, {param<::construe::kernel::TessParams>("params", true)}, resultSchema<Result<std::vector<::construe::api::LostReference>>>(),
                          "`lostReferences(params)` — `list<LostReference>` — потерянные ссылки фич активного элемента (затем — у детали и импортированного тела — записей `faceColors`, затем `faceAppearances` элемента (doc.md §2.4), имя грани которых не разрешается в итоговом состоянии, по порядку массивов: `owner` — `faceColor` | `faceAppearance`, `feature` — ID элемента, `ref` — имя грани, `paths` — один указатель `/faceColors/<i>/face` | `/faceAppearances/<i>/face` в записи граней (`{faceColors: [{face, color}], faceAppearances: [{face, appearance}]}`), `kind` — `face`; затем — у сборки — потерянные ссылки объектов сборки по перечню мест ссылок на экземпляры doc.md §3а.5 в его порядке (regen.md §8а «Объекты сборки»); ссылки на сущности подавленных экземпляров не входят; `owner` — `feature` | `faceColor` | `faceAppearance` | `mate` | `weld` | `annotation` | `pattern` | `section` | `exploded`, `feature` — ID объекта, у `exploded` — ID сборки) в последнем опубликованном результате (regen.md §8а): фичи — в порядк" "е истории, у фичи — строки `ids` её сообщений `REGEN_REF_LOST` по порядку (повторы схлопываются). `LostReference {owner, feature, ref, paths, kind, ghost}`: `paths` — JSON Pointer всех строковых значений определения фичи (`featureDefinition`), равных `ref` (обход: ключи объекта по возрастанию побайтно, элементы массива по индексу); `kind` — `face` | `edge` | `vertex` по разбору имени (regen/naming.md §2.3; контекстное имя `<путь>/<имя>` — по листу), `unknown` — не разбирается; `ghost` — призрак (regen.md §8а) или `null`: `{bodyId, positions, normals, triangles, polylines, points}` в раскладке api_geometry.md §5.2 (грань — её треугольники и ломаные её рёбер; ребро — ломаные; вершина — `points` из одной точки), сетка тела опорного состояния по `params` (`TessParams`, как у `tessellation`). Результата нет — пустой список Ошибки: `KERNEL_INVALID_ARGUMENT` (`chordTol` вне диапазона)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).lostReferences(arg<::construe::kernel::TessParams>(p, "params"))); }, false});
    t.commands.push_back({"features.remappedReferences", true, {param<std::string>("id", false)}, resultSchema<std::vector<::construe::api::RemappedReference>>(),
                          "`remappedReferences(id?)` — `list<RemappedReference>` — ссылки фич активной детали, которые в последнем опубликованном результате разрешаются `REMAPPED` в другое имя (regen/naming.md §5.6): `id` — фича (пусто — все фичи по истории). `RemappedReference {feature, ref, to, paths, how}`: `ref` — хранимая строка, `to` — замена, `paths` — JSON Pointer мест с `ref` (обход — как у `lostReferences`), `how` — `geometric` | `merged` | `ordinal` | `remapped`. Результата нет, активный элемент не деталь — пустой список",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).remappedReferences((p.contains("id") ? arg<std::string>(p, "id") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"features.visibleSketches", true, {}, resultSchema<std::vector<std::string>>(),
                          "`visibleSketches()` — ID эскизов, показываемых в детали (app_view.md §3.4): не подавлены и не служат профилем ни одной фичи выдавливания, вращения или протягивания (любой траектории), эскизом базовой стенки листовой детали (`sheetWall`), траекторией протягивания, сечением лофта, путём элементов рамы или контуром её листа (плоский и 3D-эскиз — одинаково; doc.md §2.10р); в порядке истории. Явная видимость элемента (`visibility`, doc.md §2.4ж) — поверх этого правила (окно, app_features.md §3.4)",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_features::Features(s).visibleSketches()); }, false});
    t.commands.push_back({"features.holePoints", true, {param<std::string>("sketchFeatureId", true)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`holePoints(sketchFeatureId)` — Положения отверстий эскиза по правилу regen.md §4.13 п. 1 нового отверстия (`projections` = `true`: отдельные точки, вершины конструктивной геометрии, спроецированные точки и центры спроецированных окружностей и дуг; совпадающие положения — одна точка): ID точек-представителей (у проекции — ID проекции) в порядке `compareIds`, по решённому состоянию `sketchState`; нет таких точек — пусто. Для предвыбора эскиза панели «Отверстие» (app_features.md §5.3з) Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).holePoints(arg<std::string>(p, "sketchFeatureId"))); }, false});
    t.commands.push_back({"features.extrudeSideMaterial", true, {param<std::string>("sketchFeatureId", true), param<::construe::Json>("profiles", true), param<bool>("reverse", true), param<::construe::api::StateRef>("ref", true)}, resultSchema<Result<::construe::api::SideMaterial>>(),
                          "`extrudeSideMaterial(sketchFeatureId, profiles, reverse, ref)` — Есть ли материал тел состояния по одну сторону профиля: `none` / `partial` / `full` — для автоматической операции выдавливания «Через всё» (app_features.md §5.1). Области — как у выдавливания (`profiles` = `\"all\"` или список `regionId`, regen.md §4.2 п. 3; неизвестный `regionId` пропускается). Пробы — центроиды подтреугольников сетки `regionMesh` каждой области (хорда `SIDE_PROBE_CHORD`): каждый треугольник делится двумя ступенями деления по серединам сторон на 16 (на ступени треугольник `abc` с серединами `m_ab, m_bc, m_ca` даёт по порядку `a m_ab m_ca`, `m_ab b m_bc`, `m_ca m_bc c`, `m_ab m_bc m_ca`); всего — не больше `SIDE_PROBE_MAX` на запрос: при n > `SIDE_PROBE_MAX` берётся каждая k-я по порядку (области по `regionId` побайтно, треугольники — по порядку сетки, подтреугольники — по порядку деления), k = ⌈n / `SIDE_PROBE_MAX`⌉. Мировая точка пробы `p` — через `frame` эскиза; направление `d = frame.normal`, при `rever" "se` — `−frame.normal`. Проба «в материале», если `kernel.rayHitsShape(тело, p, d, SIDE_PROBE_EPS)` хотя бы у одного тела состояния (kernel.md §3.8). Все пробы в материале — `full`, ни одной — `none`, иначе `partial`; тел или проб нет — `none` Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).extrudeSideMaterial(arg<std::string>(p, "sketchFeatureId"), arg<::construe::Json>(p, "profiles"), arg<bool>(p, "reverse"), arg<::construe::api::StateRef>(p, "ref"))); }, false});
    t.commands.push_back({"features.threadFit", true, {param<std::string>("face", true), param<::construe::api::StateRef>("ref", true), param<std::string>("system", false)}, resultSchema<Result<::construe::api::ThreadFit>>(),
                          "`threadFit(face, ref, system?)` — Подбор резьбы по цилиндрической грани `face` (имя грани состояния; контекстное имя — как у `topologyInfo`): `ThreadFit { diameter, internal, options, suggested, nearest }`. Система резьбы: `system` — значение поля `system` строк таблицы (regen.md §4.14а п. 1; нет поля — `metric`): задан — строки только этой системы (для `options` и `nearest`; неизвестная система — пустые списки, `suggested` = −1); не задан (пустая строка) — все строки. Ранг предпочтения строки для `suggested` — `threadRowRank`, кроме дюймового документа (единица длины документа `in` или `ft`, doc.md §2): у строк системы `unified` ранг 0 — документ в дюймах предлагает UN («1/4-20 UNC» на валу ⌀6,35), в метрическом подошедшие строки UN — в списке, а предлагается метрическая (ранг меньше). Сторона строки: строка с полем `side` (regen.md §4.14а п. 1) подбирается только на грани своей стороны (`external` — `internal = false`, `internal` — `internal = true`), у цилиндрической и у конической " "грани: в `options`, `suggested` и `nearest` строки другой стороны нет (R на наружном конусе трубы, Rc — в коническом отверстии); строка без `side` — на обеих сторонах. У каждого варианта — `system` строки. `diameter = 2r`, `internal` — по нормали, как regen.md §4.14 п. 3. `options` — строки таблицы резьб (src/regen/thread-tables.json) по порядку, которым диаметр подходит по правилу api.md §4.14 п. 3 (`threadDiameterFit`: наружная — номинал; внутренняя — под резьбу или номинал): `{ designation, system, nominal, tapDrill }`, `nominal` — внутренняя, подошедшая только по номиналу; у наружной грани за каждой подошедшей строкой `unified` — её форма UNR (`threadUnrDesignation`, regen.md §4.14а п. 1: «2-8 UNR» за «2-8 UN»; на внутренней — нет, UNR только наружная) с теми же полями (предлагаемой не бывает: при равном отклонении — первая); `tapDrill` — сверло под резьбу `threadTapDrillOf(designation)` (regen.md §4.14а п. 2: строка `M<d>` таблицы отверстий с шагом `P`, затем `tapDrills`, иначе `d" " − P`, округлённое до 0,1). `suggested` — индекс в `options`: сначала берутся подошедшие строки наименьшего ранга предпочтения `threadRowRank` (regen.md §4.14а п. 1: ряд ГОСТ 8724 / 6357 у метрической и трубной G, прочие системы — 4: отверстие Ø8 получает M8 по номиналу, а не M9×1 третьего ряда под резьбу); среди них — подошедшие под резьбу с наименьшим ` Ошибки: D − tapDrill",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_features::Features(s).threadFit(arg<std::string>(p, "face"), arg<::construe::api::StateRef>(p, "ref"), (p.contains("system") ? arg<std::string>(p, "system") : []() -> std::string { return {}; }()))); }, false});
    t.excluded.push_back({"features.isPatternSource", "helper"});
    t.excluded.push_back({"features.isToolFeature", "helper"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("features"); }
} registration;

}
