// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_freecad/freecad.h"
#include "api/core.h"
#include "api/theme_host.h"
#include "api/units.h"
#include "regen/assembly_model.h"
#include "doc/document_io.h"
#include "doc/element_copy.h"
#include "fcstd/file.h"
#include "io_mesh/atomic_file.h"
#include "regen/part_model.h"
#include "regen/results.h"
#include "doc/naming.h"

#include "api/errors.h"
#include "base_util/files.h"
#include "version/version.h"

#include <filesystem>
#include <functional>
#include <set>

namespace construe::api_exchange_freecad {

namespace {

std::string withoutExtension(const std::string& path) {
    const std::filesystem::path p = u8path(path);
    return u8str(p.parent_path() / p.stem());
}

bool exists(const std::string& path) {
    std::error_code ec;
    return std::filesystem::exists(u8path(path), ec);
}

std::string documentPathFor(const std::string& fcstdPath, std::set<std::string>& taken) {
    const std::string base = withoutExtension(fcstdPath);
    std::string out = base + ".construe";
    for (int n = 2; exists(out) || taken.count(out); ++n) out = base + " (" + std::to_string(n) + ").construe";
    taken.insert(out);
    return out;
}

struct LinkedImport {
    std::string path;
    std::map<std::string, std::string> elementOf;
    std::map<std::string, fcstd::FcPlacement> solids;
    std::shared_ptr<fcstd::FileHandle> file;
    std::shared_ptr<doc::Document> document;
};

exchange::ReportEntry fileEntry(const std::string& file, const std::string& written, const std::string& reason = {}) {
    exchange::ReportEntry e{file, fileNameU8(file), "file", reason.empty() ? exchange::ReportKind::Transferred : exchange::ReportKind::Skipped,
                         {}, written};
    if (!reason.empty()) e.reasons.push_back(reason);
    return e;
}

std::string libraryFileStem(const doc::Document& copy, const std::string& ref) {
    std::string name = copy.elements().empty() ? std::string() : copy.elements().front().name();
    if (name.empty()) name = ref.substr(ref.find(':') + 1);
    for (char& ch : name)
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') ch = '_';
    return name;
}

}

Freecad::Freecad(Session& s) : s_(&s) {}

Freecad of(Session& s) {
    return Freecad(s);
}

const Freecad of(const Session& s) {
    return Freecad(const_cast<Session&>(s));
}

Result<FcstdReport> Freecad::openFcstd(const std::string& path, const FcstdOpenOptions& options) {
    auto p = prepareOpenFcstd(path, nullptr, options);
    if (!p) return p.error();
    return applyOpenFcstd(std::move(*p));
}

Result<std::vector<FcstdLinkedFile>> Freecad::fcstdLinkedFiles(const std::string& path) const {
    auto fc = fcstd::openFcstdFile(path);
    if (!fc) return fc.error();
    std::vector<FcstdLinkedFile> out;
    std::set<std::string> seen = {absoluteU8(path)};
    std::function<void(const fcstd::FcstdFile&, const std::string&)> walk = [&](const fcstd::FcstdFile& d, const std::string& owner) {
        for (const auto& f : fcstd::linkedFcstdFiles(d)) {
            const std::string abs = regen::linkPath(regen::parentDir(owner), f);
            if (!seen.insert(abs).second) continue;
            auto sub = fcstd::openFcstdFile(abs);
            out.push_back({f, abs, sub.ok()});
            if (sub) walk(**sub, abs);
        }
    };
    walk(**fc, absoluteU8(path));
    return out;
}

Result<FcstdPrepared> Freecad::prepareOpenFcstd(const std::string& path, const Cancel* cancel, const FcstdOpenOptions& options) const {
    if (ThemeHost(*s_).groupOpen()) return apiError("API_GROUP_OPEN");
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (cancelled(cancel)) return Error("API_CANCELLED");
    auto fc = fcstd::openFcstdFile(path);
    if (!fc) return fc.error();
    if (cancelled(cancel)) return Error("API_CANCELLED");
    if (!options.linked) {
        auto imp = fcstd::importFile(**fc, ThemeHost(*s_).kernel());
        if (!imp) return imp.error();
        if (cancelled(cancel)) return Error("API_CANCELLED");
        return FcstdPrepared{std::move(*imp), {}, {}};
    }

    FcstdPrepared out;
    std::set<std::string> taken;
    std::map<std::string, LinkedImport> done;
    std::set<std::string> visiting, failed;
    std::vector<exchange::ReportEntry> linkedReport;
    const std::string mainAbs = absoluteU8(path), mainDir = regen::parentDir(mainAbs);
    auto importWith = [&](const fcstd::FcstdFile& d, const std::string& owner, const std::string& written) {
        fcstd::ImportParams o;
        o.resolveLink = [&, owner, written](const std::string& file, const std::string& object) -> std::optional<fcstd::ResolvedLink> {
            auto it = done.find(regen::linkPath(regen::parentDir(owner), file));
            if (it == done.end()) return std::nullopt;
            auto el = it->second.elementOf.find(object);
            if (el == it->second.elementOf.end()) return std::nullopt;
            fcstd::ResolvedLink le;
            le.file = relativeU8(it->second.path, regen::parentDir(written));
            le.element = el->second;
            if (auto s = it->second.solids.find(object); s != it->second.solids.end()) le.solid = true, le.placement = s->second;
            return le;
        };
        auto sources = [&, owner](const std::string& file) -> std::optional<fcstd::LinkedSource> {
            auto it = done.find(regen::linkPath(regen::parentDir(owner), file));
            if (it == done.end() || !it->second.file || !it->second.document) return std::nullopt;
            return fcstd::LinkedSource{it->second.file->get(), it->second.document.get()};
        };
        return fcstd::importFileLinked(d, ThemeHost(*s_).kernel(), o, sources);
    };
    std::function<void(const fcstd::FcstdFile&, const std::string&)> visit = [&](const fcstd::FcstdFile& d, const std::string& owner) {
        for (const auto& f : fcstd::linkedFcstdFiles(d)) {
            const std::string abs = regen::linkPath(regen::parentDir(owner), f);
            const std::string shown = relativeU8(abs, mainDir);
            if (abs == mainAbs || visiting.count(abs)) {
                linkedReport.push_back(fileEntry(shown, {}, "externalCycle:" + shown));
                continue;
            }
            if (done.count(abs) || failed.count(abs)) continue;
            auto sub = fcstd::openFcstdFile(abs);
            if (!sub) {
                failed.insert(abs);
                linkedReport.push_back(fileEntry(shown, {}, "externalFile:" + shown));
                continue;
            }
            visiting.insert(abs);
            visit(**sub, abs);
            visiting.erase(abs);
            const std::string written = documentPathFor(abs, taken);
            auto imp = importWith(**sub, abs, written);
            if (!imp) {
                failed.insert(abs);
                linkedReport.push_back(fileEntry(shown, {}, "externalFile:" + shown));
                continue;
            }
            LinkedImport li{written, imp->elementOf, {}, nullptr, std::make_shared<doc::Document>(imp->document)};
            for (const auto& [object, element] : imp->elementOf)
                if (const auto ob = fcstd::objectInfo(**sub, object); ob && ob->type != "PartDesign::Body" && ob->type != "Assembly::AssemblyObject")
                    if (const auto pl = fcstd::propertyPlacement(**sub, object, "Placement")) li.solids[object] = *pl;
            li.file = std::make_shared<fcstd::FileHandle>(std::move(*sub));
            done[abs] = li;
            linkedReport.push_back(fileEntry(shown, written));
            for (auto& e : imp->report) linkedReport.push_back(std::move(e));
            out.writes.push_back({written, std::move(imp->document)});
        }
    };
    visit(**fc, mainAbs);
    if (cancelled(cancel)) return Error("API_CANCELLED");
    out.mainPath = documentPathFor(mainAbs, taken);
    auto imp = importWith(**fc, mainAbs, out.mainPath);
    if (!imp) return imp.error();
    for (auto& e : linkedReport) imp->report.push_back(std::move(e));
    out.import = std::move(*imp);
    if (cancelled(cancel)) return Error("API_CANCELLED");
    return out;
}

Result<FcstdReport> Freecad::applyOpenFcstd(FcstdPrepared prepared) {
    if (ThemeHost(*s_).groupOpen()) return apiError("API_GROUP_OPEN");
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (!prepared.mainPath.empty()) {
        prepared.writes.push_back({prepared.mainPath, std::move(prepared.import.document)});
        for (auto& [file, d] : prepared.writes) {
            d.savedBy() = doc::SavedBy{"construe", construe::version::number()};
            if (auto s = exchange::writeFileAtomic(file, doc::serialize(d)); !s) return s.error();
        }
        if (auto s = api::core(*s_).openDocument(prepared.mainPath); !s) return s.error();
        return FcstdReport{std::move(prepared.import.report)};
    }
    ThemeHost(*s_).replaceDocument(std::move(prepared.import.document));
    return FcstdReport{std::move(prepared.import.report)};
}

Result<FcstdReport> Freecad::exportFcstd(const std::string& path0, const std::optional<std::string>& element) {
    auto out = ThemeHost(*s_).outputPath(path0);
    if (!out) return out.error();
    ThemeHost(*s_).syncBeforeExport();
    auto p = prepareExportFcstd(*out, element);
    if (!p) return p.error();
    return applyExportFcstd(std::move(*p));
}

Result<FcstdReport> Freecad::applyExportFcstd(FcstdExportPrepared prepared) {
    for (const auto& [file, bytes] : prepared.files)
        if (auto s = exchange::writeFileAtomic(file, bytes); !s) return s.error();
    return FcstdReport{std::move(prepared.report)};
}

Result<FcstdExportPrepared> Freecad::prepareExportFcstd(const std::string& path, const std::optional<std::string>& element,
                                                        const Cancel* cancel) const {
    if (cancelled(cancel)) return Error("API_CANCELLED");
    const doc::Document& d = (*ThemeHost(*s_).document());
    if (element && d.elementIndex(*element) < 0) return notFound(*element);
    const std::string outDir = regen::parentDir(absoluteU8(path));
    const std::string mainName = fileStem(path);
    std::map<std::string, std::pair<std::string, std::map<std::string, std::string>>> written;
    std::set<std::string> names = {mainName}, visiting;
    std::vector<exchange::ReportEntry> linkedReport;
    std::vector<std::pair<std::string, std::string>> files;
    bool stopped = false;
    std::function<std::optional<std::pair<std::string, std::string>>(const std::string&, const std::string&, const std::string&)> object;
    std::function<void(const doc::Document&, const std::string&, const std::string&)> exportRefs =
        [&](const doc::Document& owner, const std::string& ownerPath, const std::string& only) {
        std::vector<std::string> refs;
        for (const auto& el : owner.elements())
            for (const auto& in : el.instances())
                if (only.empty() || el.id() == only)
                if (!in.refFile().empty() && std::find(refs.begin(), refs.end(), in.refFile()) == refs.end())
                    refs.push_back(in.refFile());
        for (const auto& ref : refs) {
            if (stopped) return;
            const bool library = doc::isLibraryRef(ref);
            const std::string abs = library ? regen::linkKey(&ThemeHost(*s_).links(), ownerPath, ref)
                                            : regen::linkPath(regen::parentDir(ownerPath), ref);
            if (written.count(abs) || visiting.count(abs)) continue;
            auto ld = ThemeHost(*s_).links().find(abs);
            if (ld == ThemeHost(*s_).links().end() || ld->second.error || !ld->second.doc) continue;
            const auto& ldoc = *static_cast<const doc::Document*>(ld->second.doc);
            visiting.insert(abs);
            exportRefs(ldoc, abs, {});
            visiting.erase(abs);
            const std::string stem = library ? libraryFileStem(ldoc, ref) : fileStem(abs);
            std::string name = stem;
            for (int n = 2; names.count(name); ++n) name = stem + "_" + std::to_string(n);
            fcstd::ExportParams o;
            o.links = &ThemeHost(*s_).links();
            o.selfPath = abs;
            o.externalObject = [&, abs](const std::string& r, const std::string& el) { return object(abs, r, el); };
            o.cancel = cancel;
            auto x = fcstd::exportFile(ldoc, ThemeHost(*s_).kernel(), o);
            if (!x && x.error().code == "API_CANCELLED") { stopped = true; return; }
            if (!x) continue;
            names.insert(name);
            const std::string file = name + ".FCStd";
            written[abs] = {file, x->objectOfElement};
            files.push_back({u8str(u8path(outDir) / u8path(file)), std::move(x->bytes)});
            linkedReport.push_back(fileEntry(ref, file));
            for (auto& e : x->report) linkedReport.push_back(std::move(e));
        }
    };
    object = [&](const std::string& ownerPath, const std::string& ref, const std::string& el) -> std::optional<std::pair<std::string, std::string>> {
        auto it = written.find(doc::isLibraryRef(ref) ? regen::linkKey(&ThemeHost(*s_).links(), ownerPath, ref)
                                                      : regen::linkPath(regen::parentDir(ownerPath), ref));
        if (it == written.end()) return std::nullopt;
        auto ob = it->second.second.find(el);
        if (ob == it->second.second.end() || ob->second.empty()) return std::nullopt;
        return std::make_pair(it->second.first, ob->second);
    };
    const auto selfPath = ThemeHost(*s_).path();
    const std::string selfFile = selfPath ? absoluteU8(*selfPath) : std::string();
    if (!selfFile.empty()) exportRefs(d, selfFile, element.value_or(std::string()));
    fcstd::ExportParams o;
    o.element = element.value_or(std::string());
    o.links = &ThemeHost(*s_).links();
    o.selfPath = selfFile;
    if (!selfFile.empty()) o.externalObject = [&](const std::string& r, const std::string& el) { return object(selfFile, r, el); };
    o.cancel = cancel;
    if (stopped || cancelled(cancel)) return Error("API_CANCELLED");
    auto r = fcstd::exportFile(d, ThemeHost(*s_).kernel(), o);
    if (!r) return r.error();
    if (cancelled(cancel)) return Error("API_CANCELLED");
    FcstdExportPrepared out;
    out.files = std::move(files);
    out.files.push_back({path, std::move(r->bytes)});
    out.report = std::move(r->report);
    for (auto& e : linkedReport) out.report.push_back(std::move(e));
    return out;
}

namespace {
bool isComponentKind(const std::string& kind) { return kind == "part" || kind == "body" || kind == "assembly"; }
}

Result<std::vector<ElementSummary>> Freecad::fcstdElements(const std::string& path) const {
    auto fc = fcstd::openFcstdFile(path);
    if (!fc) return fc.error();
    auto imp = fcstd::importFile(**fc, ThemeHost(*s_).kernel());
    if (!imp) return imp.error();
    std::vector<ElementSummary> out;
    for (const auto& e : imp->document.elements())
        if (isComponentKind(e.kind())) out.push_back({e.id(), e.name(), e.kind()});
    return out;
}

Result<FcstdInsert> Freecad::insertFromFcstd(const std::string& path, const std::string& element,
                                             const std::optional<std::array<double, 3>>& position) {
    if (ThemeHost(*s_).groupOpen()) return apiError("API_GROUP_OPEN");
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (ThemeHost(*s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *ThemeHost(*s_).editContext().sketch);
    auto fc = fcstd::openFcstdFile(path);
    if (!fc) return fc.error();
    auto imp = fcstd::importFile(**fc, ThemeHost(*s_).kernel());
    if (!imp) return imp.error();
    const int si = imp->document.elementIndex(element);
    if (si < 0) return notFound(element);
    if (!isComponentKind(imp->document.elements()[size_t(si)].kind())) return Error("API_NOT_COMPONENT").with("id", element);
    const bool intoAssembly = (*ThemeHost(*s_).document()).active().isAssembly();
    if (intoAssembly) ThemeHost(*s_).syncBeforeExport();
    doc::CopyOptions o;
    o.roots = {element};
    o.copyDependencies = true;
    o.rebase = [](const std::string& file) -> std::optional<std::string> { return file; };
    o.convertUnits = [](std::string& text, doc::ExprDim dim, const doc::Document& from, const doc::Document& to) {
        convertUnitless(text, dim, from, to);
    };
    auto r = doc::copyElements((*ThemeHost(*s_).document()), imp->document, o);
    if (!r) return r.error();
    doc::Document nd = std::move(r->document);
    FcstdInsert out;
    out.element = r->roots.at(0);
    out.entries = std::move(imp->report);
    std::string subject = out.element;
    if (intoAssembly) {
        doc::Instance in;
        in.id() = doc::allocate(nd, doc::IdKind::Instance);
        in.refElement() = out.element;
        ThemeHost(*s_).placeNewInstance(nd.active(), in, nd.elements()[size_t(nd.elementIndex(out.element))].name(), position);
        out.instance = subject = in.id();
        nd.active().instances().push_back(in);
    } else {
        nd.activeElement() = out.element;
    }
    if (auto s = ThemeHost(*s_).commit(std::move(nd), "undo.insertFromFcstd", CommitOptions{.subject = subject}); !s) return s.error();
    return out;
}

}
