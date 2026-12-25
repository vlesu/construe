// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_sketch/sketch.h"
#include "api_sketch/sketch_tools.h"

namespace construe::api::catalog {

template <>
struct EnumNames<construe::expr::VarType> {
    static constexpr const char* title = "expr::VarType";
    static constexpr std::array<std::pair<construe::expr::VarType, const char*>, 4> list{{{construe::expr::VarType::Float, "Float"}, {construe::expr::VarType::Int, "Int"}, {construe::expr::VarType::String, "String"}, {construe::expr::VarType::List, "List"}}};
};
template <>
struct EnumNames<construe::sketch::Branch::Kind> {
    static constexpr const char* title = "sketch::Branch::Kind";
    static constexpr std::array<std::pair<construe::sketch::Branch::Kind, const char*>, 3> list{{{construe::sketch::Branch::Kind::Side, "Side"}, {construe::sketch::Branch::Kind::Contact, "Contact"}, {construe::sketch::Branch::Kind::Angle, "Angle"}}};
};
template <>
struct EnumNames<construe::sketch::EntityState> {
    static constexpr const char* title = "sketch::EntityState";
    static constexpr std::array<std::pair<construe::sketch::EntityState, const char*>, 3> list{{{construe::sketch::EntityState::Free, "Free"}, {construe::sketch::EntityState::Fixed, "Fixed"}, {construe::sketch::EntityState::Conflict, "Conflict"}}};
};
template <>
struct EnumNames<construe::sketch::Projection::Kind> {
    static constexpr const char* title = "sketch::Projection::Kind";
    static constexpr std::array<std::pair<construe::sketch::Projection::Kind, const char*>, 7> list{{{construe::sketch::Projection::Kind::Point, "Point"}, {construe::sketch::Projection::Kind::Line, "Line"}, {construe::sketch::Projection::Kind::Arc, "Arc"}, {construe::sketch::Projection::Kind::Circle, "Circle"}, {construe::sketch::Projection::Kind::Ellipse, "Ellipse"}, {construe::sketch::Projection::Kind::EllipseArc, "EllipseArc"}, {construe::sketch::Projection::Kind::Spline, "Spline"}}};
};
template <>
struct EnumNames<construe::sketch::Segment::Kind> {
    static constexpr const char* title = "sketch::Segment::Kind";
    static constexpr std::array<std::pair<construe::sketch::Segment::Kind, const char*>, 6> list{{{construe::sketch::Segment::Kind::Line, "Line"}, {construe::sketch::Segment::Kind::Arc, "Arc"}, {construe::sketch::Segment::Kind::Circle, "Circle"}, {construe::sketch::Segment::Kind::Ellipse, "Ellipse"}, {construe::sketch::Segment::Kind::EllipseArc, "EllipseArc"}, {construe::sketch::Segment::Kind::Spline, "Spline"}}};
};
template <>
struct EnumNames<construe::sketch::SketchStatus> {
    static constexpr const char* title = "sketch::SketchStatus";
    static constexpr std::array<std::pair<construe::sketch::SketchStatus, const char*>, 6> list{{{construe::sketch::SketchStatus::UnderConstrained, "UnderConstrained"}, {construe::sketch::SketchStatus::FullyConstrained, "FullyConstrained"}, {construe::sketch::SketchStatus::OverConstrainedRedundant, "OverConstrainedRedundant"}, {construe::sketch::SketchStatus::Conflict, "Conflict"}, {construe::sketch::SketchStatus::NotConverged, "NotConverged"}, {construe::sketch::SketchStatus::Error, "Error"}}};
};
template <>
struct EnumNames<construe::sketch::TrimPiece::Kind> {
    static constexpr const char* title = "sketch::TrimPiece::Kind";
    static constexpr std::array<std::pair<construe::sketch::TrimPiece::Kind, const char*>, 6> list{{{construe::sketch::TrimPiece::Kind::Line, "Line"}, {construe::sketch::TrimPiece::Kind::Arc, "Arc"}, {construe::sketch::TrimPiece::Kind::Circle, "Circle"}, {construe::sketch::TrimPiece::Kind::Ellipse, "Ellipse"}, {construe::sketch::TrimPiece::Kind::EllipseArc, "EllipseArc"}, {construe::sketch::TrimPiece::Kind::Spline, "Spline"}}};
};
template <>
struct EnumNames<construe::sketch::TrimPlan::Action> {
    static constexpr const char* title = "sketch::TrimPlan::Action";
    static constexpr std::array<std::pair<construe::sketch::TrimPlan::Action, const char*>, 7> list{{{construe::sketch::TrimPlan::Action::Delete, "Delete"}, {construe::sketch::TrimPlan::Action::TrimStart, "TrimStart"}, {construe::sketch::TrimPlan::Action::TrimEnd, "TrimEnd"}, {construe::sketch::TrimPlan::Action::Split, "Split"}, {construe::sketch::TrimPlan::Action::CircleToArc, "CircleToArc"}, {construe::sketch::TrimPlan::Action::EllipseToArc, "EllipseToArc"}, {construe::sketch::TrimPlan::Action::PeriodicToOpen, "PeriodicToOpen"}}};
};
template <>
struct Fields<construe::Plane> {
    static constexpr const char* title = "Plane";
    static constexpr auto list = std::make_tuple(field("origin", &construe::Plane::origin), field("x", &construe::Plane::x), field("y", &construe::Plane::y), field("normal", &construe::Plane::normal));
};
template <>
struct Fields<construe::api::RegionMesh> {
    static constexpr const char* title = "api::RegionMesh";
    static constexpr auto list = std::make_tuple(field("regionId", &construe::api::RegionMesh::regionId), field("vertices", &construe::api::RegionMesh::vertices), field("triangles", &construe::api::RegionMesh::triangles), field("interiorPoint", &construe::api::RegionMesh::interiorPoint));
};
template <>
struct Fields<construe::api::SketchState> {
    static constexpr const char* title = "api::SketchState";
    static constexpr auto list = std::make_tuple(field("revision", &construe::api::SketchState::revision), field("frame", &construe::api::SketchState::frame), field("result", &construe::api::SketchState::result), field("projections", &construe::api::SketchState::projections), field("weak", &construe::api::SketchState::weak), field("weakAuxiliary", &construe::api::SketchState::weakAuxiliary), field("weakBases", &construe::api::SketchState::weakBases), field("weakDof", &construe::api::SketchState::weakDof), field("underlay", &construe::api::SketchState::underlay));
};
template <>
struct Fields<construe::api_sketch::VectorFileInfo> {
    static constexpr const char* title = "api_sketch::VectorFileInfo";
    static constexpr auto list = std::make_tuple(field("layers", &construe::api_sketch::VectorFileInfo::layers), field("unitMm", &construe::api_sketch::VectorFileInfo::unitMm), field("unitsFromFile", &construe::api_sketch::VectorFileInfo::unitsFromFile), field("box", &construe::api_sketch::VectorFileInfo::box), field("curves", &construe::api_sketch::VectorFileInfo::curves), field("skipped", &construe::api_sketch::VectorFileInfo::skipped));
};
template <>
struct Fields<construe::api_sketch::VectorImportOptions> {
    static constexpr const char* title = "api_sketch::VectorImportOptions";
    static constexpr auto list = std::make_tuple(field("layers", &construe::api_sketch::VectorImportOptions::layers), field("unitMm", &construe::api_sketch::VectorImportOptions::unitMm), field("scale", &construe::api_sketch::VectorImportOptions::scale), field("anchor", &construe::api_sketch::VectorImportOptions::anchor), field("rotation", &construe::api_sketch::VectorImportOptions::rotation), field("construction", &construe::api_sketch::VectorImportOptions::construction), field("fix", &construe::api_sketch::VectorImportOptions::fix), field("tangents", &construe::api_sketch::VectorImportOptions::tangents), field("tolerance", &construe::api_sketch::VectorImportOptions::tolerance));
};
template <>
struct Fields<construe::api_sketch::VectorImportResult> {
    static constexpr const char* title = "api_sketch::VectorImportResult";
    static constexpr auto list = std::make_tuple(field("sketch", &construe::api_sketch::VectorImportResult::sketch), field("entities", &construe::api_sketch::VectorImportResult::entities), field("duplicates", &construe::api_sketch::VectorImportResult::duplicates), field("coincident", &construe::api_sketch::VectorImportResult::coincident), field("tangent", &construe::api_sketch::VectorImportResult::tangent), field("skipped", &construe::api_sketch::VectorImportResult::skipped));
};
template <>
struct Fields<construe::api_sketch::VectorLayerInfo> {
    static constexpr const char* title = "api_sketch::VectorLayerInfo";
    static constexpr auto list = std::make_tuple(field("name", &construe::api_sketch::VectorLayerInfo::name), field("visible", &construe::api_sketch::VectorLayerInfo::visible), field("curves", &construe::api_sketch::VectorLayerInfo::curves));
};
template <>
struct Fields<construe::expr::Dim> {
    static constexpr const char* title = "expr::Dim";
    static constexpr auto list = std::make_tuple(field("L", &construe::expr::Dim::L), field("A", &construe::expr::Dim::A), field("M", &construe::expr::Dim::M), field("T", &construe::expr::Dim::T));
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
template <>
struct Fields<construe::regen::BodyTarget> {
    static constexpr const char* title = "regen::BodyTarget";
    static constexpr auto list = std::make_tuple(field("source", &construe::regen::BodyTarget::source), field("geometry", &construe::regen::BodyTarget::geometry), field("revolution", &construe::regen::BodyTarget::revolution));
};
template <>
struct Fields<construe::sketch::Branch> {
    static constexpr const char* title = "sketch::Branch";
    static constexpr auto list = std::make_tuple(field("kind", &construe::sketch::Branch::kind), field("side", &construe::sketch::Branch::side), field("contact", &construe::sketch::Branch::contact), field("sign", &construe::sketch::Branch::sign), field("supplementary", &construe::sketch::Branch::supplementary));
};
template <>
struct Fields<construe::sketch::ConflictGroup> {
    static constexpr const char* title = "sketch::ConflictGroup";
    static constexpr auto list = std::make_tuple(field("ids", &construe::sketch::ConflictGroup::ids), field("suggested", &construe::sketch::ConflictGroup::suggested), field("undetermined", &construe::sketch::ConflictGroup::undetermined), field("arcs", &construe::sketch::ConflictGroup::arcs), field("explanation", &construe::sketch::ConflictGroup::explanation));
};
template <>
struct Fields<construe::sketch::Constraint> {
    static constexpr const char* title = "sketch::Constraint";
    static constexpr auto list = std::make_tuple(field("id", &construe::sketch::Constraint::id), field("type", &construe::sketch::Constraint::type), field("refs", &construe::sketch::Constraint::refs), field("target", &construe::sketch::Constraint::target), field("vector", &construe::sketch::Constraint::vector), field("rotation", &construe::sketch::Constraint::rotation), field("value", &construe::sketch::Constraint::value), field("driving", &construe::sketch::Constraint::driving), field("name", &construe::sketch::Constraint::name), field("arc", &construe::sketch::Constraint::arc), field("diametral", &construe::sketch::Constraint::diametral), field("branch", &construe::sketch::Constraint::branch), field("labelOffset", &construe::sketch::Constraint::labelOffset), field("glyphOffset", &construe::sketch::Constraint::glyphOffset), field("automatic", &construe::sketch::Constraint::automatic), field("yielded", &construe::sketch::Constraint::yielded));
};
template <>
struct Fields<construe::sketch::Cut> {
    static constexpr const char* title = "sketch::Cut";
    static constexpr auto list = std::make_tuple(field("point", &construe::sketch::Cut::point), field("param", &construe::sketch::Cut::param), field("cutter", &construe::sketch::Cut::cutter), field("cutterPoint", &construe::sketch::Cut::cutterPoint));
};
template <>
struct Fields<construe::sketch::Loop> {
    static constexpr const char* title = "sketch::Loop";
    static constexpr auto list = std::make_tuple(field("segments", &construe::sketch::Loop::segments));
};
template <>
struct Fields<construe::sketch::ProfileSet> {
    static constexpr const char* title = "sketch::ProfileSet";
    static constexpr auto list = std::make_tuple(field("regions", &construe::sketch::ProfileSet::regions), field("messages", &construe::sketch::ProfileSet::messages));
};
template <>
struct Fields<construe::sketch::Projection> {
    static constexpr const char* title = "sketch::Projection";
    static constexpr auto list = std::make_tuple(field("kind", &construe::sketch::Projection::kind), field("px", &construe::sketch::Projection::px), field("py", &construe::sketch::Projection::py), field("x1", &construe::sketch::Projection::x1), field("y1", &construe::sketch::Projection::y1), field("x2", &construe::sketch::Projection::x2), field("y2", &construe::sketch::Projection::y2), field("cx", &construe::sketch::Projection::cx), field("cy", &construe::sketch::Projection::cy), field("r", &construe::sketch::Projection::r), field("sx", &construe::sketch::Projection::sx), field("sy", &construe::sketch::Projection::sy), field("ex", &construe::sketch::Projection::ex), field("ey", &construe::sketch::Projection::ey), field("rx", &construe::sketch::Projection::rx), field("ry", &construe::sketch::Projection::ry), field("angle", &construe::sketch::Projection::angle), field("spline", &construe::sketch::Projection::spline));
};
template <>
struct Fields<construe::sketch::Region> {
    static constexpr const char* title = "sketch::Region";
    static constexpr auto list = std::make_tuple(field("regionId", &construe::sketch::Region::regionId), field("depth", &construe::sketch::Region::depth), field("outer", &construe::sketch::Region::outer), field("holes", &construe::sketch::Region::holes), field("area", &construe::sketch::Region::area), field("interiorPoint", &construe::sketch::Region::interiorPoint));
};
template <>
struct Fields<construe::sketch::Segment> {
    static constexpr const char* title = "sketch::Segment";
    static constexpr auto list = std::make_tuple(field("id", &construe::sketch::Segment::id), field("kind", &construe::sketch::Segment::kind), field("p1", &construe::sketch::Segment::p1), field("p2", &construe::sketch::Segment::p2), field("center", &construe::sketch::Segment::center), field("radius", &construe::sketch::Segment::radius), field("minorRadius", &construe::sketch::Segment::minorRadius), field("angle", &construe::sketch::Segment::angle), field("start", &construe::sketch::Segment::start), field("end", &construe::sketch::Segment::end), field("curve", &construe::sketch::Segment::curve), field("reversed", &construe::sketch::Segment::reversed));
};
template <>
struct Fields<construe::sketch::SketchResult> {
    static constexpr const char* title = "sketch::SketchResult";
    static constexpr auto list = std::make_tuple(field("status", &construe::sketch::SketchResult::status), field("dof", &construe::sketch::SketchResult::dof), field("entityState", &construe::sketch::SketchResult::entityState), field("conflicts", &construe::sketch::SketchResult::conflicts), field("redundant", &construe::sketch::SketchResult::redundant), field("redundantGroups", &construe::sketch::SketchResult::redundantGroups), field("unsatisfied", &construe::sketch::SketchResult::unsatisfied), field("state", &construe::sketch::SketchResult::state), field("reference", &construe::sketch::SketchResult::reference), field("errors", &construe::sketch::SketchResult::errors), field("messages", &construe::sketch::SketchResult::messages), field("profiles", &construe::sketch::SketchResult::profiles));
};
template <>
struct Fields<construe::sketch::SolvedState> {
    static constexpr const char* title = "sketch::SolvedState";
    static constexpr auto list = std::make_tuple(field("points", &construe::sketch::SolvedState::points), field("radii", &construe::sketch::SolvedState::radii), field("ellipses", &construe::sketch::SolvedState::ellipses), field("weights", &construe::sketch::SolvedState::weights));
};
template <>
struct Fields<construe::sketch::SolvedState::EllipseShape> {
    static constexpr const char* title = "sketch::SolvedState::EllipseShape";
    static constexpr auto list = std::make_tuple(field("rx", &construe::sketch::SolvedState::EllipseShape::rx), field("ry", &construe::sketch::SolvedState::EllipseShape::ry), field("angle", &construe::sketch::SolvedState::EllipseShape::angle));
};
template <>
struct Fields<construe::sketch::TrimPiece> {
    static constexpr const char* title = "sketch::TrimPiece";
    static constexpr auto list = std::make_tuple(field("kind", &construe::sketch::TrimPiece::kind), field("a", &construe::sketch::TrimPiece::a), field("b", &construe::sketch::TrimPiece::b), field("center", &construe::sketch::TrimPiece::center), field("start", &construe::sketch::TrimPiece::start), field("end", &construe::sketch::TrimPiece::end), field("r", &construe::sketch::TrimPiece::r), field("rx", &construe::sketch::TrimPiece::rx), field("ry", &construe::sketch::TrimPiece::ry), field("angle", &construe::sketch::TrimPiece::angle), field("curve", &construe::sketch::TrimPiece::curve));
};
template <>
struct Fields<construe::sketch::TrimPlan> {
    static constexpr const char* title = "sketch::TrimPlan";
    static constexpr auto list = std::make_tuple(field("curve", &construe::sketch::TrimPlan::curve), field("action", &construe::sketch::TrimPlan::action), field("removed", &construe::sketch::TrimPlan::removed), field("lo", &construe::sketch::TrimPlan::lo), field("hi", &construe::sketch::TrimPlan::hi));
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
using namespace construe::api_sketch;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "sketch";
    t.commands.push_back({"sketch.setSketchGridStep", false, {param<double>("stepMm", true)}, resultSchema<::construe::Status>(),
                          "`setSketchGridStep(stepMm)` — Sketch grid step of the document, stepMm > 0 (else API_INVALID_ARGUMENT \"stepMm\").",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).setSketchGridStep(arg<double>(p, "stepMm"))); }, false});
    t.commands.push_back({"sketch.placeFacePoint", false, {param<std::optional<std::string>>("sketch", false), param<std::string>("faceRef", true), param<std::array<double, 3>>("at", true)}, resultSchema<Result<std::string>>(),
                          "`placeFacePoint(sketch?, faceRef, at)` — A point where a hole will be: sketch empty — a new sketch on the planar face faceRef with a standalone point at the world point at («New sketch»); otherwise a standalone point added to that sketch at the projection of at onto its plane («Add to sketch»). Result — the sketch ID. Errors: API_NOT_FOUND (sketch), API_INVALID_ARGUMENT \"face\" (not one planar face), API_STATE_UNAVAILABLE.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).placeFacePoint((p.contains("sketch") ? arg<std::optional<std::string>>(p, "sketch") : []() -> std::optional<std::string> { return std::nullopt; }()), arg<std::string>(p, "faceRef"), arg<std::array<double, 3>>(p, "at"))); }, false});
    t.commands.push_back({"sketch.createSketch", false, {param<::construe::Json>("plane", true), param<std::vector<::construe::Json>>("aux", false)}, resultSchema<Result<std::string>>(),
                          "`createSketch(plane, aux?) -> FeatureId` — `plane` = `{\"datum\": \"plane:front\" | \"plane:top\" | \"plane:right\"}`, (1б) `{\"face\": \"<стабильное имя грани>\"}` (синтаксис — `naming.parse`; разрешение — при регенерации), `{\"feature\": \"<ID фичи plane>\"}` или `{\"sheetFlat\": true}` — развёртка листовой детали (regen.md §4.1 п. 1); `aux` — принадлежащие фичи (api_features.md §4.4: плоскость, построенная по выбору, `plane` = `{\"aux\": 0}`) → в одной группе `addFeature({type: sketch, plane, entities: [], constraints: []}, aux)` и `enterSketch`; один снимок с ключом `undo.createSketch`; ошибка — контекст прежний Ошибки: `API_DRAG_ACTIVE`, `API_NOT_PART`, ошибки `addFeature` (`API_INVALID_DEFINITION`, `API_NOT_FOUND`, `API_ORDER_VIOLATION`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).createSketch(arg<::construe::Json>(p, "plane"), (p.contains("aux") ? arg<std::vector<::construe::Json>>(p, "aux") : []() -> std::vector<::construe::Json> { return {}; }()))); }, false});
    t.commands.push_back({"sketch.enterSketch", false, {param<std::string>("featureId", true)}, resultSchema<::construe::Status>(),
                          "`enterSketch(featureId)` — Фича существует, тип `sketch` → контекст = эскиз (открытый ранее закрывается); снимка не создаёт; rollback не меняется; для показа клиенту доступно `after(предыдущая фича)` Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).enterSketch(arg<std::string>(p, "featureId"))); }, false});
    t.commands.push_back({"sketch.exitSketch", false, {}, resultSchema<::construe::Status>(),
                          "`exitSketch()` — Контекст открыт → контекст пуст; снимка не создаёт Ошибки: `API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_sketch::Sketch(s).exitSketch()); }, false});
    t.commands.push_back({"sketch.sketchCancel", false, {}, resultSchema<::construe::Status>(),
                          "`sketchCancel()` — Контекст открыт → фича эскиза возвращается к виду на момент открытия контекста (`createSketch` или `enterSketch` этого эскиза — сессия хранит копию фичи; поле `data` — сущности, ограничения, группы, `weakAnchors` — заменяется сохранённым, проверка документа — как у `sketchUpdate`), один снимок `undo.sketchCancel`, если фича отличается (сравнение JSON фичи; иначе снимка нет); затем `exitSketch()`. Изменения вне эскиза (другие фичи, переменные) не откатываются. Контекст сменился на другой эскиз через undo/redo (копия — не этого эскиза) — только `exitSketch()` Ошибки: `API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchCancel()); }, false});
    t.commands.push_back({"sketch.sketchChanged", true, {}, resultSchema<bool>(),
                          "`sketchChanged()` — Только чтение: открытый эскиз отличается от вида на момент открытия контекста (то же сравнение JSON фичи, что у `sketchCancel`); нет контекста или копия — не этого эскиза — `false`",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchChanged()); }, false});
    t.commands.push_back({"sketch.sketchAdd", false, {param<::construe::Json>("items", true)}, resultSchema<Result<std::map<std::string, std::string>>>(),
                          "`sketchAdd(items)` — Adds items (entities with temporary IDs t<N>, constraints, dimensions) to the open sketch and solves it. Result — temporary ID → permanent ID. Errors: API_INVALID_DEFINITION, API_NOT_FOUND, EXPR_RESERVED_NAME, API_NAME_TAKEN.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchAdd(arg<::construe::Json>(p, "items"))); }, false});
    t.commands.push_back({"sketch.sketchUpdate", false, {param<::construe::Json>("changes", true)}, resultSchema<::construe::Status>(),
                          "`sketchUpdate(changes: list<SketchChange>)` — Размер, ставший справочным (`driving: false`), в той же ревизии возвращает авто-ограничения, снятые при его постановке (поле `yielded`, правило `sketchDelete` ниже). У геометрического ограничения допустимо поле `auto` (только `false` — «усилить» авто-ограничение: поле удаляется); элементы `sketchAdd` могут нести `auto: true`. У `distance` к кривой допустимо поле `arc` (`\"near\"`/`\"far\"`; у формы «кривая, кривая» ещё `\"inside\"`/`\"insideFar\"` — стенка вложенных кривых, sketch.md §2.2; у других форм — `API_INVALID_ITEMS`); в `sketchAdd` при его отсутствии у формы с кривой записывается `\"near\"`, у других форм оно — `API_INVALID_ITEMS`. `sketchUpdate` меняет `arc` только внутри своей пары — `near` ↔ `far` или `inside` ↔ `insideFar` (ветвь при этом сохраняется); переход между парами — `API_INVALID_ITEMS` (у пар разные ветви: размер ставится заново). Ветвь нового размера — управляющего или справочного (у справочного — его хранимое выражение, которо" "е станет значением при переключении) — `sketchAdd` выводит со значением его выражения, если оно вычисляется (`sketch.inferBranch` с `value`), иначе — по геометрии.",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchUpdate(arg<::construe::Json>(p, "changes"))); }, false});
    t.commands.push_back({"sketch.sketchDelete", false, {param<std::vector<std::string>>("ids", true)}, resultSchema<::construe::Status>(),
                          "`sketchDelete(ids: list<Id>)` — Удаляет сущности (с принадлежащими им точками и всеми ссылающимися ограничениями — sketch.md §2.1) и ограничения; одна ревизия; эскиз решён. Удаление размера не удаляет взаимосвязей (возврат снятых, одно правило для всех команд эскиза: `sketchDelete`, `sketchTrim`, `sketchFillet`/`sketchChamfer`, `sketchUpdate`): у каждого ограничения с непустым `yielded` (по порядку в `constraints` до команды), которое команда удалила (в том числе каскадом — со ссылающейся сущностью) или которое из управляющего размера стало справочным (`driving: false`; у него поле `yielded` очищается — возвращённое не возвращается повторно), записи `yielded` по порядку возвращаются в конец `constraints` с `auto: true` и тем же ID, если: ограничения с таким ID нет; все `refs` — `origin` или существующие сущности; нет ограничения того же типа с тем же набором ссылок (порядок не важен); после добавления (решение `sketch.solve` с геометрией проекций и значениями размеров документа) оно не" " входит в `redundant` и ни в одну группу `conflicts`, а статус не стал `notConverged`/`error`, если до него таким не был. Иначе запись пропускается. Возврат — в той же ревизии. Поле `yielded` в элементах `sketchAdd` игнорируется (пишет только `sketchYieldAuto`). Точку, принадлежащую кривой, и `origin` удалить нельзя. Ссылки других фич на удалённые сущности (`revolve.axis.sketchLine`) остаются — это не ошибка документа (doc.md §5); при регенерации фича получает `REGEN_INPUT_ERROR` (regen.md §4.3).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchDelete(arg<std::vector<std::string>>(p, "ids"))); }, false});
    t.commands.push_back({"sketch.sketchPointMotions", true, {param<std::string>("pointId", true)}, resultSchema<Result<std::vector<::construe::Point2>>>(),
                          "`sketchPointMotions(pointId)` — Запрос, ничего не меняет: направления движения точки открытого эскиза — `sketch.pointMotions` (sketch.md §4.2а) по данным, проекциям и значениям размеров как в `sketchDragUpdate`, в состоянии перетаскивания (если идёт) или последнем `SketchResult.state`; 0–2 единичных вектора; `origin`, проекция, не точка — пусто Ошибки: `API_NOT_FOUND`, `API_NO_SKETCH_CONTEXT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchPointMotions(arg<std::string>(p, "pointId"))); }, false});
    t.commands.push_back({"sketch.sketchDragBegin", false, {param<std::string>("entityId", true), param<::construe::Point2>("grabPoint", true)}, resultSchema<::construe::Status>(),
                          "`sketchDragBegin(entityId, grabPoint)` — Сущность открытого эскиза (или `origin`), перетаскивания нет → начато: `sketch.dragBegin` по данным и последнему `SketchResult.state` открытого эскиза строит `DragPlan` (цели Solver — sketch.md §4.2); сеанс хранит план до конца перетаскивания; ревизия не создаётся Ошибки: `API_NOT_FOUND`, `API_DRAG_ACTIVE`, `API_NO_SKETCH_CONTEXT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchDragBegin(arg<std::string>(p, "entityId"), arg<::construe::Point2>(p, "grabPoint"))); }, false});
    t.commands.push_back({"sketch.sketchDragUpdate", false, {param<::construe::Point2>("targetPoint", true)}, resultSchema<Result<::construe::api::SketchState>>(),
                          "`sketchDragUpdate(targetPoint) -> SketchState` — Перетаскивание идёт → синхронный шаг `sketch.drag(…, plan, cursor = targetPoint)` от `state` предыдущего шага (sketch.md §4); документ не меняется, ревизии и регенерации нет Ошибки: `API_NO_DRAG`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchDragUpdate(arg<::construe::Point2>(p, "targetPoint"))); }, false});
    t.commands.push_back({"sketch.sketchDragEnd", false, {param<bool>("commit", true)}, resultSchema<::construe::Status>(),
                          "`sketchDragEnd(commit: bool)` — Перетаскивание идёт → `commit`: итоговые координаты (`sketch.applySolution`) записываются одной ревизией (`undo.sketchDragEnd`), затем регенерация; иначе документ не меняется Ошибки: `API_NO_DRAG`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchDragEnd(arg<bool>(p, "commit"))); }, false});
    t.commands.push_back({"sketch.sketchVariables", true, {param<std::string>("featureId", true)}, resultSchema<::construe::expr::VariableTable>(),
                          "",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchVariables(arg<std::string>(p, "featureId"))); }, false});
    t.commands.push_back({"sketch.sketchState", true, {param<std::string>("featureId", true)}, resultSchema<Result<::construe::api::SketchState>>(),
                          "`sketchState(featureId)` — `SketchState` (ниже) Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchState(arg<std::string>(p, "featureId"))); }, false});
    t.commands.push_back({"sketch.sketchAddPreview", true, {param<::construe::Json>("items", true)}, resultSchema<Result<::construe::api::SketchState>>(),
                          "`sketchAddPreview(items) -> SketchState` — Что дал бы `sketchAdd(items)`: те же пункты и проверки, что у `sketchAdd`, решение эскиза с ними (`frame`, `result`, `projections` открытого эскиза, без слабых размеров) тем же расчётом, что у `sketchAdd` и следующего `sketchState`: координаты — решение с удержанием слабыми размерами, как их записывает команда (sketch.md §4.4 п. 3), затем решение с ними, как у открытого эскиза (api_features.md §4.4 п. 5а); положение кривых в ответе — то, в которое их поставит `sketchAdd`; документ, ревизия и стек отмены не меняются. Сущности пакета в решении — под теми ID, которые выдал бы `sketchAdd` (по счётчику сущностей документа в порядке пунктов): по ним клиент находит решённое положение новых кривых (предпросмотр щелчка, app_sketch.md §6.3). Ошибки — как у `sketchAdd` (`API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`, ошибки пунктов).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchAddPreview(arg<::construe::Json>(p, "items"))); }, false});
    t.commands.push_back({"sketch.projectionPreview", true, {param<std::string>("sketchId", true), param<std::vector<std::string>>("sources", true)}, resultSchema<Result<std::vector<std::optional<::construe::sketch::Projection>>>>(),
                          "`projectionPreview(sketchId, sources: list<string>)` — `list<Projection | null>` — геометрия проекции каждого источника (`source` сущности `projected`: ребро или вершина тела, ось эскиза) в плоскость эскиза по sketch.md §2.5, в состоянии «до эскиза» — как у временной сущности `projected`; документ не меняется; `null` — источник не проецируется (не найден, не даёт кривую эскиза). Для предпросмотра размера до ещё не спроецированного ребра (app_sketch.md §6.9) Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`, `API_STATE_UNAVAILABLE` (состояние «до эскиза» не вычислено)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).projectionPreview(arg<std::string>(p, "sketchId"), arg<std::vector<std::string>>(p, "sources"))); }, false});
    t.commands.push_back({"sketch.sketchEdgeContour", true, {param<std::string>("sketchId", true), param<std::string>("edge", true)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`sketchEdgeContour(sketchId, edge)` — `list<string>` — имена рёбер замкнутого контура, в который входит ребро `edge` на виде с плоскости эскиза (`edgeContour`, sketch.md §2.6.5: проекции рёбер состояния «до эскиза», совпадающие — одной кривой, обход грани плоского графа влево и вправо, больший по площади), в порядке обхода от `edge`; пусто — ребро не входит в замкнутый контур или не проецируется в кривую. Документ не меняется. Для «Смещения» по щелчку по ребру тела (app_sketch.md §6.3) Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchEdgeContour(arg<std::string>(p, "sketchId"), arg<std::string>(p, "edge"))); }, false});
    t.commands.push_back({"sketch.sketchFaceEdges", true, {param<std::string>("sketchId", true), param<std::string>("face", true)}, resultSchema<Result<std::vector<std::string>>>(),
                          "`sketchFaceEdges(sketchId, face)` — `list<string>` — полные имена рёбер таблицы имён состояния «до эскиза», смежных с гранью `face` (у ребра одна из двух граней — она), в порядке таблицы, без повторов. Документ не меняется. Для «Проекции» плоской грани целиком (app_sketch.md §6.11а): клиент проецирует каждое ребро отдельной проекцией (sketch.md §2.5) Ошибки: `API_NOT_FOUND` (эскиз; имя грани не разрешается в одну грань), `API_NOT_SKETCH`, `API_STATE_UNAVAILABLE`, `API_INVALID_ARGUMENT` (`name: \"face\"` — грань не плоская)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchFaceEdges(arg<std::string>(p, "sketchId"), arg<std::string>(p, "face"))); }, false});
    t.commands.push_back({"sketch.sketchBodyTargets", true, {param<std::string>("sketchId", true)}, resultSchema<Result<std::shared_ptr<const std::vector<::construe::regen::BodyTarget>>>>(),
                          "`sketchBodyTargets(sketchId)` — `list<{source, geometry: Point2 | Line2 | Arc2 | Circle2, revolution: bool}>` — неявные цели привязки тел состояния «до эскиза» (`bodyTargets`, sketch.md §2.5): проекции рёбер и вершин вне плоскости эскиза (по возрастанию глубины; `revolution = false`), затем силуэты и экстремумы тел вращения (`revolution = true` — клиенту не нужно разбирать `source`); состояние ещё не вычислено — пусто; кэш на сессию по паре (состояние, плоскость эскиза) Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchBodyTargets(arg<std::string>(p, "sketchId"))); }, false});
    t.commands.push_back({"sketch.regionMesh", true, {param<std::string>("sketchFeatureId", true), param<std::string>("regionId", true), param<double>("chordTol", true)}, resultSchema<Result<::construe::api::RegionMesh>>(),
                          "`regionMesh(sketchFeatureId, regionId, chordTol)` — `RegionMesh` (§5.3); `regionId` — ID области из `sketchState` (`profiles.regions[].regionId`, вида `r:<сегменты внешнего контура>`, sketch.md §3.2); неизвестная область — `API_NOT_FOUND` с `id`, `kind: \"region\"`, `ids` — ID областей эскиза (первые 20 в порядке областей) и `total` — их число Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`, `API_STATE_UNAVAILABLE`, `API_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).regionMesh(arg<std::string>(p, "sketchFeatureId"), arg<std::string>(p, "regionId"), arg<double>(p, "chordTol"))); }, false});
    t.commands.push_back({"sketch.sketchTrimPreview", true, {param<std::string>("curve", true), param<::construe::Point2>("pick", true)}, resultSchema<Result<::construe::sketch::TrimPlan>>(),
                          "`sketchTrimPreview(curve, pick)` — `TrimPlan` (sketch.md `trimPlan`) по тем же данным открытого эскиза, что `sketchTrim` (с текущей геометрией проекций): что удалит клик; кривая — отрезок, окружность, дуга, эллипс или сплайн Ошибки: `API_NO_SKETCH_CONTEXT`, `API_NOT_FOUND`, `API_INVALID_ITEMS` (не кривая)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).sketchTrimPreview(arg<std::string>(p, "curve"), arg<::construe::Point2>(p, "pick"))); }, false});
    t.commands.push_back({"sketch.vectorFileInfo", true, {param<std::string>("path", true)}, resultSchema<Result<::construe::api_sketch::VectorFileInfo>>(),
                          "`vectorFileInfo(path) -> VectorFileInfo` — Запрос: файл по `path` (расширение `.dxf`, `.svg`, `.svgz`) → слои `layers` `{name, visible, curves}` в порядке файла (затем слои кривых, которых нет в таблице файла, — видимые, кривые вне слоёв — слой с пустым именем), `unitMm` и `unitsFromFile`, рамка `box` `[x0, y0, x1, y1]` всех кривых в единицах файла, число кривых `curves`, пропущенное при чтении `skipped` Ошибки: `IO_READ`, `IO_FORMAT`, `IO_DWG`, `IO_DXF_BINARY`, `IO_DXF_PARSE`, `IO_SVG_PARSE`, `IO_SVG_LIMIT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).vectorFileInfo(arg<std::string>(p, "path"))); }, false});
    t.commands.push_back({"sketch.vectorImportPreview", true, {param<std::string>("path", true), param<::construe::api_sketch::VectorImportOptions>("options", true)}, resultSchema<Result<std::vector<std::vector<::construe::Point2>>>>(),
                          "`vectorImportPreview(path, options) -> list<list<Point2>>` — Запрос: кривые, которые добавил бы `importVectorFile` с `options`, — ломаными в координатах эскиза (отрезок — концы; дуга, окружность, эллипс — `IMPORT_BOX_SAMPLES + 1` точек; сплайн — столько же точек по параметру; точка и текст — одна точка) Ошибки: Как у `vectorFileInfo`; `API_INVALID_ARGUMENT`, `API_IMPORT_RANGE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).vectorImportPreview(arg<std::string>(p, "path"), arg<::construe::api_sketch::VectorImportOptions>(p, "options"))); }, false});
    t.commands.push_back({"sketch.importVectorFile", false, {param<std::string>("path", true), param<::construe::api_sketch::VectorImportOptions>("options", true), param<std::optional<::construe::Json>>("plane", false)}, resultSchema<Result<::construe::api_sketch::VectorImportResult>>(),
                          "`importVectorFile(path, options, plane?) -> VectorImportResult` — Активный элемент — деталь (`kind` `part`; сборка, чертёж, тело — `API_NOT_PART`); открыт эскиз — кривые в него; иначе — новый эскиз на `plane` (как `createSketch`, он становится открытым); нет открытого и нет `plane` — `API_NO_SKETCH_CONTEXT` → кривые выбранных слоёв размещены и склеены (ниже) и добавлены одним `sketchAdd`, всё — одним шагом отмены `undo.importVectors` (вместе с новым эскизом); ответ — эскиз `sketch`, ID новых кривых и текстов `entities` (по возрастанию), `duplicates`, `coincident`, `tangent`, `skipped` — пропущенное файлом и импортом; повтор импорта — новые сущности, прежние не меняются Ошибки: Как у `vectorImportPreview`; `API_NOT_PART`, `API_NO_SKETCH_CONTEXT`, `API_DRAG_ACTIVE`, ошибки `createSketch` и `sketchAdd`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).importVectorFile(arg<std::string>(p, "path"), arg<::construe::api_sketch::VectorImportOptions>(p, "options"), (p.contains("plane") ? arg<std::optional<::construe::Json>>(p, "plane") : []() -> std::optional<::construe::Json> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"sketch.exportSketchVectors", true, {param<std::string>("sketchId", true), param<std::string>("path", true)}, resultSchema<::construe::Status>(),
                          "`exportSketchVectors(sketchId, path)` — Эскиз `sketchId` активного элемента → его кривые без вспомогательных (отрезки, окружности, дуги, эллипсы, дуги эллипса, Безье, сплайны, тексты; без точек и проекций) в координатах эскиза по сохранённым координатам точек записаны в файл DXF или SVG по расширению (io_sheet.md §2ж); документ не меняется Ошибки: `API_NOT_FOUND`, `API_NOT_SKETCH`, `IO_FORMAT`, `IO_WRITE`, `IO_PATH_TOO_LONG`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_sketch::Sketch(s).exportSketchVectors(arg<std::string>(p, "sketchId"), arg<std::string>(p, "path"))); }, false});
    t.excluded.push_back({"sketch.applyDimensionNames", "in-process"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerThemePart(spec(), "api_sketch"); }
    ~Registration() { api_catalog::unregisterThemePart("sketch", "api_sketch"); }
} registration;

}
