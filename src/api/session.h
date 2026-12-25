// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/session_types.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::kernel {
class Kernel;
}

namespace construe::api {

class SessionState;

class ExportApi;
class CatalogsApi;
class SolutionsApi;
class ExchangeApi;
class LibraryApi;
class ReconstructApi;

class Session {
public:
    explicit Session(const kernel::Kernel& k, Callbacks callbacks = {});
    Session(std::unique_ptr<kernel::Kernel> owned, Callbacks callbacks = {});
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    ExportApi exportApi();
    const ExportApi exportApi() const;
    CatalogsApi catalogsApi();
    const CatalogsApi catalogsApi() const;
    SolutionsApi solutionsApi();
    const SolutionsApi solutionsApi() const;
    ExchangeApi exchangeApi();
    const ExchangeApi exchangeApi() const;
    LibraryApi libraryApi();
    const LibraryApi libraryApi() const;
    ReconstructApi reconstructApi();
    const ReconstructApi reconstructApi() const;

    Status newDocument(const std::string& lengthUnit = "mm", const std::string& angleUnit = "deg");
    Status openDocument(const std::string& path, const std::optional<std::string>& linksFrom = std::nullopt);
    Status openRecovery(const std::string& copyPath, const std::optional<std::string>& originalPath,
                        const std::optional<std::string>& linksFrom = std::nullopt);
    const std::vector<std::pair<std::string, std::string>>& renamedOnOpen() const;
    std::string documentText();
    Status saveDocument(const std::optional<std::string>& path = std::nullopt);
    Status rebuild();
    std::optional<std::string> path() const;
    void setRegenCacheDir(const std::string& dir);
    void setRegenCacheDir(const std::string& dir, uint64_t maxBytes);
    void setEmbedGeometryCache(bool on);
    bool embedGeometryCache() const;
    Status undo();
    Status redo();
    Status mergeLastUndo(const std::string& labelKey, const std::string& labelName);
    std::optional<UndoLabel> undoLabel() const;
    std::optional<UndoLabel> redoLabel() const;
    void beginGroup(const std::string& labelKey);
    Status endGroup();
    std::string activeElement() const;
    DocumentInfo document() const;
    PartResultPtr regenResult() const;
    std::map<std::string, int> regenStats() const;
    std::map<std::string, double> regenTimings() const;
    EditContext editContext() const;
    size_t undoDepth() const;
    bool waitIdle(int timeoutMs);
    void setRegenDelayForTest(int ms);
    void setRefHintWaitForTest(int ms);
    uint64_t revision() const;
    Status runInUndoGroupForTest(const std::string& labelKey, const std::function<Status()>& steps);
    Status runInUndoGroup(const std::string& labelKey, const std::function<Status()>& steps);
    std::unique_ptr<Session> mirror() const;
    void mirrorOf(const Session& src);

private:
    friend SessionState& stateOf(Session& s);

    std::unique_ptr<SessionState> st_;
};

}
