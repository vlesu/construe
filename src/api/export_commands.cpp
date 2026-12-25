// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api/session_state.h"

#include "api/errors.h"
#include "api/export_common.h"
#include "drawing_annotate/specs.h"
#include "doc/types.h"
#include "expr/variables.h"
#include "base_error/error.h"
#include "base_geom/math.h"
#include "regen/assembly_model.h"
#include "base_geom/approx.h"
#include "base_error/cancel.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "expr/expression.h"
#include "expr/quantity.h"
#include "kernel/kernel_fwd.h"
#include "kernel/operation_params.h"
#include "kernel/profile.h"
#include "kernel/projection.h"
#include "kernel/shape.h"
#include "regen/public_constants.h"
#include "regen/names.h"
#include "kernel/history.h"
#include "base_json/json.h"
#include "sheet/sheet_fwd.h"
#include "sketch/projection.h"
#include "sketch/result.h"
#include "regen/part_model.h"
#include "regen/frame_profile.h"
#include "sketch/sketch.h"
#include "regen/connections.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "sketch/formula_curve.h"
#include "solutions/solutions.h"

#include <chrono>
#include <filesystem>
#include <map>
#include <thread>

namespace construe::api {

Result<doc::Document> SessionState::exportDocument(const std::string& element) const {
    doc::Document d = doc();
    if (!element.empty()) {
        if (d.elementIndex(element) < 0) return notFound(element);
        d.activeElement() = element;
    }
    return d;
}

Result<PartResultPtr> SessionState::elementResult(const doc::Document& d) {
    PartResultPtr pr;
    if (d.activeElement() == doc().activeElement()) pr = regenResult();
    if (pr && pr->revision == revision_) return pr;
    regen::Rebuild rg(k_);
    auto r = rg.regenerate(d, revision_, nullptr, false, &links_, selfPath());
    if (!r) return Error("REGEN_CANCELLED");
    return PartResultPtr(std::make_shared<const regen::PartResult>(std::move(*r)));
}

namespace {

using OutputSnapshot = std::map<std::filesystem::path, std::filesystem::file_time_type>;

std::filesystem::path fsPath(const std::string& utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

OutputSnapshot outputSnapshot(const std::string& path) {
    namespace fs = std::filesystem;
    OutputSnapshot out;
    std::error_code ec;
    const fs::path p = fsPath(path);
    if (fs::is_directory(p, ec)) {
        for (const auto& e : fs::directory_iterator(p, ec))
            if (e.is_regular_file(ec)) out[e.path()] = fs::last_write_time(e.path(), ec);
    } else if (fs::is_regular_file(p, ec)) {
        out[p] = fs::last_write_time(p, ec);
    }
    return out;
}

void removeWritten(const std::string& path, const OutputSnapshot& before) {
    std::error_code ec;
    for (const auto& [f, t] : outputSnapshot(path)) {
        const auto it = before.find(f);
        if (it == before.end() || it->second != t) std::filesystem::remove(f, ec);
    }
}

}

ExportId SessionState::enqueueExportJob(std::function<Status(const Cancel*, exchange::Report&)> run, const std::string& path) {
    const ExportId id = "x" + std::to_string(nextExport_++);
    Job job;
    job.kind = Job::Kind::Export;
    job.cancel = std::make_shared<Cancel>();
    {
        std::lock_guard lk(exportMu_);
        exportCancels_[id] = job.cancel;
    }
    job.run = [this, id, path, run = std::move(run)](const Cancel* c) {
        const OutputSnapshot before = outputSnapshot(path);
        while (exportHold_ && !cancelled(c)) std::this_thread::sleep_for(std::chrono::milliseconds(5));
        Status s = okStatus();
        exchange::Report report;
        if (cancelled(c)) {
            s = Error("API_CANCELLED");
        } else {
            s = run(c, report);
            if (exportAfterRunHook_) exportAfterRunHook_(id);
            if (cancelled(c)) {
                removeWritten(path, before);
                s = Error("API_CANCELLED");
            }
        }
        {
            std::lock_guard lk(exportMu_);
            exportCancels_.erase(id);
            if (exportReports_.size() >= EXPORT_REPORTS_KEPT) exportReports_.erase(exportReports_.begin());
            if (exportStatuses_.size() >= EXPORT_REPORTS_KEPT) exportStatuses_.erase(exportStatuses_.begin());
            exportReports_[id] = std::move(report);
            exportStatuses_.insert_or_assign(id, s);
        }
        if (cb_.onExportFinished) cb_.onExportFinished(id, s);
    };
    runner_.enqueue(std::move(job));
    return id;
}

std::optional<exchange::Report> SessionState::exportReport(const ExportId& id) const {
    std::lock_guard lk(exportMu_);
    if (const auto it = exportReports_.find(id); it != exportReports_.end()) return it->second;
    return std::nullopt;
}

std::optional<Status> SessionState::exportStatus(const ExportId& id) const {
    std::lock_guard lk(exportMu_);
    if (const auto it = exportStatuses_.find(id); it != exportStatuses_.end()) return it->second;
    return std::nullopt;
}

Status SessionState::cancelExport(const ExportId& id) {
    std::lock_guard lk(exportMu_);
    if (const auto it = exportCancels_.find(id); it != exportCancels_.end()) it->second->requested = true;
    return okStatus();
}

ExportId SessionState::enqueueExport(doc::Document doc0, ExportWrite write, const std::string& path) {
    auto d = std::make_shared<const doc::Document>(std::move(doc0));
    const bool activeObject = d->activeElement() == doc().activeElement();
    const uint64_t rev = revision_;
    auto links = std::make_shared<const regen::LinkMap>(links_);
    return enqueueExportJob([this, d, rev, activeObject, links, self = selfPath(), write = std::move(write)](const Cancel* c, exchange::Report& report) -> Status {
        PartResultPtr pr;
        if (activeObject) {
            std::lock_guard lk(mu_);
            if (published_ && published_->revision == rev) pr = published_;
        }
        if (!pr) {
            auto r = regen_.regenerate(*d, rev, c, false, links.get(), self);
            if (!r) return Error("REGEN_CANCELLED");
            pr = std::make_shared<const regen::PartResult>(std::move(*r));
        }
        return write(*d, *pr, *links, report);
    }, path);
}

std::string SessionState::exportFileName(const std::string& element, const std::string& sheet) const {
    const auto info = document();
    const int i = info.document->elementIndex(element);
    if (i < 0) return "export";
    const doc::Element& el = info.document->elements()[size_t(i)];
    if (el.isSpecification() && !sheet.empty()) {
        const int page = drawing::specPageIndex(sheet);
        const auto pages = drawing::specificationPagesOf(specContent(el), el);
        if (page >= 0 && page < int(pages.size()) && pages.size() > 1)
            return sanitizeFileName(drawing::exportFileStem(*info.document, el) + " " + doc::nameBase("sheet") + std::to_string(page + 1));
    }
    if (const int si = el.sheetIndex(sheet); !sheet.empty() && si >= 0 && el.sheets().size() > 1)
        return sanitizeFileName(drawing::exportFileStem(*info.document, el) + " " + el.sheets()[size_t(si)].name());
    return sanitizeFileName(drawing::exportFileStem(*info.document, el));
}

void SessionState::syncBeforeExport() {
    runSyncHooks(SyncPoint::Export);
    syncAssemblyPositions();
    loadLinks();
}

}
