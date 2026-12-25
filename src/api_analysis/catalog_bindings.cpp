// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_analysis/analysis.h"

namespace construe::api::catalog {

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_analysis;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "analysis";
    t.commands.push_back({"analysis.addStudy", false, {param<std::string>("element", true), param<::construe::Json>("def", true)}, resultSchema<Result<std::string>>(),
                          "`addStudy(element, def) -> StudyId` — `element` — деталь, тело или сборка (пусто — активный элемент); определение §2 → запись в конец `studies`, ID из счётчика `study`; шаг `undo.addStudy` Ошибки: `API_NOT_FOUND`, `API_NOT_PART`, `API_INVALID_DEFINITION`, `STUDY_BAD_VALUE`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).addStudy(arg<std::string>(p, "element"), arg<::construe::Json>(p, "def"))); }, false});
    t.commands.push_back({"analysis.updateStudy", false, {param<std::string>("id", true), param<::construe::Json>("patch", true)}, resultSchema<::construe::Status>(),
                          "`updateStudy(id, patch)` — Поле `patch` заменяет поле записи, `null` — удаляет; `id` не меняется; без изменений — ничего; шаг `undo.editStudy` Ошибки: `API_NOT_FOUND`, `API_INVALID_DEFINITION`, `STUDY_BAD_VALUE`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).updateStudy(arg<std::string>(p, "id"), arg<::construe::Json>(p, "patch"))); }, false});
    t.commands.push_back({"analysis.removeStudy", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`removeStudy(id)` — Запись удалена, её результат и задание — тоже; шаг `undo.deleteStudy` Ошибки: `API_NOT_FOUND`, `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).removeStudy(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.studyContacts", false, {param<std::string>("id", true)}, resultSchema<Result<::construe::Json>>(),
                          "`studyContacts(id) -> Json` — `[{a, b, area, excluded, added}]` — пары §3 п. 7: `a`, `b` — имена граней (у сборки — «<путь>/<имя>»), площадь мм² Ошибки: Ошибки входа §3",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studyContacts(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.meshStudy", false, {param<std::string>("id", true)}, resultSchema<Result<::construe::Json>>(),
                          "`meshStudy(id) -> Json` — Сетка входа сейчас (до неё — оценка числа элементов, §6), без решения: `{nodes, elements, worst, minDihedralDeg, belowShare, parts: [{name, nodes, elements, worst}]}` Ошибки: Ошибки входа §3, `FEA_MESH_FAILED {part, face}`, `FEA_MAX_ELEMENTS`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).meshStudy(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.runStudy", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`runStudy(id)` — Расчёт в фоне (`ThemeHost::runInBackground`): вход §3 собирается сейчас, сетка, проверка свободных движений и решение — в фоне; два подряд — очередь; состояние `running` Ошибки: `API_NOT_FOUND`, ошибки входа §3",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).runStudy(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.cancelStudy", false, {param<std::string>("id", true)}, resultSchema<::construe::Status>(),
                          "`cancelStudy(id)` — Идущий или ожидающий расчёт прерывается без результата; прежний результат остаётся Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).cancelStudy(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.studyState", false, {param<std::string>("id", true)}, resultSchema<Result<::construe::Json>>(),
                          "`studyState(id) -> Json` — §2 Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studyState(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.studyResult", false, {param<std::string>("id", true)}, resultSchema<Result<::construe::Json>>(),
                          "`studyResult(id) -> Json` — `{key, outdated, summary, reactions, warnings, report, convergence?}` §5 Ошибки: `API_NOT_FOUND`, `STUDY_NO_RESULT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studyResult(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.studyField", false, {param<std::string>("id", true), param<std::string>("quantity", true)}, resultSchema<Result<::construe::Json>>(),
                          "`studyField(id, quantity) -> Json` — Значения на поверхности: по детали `{name, positions, displacements, triangles, values}` (граничные треугольники 6-узловые — по 4 плоских), `min`, `max` с точкой и деталью, `unit`, `deformScale` — множитель перемещений автомасштаба деформированной формы (наибольшее перемещение — `FEA_DEFORM_SCALE` диагонали габарита; перемещений нет — 0) Ошибки: `API_NOT_FOUND`, `STUDY_NO_RESULT`, `STUDY_NO_YIELD`, `API_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studyField(arg<std::string>(p, "id"), arg<std::string>(p, "quantity"))); }, false});
    t.commands.push_back({"analysis.studyProbe", false, {param<std::string>("id", true), param<::construe::Point3>("point", true)}, resultSchema<Result<::construe::Json>>(),
                          "`studyProbe(id, point) -> Json` — `{part, values: {<величина>: число}}` в точке (мм) Ошибки: `API_NOT_FOUND`, `STUDY_NO_RESULT`, `FEA_POINT_OUTSIDE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studyProbe(arg<std::string>(p, "id"), arg<::construe::Point3>(p, "point"))); }, false});
    t.commands.push_back({"analysis.studySection", false, {param<std::string>("id", true), param<::construe::Json>("plane", true), param<std::string>("quantity", true)}, resultSchema<Result<::construe::Json>>(),
                          "`studySection(id, plane, quantity) -> Json` — `plane` — `{origin, normal}`: треугольники сечения `[{p, values, part}]` Ошибки: `API_NOT_FOUND`, `STUDY_NO_RESULT`, `API_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studySection(arg<std::string>(p, "id"), arg<::construe::Json>(p, "plane"), arg<std::string>(p, "quantity"))); }, false});
    t.commands.push_back({"analysis.studyConvergence", false, {param<std::string>("id", true), param<std::vector<::construe::Point3>>("probes", false)}, resultSchema<::construe::Status>(),
                          "`studyConvergence(id, probes?)` — `probes` — точки, значения Мизеса в которых ведёт таблица; в фоне серия из `FEA_CONVERGENCE_STEPS` расчётов, размер (общий и местные) каждого следующего в `FEA_CONVERGENCE_RATIO` раз меньше; таблица — в `studyResult(id).convergence`: `{rows: [{size, nodes, maxVonMises, maxDisplacement, probes}], converged, hint?}`; не сошлось — `hint` — точка наибольшего напряжения Ошибки: Как `runStudy`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studyConvergence(arg<std::string>(p, "id"), (p.contains("probes") ? arg<std::vector<::construe::Point3>>(p, "probes") : []() -> std::vector<::construe::Point3> { return {}; }()))); }, false});
    t.commands.push_back({"analysis.studyReportCsv", false, {param<std::string>("id", true)}, resultSchema<Result<std::string>>(),
                          "`studyReportCsv(id) -> string` — Таблица отчёта §5 текстом CSV Ошибки: `API_NOT_FOUND`, `STUDY_NO_RESULT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studyReportCsv(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.studyNodesCsv", false, {param<std::string>("id", true)}, resultSchema<Result<std::string>>(),
                          "`studyNodesCsv(id) -> string` — Значения в узлах: строка заголовка `part,x,y,z,ux,uy,uz,u,vonMises,s1,s2,s3,sxx,syy,szz,sxy,syz,szx,safety`, затем узлы деталей по порядку Ошибки: `API_NOT_FOUND`, `STUDY_NO_RESULT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).studyNodesCsv(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"analysis.computeStiffness", false, {param<std::string>("element", false)}, resultSchema<Result<::construe::Json>>(),
                          "`computeStiffness(element?) -> Json` — «Рассчитать жёсткость» детали или тела (пусто — активный элемент) с упругим элементом вида `fea` (elastic.md §2, doc.md §2.4 «Упругий элемент»): расчёт §3 по записи, которой нет в документе, — заделка `fixed` граней `fea.fixed`, сила `STIFFNESS_FORCE_N` (§6) на грань `fea.loaded` вдоль `fea.direction`, сетка `medium`; решается сразу, не в фоне; прогиб `δ` — среднее по узлам нагружаемой грани перемещение вдоль силы; в `elastic.fea` записываются жёсткость `stiffness = F/δ` (Н/мм), напряжение при единичной силе `stressPerForce` — наибольшее по Мизесу, делённое на `F` (МПа/Н), и ключ расчёта `key` (regen.md §4.20а «Ключ расчёта МКЭ»); шаг `undo.computeStiffness`; ответ `{stiffness, stressPerForce, deflection, force, key}` Ошибки: `API_NOT_FOUND`, `API_NOT_PART`, `API_INVALID_ARGUMENT` (`name: \"elastic\"` — нет упругого элемента вида `fea`), ошибки входа §3 и решения, `STUDY_BAD_LOAD` (`load`: нет прогиба вдоль силы), `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).computeStiffness((p.contains("element") ? arg<std::string>(p, "element") : []() -> std::string { return ""; }()))); }, false});
    t.commands.push_back({"analysis.waitStudies", false, {param<int>("ms", true)}, resultSchema<bool>(),
                          "`waitStudies(ms)` — The jobs of the studies of the session finished within ms milliseconds (tests and agents).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_analysis::Analysis(s).waitStudies(arg<int>(p, "ms"))); }, false});
    t.excluded.push_back({"analysis.setSolverLimitsForTest", "test"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("analysis"); }
} registration;

}
