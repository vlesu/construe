// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_catalog/binding.h"

#include "api/core.h"

namespace construe::api::catalog {

void bindAll(Registry& r) {
    r.add({"session.newDocument", false, {param<std::string>("lengthUnit", false), param<std::string>("angleUnit", false)}, ResultOf<Status>::schema(),
           [](Session& s, const Args& a) -> Answer { return answer(api::core(s).newDocument((a.has(0) ? a.get<std::string>(0) : []() -> std::string { return "mm"; }()), (a.has(1) ? a.get<std::string>(1) : []() -> std::string { return "deg"; }()))); },
           "`newDocument(lengthUnit?, angleUnit?)` — — → документ document.md `createNew`, undo очищен, контекст пуст, путь не задан; кэш вычислителей в памяти очищается (§4.1ж)"});
    r.add({"session.openDocument", false, {param<std::string>("path", true), param<std::optional<std::string>>("linksFrom", false)}, ResultOf<Status>::schema(),
           [](Session& s, const Args& a) -> Answer { return answer(api::core(s).openDocument(a.get<std::string>(0), (a.has(1) ? a.get<std::optional<std::string>>(1) : []() -> std::optional<std::string> { return std::nullopt; }()))); },
           "`openDocument(path, linksFrom?)` — — → документ из файла (UTF-8, `doc.parse`; файл версии схемы ≤ 7 — с переписью ссылок на грани по шву, document.md §4.4 версия 8), undo очищен, путь = `path`, «не изменён»; `linksFrom` — файл, копия которого открыта: ссылки экземпляров и видов (assembly.md §5а) разрешаются относительно его каталога, путь сеанса — `path`; «Сохранить как» снимает `linksFrom`; кэш вычислителей в памяти очищается, затем — из кэша на диске, если он включён (§4.1ж); при ошибке текущий документ не меняется Ошибки: `IO_READ`, `DOC_*`"});
    r.add({"session.openRecovery", false, {param<std::string>("copyPath", true), param<std::optional<std::string>>("originalPath", false), param<std::optional<std::string>>("linksFrom", false)}, ResultOf<Status>::schema(),
           [](Session& s, const Args& a) -> Answer { return answer(api::core(s).openRecovery(a.get<std::string>(0), (a.has(1) ? a.get<std::optional<std::string>>(1) : []() -> std::optional<std::string> { return std::nullopt; }()), (a.has(2) ? a.get<std::optional<std::string>>(2) : []() -> std::optional<std::string> { return std::nullopt; }()))); },
           "`openRecovery(copyPath, originalPath?, linksFrom?)` — Как `openDocument(copyPath, linksFrom)`, но путь сеанса = `originalPath` (или не задан), документ «изменён» (снимка сохранения нет) — восстановление автосохранённой работы (app-ux/files.md §10.5). Путь сеанса выставляется до чтения связанных файлов: ссылки экземпляров и видов (assembly.md §5а) разрешаются относительно каталога `originalPath`, а не каталога копии; без `originalPath` — относительно `linksFrom` (версия автосохранения, открытая как новый документ, app-ux/files.md §10.5); сохранение пересчитывает их от каталога `linksFrom` к каталогу цели и снимает `linksFrom` Ошибки: `IO_READ`, `DOC_*`"});
    r.add({"session.renamedOnOpen", true, {}, ResultOf<std::vector<std::pair<std::string, std::string>>>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).renamedOnOpen()); },
           "`renamedOnOpen() -> list<(string, string)>` — Пары «старое имя → новое имя» переменных, переименованных последним открытием документа (document.md §5в, expr.md §3.5), в порядке массива переменных; пусто — переименований не было (и после `newDocument`)"});
    r.add({"session.documentText", false, {}, ResultOf<std::string>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).documentText()); },
           "`documentText()` — Каноническая форма текущего документа (`doc.serialize`, document.md §4.1) — то, что записал бы `saveDocument` без `savedBy` (в том числе без отметки `savedBy`, прочитанной из открытого файла: она снимается в копии документа, сам документ сессии не меняется); для автосохранения клиента (app-ux/files.md §10.5). Перед записью, как и `saveDocument`, переносит решённые положения экземпляров активной сборки в текущий снимок (`syncAssemblyPositions`, assembly.md §7.5; без шага undo и без смены ревизии) — так автокопия совпадает с сохранением; это единственное исключение из «запросы — только чтение»"});
    r.add({"session.saveDocument", false, {param<std::optional<std::string>>("path", false)}, ResultOf<Status>::schema(),
           [](Session& s, const Args& a) -> Answer { return answer(api::core(s).saveDocument((a.has(0) ? a.get<std::optional<std::string>>(0) : []() -> std::optional<std::string> { return std::nullopt; }()))); },
           "`saveDocument(path?)` — Путь задан аргументом или известен → в документ записывается `savedBy = {app: \"construe\", version: <версия сборки>}` (document.md §2), `doc.serialize`, атомарная запись (временный файл в том же каталоге + переименование); путь сеанса = `path`; отметка снимка сохранения; запись кэша на диске для сохранённого содержимого (§4.1ж). Ревизию не создаёт Ошибки: `API_NO_PATH`, `IO_WRITE`"});
    r.add({"session.path", true, {}, ResultOf<std::optional<std::string>>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).path()); },
           ""});
    r.add({"session.rebuild", false, {}, ResultOf<Status>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).rebuild()); },
           "`rebuild() -> Result<void>` — Принудительная полная регенерация текущей ревизии: идёт так же, как регенерация после изменяющей команды (§3) — идущая регенерация отменяется, в очередь ставится задание, которое в рабочем потоке сначала очищает кэш вычислителей (regen.md §5.1), затем регенерирует ту же ревизию (`onRegenStarted`, затем публикация с `onRegenerated`; результат той же ревизии заменяет опубликованный). Документ, ревизия, undo, предпросмотр и кэш тесселяции не меняются. Допустима внутри группы. Ошибки: `API_DRAG_ACTIVE`."});
    r.add({"session.setRegenCacheDir", false, {param<std::string>("dir", true)}, ResultOf<void>::schema(),
           [](Session& s, const Args& a) -> Answer { api::core(s).setRegenCacheDir(a.get<std::string>(0)); return Json(nullptr); },
           ""});
    r.add({"session.setEmbedGeometryCache", false, {param<bool>("on", true)}, ResultOf<void>::schema(),
           [](Session& s, const Args& a) -> Answer { api::core(s).setEmbedGeometryCache(a.get<bool>(0)); return Json(nullptr); },
           "`setEmbedGeometryCache(on)` — Флаг сохранения сеанса (по умолчанию выключен; клиент задаёт его из настройки программы «Сохранять геометрию в файле», app-ux/files.md §10.6, ключ `save/embedGeometry`); не команда документа — без undo и ревизии"});
    r.add({"session.embedGeometryCache", true, {}, ResultOf<bool>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).embedGeometryCache()); },
           "`embedGeometryCache()` — Действующий флаг"});
    r.add({"session.undo", false, {}, ResultOf<Status>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).undo()); },
           "`undo()` — Переход к соседнему снимку (document.md §6); контекст редактирования: если перед командой открыт эскиз и фича с этим ID есть (типа `sketch`) в активном элементе восстановленного снимка — он остаётся открытым (undo в эскизе откатывает одну правку и не выходит из эскиза, даже если снимок записан до входа в него); иначе — контекст снимка; эскизы не решаются (снимок восстанавливается как есть) Ошибки: `UNDO_EMPTY` / `REDO_EMPTY`, `API_GROUP_OPEN`"});
    r.add({"session.redo", false, {}, ResultOf<Status>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).redo()); },
           ""});
    r.add({"session.mergeLastUndo", false, {param<std::string>("labelKey", true), param<std::string>("labelName", true)}, ResultOf<Status>::schema(),
           [](Session& s, const Args& a) -> Answer { return answer(api::core(s).mergeLastUndo(a.get<std::string>(0), a.get<std::string>(1))); },
           "`mergeLastUndo(labelKey, labelName)` — Последний шаг undo сливается с предыдущим: оба шага — один снимок (документ — текущий) с названием `{labelKey, params.name = labelName}`; ветка redo отбрасывается; ревизия не меняется (документ тот же). Поручения агента — один шаг undo (mcp.md §3.8) Ошибки: `UNDO_EMPTY` (меньше двух шагов), `API_GROUP_OPEN`"});
    r.add({"session.undoLabel", true, {}, ResultOf<std::optional<UndoLabel>>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).undoLabel()); },
           "`undoLabel()` — Название шага `{key, params}` или `null` (§2)"});
    r.add({"session.redoLabel", true, {}, ResultOf<std::optional<UndoLabel>>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).redoLabel()); },
           ""});
    r.add({"session.undoDepth", true, {}, ResultOf<size_t>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).undoDepth()); },
           "`undoDepth()` — Число шагов, которые можно отменить (позиция текущего снимка в истории undo, document.md §6); клиент запоминает её как точку отмены мастера восстановления привязок (app-ux/feature-panel.md §5.5в)"});
    r.add({"session.beginGroup", false, {param<std::string>("labelKey", true)}, ResultOf<void>::schema(),
           [](Session& s, const Args& a) -> Answer { api::core(s).beginGroup(a.get<std::string>(0)); return Json(nullptr); },
           "`beginGroup(labelKey)` — Команды между ними образуют один снимок с названием `labelKey` (ключ `undo.<…>`, задаёт клиент); вложенность допускается (учитывается внешняя группа); пустая группа снимка не создаёт. Внутри группы каждая команда всё равно увеличивает ревизию и вызывает `onDocumentChanged` Ошибки: `API_GROUP_OPEN` (undo/redo/open/new внутри группы), `API_NO_GROUP` (`endGroup` без `beginGroup`)"});
    r.add({"session.endGroup", false, {}, ResultOf<Status>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).endGroup()); },
           ""});
    r.add({"session.document", true, {}, ResultOf<DocumentInfo>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).document()); },
           "`document()` — Снимок описания текущей ревизии + `revision` + флаг «изменён». Снимок — сам неизменяемый документ истории отмен без копирования (document.md §6): пока документ не меняется, повторные вызовы дают тот же объект; изменение даёт новый, полученный раньше остаётся прежним, пока его держат"});
    r.add({"session.revision", true, {}, ResultOf<uint64_t>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).revision()); },
           "`revision()` — Как у `Core`"});
    r.add({"session.activeElement", true, {}, ResultOf<std::string>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).activeElement()); },
           "`activeElement() -> ElementId` — Запрос"});
    r.add({"session.editContext", true, {}, ResultOf<EditContext>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).editContext()); },
           "`editContext()` — `{sketch: featureId | null}` — открытый эскиз"});
    r.add({"session.regenResult", true, {}, ResultOf<PartResultPtr>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).regenResult()); },
           "`regenResult()` — Последний опубликованный `PartResult` (regen.md §2.3) с его ревизией (может отставать) или `null`"});
    r.add({"session.regenStats", true, {}, ResultOf<std::map<std::string, int>>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).regenStats()); },
           "`regenStats()` — `map<featureId, int>` — счётчики вычислителей с начала сеанса (regen.md §5.3)"});
    r.add({"session.regenTimings", true, {}, ResultOf<std::map<std::string, double>>::schema(),
           [](Session& s, const Args&) -> Answer { return answer(api::core(s).regenTimings()); },
           "`regenTimings()` — `map<featureId, double>` — длительность последнего вычисления фичи, мс (regen.md §5.3); диагностика"});
    r.add({"session.waitIdle", false, {param<int>("timeoutMs", true)}, ResultOf<bool>::schema(),
           [](Session& s, const Args& a) -> Answer { return answer(api::core(s).waitIdle(a.get<int>(0))); },
           "`waitIdle(timeoutMs) -> bool` — Ожидание завершения всех заданий рабочего потока для текущей ревизии; только для тестов, инструментов и потоков зеркал (§3 «Зеркало сеанса»: поток зеркала ждёт его регенерации; UI-поток его не вызывает)."});
    r.exclude("session.mirror", "in-process");
    r.exclude("session.mirrorOf", "in-process");
    r.exclude("session.runInUndoGroup", "callback");
    r.exclude("session.setRefHintWaitForTest", "test");
    r.exclude("session.setRegenCacheDir", "overload");
    r.exclude("session.setRegenDelayForTest", "test");
}

}
