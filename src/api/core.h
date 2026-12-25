// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/api_export.h"
#include "api/session_types.h"
#include "kernel/kernel_fwd.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {

class Session;

struct CONSTRUE_API_API SessionDeleter {
    void operator()(Session* s) const;
};

using SessionPtr = std::unique_ptr<Session, SessionDeleter>;

CONSTRUE_API_API SessionPtr createSession(const kernel::Kernel& k, Callbacks callbacks = {});
CONSTRUE_API_API SessionPtr createSession(std::unique_ptr<kernel::Kernel> k, Callbacks callbacks = {});

CONSTRUE_API_API void setHardwareFaultListener(std::function<void(const std::string& entry, const std::string& detail)> f);
CONSTRUE_API_API unsigned hardwareFaultCount();

inline constexpr int REGEN_THREADS_MAX = 4;
CONSTRUE_API_API void setRegenThreads(int n);
CONSTRUE_API_API int regenThreads();

class CONSTRUE_API_API Core {
public:
    explicit Core(Session& s);

    Status newDocument(const std::string& lengthUnit = "mm", const std::string& angleUnit = "deg");
    Status openDocument(const std::string& path, const std::optional<std::string>& linksFrom = std::nullopt);
    Status openRecovery(const std::string& copyPath, const std::optional<std::string>& originalPath,
                        const std::optional<std::string>& linksFrom = std::nullopt);
    std::vector<std::pair<std::string, std::string>> renamedOnOpen() const;
    std::string documentText();
    Status saveDocument(const std::optional<std::string>& path = std::nullopt);
    std::optional<std::string> path() const;
    Status rebuild();
    void setRegenCacheDir(const std::string& dir);
    void setRegenCacheDir(const std::string& dir, uint64_t maxBytes);
    void setEmbedGeometryCache(bool on);
    bool embedGeometryCache() const;

    Status undo();
    Status redo();
    Status mergeLastUndo(const std::string& labelKey, const std::string& labelName);
    std::optional<UndoLabel> undoLabel() const;
    std::optional<UndoLabel> redoLabel() const;
    size_t undoDepth() const;
    void beginGroup(const std::string& labelKey);
    Status endGroup();
    Status runInUndoGroup(const std::string& labelKey, const std::function<Status()>& steps);

    DocumentInfo document() const;
    uint64_t revision() const;
    std::string activeElement() const;
    EditContext editContext() const;
    PartResultPtr regenResult() const;
    std::map<std::string, int> regenStats() const;
    std::map<std::string, double> regenTimings() const;

    bool waitIdle(int timeoutMs);
    SessionPtr mirror() const;
    void mirrorOf(const Session& src);

    void setRegenDelayForTest(int ms);
    void setRefHintWaitForTest(int ms);

private:
    Session* s_;
};

CONSTRUE_API_API Core core(Session& s);
CONSTRUE_API_API const Core core(const Session& s);

}
