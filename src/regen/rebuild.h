// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/cancel.h"
#include "base_error/error.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/types.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "expr/variables.h"
#include "kernel/kernel_fwd.h"
#include "regen/frame_profile.h"
#include "regen/part_model.h"
#include "regen/regen_export.h"

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace construe::regen {

using CacheEntries = std::vector<std::pair<uint64_t, EvalPtr>>;

struct SubResultCounts {
    std::map<std::string, long long> computed;
    long long hits = 0;
};

class CONSTRUE_REGEN_API Rebuild {
public:
    explicit Rebuild(const kernel::Kernel& k);
    ~Rebuild();
    Rebuild(const Rebuild&) = delete;
    Rebuild& operator=(const Rebuild&) = delete;

    std::optional<PartResult> regenerate(const doc::Document& d, uint64_t revision, const Cancel* cancel = nullptr,
                                         bool countStats = true, const LinkMap* links = nullptr, const std::string& selfPath = {},
                                         const expr::VariableTable* vars = nullptr);

    std::optional<EvalPtr> evaluateFeature(const doc::Document& d, const doc::Feature& f, int featureIndex, const StatePtr& input,
                                           uint64_t inputKey, const expr::VariableTable& vars, const Cancel* cancel = nullptr);

    std::optional<frame::ProfileSection> profileSection(const doc::Document& d, const std::string& library, const std::string& row,
                                                        const Cancel* cancel = nullptr);

    const std::map<std::string, int>& stats() const;
    const std::map<std::string, double>& timings() const;
    void clearCache();
    long long drawingModelBuilds() const;
    void preload(const CacheEntries& entries);
    void startRecording();
    CacheEntries stopRecording();
    long long evaluations() const;
    long long parallelPasses() const;
    int parallelThreadsMax() const;
    SubResultCounts subResults() const;
    long long featurePasses() const;
    int featureThreadsMax() const;

    static uint64_t initialKey();
    static uint64_t evaluatorKey(const doc::Document& d, const doc::Feature& f, uint64_t inputKey, const expr::VariableTable& vars);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

inline constexpr int REGEN_THREADS_MAX = 4;
CONSTRUE_REGEN_API int defaultRegenThreads();
CONSTRUE_REGEN_API void setRegenThreads(int n);
CONSTRUE_REGEN_API int regenThreads();

CONSTRUE_REGEN_API Result<std::string> writeCacheEntries(const kernel::Kernel& k, const CacheEntries& entries);
CONSTRUE_REGEN_API Result<CacheEntries> readCacheEntries(const kernel::Kernel& k, std::string_view bytes);

}
