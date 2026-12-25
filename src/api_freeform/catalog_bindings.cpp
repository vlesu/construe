// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_freeform/forms.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api_freeform::FreeformInfo> {
    static constexpr const char* title = "api_freeform::FreeformInfo";
    static constexpr auto list = std::make_tuple(field("nodes", &construe::api_freeform::FreeformInfo::nodes), field("cells", &construe::api_freeform::FreeformInfo::cells), field("sides", &construe::api_freeform::FreeformInfo::sides), field("sharp", &construe::api_freeform::FreeformInfo::sharp), field("mirrored", &construe::api_freeform::FreeformInfo::mirrored), field("bindings", &construe::api_freeform::FreeformInfo::bindings), field("seams", &construe::api_freeform::FreeformInfo::seams), field("level", &construe::api_freeform::FreeformInfo::level));
};
template <>
struct Fields<construe::api_freeform::FreeformMesh> {
    static constexpr const char* title = "api_freeform::FreeformMesh";
    static constexpr auto list = std::make_tuple(field("vertices", &construe::api_freeform::FreeformMesh::vertices), field("normals", &construe::api_freeform::FreeformMesh::normals), field("triangles", &construe::api_freeform::FreeformMesh::triangles));
};
template <>
struct Fields<construe::api_freeform::FreeformPick> {
    static constexpr const char* title = "api_freeform::FreeformPick";
    static constexpr auto list = std::make_tuple(field("side", &construe::api_freeform::FreeformPick::side), field("u", &construe::api_freeform::FreeformPick::u), field("v", &construe::api_freeform::FreeformPick::v), field("distance", &construe::api_freeform::FreeformPick::distance));
};
template <>
struct Fields<construe::api_freeform::FreeformSide> {
    static constexpr const char* title = "api_freeform::FreeformSide";
    static constexpr auto list = std::make_tuple(field("key", &construe::api_freeform::FreeformSide::key), field("nodes", &construe::api_freeform::FreeformSide::nodes), field("name", &construe::api_freeform::FreeformSide::name));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_freeform;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "freeform";
    t.commands.push_back({"freeform.addFreeform", false, {param<::construe::Json>("def", true)}, resultSchema<Result<std::string>>(),
                          "`addFreeform(def)` — Новая фича формы: `def` = `{plane: PlaneRef, a, b, c, nx, ny, nz, symmetry?: [PlaneRef], operation?, name?}`; коробка freeform.md §3.4 на плоскости (`origin` — проекция начала детали на плоскость, сдвинутая так, что центр нижней грани — в ней), затем включение симметрий §4.2 по порядку; ID фичи Ошибки: `API_INVALID_ARGUMENT`, `FREEFORM_TOO_MANY_CELLS`, `FREEFORM_NOT_SYMMETRIC`, `FREEFORM_SYMMETRY_PLANES`, `REGEN_REF_LOST`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).addFreeform(arg<::construe::Json>(p, "def"))); }, false});
    t.commands.push_back({"freeform.freeformMoveNodes", false, {param<std::string>("id", true), param<::construe::api_freeform::NodeMoves>("moves", true)}, resultSchema<::construe::Status>(),
                          "`freeformMoveNodes(id, moves)` — Правка узлов с симметриями (freeform.md §4.3); `moves` — `{узел: [x,y,z]}` Ошибки: `API_NOT_FOUND`, `FREEFORM_SYMMETRY_CROSS`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformMoveNodes(arg<std::string>(p, "id"), arg<::construe::api_freeform::NodeMoves>(p, "moves"))); }, false});
    t.commands.push_back({"freeform.freeformAddCell", false, {param<std::string>("id", true), param<std::string>("side", true), param<double>("depth", true)}, resultSchema<Result<std::string>>(),
                          "`freeformAddCell(id, side, depth)` — Ячейка на наружной стороне и её зеркала (freeform.md §4.4); ID новой ячейки Ошибки: `API_NOT_FOUND`, `API_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformAddCell(arg<std::string>(p, "id"), arg<std::string>(p, "side"), arg<double>(p, "depth"))); }, false});
    t.commands.push_back({"freeform.freeformRemoveCell", false, {param<std::string>("id", true), param<std::string>("cell", true)}, resultSchema<::construe::Status>(),
                          "`freeformRemoveCell(id, cell)` — Удаление ячейки и её зеркал (freeform.md §4.4) Ошибки: `API_NOT_FOUND`, `FREEFORM_BAD_CAGE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformRemoveCell(arg<std::string>(p, "id"), arg<std::string>(p, "cell"))); }, false});
    t.commands.push_back({"freeform.freeformSetCrease", false, {param<std::string>("id", true), param<std::vector<std::string>>("nodes", true), param<bool>("sharp", true)}, resultSchema<::construe::Status>(),
                          "`freeformSetCrease(id, nodes, sharp)` — Ребро в `creases` или из него Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformSetCrease(arg<std::string>(p, "id"), arg<std::vector<std::string>>(p, "nodes"), arg<bool>(p, "sharp"))); }, false});
    t.commands.push_back({"freeform.freeformEnableSymmetry", false, {param<std::string>("id", true), param<::construe::Json>("plane", true)}, resultSchema<::construe::Status>(),
                          "`freeformEnableSymmetry(id, plane)` — Включение плоскости (freeform.md §4.2) / запись удаляется Ошибки: `FREEFORM_NOT_SYMMETRIC`, `FREEFORM_SYMMETRY_PLANES`, `API_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformEnableSymmetry(arg<std::string>(p, "id"), arg<::construe::Json>(p, "plane"))); }, false});
    t.commands.push_back({"freeform.freeformDisableSymmetry", false, {param<std::string>("id", true), param<int>("index", true)}, resultSchema<::construe::Status>(),
                          "`freeformDisableSymmetry(id, index)` — The symmetry number `index` of the form removed. Errors: API_INVALID_ARGUMENT (index out of the list).",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformDisableSymmetry(arg<std::string>(p, "id"), arg<int>(p, "index"))); }, false});
    t.commands.push_back({"freeform.freeformAddBinding", false, {param<std::string>("id", true), param<::construe::Json>("binding", true)}, resultSchema<Result<std::string>>(),
                          "`freeformAddBinding(id, binding)` — Привязка freeform.md §5.1 (ID и имя по умолчанию); ID привязки Ошибки: `API_NOT_FOUND`, `FREEFORM_BAD_BINDING`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformAddBinding(arg<std::string>(p, "id"), arg<::construe::Json>(p, "binding"))); }, false});
    t.commands.push_back({"freeform.freeformRemoveBinding", false, {param<std::string>("id", true), param<std::string>("bindingId", true)}, resultSchema<::construe::Status>(),
                          "`freeformRemoveBinding(id, bindingId)` — Привязка удаляется Ошибки: `API_NOT_FOUND`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformRemoveBinding(arg<std::string>(p, "id"), arg<std::string>(p, "bindingId"))); }, false});
    t.commands.push_back({"freeform.reassignSupport", false, {param<std::string>("id", true), param<std::string>("bindingId", true), param<::construe::Json>("target", true)}, resultSchema<::construe::Status>(),
                          "`reassignSupport(id, bindingId, target)` — Цель привязки заменяется Ошибки: `API_NOT_FOUND`, `FREEFORM_BAD_BINDING`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).reassignSupport(arg<std::string>(p, "id"), arg<std::string>(p, "bindingId"), arg<::construe::Json>(p, "target"))); }, false});
    t.commands.push_back({"freeform.freeformState", true, {param<std::string>("id", true)}, resultSchema<Result<::construe::api_freeform::FreeformInfo>>(),
                          "`freeformState(id)` — `freeforms[id]` последнего результата (freeform.md §7.1 п. 4) Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformState(arg<std::string>(p, "id"))); }, false});
    t.commands.push_back({"freeform.freeformPreview", true, {param<std::string>("id", true), param<::construe::api_freeform::NodeMoves>("moves", true)}, resultSchema<Result<::construe::api_freeform::FreeformMesh>>(),
                          "`freeformPreview(id, moves)` — Сетка freeform.md §9б для каркаса результата со сдвинутыми узлами (§4.3 без отказа: узел, переходящий плоскость, останавливается на `FREEFORM_SYMMETRY_TOL` от неё) Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformPreview(arg<std::string>(p, "id"), arg<::construe::api_freeform::NodeMoves>(p, "moves"))); }, false});
    t.commands.push_back({"freeform.freeformPickSide", true, {param<std::string>("id", true), param<std::array<double, 3>>("point", true)}, resultSchema<Result<::construe::api_freeform::FreeformPick>>(),
                          "`freeformPickSide(id, point)` — Ближайшая к точке наружная сторона и параметры `(u, v)` ближайшей точки её поверхности: `{side, u, v, distance}` (для привязки «точка поверхности») Ошибки: `API_NOT_FOUND`, `API_STATE_UNAVAILABLE`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_freeform::Forms(s).freeformPickSide(arg<std::string>(p, "id"), arg<std::array<double, 3>>(p, "point"))); }, false});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("freeform"); }
} registration;

}
