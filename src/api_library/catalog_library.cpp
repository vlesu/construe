// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/theme_binding.h"

#include "api_library/parts.h"

namespace construe::api::catalog {

template <>
struct Fields<construe::api::LibrarySaveDef> {
    static constexpr const char* title = "api::LibrarySaveDef";
    static constexpr auto list = std::make_tuple(field("parent", &construe::api::LibrarySaveDef::parent), field("folder", &construe::api::LibrarySaveDef::folder), field("description", &construe::api::LibrarySaveDef::description), field("sizesText", &construe::api::LibrarySaveDef::sizesText));
};
template <>
struct Fields<construe::api::LibraryUpdate> {
    static constexpr const char* title = "api::LibraryUpdate";
    static constexpr auto list = std::make_tuple(field("updated", &construe::api::LibraryUpdate::updated), field("missing", &construe::api::LibraryUpdate::missing));
};
template <>
struct Fields<construe::api::LibraryUpdateVersions> {
    static constexpr const char* title = "api::LibraryUpdateVersions";
    static constexpr auto list = std::make_tuple(field("updated", &construe::api::LibraryUpdateVersions::updated), field("missing", &construe::api::LibraryUpdateVersions::missing), field("versions", &construe::api::LibraryUpdateVersions::versions), field("sameVersion", &construe::api::LibraryUpdateVersions::sameVersion), field("newerCopy", &construe::api::LibraryUpdateVersions::newerCopy), field("unavailable", &construe::api::LibraryUpdateVersions::unavailable));
};
template <>
struct Fields<construe::api::LibraryVersionUpdate> {
    static constexpr const char* title = "api::LibraryVersionUpdate";
    static constexpr auto list = std::make_tuple(field("package", &construe::api::LibraryVersionUpdate::package), field("from", &construe::api::LibraryVersionUpdate::from), field("to", &construe::api::LibraryVersionUpdate::to));
};
template <>
struct Fields<construe::api::PartPicture> {
    static constexpr const char* title = "api::PartPicture";
    static constexpr auto list = std::make_tuple(field("triangles", &construe::api::PartPicture::triangles), field("attachments", &construe::api::PartPicture::attachments), field("error", &construe::api::PartPicture::error));
};
template <>
struct Fields<construe::api::PartPictureAttachment> {
    static constexpr const char* title = "api::PartPictureAttachment";
    static constexpr auto list = std::make_tuple(field("kind", &construe::api::PartPictureAttachment::kind), field("origin", &construe::api::PartPictureAttachment::origin), field("dir", &construe::api::PartPictureAttachment::dir));
};
template <>
struct Fields<construe::library::Attachment> {
    static constexpr const char* title = "library::Attachment";
    static constexpr auto list = std::make_tuple(field("name", &construe::library::Attachment::name), field("kind", &construe::library::Attachment::kind), field("ref", &construe::library::Attachment::ref), field("flip", &construe::library::Attachment::flip), field("label", &construe::library::Attachment::label), field("mate", &construe::library::Attachment::mate), field("optional", &construe::library::Attachment::optional), field("autoRule", &construe::library::Attachment::autoRule), field("matchDiameter", &construe::library::Attachment::matchDiameter), field("diameterKey", &construe::library::Attachment::diameterKey), field("diameter", &construe::library::Attachment::diameter), field("rangeMin", &construe::library::Attachment::rangeMin), field("rangeMax", &construe::library::Attachment::rangeMax), field("offset", &construe::library::Attachment::offset));
};
template <>
struct Fields<construe::library::Cut> {
    static constexpr const char* title = "library::Cut";
    static constexpr auto list = std::make_tuple(field("name", &construe::library::Cut::name), field("title", &construe::library::Cut::title), field("attachment", &construe::library::Cut::attachment), field("revolve", &construe::library::Cut::revolve), field("through", &construe::library::Cut::through), field("box", &construe::library::Cut::box), field("disc", &construe::library::Cut::disc), field("prism", &construe::library::Cut::prism), field("patternCount", &construe::library::Cut::patternCount), field("patternAngle", &construe::library::Cut::patternAngle), field("atPlace", &construe::library::Cut::atPlace));
};
template <>
struct Fields<construe::library::Cut::Disc> {
    static constexpr const char* title = "library::Cut::Disc";
    static constexpr auto list = std::make_tuple(field("center", &construe::library::Cut::Disc::center), field("radius", &construe::library::Cut::Disc::radius), field("width", &construe::library::Cut::Disc::width), field("axis", &construe::library::Cut::Disc::axis));
};
template <>
struct Fields<construe::library::Cut::Prism> {
    static constexpr const char* title = "library::Cut::Prism";
    static constexpr auto list = std::make_tuple(field("profile", &construe::library::Cut::Prism::profile), field("z", &construe::library::Cut::Prism::z));
};
template <>
struct Fields<construe::library::Description> {
    static constexpr const char* title = "library::Description";
    static constexpr auto list = std::make_tuple(field("id", &construe::library::Description::id), field("title", &construe::library::Description::title), field("description", &construe::library::Description::description), field("section", &construe::library::Description::section), field("standards", &construe::library::Description::standards), field("equivalents", &construe::library::Description::equivalents), field("icon", &construe::library::Description::icon), field("templateFile", &construe::library::Description::templateFile), field("element", &construe::library::Description::element), field("sizesFile", &construe::library::Description::sizesFile), field("keyVariables", &construe::library::Description::keyVariables), field("defaultSize", &construe::library::Description::defaultSize), field("designation", &construe::library::Description::designation), field("isoAnalog", &construe::library::Description::isoAnalog), field("kind", &construe::library::Description::kind), field("source", &construe::library::Description::source), field("attachments", &construe::library::Description::attachments), field("cuts", &construe::library::Description::cuts), field("profile", &construe::library::Description::profile), field("options", &construe::library::Description::options), field("kit", &construe::library::Description::kit), field("version", &construe::library::Description::version));
};
template <>
struct Fields<construe::library::Option> {
    static constexpr const char* title = "library::Option";
    static constexpr auto list = std::make_tuple(field("variable", &construe::library::Option::variable), field("title", &construe::library::Option::title), field("values", &construe::library::Option::values));
};
template <>
struct Fields<construe::library::Option::Value> {
    static constexpr const char* title = "library::Option::Value";
    static constexpr auto list = std::make_tuple(field("value", &construe::library::Option::Value::value), field("label", &construe::library::Option::Value::label), field("when", &construe::library::Option::Value::when));
};
template <>
struct Fields<construe::library::Source> {
    static constexpr const char* title = "library::Source";
    static constexpr auto list = std::make_tuple(field("standard", &construe::library::Source::standard), field("table", &construe::library::Source::table), field("note", &construe::library::Source::note));
};
template <>
struct Fields<construe::library::StandardRef> {
    static constexpr const char* title = "library::StandardRef";
    static constexpr auto list = std::make_tuple(field("code", &construe::library::StandardRef::code), field("year", &construe::library::StandardRef::year), field("designation", &construe::library::StandardRef::designation), field("degree", &construe::library::StandardRef::degree), field("sizes", &construe::library::StandardRef::sizes));
};

}

