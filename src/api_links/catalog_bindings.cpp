// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_links/links.h"

namespace construe::api::catalog {

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_links;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "links";
    t.commands.push_back({"links.linkChanges", true, {}, resultSchema<std::vector<std::string>>(),
                          "`linkChanges()` — Связанные файлы, изменившиеся на диске с момента чтения (assembly.md §5а): абсолютные пути по возрастанию",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_links::Links(s).linkChanges()); }, false});
    t.commands.push_back({"links.linkedFiles", true, {}, resultSchema<std::vector<std::pair<std::string, std::optional<::construe::Error>>>>(),
                          "`linkedFiles()` — Связанные файлы сеанса: абсолютный путь и ошибка чтения (если есть); копии пакетов библиотеки (`library:…`, library.md §6.3) — не файлы и не входят",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_links::Links(s).linkedFiles()); }, false});
    t.commands.push_back({"links.refreshLinks", false, {}, resultSchema<Result<std::vector<std::string>>>(),
                          "`refreshLinks() -> list<path>` — Перечитать изменённые связанные файлы (assembly.md §5а) и перевычислить (как `rebuild`); ответ — перечитанные (абсолютные пути) Ошибки: `API_DRAG_ACTIVE`",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_links::Links(s).refreshLinks()); }, false});
    t.excluded.push_back({"links.fileElements", "helper"});
    t.excluded.push_back({"links.referencedFiles", "helper"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("links"); }
} registration;

}
