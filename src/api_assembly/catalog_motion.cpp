// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_assembly/motion.h"

namespace construe::api::catalog {

template <>
struct EnumNames<construe::api_assembly::DynamicsGlyph::Kind> {
    static constexpr const char* title = "api_assembly::DynamicsGlyph::Kind";
    static constexpr std::array<std::pair<construe::api_assembly::DynamicsGlyph::Kind, const char*>, 3> list{{{construe::api_assembly::DynamicsGlyph::Kind::Spring, "Spring"}, {construe::api_assembly::DynamicsGlyph::Kind::Torsion, "Torsion"}, {construe::api_assembly::DynamicsGlyph::Kind::Load, "Load"}}};
};
template <>
struct EnumNames<construe::dynamics::Motion::Stop> {
    static constexpr const char* title = "dynamics::Motion::Stop";
    static constexpr std::array<std::pair<construe::dynamics::Motion::Stop, const char*>, 6> list{{{construe::dynamics::Motion::Stop::End, "End"}, {construe::dynamics::Motion::Stop::Limit, "Limit"}, {construe::dynamics::Motion::Stop::Condition, "Condition"}, {construe::dynamics::Motion::Stop::Jam, "Jam"}, {construe::dynamics::Motion::Stop::MinStep, "MinStep"}, {construe::dynamics::Motion::Stop::Cancelled, "Cancelled"}}};
};
template <>
struct EnumNames<construe::regen::MotionEvent::Kind> {
    static constexpr const char* title = "regen::MotionEvent::Kind";
    static constexpr std::array<std::pair<construe::regen::MotionEvent::Kind, const char*>, 3> list{{{construe::regen::MotionEvent::Kind::Limit, "Limit"}, {construe::regen::MotionEvent::Kind::Jam, "Jam"}, {construe::regen::MotionEvent::Kind::Collision, "Collision"}}};
};
template <>
struct Fields<construe::api_assembly::DynamicsGlyph> {
    static constexpr const char* title = "api_assembly::DynamicsGlyph";
    static constexpr auto list = std::make_tuple(field("kind", &construe::api_assembly::DynamicsGlyph::kind), field("bodyA", &construe::api_assembly::DynamicsGlyph::bodyA), field("bodyB", &construe::api_assembly::DynamicsGlyph::bodyB), field("a", &construe::api_assembly::DynamicsGlyph::a), field("b", &construe::api_assembly::DynamicsGlyph::b), field("dir", &construe::api_assembly::DynamicsGlyph::dir), field("bodyFixed", &construe::api_assembly::DynamicsGlyph::bodyFixed));
};
template <>
struct Fields<construe::api_assembly::DynamicsMass> {
    static constexpr const char* title = "api_assembly::DynamicsMass";
    static constexpr auto list = std::make_tuple(field("instance", &construe::api_assembly::DynamicsMass::instance), field("name", &construe::api_assembly::DynamicsMass::name), field("material", &construe::api_assembly::DynamicsMass::material), field("mass", &construe::api_assembly::DynamicsMass::mass), field("com", &construe::api_assembly::DynamicsMass::com), field("moments", &construe::api_assembly::DynamicsMass::moments), field("manual", &construe::api_assembly::DynamicsMass::manual));
};
template <>
struct Fields<construe::api_assembly::DynamicsResult> {
    static constexpr const char* title = "api_assembly::DynamicsResult";
    static constexpr auto list = std::make_tuple(field("motion", &construe::api_assembly::DynamicsResult::motion), field("bodies", &construe::api_assembly::DynamicsResult::bodies), field("drives", &construe::api_assembly::DynamicsResult::drives), field("springs", &construe::api_assembly::DynamicsResult::springs), field("error", &construe::api_assembly::DynamicsResult::error), field("glyphs", &construe::api_assembly::DynamicsResult::glyphs), field("matePoints", &construe::api_assembly::DynamicsResult::matePoints));
};
template <>
struct Fields<construe::dynamics::BodyFrame> {
    static constexpr const char* title = "dynamics::BodyFrame";
    static constexpr auto list = std::make_tuple(field("pose", &construe::dynamics::BodyFrame::pose), field("comVelocity", &construe::dynamics::BodyFrame::comVelocity), field("comAcceleration", &construe::dynamics::BodyFrame::comAcceleration), field("angularVelocity", &construe::dynamics::BodyFrame::angularVelocity), field("angularAcceleration", &construe::dynamics::BodyFrame::angularAcceleration));
};
template <>
struct Fields<construe::dynamics::CoordinateFrame> {
    static constexpr const char* title = "dynamics::CoordinateFrame";
    static constexpr auto list = std::make_tuple(field("mate", &construe::dynamics::CoordinateFrame::mate), field("name", &construe::dynamics::CoordinateFrame::name), field("turn", &construe::dynamics::CoordinateFrame::turn), field("q", &construe::dynamics::CoordinateFrame::q), field("v", &construe::dynamics::CoordinateFrame::v), field("a", &construe::dynamics::CoordinateFrame::a));
};
template <>
struct Fields<construe::dynamics::Energy> {
    static constexpr const char* title = "dynamics::Energy";
    static constexpr auto list = std::make_tuple(field("kinetic", &construe::dynamics::Energy::kinetic), field("gravity", &construe::dynamics::Energy::gravity), field("springs", &construe::dynamics::Energy::springs), field("work", &construe::dynamics::Energy::work), field("dissipated", &construe::dynamics::Energy::dissipated));
};
template <>
struct Fields<construe::dynamics::Frame> {
    static constexpr const char* title = "dynamics::Frame";
    static constexpr auto list = std::make_tuple(field("t", &construe::dynamics::Frame::t), field("bodies", &construe::dynamics::Frame::bodies), field("coordinates", &construe::dynamics::Frame::coordinates), field("reactions", &construe::dynamics::Frame::reactions), field("drives", &construe::dynamics::Frame::drives), field("springs", &construe::dynamics::Frame::springs), field("energy", &construe::dynamics::Frame::energy));
};
template <>
struct Fields<construe::dynamics::Motion> {
    static constexpr const char* title = "dynamics::Motion";
    static constexpr auto list = std::make_tuple(field("frames", &construe::dynamics::Motion::frames), field("stop", &construe::dynamics::Motion::stop), field("stopTime", &construe::dynamics::Motion::stopTime), field("stopMate", &construe::dynamics::Motion::stopMate), field("stopCoordinate", &construe::dynamics::Motion::stopCoordinate), field("energyResidual", &construe::dynamics::Motion::energyResidual), field("steps", &construe::dynamics::Motion::steps), field("rejected", &construe::dynamics::Motion::rejected), field("warnings", &construe::dynamics::Motion::warnings));
};
template <>
struct Fields<construe::dynamics::Pose> {
    static constexpr const char* title = "dynamics::Pose";
    static constexpr auto list = std::make_tuple(field("R", &construe::dynamics::Pose::R), field("t", &construe::dynamics::Pose::t));
};
template <>
struct Fields<construe::dynamics::ReactionFrame> {
    static constexpr const char* title = "dynamics::ReactionFrame";
    static constexpr auto list = std::make_tuple(field("mate", &construe::dynamics::ReactionFrame::mate), field("onBody", &construe::dynamics::ReactionFrame::onBody));
};
template <>
struct Fields<construe::regen::CollisionPair> {
    static constexpr const char* title = "regen::CollisionPair";
    static constexpr auto list = std::make_tuple(field("pair", &construe::regen::CollisionPair::pair), field("point", &construe::regen::CollisionPair::point), field("boxMin", &construe::regen::CollisionPair::boxMin), field("boxMax", &construe::regen::CollisionPair::boxMax));
};
template <>
struct Fields<construe::regen::DrivePreview> {
    static constexpr const char* title = "regen::DrivePreview";
    static constexpr auto list = std::make_tuple(field("solved", &construe::regen::DrivePreview::solved), field("atLimit", &construe::regen::DrivePreview::atLimit), field("value", &construe::regen::DrivePreview::value), field("collisions", &construe::regen::DrivePreview::collisions), field("placements", &construe::regen::DrivePreview::placements));
};
template <>
struct Fields<construe::regen::ExtremeResult> {
    static constexpr const char* title = "regen::ExtremeResult";
    static constexpr auto list = std::make_tuple(field("rows", &construe::regen::ExtremeResult::rows), field("combined", &construe::regen::ExtremeResult::combined));
};
template <>
struct Fields<construe::regen::ExtremeRow> {
    static constexpr const char* title = "regen::ExtremeRow";
    static constexpr auto list = std::make_tuple(field("coordinates", &construe::regen::ExtremeRow::coordinates), field("solved", &construe::regen::ExtremeRow::solved), field("pairs", &construe::regen::ExtremeRow::pairs), field("volumes", &construe::regen::ExtremeRow::volumes));
};
template <>
struct Fields<construe::regen::Motion3> {
    static constexpr const char* title = "regen::Motion3";
    static constexpr auto list = std::make_tuple(field("R", &construe::regen::Motion3::R), field("t", &construe::regen::Motion3::t));
};
template <>
struct Fields<construe::regen::MotionEvent> {
    static constexpr const char* title = "regen::MotionEvent";
    static constexpr auto list = std::make_tuple(field("kind", &construe::regen::MotionEvent::kind), field("t", &construe::regen::MotionEvent::t), field("mate", &construe::regen::MotionEvent::mate), field("coordinate", &construe::regen::MotionEvent::coordinate), field("value", &construe::regen::MotionEvent::value), field("mates", &construe::regen::MotionEvent::mates), field("collision", &construe::regen::MotionEvent::collision), field("drives", &construe::regen::MotionEvent::drives));
};
template <>
struct Fields<construe::regen::MotionFrame> {
    static constexpr const char* title = "regen::MotionFrame";
    static constexpr auto list = std::make_tuple(field("t", &construe::regen::MotionFrame::t), field("placements", &construe::regen::MotionFrame::placements), field("drives", &construe::regen::MotionFrame::drives));
};
template <>
struct Fields<construe::regen::MotionResult> {
    static constexpr const char* title = "regen::MotionResult";
    static constexpr auto list = std::make_tuple(field("frames", &construe::regen::MotionResult::frames), field("events", &construe::regen::MotionResult::events), field("driveErrors", &construe::regen::MotionResult::driveErrors), field("stopped", &construe::regen::MotionResult::stopped), field("cancelled", &construe::regen::MotionResult::cancelled));
};
template <>
struct Fields<construe::regen::TracePoint> {
    static constexpr const char* title = "regen::TracePoint";
    static constexpr auto list = std::make_tuple(field("t", &construe::regen::TracePoint::t), field("p", &construe::regen::TracePoint::p));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_assembly;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "motion";
    t.commands.push_back({"motion.addMotion", false, {param<::construe::Json>("def", true), param<std::optional<std::string>>("name", false)}, resultSchema<Result<std::string>>(),
                          "`addMotion(def, name?) -> ID` — Новое исследование: поля записи `motionStudy` без `id`, `name`; ID — `ms<N>` из счётчика `motion`; имя — данное или «Движение» + N (`motionStudy`, первое свободное); шаг `undo.addMotion` Ошибки: `API_INVALID_DEFINITION`, `API_INVALID_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).addMotion(arg<::construe::Json>(p, "def"), (p.contains("name") ? arg<std::optional<std::string>>(p, "name") : []() -> std::optional<std::string> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"motion.updateMotion", false, {param<std::string>("id", true), param<::construe::Json>("def", true)}, resultSchema<::construe::Status>(),
                          "`updateMotion(id, def)` — Поля `def` заменяют поля записи, `null` — снимает; шаг `undo.updateMotion` Ошибки: `API_NOT_FOUND`, `API_INVALID_DEFINITION`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).updateMotion(arg<std::string>(p, "id"), arg<::construe::Json>(p, "def"))); }, false});
    t.commands.push_back({"motion.renameMotion", false, {param<std::string>("id", true), param<std::string>("name", true)}, resultSchema<::construe::Status>(),
                          "`renameMotion(id, name)` — Имя (обрезанное); шаг `undo.renameMotion` Ошибки: `API_NOT_FOUND`, `API_INVALID_NAME`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).renameMotion(arg<std::string>(p, "id"), arg<std::string>(p, "name"))); }, false});
    t.commands.push_back({"motion.deleteMotion", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`deleteMotion(id)` — Удаляет запись и её кадры; шаг `undo.deleteMotion` Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).deleteMotion(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"motion.solveMotion", false, {param<std::string>("id", true), param<bool>("continueAfterCollision", false)}, resultSchema<Result<std::shared_ptr<const ::construe::regen::MotionResult>>>(),
                          "`solveMotion(id, continueAfterCollision?) -> MotionResult` — Решает исследование от опубликованной сборки (ждёт регенерацию, не дольше `SOL_SYNC_WAIT_MS`): `regen.solveMotion`; `continueAfterCollision` — расчёт идёт через все столкновения хода («Продолжить», итог — их список), нет — останавливается на первом; вызов из C++ передаёт ещё функции хода `0…1` и отмены — они вызываются в этом же потоке; кадры запоминаются для текущей ревизии; документ не меняется Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`, `API_CANCELLED`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).solveMotion(arg<std::string>(p, "id"), (p.contains("continueAfterCollision") ? arg<bool>(p, "continueAfterCollision") : []() -> bool { return false; }()))); }, false});
    t.commands.push_back({"motion.motionFrames", true, {param<std::string>("id", true)}, resultSchema<std::shared_ptr<const ::construe::regen::MotionResult>>(),
                          "`motionFrames(id) -> MotionResult?` — Запомненные кадры исследования при текущей ревизии; нет — пусто",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).motionFrames(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"motion.applyMotionFrame", false, {param<std::string>("id", true), param<int>("k", true)}, resultSchema<::construe::Status>(),
                          "`applyMotionFrame(id, k)` — «Перейти к кадру и оставить»: положения экземпляров верхнего уровня (не закреплённых) кадра `k` — `moveInstances` одним шагом Ошибки: `API_NOT_FOUND` (исследование, кадр), `API_STATE_UNAVAILABLE` (нет кадров)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).applyMotionFrame(arg<std::string>(p, "id"), arg<int>(p, "k"))); }, false});
    t.commands.push_back({"motion.previewDrive", true, {param<std::string>("mate", true), param<std::string>("coordinate", true), param<double>("value", true), param<std::string>("study", false)}, resultSchema<Result<::construe::regen::DrivePreview>>(),
                          "`previewDrive(mate, coordinate, value, study?) -> DrivePreview` — «Покачать»: копия опубликованной сборки с координатой, удержанной на `value` (мм, рад; в пределах — упор), столкновения — по настройкам исследования `study` (пусто — все тела); документ не меняется Ошибки: `API_NOT_FOUND` (сопряжение), `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).previewDrive(arg<std::string>(p, "mate"), arg<std::string>(p, "coordinate"), arg<double>(p, "value"), (p.contains("study") ? arg<std::string>(p, "study") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"motion.checkExtremePositions", true, {param<std::string>("study", false)}, resultSchema<Result<::construe::regen::ExtremeResult>>(),
                          "`checkExtremePositions(study?) -> ExtremeResult` — Крайние положения координат с обоими пределами и столкновения в них (`regen.checkExtremePositions`) Ошибки: `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).checkExtremePositions((p.contains("study") ? arg<std::string>(p, "study") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"motion.motionTrace", true, {param<std::string>("id", true), param<std::string>("point", true), param<std::string>("relative", false)}, resultSchema<Result<std::vector<::construe::regen::TracePoint>>>(),
                          "`motionTrace(id, point, relative?) -> [TracePoint]` — Траектория точки `point` по запомненным кадрам, в системе экземпляра `relative` (пусто — сборки) Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).motionTrace(arg<std::string>(p, "id"), arg<std::string>(p, "point"), (p.contains("relative") ? arg<std::string>(p, "relative") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"motion.traceToSketch", false, {param<std::string>("id", true), param<std::string>("point", true), param<std::string>("relative", false)}, resultSchema<Result<std::string>>(),
                          "`traceToSketch(id, point, relative?) -> FeatureId` — «Кривая по траектории»: новый эскиз сборки — сплайн по точкам траектории (полюсы — точки; на плоскости — `bspline` степени `min(3, n − 1)`, зажатый, с равномерными узлами `0…n − степень`): все точки в главной плоскости (`front` — `z = 0`, `top` — `y = 0`, `right` — `x = 0`, допуск `TRACE_PLANE_TOL`) — эскиз на ней, иначе — 3D-эскиз; с исследованием не связан; шаг `undo.traceToSketch` Ошибки: Как `motionTrace`; меньше двух точек — `API_INVALID_DEFINITION`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).traceToSketch(arg<std::string>(p, "id"), arg<std::string>(p, "point"), (p.contains("relative") ? arg<std::string>(p, "relative") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"motion.massTable", true, {param<std::string>("id", true)}, resultSchema<Result<std::vector<::construe::api_assembly::DynamicsMass>>>(),
                          "`massTable(id) -> [DynamicsMass]` — Таблица масс: строка на тело расчёта (экземпляр верхнего уровня; деталь гибкой подсборки — своё тело) — `instance`, `name`, `material`, `mass` (кг), `com` (мм, оси сборки), `moments` (главные моменты инерции относительно центра масс, кг·м², по возрастанию), `manual`; масса и центр — сумма записей экземпляра так же, как у `assemblyMassProperties`; масса из `dynamics.masses` заменяет массу тела (тензор геометрии масштабируется на отношение масс, `moments` записи — главные моменты в осях тела); тело без материала и без ручной массы — `mass = 0`, `material` пусто Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).massTable(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"motion.solveDynamics", false, {param<std::string>("id", true)}, resultSchema<Result<std::shared_ptr<const ::construe::api_assembly::DynamicsResult>>>(),
                          "`solveDynamics(id) -> DynamicsResult` — Расчёт от опубликованной сборки (ждёт регенерацию, не дольше `SOL_SYNC_WAIT_MS`): тела и массы — как `massTable`; длительность и частота кадров — поля `duration`, `fps` исследования; законы приводов исследования — заданное движение своих координат; `dynamics` — тяжесть (`gravity.value` — выражение размерности ускорения, по умолчанию `DYN_GRAVITY` вдоль `−z`; `off` — без тяжести), нагрузки (`point` — сила в точке ссылки `point` по `dir`, `bodyFixed` — направление вместе с телом; иначе — сила или момент по координате `mate`/`coord`), трение, пружины (`linear` — между точками двух ссылок `refs`; `torsion` — по координате; `part` — экземпляр пружины: жёсткость `elastic.calculate` по виткам и материалу детали, свободная длина — высота пружины, если `k`, `free`, `preload` не заданы), начальные скорости `initial`, условия остановки `stops`, `solver.rtol`, `solver.maxStep`; результат — `motion` (кадры, причина остановки, невязка энергии, шаги, предупрежд" "ения), `bodies` (пути тел в порядке кадров), `drives` и `springs` (метки `<сопряжение>#<координата>`, `spring<N>` с 1), `glyphs` (знаки вида: линейная пружина — концы на своих телах, крутильная — точка и ось сопряжения, сосредоточенная нагрузка — точка и направление; точка — в системе своего тела, м, без тела — сборки), `matePoints` (сопряжение → тело, на которое отдаётся реакция, и точка сопряжения в его системе, м); остановка по заклиниванию или по наименьшему шагу — `error` результата `ASM_DYN_JAM` или `ASM_DYN_MIN_STEP` (`t` — время), кадры до неё сохраняются; ход расчёта (0…1) и запрос отмены (вызов C++) опрашиваются из этого потока Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`, `ASM_DYN_NO_MASS` (`ids` — тела без материала и ручной массы), `ASM_DYN_BAD_LOAD` (`index` записи, `detail` — `gravity`, `point`, `spring`, `part`, `drive`, `driveAxis`; ошибка входа расчёта — её `index`, `detail`, `cause` и код `source`), `API_CANCELLED`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).solveDynamics(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"motion.dynamicsResult", true, {param<std::string>("id", true)}, resultSchema<std::shared_ptr<const ::construe::api_assembly::DynamicsResult>>(),
                          "`dynamicsResult(id) -> DynamicsResult?` — Запомненный результат при текущей ревизии; нет — пусто",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).dynamicsResult(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"motion.dynamicsCsv", true, {param<std::string>("id", true), param<std::vector<std::string>>("columns", true)}, resultSchema<Result<std::string>>(),
                          "`dynamicsCsv(id, columns) -> string` — Запомненный результат в CSV: строка заголовка — имена столбцов, строка на кадр; числа — в СИ (м, м/с, м/с², рад/с, Н, Н·м, Вт, Дж), разделитель — запятая, точка — десятичный знак Ошибки: `API_STATE_UNAVAILABLE` (нет результата), `API_INVALID_DEFINITION` (неизвестный столбец)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_assembly::MotionApi(s).dynamicsCsv(arg<std::string>(p, "id"), arg<std::vector<std::string>>(p, "columns"))); }, false});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("motion"); }
} registration;

}