namespace {

using namespace construe;
using namespace construe::api;
using namespace construe::api_library;
using namespace construe::api_catalog::binding;

api_catalog::ThemeSpec spec() {
    api_catalog::ThemeSpec t;
    t.theme = "library";
    t.commands.push_back({"library.librarySearch", true, {param<std::string>("query", true)}, resultSchema<std::vector<size_t>>(),
                          "`librarySearch(query) -> list<index>` — Индексы элементов каталога по запросу (library.md §5)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).librarySearch(arg<std::string>(p, "query"))); }, false});
    t.commands.push_back({"library.librarySections", true, {param<std::string>("section", false), param<size_t>("offset", false), param<size_t>("limit", false)}, resultSchema<Result<::construe::Json>>(),
                          "`librarySections(section?, offset?, limit?) -> {total, offset, sections}` — Подразделы раздела каталога для агента частями (library.md §5а `agentSections`) Ошибки: `API_NOT_FOUND` (`id` — путь раздела)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).librarySections((p.contains("section") ? arg<std::string>(p, "section") : []() -> std::string { return {}; }()), (p.contains("offset") ? arg<size_t>(p, "offset") : []() -> size_t { return 0; }()), (p.contains("limit") ? arg<size_t>(p, "limit") : []() -> size_t { return 0; }()))); }, false});
    t.commands.push_back({"library.libraryFind", true, {param<std::string>("query", true), param<std::string>("section", false), param<size_t>("offset", false), param<size_t>("limit", false)}, resultSchema<::construe::Json>(),
                          "`libraryFind(query, section?, offset?, limit?) -> {total, offset, items} \\| {total, categories}` — Поиск для агента стандартной детали библиотеки — вставляемой, а не строящейся заново: стандарт, название и типоразмер в запросе (подшипник 6005 ГОСТ 8338, болт М8×40, шпонка, профиль); записи элементов `{id, title, standard, section, kind, rowsCount, matchedRow?}` частями или, когда найдено больше `AGENT_LIST_LIMIT` в разных подразделах, — подразделы с числом найденных (library.md §5а `agentSearch`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).libraryFind(arg<std::string>(p, "query"), (p.contains("section") ? arg<std::string>(p, "section") : []() -> std::string { return {}; }()), (p.contains("offset") ? arg<size_t>(p, "offset") : []() -> size_t { return 0; }()), (p.contains("limit") ? arg<size_t>(p, "limit") : []() -> size_t { return 0; }()))); }, false});
    t.commands.push_back({"library.libraryElement", true, {param<std::string>("id", true), param<size_t>("offset", false), param<size_t>("limit", false)}, resultSchema<Result<::construe::Json>>(),
                          "`libraryElement(id, offset?, limit?) -> Element` — Элемент по `id` для агента: запись, описание, параметры шаблона, столбцы, выбор исполнения, привязки, стандарты и часть таблицы типоразмеров с обозначениями (library.md §5а `agentElement`) Ошибки: `API_NOT_FOUND` (`id`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).libraryElement(arg<std::string>(p, "id"), (p.contains("offset") ? arg<size_t>(p, "offset") : []() -> size_t { return 0; }()), (p.contains("limit") ? arg<size_t>(p, "limit") : []() -> size_t { return 0; }()))); }, false});
    t.commands.push_back({"library.librarySearchRow", true, {param<size_t>("item", true), param<std::string>("query", true)}, resultSchema<std::optional<std::string>>(),
                          "`librarySearchRow(item, query) -> row \\| nothing` — Типоразмер элемента каталога `item`, найденный запросом (`searchRow`, library.md §5); нет элемента — ничего",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).librarySearchRow(arg<size_t>(p, "item"), arg<std::string>(p, "query"))); }, false});
    t.commands.push_back({"library.libraryOptionAvailability", true, {param<std::string>("packageId", true), param<std::string>("size", true), param<std::string>("standard", false)}, resultSchema<std::map<std::string, std::vector<bool>>>(),
                          "`libraryOptionAvailability(packageId, size, standard?) -> {переменная: [bool]}` — Доступность пунктов выбора исполнения (library.md §2.9) у типоразмера `size` пакета (стандарт обозначения `standard`): по каждому выбору — пункты в порядке `values`, `when` вычисляется по переменным строки (`optionAvailable`); нет пакета или строки — пусто. Клиент условий сам не вычисляет",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).libraryOptionAvailability(arg<std::string>(p, "packageId"), arg<std::string>(p, "size"), (p.contains("standard") ? arg<std::string>(p, "standard") : []() -> std::string { return {}; }()))); }, false});
    t.commands.push_back({"library.libraryKeptSize", true, {param<std::string>("fromPackage", true), param<std::string>("size", true), param<std::string>("toPackage", true), param<std::vector<size_t>>("rows", true)}, resultSchema<std::optional<std::string>>(),
                          "`libraryKeptSize(fromPackage, size, toPackage, rows) -> строка?` — Типоразмер, сохраняемый при смене элемента (library.md §6.7а `keptSize`): имя строки пакета `toPackage` среди индексов `rows` для типоразмера `size` пакета `fromPackage`; нет пакета или строки — пусто",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).libraryKeptSize(arg<std::string>(p, "fromPackage"), arg<std::string>(p, "size"), arg<std::string>(p, "toPackage"), arg<std::vector<size_t>>(p, "rows"))); }, false});
    t.commands.push_back({"library.embedLibraryProfile", false, {param<std::string>("packageId", true)}, resultSchema<Result<std::string>>(),
                          "`embedLibraryProfile(packageId) -> LibraryPartId` — Активный элемент — сборка; `packageId` — `id` действующего пакета каталога с описанием профиля (library.md §2.8) → копия пакета (§6.1) в `libraryParts` без экземпляра — для групп рамы (regen.md §9); шаг undo `undo.embedLibraryProfile`; копия с этим `id` уже есть — без шага, тот же `id` Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND` (пакет), `API_INVALID_DEFINITION` (`detail: \"profile\"` — пакет не профиль)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).embedLibraryProfile(arg<std::string>(p, "packageId"))); }, false});
    t.commands.push_back({"library.insertLibraryPart", false, {param<std::string>("packageId", true), param<std::string>("size", true), param<std::optional<std::array<double, 3>>>("position", false), param<std::string>("standard", false), param<std::map<std::string, std::string>>("options", false)}, resultSchema<Result<std::string>>(),
                          "`insertLibraryPart(packageId, size, position?, standard?, options?) -> InstanceId` — Активный элемент — сборка; `packageId` — `id` действующего пакета каталога; `size` — типоразмер текстом (`resolveSize`, library.md §5а: имя строки, её обозначение или обозначение ISO с нормализацией поиска) → в документе копия пакета (library.md §6.1; уже есть с тем же ключом — не дублируется), в активной сборке экземпляр `ref.library` с выбором строки `size` таблицы типоразмеров; `standard` — стандарт обозначения экземпляра (`libraryStandard`, library.md §7; пусто или основной — основной; по тексту — `resolveStandard`, §5а); `options` — выбор исполнения (переменная → значение пункта, library.md §2.9; пункт не по умолчанию — формула экземпляра); имя, положение и закрепление — как у `insertInstance` (база имени — имя детали шаблона); шаг `undo.insertLibraryPart` (`params.name`) Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND` (`id` — пакет; типоразмер — с `nearest`), `API_AMBIGUOUS` (`name: \"size\"`, `rows`)," " `API_INVALID_ARGUMENT` (`name: \"standard\"` — не стандарт копии, `allowed`; `name` — переменная выбора исполнения: не из `options`, значение не из пунктов или пункт недоступен у строки)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).insertLibraryPart(arg<std::string>(p, "packageId"), arg<std::string>(p, "size"), (p.contains("position") ? arg<std::optional<std::array<double, 3>>>(p, "position") : []() -> std::optional<std::array<double, 3>> { return std::nullopt; }()), (p.contains("standard") ? arg<std::string>(p, "standard") : []() -> std::string { return {}; }()), (p.contains("options") ? arg<std::map<std::string, std::string>>(p, "options") : []() -> std::map<std::string, std::string> { return {}; }()))); }, false});
    t.commands.push_back({"library.selectSpring", true, {param<::construe::Json>("requirement", true)}, resultSchema<Result<::construe::Json>>(),
                          "`selectSpring(requirement) -> {variants, reason}` — Подбор пружины мастера «Подобрать пружину»: требование (вид, силы, ход или длины, место, циклы, материал) по строкам пакетов пружин библиотеки (винтовые сжатия, тарельчатые) или рядам проволоки и ленты (кручение, плоские); варианты, проходящие проверки, по возрастанию массы; пусто — с ограничением, отсёкшим строки Ошибки: `API_INVALID_ARGUMENT`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).selectSpring(arg<::construe::Json>(p, "requirement"))); }, false});
    t.commands.push_back({"library.insertSpring", false, {param<::construe::Json>("variant", true), param<std::optional<std::array<double, 3>>>("position", false)}, resultSchema<Result<::construe::Json>>(),
                          "`insertSpring(variant, position?) -> {instance, element?}` — Вставка варианта подбора: строка пакета — экземпляр строки в активной сборке с числом рабочих витков `n` варианта формулой экземпляра; своя пружина — `createSpringPart`; один шаг `undo.insertSpring` Ошибки: как у `insertLibraryPart` и `createSpringPart`",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).insertSpring(arg<::construe::Json>(p, "variant"), (p.contains("position") ? arg<std::optional<std::array<double, 3>>>(p, "position") : []() -> std::optional<std::array<double, 3>> { return std::nullopt; }()))); }, false});
    t.commands.push_back({"library.setLibraryStandard", false, {param<std::string>("instance", true), param<std::string>("standard", true)}, resultSchema<::construe::Status>(),
                          "`setLibraryStandard(instance, standard)` — Экземпляр верхнего уровня активной сборки со ссылкой `ref.library` → поле `libraryStandard` (пусто или основной стандарт копии своим обозначением — удалить: основной стандарт; сравнение — `resolveStandard`, library.md §5а, §7); при смене таблицы типоразмеров (своя таблица стандарта, library.md §2.2в) строка экземпляра заменяется строкой новой таблицы с теми же ключевыми значениями, иначе первой (основной — `defaultSize`); то же значение — без шага; шаг `undo.setLibraryStandard` (`params.name`) Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND` (`id`), `API_NOT_LIBRARY_INSTANCE` (`id`), `API_INVALID_ARGUMENT` (`name: \"standard\"`, `allowed`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).setLibraryStandard(arg<std::string>(p, "instance"), arg<std::string>(p, "standard"))); }, false});
    t.commands.push_back({"library.setLibraryNoSection", false, {param<std::string>("instance", true), param<bool>("on", true)}, resultSchema<::construe::Status>(),
                          "`setLibraryNoSection(instance, on)` — Экземпляр верхнего уровня активной сборки со ссылкой `ref.library` → поле `noSection` его копии библиотеки (doc.md §2.13; действует на все экземпляры копии): значение, равное правилу элемента шаблона и стандарта (drawing_views.md §6.11 «Нерассекаемая деталь», `libraryCopyNoSection` без выбора), не пишется — поле удаляется; то же значение — без шага; шаг `undo.setLibraryNoSection` (`params.name`) Ошибки: `API_NOT_ASSEMBLY`, `API_NOT_FOUND` (`id`), `API_NOT_LIBRARY_INSTANCE` (`id`)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).setLibraryNoSection(arg<std::string>(p, "instance"), arg<bool>(p, "on"))); }, false});
    t.commands.push_back({"library.libraryNoSection", true, {param<std::string>("instance", true)}, resultSchema<std::optional<bool>>(),
                          "`libraryNoSection(instance) -> bool?` — Действующий признак «Не рассекать в разрезах» копии библиотеки экземпляра активной сборки (`libraryCopyNoSection`, drawing_views.md §6.11 «Нерассекаемая деталь») — флажок свойств экземпляра; не экземпляр элемента библиотеки — нет значения",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).libraryNoSection(arg<std::string>(p, "instance"))); }, false});
    t.commands.push_back({"library.libraryPartPicture", true, {param<std::string>("packageId", true), param<std::string>("row", true)}, resultSchema<Result<::construe::api::PartPicture>>(),
                          "`libraryPartPicture(packageId, row) -> PartPicture` — Модель строки `row` действующего пакета `packageId` для изображения элемента (app_library.md §8г «Изображение элемента», SD-UI-096): копия пакета с этой строкой регенерируется отдельно от документа (как тело строки распознавания, library.md §6.9); `triangles` — треугольники тел (у элемента-сборки — всех деталей в их положении) в координатах шаблона, `attachments` — привязки пакета (§2.4): вид (`plane`, `axis`, `point`), начало и направление (нормаль плоскости, направление оси) в тех же координатах; ошибка регенерации или нет тел — `error` с её кодом (§9.2), треугольников нет; нет пакета или строки — `API_INVALID_ARGUMENT`. Только чтение, без отмены; вызывается из фонового потока панели",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).libraryPartPicture(arg<std::string>(p, "packageId"), arg<std::string>(p, "row"))); }, false});
    t.commands.push_back({"library.updateFromLibrary", false, {}, resultSchema<Result<::construe::api::LibraryUpdate>>(),
                          "`updateFromLibrary() -> {updated, missing}` — → копии пакетов библиотеки и копии решений документа обновлены по каталогам (library.md §6.4): `updated` — ключи новых копий, `missing` — `package` копий, которых нет в каталоге; ссылки экземпляров, таблиц `tables` и решения `solution` фич-соединений переведены на новые копии, копии без ссылок экземпляров и соединений удалены; шаг `undo.updateFromLibrary`; без изменений — шага нет",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_library::Parts(s).updateFromLibrary()); }, false});
    t.commands.push_back({"library.updateFromLibraryVersions", false, {}, resultSchema<Result<::construe::api::LibraryUpdateVersions>>(),
                          "`updateFromLibraryVersions() -> {updated, missing, versions, sameVersion, newerCopy, unavailable}` — То же обновление, что `updateFromLibrary` (тот же шаг undo, library.md §6.4), с ответом о версиях (DEF-148): `versions` — `{package, from, to}` каждой копии, обновлённой из пакета с версией (`from` — версия прежней копии, 0 — копия была без версии; `to` — версия пакета); `sameVersion` — `package` копий, пакет которых изменён без смены версии (не обновлены); `newerCopy` — `package` копий новее пакета библиотеки (не обновлены); `unavailable` — папки библиотеки, которых нет при обходе (`LIB_FOLDER_NOT_FOUND`: сетевой диск не подключён); `updated`, `missing` — как у `updateFromLibrary`. Почему отдельная команда: ответ `updateFromLibrary` — значение контракта, новое поле в нём ломало бы контракт",
                          [](api::Session& s, const Json& ) -> Result<Json> { return answer(api_library::Parts(s).updateFromLibraryVersions()); }, false});
    t.commands.push_back({"library.saveLibraryPart", false, {param<::construe::api::LibrarySaveDef>("def", true)}, resultSchema<Result<std::string>>(),
                          "`saveLibraryPart(def) -> dir` — Активный элемент — деталь или сборка (элемент-сборка, library.md §2.6); `sizesText` — текст таблицы (api_variables.md §4.3а; пишется как CSV через `,`); `description` — поля описания без `format`, `formatVersion`, `template`, `sizes`, `icon`, `element` (элемент — активная деталь или сборка; `attachments`, `cuts` — как в описании, library.md §2.4, §2.5) → пакет записан в `parent/folder` и проверен (library.md §8), каталог перестроен; документ не меняется Ошибки: `API_NOT_PART`, `API_INVALID_ARGUMENT` (`parent`, `folder`), `API_TABLE_TEXT`, `LIB_FOLDER_EXISTS`, `IO_WRITE`, ошибки проверки пакета (library.md §2.3)",
                          [](api::Session& s, const Json& p) -> Result<Json> { return answer(api_library::Parts(s).saveLibraryPart(arg<::construe::api::LibrarySaveDef>(p, "def"))); }, false});
    t.excluded.push_back({"library.libraryPartPictureJob", "callback"});
    return t;
}

struct Registration {
    Registration() { api_catalog::registerTheme(spec()); }
    ~Registration() { api_catalog::unregisterTheme("library"); }
} registration;

}
