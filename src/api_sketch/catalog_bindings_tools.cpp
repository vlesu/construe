// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_sketch/sketch_tools.h"

namespace construe::api::catalog {

template <>
struct EnumNames<construe::api::sketchops::Motion::Kind> {
    static constexpr const char* title = "api::sketchops::Motion::Kind";
    static constexpr std::array<std::pair<construe::api::sketchops::Motion::Kind, const char*>, 3> list{{{construe::api::sketchops::Motion::Kind::Move, "Move"}, {construe::api::sketchops::Motion::Kind::Rotate, "Rotate"}, {construe::api::sketchops::Motion::Kind::Scale, "Scale"}}};
};
template <>
struct EnumNames<construe::sketch::SplineEditOp::Kind> {
    static constexpr const char* title = "sketch::SplineEditOp::Kind";
    static constexpr std::array<std::pair<construe::sketch::SplineEditOp::Kind, const char*>, 3> list{{{construe::sketch::SplineEditOp::Kind::InsertPole, "InsertPole"}, {construe::sketch::SplineEditOp::Kind::DeletePole, "DeletePole"}, {construe::sketch::SplineEditOp::Kind::SetDegree, "SetDegree"}}};
};
template <>
struct EnumNames<construe::sketch::TrimPiece::Kind> {
    static constexpr const char* title = "sketch::TrimPiece::Kind";
    static constexpr std::array<std::pair<construe::sketch::TrimPiece::Kind, const char*>, 6> list{{{construe::sketch::TrimPiece::Kind::Line, "Line"}, {construe::sketch::TrimPiece::Kind::Arc, "Arc"}, {construe::sketch::TrimPiece::Kind::Circle, "Circle"}, {construe::sketch::TrimPiece::Kind::Ellipse, "Ellipse"}, {construe::sketch::TrimPiece::Kind::EllipseArc, "EllipseArc"}, {construe::sketch::TrimPiece::Kind::Spline, "Spline"}}};
};
template <>
struct Fields<construe::Plane> {
    static constexpr const char* title = "Plane";
    static constexpr auto list = std::make_tuple(field("origin", &construe::Plane::origin), field("x", &construe::Plane::x), field("y", &construe::Plane::y), field("normal", &construe::Plane::normal));
};
template <>
struct Fields<construe::api::DuplicateMerge> {
    static constexpr const char* title = "api::DuplicateMerge";
    static constexpr auto list = std::make_tuple(field("removed", &construe::api::DuplicateMerge::removed), field("kept", &construe::api::DuplicateMerge::kept), field("refused", &construe::api::DuplicateMerge::refused));
};
template <>
struct Fields<construe::api::ExtendResult> {
    static constexpr const char* title = "api::ExtendResult";
    static constexpr auto list = std::make_tuple(field("extended", &construe::api::ExtendResult::extended), field("skipped", &construe::api::ExtendResult::skipped), field("removedConstraints", &construe::api::ExtendResult::removedConstraints), field("created", &construe::api::ExtendResult::created));
};
template <>
struct Fields<construe::api::FullyDefineLayout> {
    static constexpr const char* title = "api::FullyDefineLayout";
    static constexpr auto list = std::make_tuple(field("textHeight", &construe::api::FullyDefineLayout::textHeight), field("charWidth", &construe::api::FullyDefineLayout::charWidth), field("maxRows", &construe::api::FullyDefineLayout::maxRows), field("besideElement", &construe::api::FullyDefineLayout::besideElement));
};
template <>
struct Fields<construe::api::SplineEditResult> {
    static constexpr const char* title = "api::SplineEditResult";
    static constexpr auto list = std::make_tuple(field("removedConstraints", &construe::api::SplineEditResult::removedConstraints), field("created", &construe::api::SplineEditResult::created), field("deviation", &construe::api::SplineEditResult::deviation), field("shapeChanged", &construe::api::SplineEditResult::shapeChanged));
};
template <>
struct Fields<construe::api::SplitResult> {
    static constexpr const char* title = "api::SplitResult";
    static constexpr auto list = std::make_tuple(field("parts", &construe::api::SplitResult::parts), field("removedConstraints", &construe::api::SplitResult::removedConstraints), field("created", &construe::api::SplitResult::created));
};
template <>
struct Fields<construe::api::TransformResult> {
    static constexpr const char* title = "api::TransformResult";
    static constexpr auto list = std::make_tuple(field("created", &construe::api::TransformResult::created), field("removed", &construe::api::TransformResult::removed));
};
template <>
struct Fields<construe::api::TrimResult> {
    static constexpr const char* title = "api::TrimResult";
    static constexpr auto list = std::make_tuple(field("removedConstraints", &construe::api::TrimResult::removedConstraints), field("created", &construe::api::TrimResult::created));
};
template <>
struct Fields<construe::api::sketchops::Motion> {
    static constexpr const char* title = "api::sketchops::Motion";
    static constexpr auto list = std::make_tuple(field("kind", &construe::api::sketchops::Motion::kind), field("vector", &construe::api::sketchops::Motion::vector), field("center", &construe::api::sketchops::Motion::center), field("angle", &construe::api::sketchops::Motion::angle), field("factor", &construe::api::sketchops::Motion::factor));
};
template <>
struct Fields<construe::sketch::ExtendPick> {
    static constexpr const char* title = "sketch::ExtendPick";
    static constexpr auto list = std::make_tuple(field("curve", &construe::sketch::ExtendPick::curve), field("pick", &construe::sketch::ExtendPick::pick));
};
template <>
struct Fields<construe::sketch::ExtendPlan> {
    static constexpr const char* title = "sketch::ExtendPlan";
    static constexpr auto list = std::make_tuple(field("curve", &construe::sketch::ExtendPlan::curve), field("atEnd", &construe::sketch::ExtendPlan::atEnd), field("point", &construe::sketch::ExtendPlan::point), field("from", &construe::sketch::ExtendPlan::from), field("to", &construe::sketch::ExtendPlan::to), field("target", &construe::sketch::ExtendPlan::target), field("implicit", &construe::sketch::ExtendPlan::implicit), field("targetPoint", &construe::sketch::ExtendPlan::targetPoint), field("added", &construe::sketch::ExtendPlan::added), field("length", &construe::sketch::ExtendPlan::length));
};
template <>
struct Fields<construe::sketch::SplineEditOp> {
    static constexpr const char* title = "sketch::SplineEditOp";
    static constexpr auto list = std::make_tuple(field("kind", &construe::sketch::SplineEditOp::kind), field("at", &construe::sketch::SplineEditOp::at), field("pole", &construe::sketch::SplineEditOp::pole), field("degree", &construe::sketch::SplineEditOp::degree));
};
template <>
struct Fields<construe::sketch::TrimPiece> {
    static constexpr const char* title = "sketch::TrimPiece";
    static constexpr auto list = std::make_tuple(field("kind", &construe::sketch::TrimPiece::kind), field("a", &construe::sketch::TrimPiece::a), field("b", &construe::sketch::TrimPiece::b), field("center", &construe::sketch::TrimPiece::center), field("start", &construe::sketch::TrimPiece::start), field("end", &construe::sketch::TrimPiece::end), field("r", &construe::sketch::TrimPiece::r), field("rx", &construe::sketch::TrimPiece::rx), field("ry", &construe::sketch::TrimPiece::ry), field("angle", &construe::sketch::TrimPiece::angle), field("curve", &construe::sketch::TrimPiece::curve));
};
template <>
struct Fields<construe::sketch::Underlay> {
    static constexpr const char* title = "sketch::Underlay";
    static constexpr auto list = std::make_tuple(field("bytes", &construe::sketch::Underlay::bytes), field("mime", &construe::sketch::Underlay::mime), field("x", &construe::sketch::Underlay::x), field("y", &construe::sketch::Underlay::y), field("width", &construe::sketch::Underlay::width), field("opacity", &construe::sketch::Underlay::opacity), field("visible", &construe::sketch::Underlay::visible));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "sketchTools";
    t.commands.push_back({"sketchTools.sketchYieldAuto", false, {param<std::vector<std::string>>("added", true)}, resultSchema<Result<std::string>>(),
                          "`sketchYieldAuto(added: list<ConstraintId>) -> ConstraintId | \"\"` — (app-ux/sketcher.md §6.4) — снимает одно авто-ограничение (`auto: true`), мешающее только что поставленным `added`; результат — ID снятого или `\"\"` (снимать нечего, документ не меняется). Снятое ограничение (копия без поля `yielded`) дописывается в конец поля `yielded` каждого ограничения из `added` — размера или явной взаимосвязи (sketch.md §2.2), и оно удаляется — в одной ревизии, как `sketchDelete` с ключом `undo.sketchDelete` (тот же шаг undo, если открыта группа), без возврата снятых (ниже); ошибки — как у `sketchDelete`; ID в `added`, которых нет в эскизе, просто не встречаются в группах. Вызывающий повторяет команду, пока она что-то снимает. Почему снятое запоминается, а не авто-ограничение остаётся при постановке размера: без снятия ломается правка значения размера, конфликтующего с ним, а запомненное возвращается при удалении размера — взаимосвязи не теряются.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchYieldAuto(arg<std::vector<std::string>>(p, "added"))); }, false});
    t.commands.push_back({"sketchTools.sketchFullyDefine", false, {param<::construe::api::FullyDefineLayout>("layout", false), param<bool>("splines", false)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`sketchFullyDefine(layout?: {textHeight: number, charWidth: number, maxRows?: int}, splines?: bool = true) -> list<ConstraintId>` — «Образмерить всё» — слабые размеры открытого эскиза становятся обычными одним шагом undo, геометрия не сдвигается (кроме округления значений до 6 значащих цифр). Набор — `SketchState.weak` открытого эскиза (api.md §5; выбор — sketch.md §4.4: образмеривается только основная геометрия и вспомогательная, на которой она держится; длина оси и свободная вспомогательная геометрия размеров не получают: её слабые элементы — с отметкой `weakAuxiliary` — остаются слабыми). Слабый размер от временной базы (`weakBases`, вершина тела) закрепляется до проекции этой вершины, создаваемой в том же пакете (тот же порядок — у `sketchStrengthen`). `splines: false` («Образмерить основное») — слабые, у которых среди `refs` есть сплайн (`bezier`, `bspline`) или его полюс, не берутся (остаются слабыми). Слабых нет → пустой ответ, документ не меняется.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchFullyDefine((p.contains("layout") ? arg<::construe::api::FullyDefineLayout>(p, "layout") : []() -> ::construe::api::FullyDefineLayout { return {}; }()), (p.contains("splines") ? arg<bool>(p, "splines") : []() -> bool { return true; }()))); }, false});
    t.commands.push_back({"sketchTools.sketchStrengthen", false, {param<std::string>("weakId", true), param<std::optional<std::string>>("value", false), param<std::optional<::construe::Point2>>("label", false)}, resultSchema<Result<std::string>>(),
                          "`sketchStrengthen(weakId: \"w<N>\", value?: string, label?: [x, y]) -> ConstraintId` — (`label` — абсолютное положение центра надписи в координатах эскиза, в документ записывается как `labelOffset` от опорной точки по решённому состоянию) — один слабый размер (или слабая взаимосвязь) открытого эскиза становится обычным: пункт `sketchAdd`, как в `sketchFullyDefine`; `value` — новое значение размера (выражение): та же сторона, отрицательное — другая, как правка значения (`sketchops.dimensionValueChanges` с текущим значением слабого: у `distanceX/Y` при смене знака ссылки меняются местами, записывается модуль); нет `value` — текущее значение; `label` — положение надписи (у взаимосвязи `value` и `label` не используются). Группа `undo.group.strengthen` (один шаг undo); ответ — ID нового ограничения. Остальные слабые пересчитываются (api.md §5), недоопределённая часть удерживается ими при записи координат (§4.6). Ошибки: `API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`; `weakId` нет в наборе — `API_" "NOT_FOUND`; `value` не выражение нужной размерности — `API_INVALID_ARGUMENT` (`name: \"value\"`).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchStrengthen(arg<std::string>(p, "weakId"), (p.contains("value") ? arg<std::optional<std::string>>(p, "value") : []() -> std::optional<std::string> { return std::nullopt; }()), (p.contains("label") ? arg<std::optional<::construe::Point2>>(p, "label") : []() -> std::optional<::construe::Point2> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"sketchTools.sketchFillet", false, {param<std::string>("point", true), param<std::string>("radius", true)}, resultSchema<Result<std::map<std::string, std::string>>>(),
                          "`sketchFillet(point, radius) -> map<role, id>` — Скругление или фаска угла двух отрезков открытого эскиза (и угла со стороной-сплайном, sketch.md §2.7.13: скругление и фаска с длиной по кривой); один снимок `undo.sketchFillet` / `undo.sketchChamfer`; изменение размеров эскиза сохраняет скругление (ниже «Изменения»).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchFillet(arg<std::string>(p, "point"), arg<std::string>(p, "radius"))); }, false});
    t.commands.push_back({"sketchTools.sketchChamfer", false, {param<std::string>("point", true), param<std::string>("d1", true), param<std::string>("second", true), param<bool>("secondIsAngle", true)}, resultSchema<Result<std::map<std::string, std::string>>>(),
                          "`sketchChamfer(point, d1, second, secondIsAngle) -> map` — Скругление или фаска угла двух отрезков открытого эскиза (и угла со стороной-сплайном, sketch.md §2.7.13: скругление и фаска с длиной по кривой); один снимок `undo.sketchFillet` / `undo.sketchChamfer`; изменение размеров эскиза сохраняет скругление (ниже «Изменения»).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchChamfer(arg<std::string>(p, "point"), arg<std::string>(p, "d1"), arg<std::string>(p, "second"), arg<bool>(p, "secondIsAngle"))); }, false});
    t.commands.push_back({"sketchTools.sketchCorner", false, {param<std::string>("point", true), param<std::string>("v1", true), param<std::string>("v2", true), param<bool>("v2Angle", true), param<bool>("fillet", true)}, resultSchema<Result<std::map<std::string, std::string>>>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchCorner(arg<std::string>(p, "point"), arg<std::string>(p, "v1"), arg<std::string>(p, "v2"), arg<bool>(p, "v2Angle"), arg<bool>(p, "fillet"))); }, false});
    t.commands.push_back({"sketchTools.sketchJoinCorner", false, {param<std::string>("a", true), param<std::optional<::construe::Point2>>("pickA", false), param<std::string>("b", true), param<std::optional<::construe::Point2>>("pickB", false)}, resultSchema<Result<::construe::api::TrimResult>>(),
                          "`sketchCorner(a: Id, pickA?: Point2, b: Id, pickB?: Point2) -> то же` — Обрезка протяжкой (sketch.md §4.3в: `sketch.trimPath` по пути курсора) и «Угол» (core-api.md §4.3г: `sketch.corner`); данные — с геометрией проекций, развязывание групп пересечённых кривых (кривых угла), согласование (`retyped` — пересечённые, сменившие тип) и возврат вытесненных авто-ограничений — как у `sketchTrim`; одна ревизия `undo.sketchTrim` / `undo.sketchCorner`. Нет кривой — `API_NOT_FOUND`; прочие ошибки — `sketch` как есть (`SKETCH_TRIM_NOTHING`, `SKETCH_CORNER_NO_INTERSECTION`, `SKETCH_EXTEND_CLOSED`, `SKETCH_BAD_REFS`).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchCorner(arg<std::string>(p, "a"), (p.contains("pickA") ? arg<std::optional<::construe::Point2>>(p, "pickA") : []() -> std::optional<::construe::Point2> { return std::nullopt; }()), arg<std::string>(p, "b"), (p.contains("pickB") ? arg<std::optional<::construe::Point2>>(p, "pickB") : []() -> std::optional<::construe::Point2> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"sketchTools.sketchTrim", false, {param<std::string>("curve", true), param<::construe::Point2>("pick", true)}, resultSchema<Result<::construe::api::TrimResult>>(),
                          "`sketchTrim(curve: Id, pick: Point2) -> { removedConstraints: list<Id>, created: list<Id> }` — Обрезка (sketch.md §4.3): `sketch.trim` по данным открытого эскиза — с геометрией проекций по текущему состоянию «до эскиза» (`withProjections`; так же у `sketchTrimPreview`: после открытия файла проекции режут) — с `allocate` из счётчиков документа; новые данные эскиза записываются одной ревизией (`undo.sketchTrim`); эскиз решён по правилу записи координат. Член связанной группы — группа сначала развязывается (выше); после обрезки — согласование групп (`reconcileGroups`, `retyped` — обрезанная кривая, если она сменила тип) и возврат авто-ограничений, снятых удалёнными ограничениями (правило `sketchDelete`), в той же ревизии. Ответ — `removedConstraints` и `created` из `TrimOutcome`. Подсветку участка до клика клиент получает чистой функцией `sketch.trimPlan` по данным документа (документ не меняется).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchTrim(arg<std::string>(p, "curve"), arg<::construe::Point2>(p, "pick"))); }, false});
    t.commands.push_back({"sketchTools.sketchExtend", false, {param<std::vector<::construe::sketch::ExtendPick>>("picks", true)}, resultSchema<Result<::construe::api::ExtendResult>>(),
                          "`sketchExtend(picks: list<{curve: Id, pick?: Point2}>) -> { extended: list<Id>, skipped: list<{curve, code}>, removedConstraints: list<Id>, created: list<Id> }` — «Удлинить» (sketch.md §4.3а): `sketch.extend` по данным открытого эскиза с геометрией проекций (`withProjections`, как у обрезки) и неявными целями `extendTargets()` — оси эскиза `sketch:x`, `sketch:y` и рёбра тел в плоскости эскиза по состоянию «до эскиза» (`regen.inPlaneEdgeTargets`; состояния нет — только оси); использованная неявная цель становится вспомогательной проекцией в той же ревизии. Члены связанных групп среди кривых — группы сначала развязываются; затем согласование групп и возврат вытесненных авто-ограничений (как у `sketchTrim`); одна ревизия `undo.sketchExtend`. Пустой `picks` — `API_INVALID_ARGUMENT` (`name: \"picks\"`); нет кривой — `API_NOT_FOUND`; ничего не удлинено — ошибка `sketch.extend` первой кривой (`SKETCH_EXTEND_*`). Подсветку до клика клиент получает `sketchExtendPreview(curve, pick?) -> ExtendPlan" "` (документ не меняется).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchExtend(arg<std::vector<::construe::sketch::ExtendPick>>(p, "picks"))); }, false});
    t.commands.push_back({"sketchTools.sketchSplit", false, {param<std::string>("curve", true), param<std::vector<::construe::Point2>>("at", true)}, resultSchema<Result<::construe::api::SplitResult>>(),
                          "`sketchSplit(curve: Id, at: list<Point2>) -> { parts: list<Id>, removedConstraints: list<Id>, created: list<Id> }` — «Разбить» и «Разбить по пересечениям» (sketch.md §4.3б): `sketch.split` в точках `at` / в точках `cutPoints` каждой кривой (берутся до первого деления), данные — с геометрией проекций; развязывание групп, согласование (`retyped` — окружность или эллипс, ставшие дугой), возврат авто-ограничений — как у `sketchTrim`; одна ревизия `undo.sketchSplit`. Нет кривой — `API_NOT_FOUND`; пустой `curves` — `API_INVALID_ARGUMENT`; ошибки `sketch.split` (`SKETCH_SPLIT_*`, `SKETCH_BAD_REFS`) — как есть; «по пересечениям»: кривые без пересечений пропускаются, не разбита ни одна — ошибка первой.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchSplit(arg<std::string>(p, "curve"), arg<std::vector<::construe::Point2>>(p, "at"))); }, false});
    t.commands.push_back({"sketchTools.sketchSplitAtIntersections", false, {param<std::vector<std::string>>("curves", true)}, resultSchema<Result<::construe::api::SplitResult>>(),
                          "`sketchSplitAtIntersections(curves: list<Id>) -> то же` — «Разбить» и «Разбить по пересечениям» (sketch.md §4.3б): `sketch.split` в точках `at` / в точках `cutPoints` каждой кривой (берутся до первого деления), данные — с геометрией проекций; развязывание групп, согласование (`retyped` — окружность или эллипс, ставшие дугой), возврат авто-ограничений — как у `sketchTrim`; одна ревизия `undo.sketchSplit`. Нет кривой — `API_NOT_FOUND`; пустой `curves` — `API_INVALID_ARGUMENT`; ошибки `sketch.split` (`SKETCH_SPLIT_*`, `SKETCH_BAD_REFS`) — как есть; «по пересечениям»: кривые без пересечений пропускаются, не разбита ни одна — ошибка первой.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchSplitAtIntersections(arg<std::vector<std::string>>(p, "curves"))); }, false});
    t.commands.push_back({"sketchTools.sketchSplineEdit", false, {param<std::string>("spline", true), param<::construe::sketch::SplineEditOp>("op", true)}, resultSchema<Result<::construe::api::SplineEditResult>>(),
                          "`sketchSplineEdit(spline: Id, op) -> { removedConstraints: list<Id>, created: list<Id>, deviation: number, shapeChanged: bool }` — Правка сплайна (sketch.md §2.7.12): `op` — «вставить полюс» (`at: Point2`), «удалить полюс» (`pole: Id`) или «степень» (`degree: int`); данные — с геометрией проекций; развязывание групп сплайна и возврат авто-ограничений — как у `sketchSplit`; одна ревизия `undo.sketchSplineEdit`; `deviation` — наибольшее отклонение формы (мм), `shapeChanged` — `deviation > SPLINE_EDIT_TOL` (клиент предупреждает). Нет сплайна — `API_NOT_FOUND`; ошибки `sketch.editSpline` (`SKETCH_SPLINE_EDIT`, `SKETCH_BAD_REFS`) — как есть.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchSplineEdit(arg<std::string>(p, "spline"), arg<::construe::sketch::SplineEditOp>(p, "op"))); }, false});
    t.commands.push_back({"sketchTools.sketchTrimPath", false, {param<std::vector<::construe::Point2>>("path", true)}, resultSchema<Result<::construe::api::TrimResult>>(),
                          "`sketchTrimPath(path: list<Point2>) -> { removedConstraints, created }` — Обрезка протяжкой (sketch.md §4.3в: `sketch.trimPath` по пути курсора) и «Угол» (core-api.md §4.3г: `sketch.corner`); данные — с геометрией проекций, развязывание групп пересечённых кривых (кривых угла), согласование (`retyped` — пересечённые, сменившие тип) и возврат вытесненных авто-ограничений — как у `sketchTrim`; одна ревизия `undo.sketchTrim` / `undo.sketchCorner`. Нет кривой — `API_NOT_FOUND`; прочие ошибки — `sketch` как есть (`SKETCH_TRIM_NOTHING`, `SKETCH_CORNER_NO_INTERSECTION`, `SKETCH_EXTEND_CLOSED`, `SKETCH_BAD_REFS`).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchTrimPath(arg<std::vector<::construe::Point2>>(p, "path"))); }, false});
    t.commands.push_back({"sketchTools.sketchMergeDuplicate", false, {param<std::string>("curve", true)}, resultSchema<Result<::construe::api::DuplicateMerge>>(),
                          "`sketchMergeDuplicate(curve) -> {removed, kept, refused}` — (app-ux/sketcher.md §6.3 «Режим конструктивной геометрии» п. 3) — упрощение без изменения чертежа: если в открытом эскизе есть кривая `D` того же типа, лежащая целиком на том же пути, что `curve`, и хотя бы одна из двух конструктивная, лишняя удаляется, её ограничения и размеры переносятся на оставшуюся.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchMergeDuplicate(arg<std::string>(p, "curve"))); }, false});
    t.commands.push_back({"sketchTools.sketchDetachProjection", false, {param<std::vector<std::string>>("ids", true)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`sketchDetachProjection(ids: list<Id>) -> list<Id>` — (app-ux/sketcher.md §6.11а «Отвязать проекцию») — каждая проекция `ids` открытого эскиза становится обычной сущностью того же вида по своей текущей геометрии (sketch.md §2.5): `Point2` — точка `(px, py)`; `Line2` — отрезок с новыми точками `p1`, `p2`; `Circle2` — окружность с новой точкой-центром и радиусом `r`; `Arc2` — дуга с новыми точками центра, начала и конца; `Ellipse2` — эллипс с новой точкой-центром и полями `rx`, `ry`, `angle` проекции; `EllipseArc2` — дуга эллипса с новыми точками центра, начала и конца и той же формой; `Spline2` — `bspline` с новыми точками-полюсами по порядку полюсов и теми же `degree`, `knots`, `mults`, `periodic`, `weights` (все веса 1 — поле не пишется). ID сущности сохраняется (ограничения и размеры к ней остаются в силе), `source` удаляется, `construction` — как было; новые точки получают ID `doc::allocate` по порядку `ids` (центр, начало, конец; `p1`, `p2`; полюса) и возвращаются. `coincident` точ" "ки с проекцией-кривой (точка в её центре, api.md §2.2) переписывается на новую точку-центр. Связанные группы с этими проекциями развязываются, вытесненные авто-ограничения возвращаются — как у `sketchSplit`; одна ревизия `undo.sketchDetachProjection`. Ошибки: нет эскиза — `API_NO_SKETCH_CONTEXT`; пустой `ids` — `API_INVALID_ARGUMENT`; нет сущности — `API_NOT_FOUND`; не проекция, проекция оси (`isAxisProjectionSource`) или без геометрии (`lost`) — `API_INVALID_ITEMS`; документ не меняется.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchDetachProjection(arg<std::vector<std::string>>(p, "ids"))); }, false});
    t.commands.push_back({"sketchTools.sketchGroupCreate", false, {param<std::string>("type", true), param<std::vector<std::string>>("sources", true), param<::construe::api::Json>("params", true)}, resultSchema<Result<std::string>>(),
                          "`sketchGroupCreate(type: string, sources: list<EntityId>, params: object) -> GroupId` — Новая группа: ID из счётчика `group`, `rebuildGroup` с пустыми `members` (sketch.md §2.6.2), запись группы — в конец `groups`; одна ревизия `undo.sketchGroupCreate`; эскиз решён по правилу записи координат. `params` — объект в структуре схемы для `type` (выражения — строки, числа — целые).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchGroupCreate(arg<std::string>(p, "type"), arg<std::vector<std::string>>(p, "sources"), arg<::construe::api::Json>(p, "params"))); }, false});
    t.commands.push_back({"sketchTools.sketchGroupUpdate", false, {param<std::string>("id", true), param<std::vector<std::string>>("sources", true), param<::construe::api::Json>("params", true)}, resultSchema<::construe::Status>(),
                          "`sketchGroupUpdate(id: GroupId, sources: list<EntityId>, params: object)` — Правка параметров и состава: `rebuildGroup` с новыми `sources` и `params`; затем согласование групп (каскад); одна ревизия `undo.sketchGroupUpdate`; если данные не изменились — ревизия не создаётся (как у всех команд).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchGroupUpdate(arg<std::string>(p, "id"), arg<std::vector<std::string>>(p, "sources"), arg<::construe::api::Json>(p, "params"))); }, false});
    t.commands.push_back({"sketchTools.sketchGroupUnlink", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`sketchGroupUnlink(id: GroupId)` — «Развязать»: запись группы удаляется, члены остаются; одна ревизия `undo.sketchGroupUnlink`; DOF и статус не меняются.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchGroupUnlink(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"sketchTools.sketchSetUnderlay", false, {param<std::optional<::construe::sketch::Underlay>>("underlay", false)}, resultSchema<::construe::Status>(),
                          "`sketchSetUnderlay(underlay?: Underlay)` — Подложка-изображение открытого эскиза (sketch.md §2.9): задать, изменить или (без аргумента) убрать; одна ревизия `undo.sketchSetUnderlay`; то же значение (или «убрать» без подложки) — ревизии нет. Те же байты изображения при смене места, ширины, непрозрачности, видимости — общие (копия эскиза не копирует картинку). Проверки: `mime` — `image/png` или `image/jpeg` (иначе `API_INVALID_ARGUMENT`, `name: \"mime\"`), байты начинаются с подписи типа (`\\x89PNG\\r\\n\\x1a\\n`; `\\xFF\\xD8\\xFF`) и не больше `UNDERLAY_MAX_BYTES` (`name: \"image\"`), `width` > 0 конечное (`name: \"width\"`), `x`, `y` конечные (`name: \"origin\"`), `opacity` в (0, 1] (`name: \"opacity\"`); `API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`. Пикселей ядро не читает (декодирует клиент).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchSetUnderlay((p.contains("underlay") ? arg<std::optional<::construe::sketch::Underlay>>(p, "underlay") : []() -> std::optional<::construe::sketch::Underlay> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"sketchTools.sketchSetWeakAnchor", false, {param<std::string>("point", true)}, resultSchema<::construe::Status>(),
                          "`sketchSetWeakAnchor(point: EntityId)` — «Сделать опорной»: точка открытого эскиза ставится первой в `weakAnchors` эскиза (прежнее вхождение убирается), так что слабые координаты от начала её контура переходят на неё (sketch.md §4.4 п. 2.5); одна ревизия `undo.sketchSetWeakAnchor` (точка уже первая — ревизии нет); координаты не меняются (меняется только набор слабых размеров). Ошибки: `API_NOT_FOUND` (нет сущности), `API_INVALID_ITEMS` (не точка, `detail: \"not a point\"`), `API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`. Любая команда эскиза, после которой элемент `weakAnchors` указывает на удалённую сущность, убирает его в той же ревизии (`withSketch`), поэтому документ всегда проходит проверку `DOC_DANGLING_REF`.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchSetWeakAnchor(arg<std::string>(p, "point"))); }, false});
    t.commands.push_back({"sketchTools.sketchSetWeakChain", false, {param<std::string>("point", true), param<bool>("on", true)}, resultSchema<::construe::Status>(),
                          "`sketchSetWeakChain(point: EntityId, on: bool)` — «Размеры цепочкой»: `on` — точка открытого эскиза ставится первой в `weakAnchors` (как `sketchSetWeakAnchor`) и добавляется в конец `weakChains`, слабые размеры её контура идут цепочкой (sketch.md §4.4 п. 6а); `off` — точка убирается из `weakChains` (остаётся опорной). Одна ревизия `undo.sketchSetWeakChain`; ничего не меняется (уже включено и точка первая в `weakAnchors`, или уже выключено) — ревизии нет; координаты не меняются. Ошибки — как у `sketchSetWeakAnchor`. Элемент `weakChains`, указывающий на удалённую сущность, убирается в той же ревизии (`withSketch`).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchSetWeakChain(arg<std::string>(p, "point"), arg<bool>(p, "on"))); }, false});
    t.commands.push_back({"sketchTools.sketchSetFormula", false, {param<std::string>("id", true), param<::construe::api::Json>("formula", true)}, resultSchema<::construe::Status>(),
                          "`sketchSetFormula(id: EntityId, formula: object)` — Новая формула той же кривой (поля — как в документе, без `transform`: свой `transform` кривая сохраняет) и всех кривых эскиза с прежней формулой без учёта `transform` — её копий (sketch.md §2.7.10); одна ревизия `undo.sketchSetFormula`; полюса — пересчётом при записи. Ошибки: `API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`, `API_NOT_FOUND`, `API_INVALID_ITEMS` (не кривая по формуле; поля не по схеме).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchSetFormula(arg<std::string>(p, "id"), arg<::construe::api::Json>(p, "formula"))); }, false});
    t.commands.push_back({"sketchTools.sketchFormulaCheck", true, {param<::construe::api::Json>("formula", true)}, resultSchema<::construe::Status>(),
                          "`sketchFormulaCheck(formula: object)` — (запрос) — формула вычисляется в открытом эскизе (тем же правилом, что запись): ошибка — та же, что получил бы эскиз (`EXPR_*` с `field`, `REGEN_BAD_VALUE`, `PARAM_*`, `SKETCH_CURVE_NOT_PLANAR`, `REGEN_INPUT_ERROR`); `API_NO_SKETCH_CONTEXT`, `API_INVALID_ITEMS` (не по схеме).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchFormulaCheck(arg<::construe::api::Json>(p, "formula"))); }, false});
    t.commands.push_back({"sketchTools.sketchToSpline", false, {param<std::vector<std::string>>("ids", true)}, resultSchema<::construe::Status>(),
                          "`sketchToSpline(ids: list<EntityId>)` — «Сделать обычным сплайном»: у каждой кривой удаляется поле `formula`, полюса остаются обычными точками на своих местах; одна ревизия `undo.sketchToSpline`. Ошибки: как у `sketchSetFormula`.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchToSpline(arg<std::vector<std::string>>(p, "ids"))); }, false});
    t.commands.push_back({"sketchTools.sketchTransform", false, {param<std::vector<std::string>>("ids", true), param<::construe::api::sketchops::Motion>("motion", true), param<int>("copies", false), param<bool>("keepRelations", false)}, resultSchema<Result<::construe::api::TransformResult>>(),
                          "`sketchTransform(ids: list<EntityId>, motion: Motion, copies: int = 0, keepRelations: bool = true) -> TransformResult` — «Перенести», «Повернуть», «Масштаб», «Копировать» выделенного: `motion` — `{kind: \"Move\", vector: [dx, dy]}` (мм), `{kind: \"Rotate\", center: [x, y], angle}` (радианы, против часовой) или `{kind: \"Scale\", center: [x, y], factor}`; `copies = 0` — выделенное преобразуется на месте, `copies = n ≥ 1` — `n` копий, копия `i` — движение, применённое `i` раз (перенос на `i·vector`, поворот на `i·angle`, масштаб `factorⁱ`), исходное не меняется. Чистое ядро — `sketchops.transform` (§4.6.4). Одна ревизия: `undo.sketchMove`, `undo.sketchRotate`, `undo.sketchScale`, `undo.sketchCopy`. Ответ — `{created: list<EntityId>, removed: list<ConstraintId>}`: новые сущности копий по порядку и снятые ограничения. Затем эскиз решается; при `keepRelations` у решения с конфликтом ограничений (`SketchResult.conflicts` не пуст или не решён) — отказ `SKETCH_CONFLICT` (`ids` — ограничения конфликт" "а), документ не меняется. Ошибки: `API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`, `API_NOT_FOUND` (сущности нет), `API_INVALID_ARGUMENT` (`name: \"ids\"` — нечего преобразовать (`detail: \"nothing\"`) или в выделении член связанной группы, `detail: \"group member\"`; `name: \"factor\"` — `factor ≤ 0`; `name: \"copies\"` — `copies < 0` или больше `SKETCH_TRANSFORM_MAX_COPIES` = 1000 (копий больше — заведомо ошибка ввода); `name: \"motion\"` — не по виду; `name: \"ids\"`, `detail: \"formula scale\"` — масштаб кривой по формуле: `transform` формулы — только жёсткое движение, sketch.md §2.7.10). Почему одна команда: перенос, поворот и масштаб отличаются только движением точек, а правило ограничений у них общее.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchTransform(arg<std::vector<std::string>>(p, "ids"), arg<::construe::api::sketchops::Motion>(p, "motion"), (p.contains("copies") ? arg<int>(p, "copies") : []() -> int { return 0; }()), (p.contains("keepRelations") ? arg<bool>(p, "keepRelations") : []() -> bool { return true; }()))); }, false});
    t.commands.push_back({"sketchTools.curvePlane", true, {param<std::string>("curve", true)}, resultSchema<Result<::construe::Plane>>(),
                          "`curvePlane(curve: FeatureId) -> Plane` — (запрос) — плоскость плоской кривой `paramCurve` по sketch.md §2.7.10 из итогового состояния последней регенерации. Ошибки: `API_NOT_FOUND` (нет фичи или это не `paramCurve`), `API_STATE_UNAVAILABLE` (кривая не вычислена), `SKETCH_CURVE_NOT_PLANAR`.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).curvePlane(arg<std::string>(p, "curve"))); }, false});
    t.commands.push_back({"sketchTools.sketchFromCurve", false, {param<std::string>("curve", true)}, resultSchema<Result<std::string>>(),
                          "`sketchFromCurve(curve: FeatureId) -> FeatureId` — «Эскиз по кривой»: `createSketch` с `plane = {frame: curvePlane(curve)}` и `sketchAdd` кривой детали `{formula: {curve}}` — одной группой `undo.sketchFromCurve`; контекст — новый эскиз. Пределы кривой без единицы, похожие на радианы, — предупреждение `PARAM_LIMITS_RADIANS` в `sketchState` нового эскиза (`SketchState.result.messages`). Ошибки — `curvePlane`, `API_DRAG_ACTIVE`.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchFromCurve(arg<std::string>(p, "curve"))); }, false});
    t.commands.push_back({"sketchTools.sketchExtendPreview", true, {param<std::string>("curve", true), param<std::optional<::construe::Point2>>("pick", false)}, resultSchema<Result<::construe::sketch::ExtendPlan>>(),
                          "`sketchExtendPreview(curve, pick?)` — What sketchExtend would do with one pick.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api::SketchToolsApi(s).sketchExtendPreview(arg<std::string>(p, "curve"), (p.contains("pick") ? arg<std::optional<::construe::Point2>>(p, "pick") : []() -> std::optional<::construe::Point2> { return std::nullopt; }()))); }, false});
    t.excluded.push_back({"sketchTools.sketchFullyDefineWith", "callback"});
    t.excluded.push_back({"sketchTools.underlayImageType", "helper"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerThemePart(spec(), "api_sketch"); }
    ~Registration() { api_catalog::unregisterThemePart("sketchTools", "api_sketch"); }
} registration;

}
