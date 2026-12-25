// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api/core.h"
#include "api/errors.h"
#include "api/model_lookup.h"
#include "api/theme_host.h"
#include "api_drawing/projection_cache.h"
#include "doc/model.h"
#include "drawing_annotate/dimensioning.h"
#include "drawing_annotate/specs.h"
#include "drawing_annotate/view_objects.h"
#include "drawing_views/graphics.h"
#include "io_sheet/sheet_files.h"
#include "regen/assembly_model.h"
#include "regen/part_model.h"

#include <atomic>
#include <functional>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace construe::api_drawing {

using namespace construe::api;

using DrawingModels = std::map<std::string, regen::DrawingModel>;

struct UndimEntry {
    uint64_t revision = 0;
    std::shared_ptr<const void> models;
    std::string general, annotations, room;
    std::map<std::string, regen::DrawingModel> deps;
    std::optional<std::vector<drawing::DimensionPreview>> dims;
    std::optional<std::vector<drawing::MarkPreview>> marks;
};
struct UndimCache {
    uint64_t presentation = 0;
    std::shared_ptr<const void> models;
    std::map<std::string, UndimEntry> entries;
};

struct SheetCache {
    uint64_t revision = 0;
    std::shared_ptr<const void> models;
    std::string element;
    uint64_t projections = 0;
    uint64_t links = 0;
    uint64_t presentation = 0;
    std::map<std::string, drawing::SheetGraphics> sheets;
};

struct DrawingData : ThemeData {
    mutable std::mutex mu;
    std::shared_ptr<const DrawingModels> drawingModels;
    mutable ProjectionCache projCache;
    mutable std::mutex undimMu;
    mutable UndimCache undimCache;
    mutable std::atomic<int> undimComputed{0};
    mutable std::mutex sheetMu;
    mutable SheetCache sheetCache;
    mutable std::atomic<int> sheetsComposed{0};
    std::vector<Error> drawingWarnings;
    exchange::SheetFileOptions sheetFileOptions;
    std::string drawingNameTemplate = "Чертёж {name}";
    std::string cutPlanNameTemplate = "План реза — {name}";
    std::string memoDocument;
};

DrawingData& drawingData(Session& s);

void installDrawingHooks();

uint64_t presentationGeneration();
void presentationChanged();

size_t drawingThreads();
void setDrawingThreads(size_t n);

class DrawingHost {
public:
    explicit DrawingHost(Session& s);

    Session& session_;
    ThemeHost host_;
    DrawingData& data_;
    const kernel::Kernel& k_;
    std::mutex& mu_;
    std::shared_ptr<const DrawingModels>& drawingModels_;
    ProjectionCache& projCache_;
    std::mutex& undimMu_;
    UndimCache& undimCache_;
    std::atomic<int>& undimComputed_;
    std::mutex& sheetMu_;
    SheetCache& sheetCache_;
    std::atomic<int>& sheetsComposed_;
    std::vector<Error>& drawingWarnings_;
    exchange::SheetFileOptions& sheetFileOptions_;
    std::string& drawingNameTemplate_;
    std::string& cutPlanNameTemplate_;

    const doc::Document& doc() const;
    uint64_t revision() const { return host_.revision(); }
    uint64_t linksEpoch() const { return host_.linksEpoch(); }
    const regen::LinkMap& links() const { return host_.links(); }
    std::string selfPath() const { return host_.selfPath(); }
    PartResultPtr regenResult() const { return host_.result(); }
    Status checkNoDrag() const { return host_.checkNoDrag(); }
    Status requireDrawing() const;
    Status commit(doc::Document nd, const std::string& labelKey, std::vector<std::string> touchedSketches = {},
                  const std::string& subject = {});
    Result<PartResultPtr> elementResult(const doc::Document& d) { return host_.elementResult(d); }
    ExportId enqueueExportJob(ExportJob run, const std::string& path) { return host_.enqueueExportJob(std::move(run), path); }
    const doc::Element* modelOf(const std::string& file, const std::string& element) const;
    Result<std::string> addDrawing();
    Status renameDrawing(const std::string& id, const std::string& name);
    regen::LinkMap linksOf(const doc::Document& d) const;

    template <typename T>
    Result<T> inGroup(const std::string& labelKey, const std::function<Result<T>()>& steps) {
        std::optional<Result<T>> out;
        Status s = core(session_).runInUndoGroup(labelKey, [&]() -> Status {
            out.emplace(steps());
            return out->ok() ? okStatus() : Status(out->error());
        });
        if (!out) return s.error();
        return std::move(*out);
    }
    Result<std::string> outputPath(const std::string& p) const { return host_.outputPath(p); }

    Status prepareViewPlane(Json& view, const Json& def) const;
    Result<regen::StatePtr> viewModelStateNow(const std::string& file, const std::string& element, bool exploded,
                                              const std::string& view = {}) const;
    drawing::SpecDrawingFiles specDrawingFiles() const;
    drawing::LinkedDocs specLinkedDocs() const;
    regen::StatePtr specAssemblyState(const doc::Element& spec) const;
    drawing::SpecContent specContent(const doc::Element& spec) const;
    void fillSpecZones(drawing::SpecContent& c, const doc::Element& spec) const;

private:
    mutable std::list<std::shared_ptr<const doc::Document>> held_;
};

bool followViewPlanes(Session& s);

bool precomputeSheets(const kernel::Kernel& k, ProjectionCache& cache, const doc::Document& d,
                      const std::shared_ptr<const DrawingModels>& ms, const std::string& self, const Cancel* c,
                      const regen::LinkMap* links);

bool precomputeDrawing(Session& s, const doc::Document& d, const regen::PartResult& r, const std::string& self, const Cancel* c);

}
