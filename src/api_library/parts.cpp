// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_library/parts.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "doc/library_standard.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/table_text.h"
#include "drawing_views/view_edit.h"
#include "kernel/kernel_tessellation.h"
#include "kernel/tessellation.h"
#include "library/catalog.h"
#include "library/package.h"
#include "library/texts.h"
#include "regen/assembly_model.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "regen/results.h"
#include "solutions/solutions.h"

#include <algorithm>
#include <set>
#include <utility>

namespace construe::api_library {

using api::ThemeHost;

namespace {

Status requireAssembly(const Session& s) {
    const auto d = ThemeHost(const_cast<Session&>(s)).document();
    if (!d->active().isAssembly()) return api::notAssembly(d->active().id());
    return okStatus();
}

Status commitDocument(Session& s, doc::Document nd, const std::string& labelKey, const std::string& subject = {}) {
    api::CommitOptions o;
    o.subject = subject;
    return ThemeHost(s).commit(std::move(nd), labelKey, o);
}

const doc::LibraryPart* instanceLibraryPart(const doc::Document& d, const std::string& id) {
    if (!d.active().isAssembly()) return nullptr;
    for (const auto& in : d.active().instances())
        if (in.id() == id && doc::isLibraryRef(in.refFile())) return d.libraryPart(doc::libraryRefId(in.refFile()));
    return nullptr;
}

}

Parts::Parts(Session& s) : s_(&s) {}

Parts partsOf(Session& s) {
    return Parts(s);
}

const Parts partsOf(const Session& s) {
    return Parts(const_cast<Session&>(s));
}

std::vector<size_t> Parts::librarySearch(const std::string& query) const { return library::search(*ThemeHost(*s_).libraryCatalog(), query, &ThemeHost(*s_).libraryTranslations()); }

Result<Json> Parts::librarySections(const std::string& section, size_t offset, size_t limit) const {
    return library::agentSections(*ThemeHost(*s_).libraryCatalog(), section, offset, limit, &ThemeHost(*s_).libraryTranslations());
}

Json Parts::libraryFind(const std::string& query, const std::string& section, size_t offset, size_t limit) const {
    return library::agentSearch(*ThemeHost(*s_).libraryCatalog(), query, section, offset, limit, &ThemeHost(*s_).libraryTranslations());
}

Result<Json> Parts::libraryElement(const std::string& id, size_t offset, size_t limit) const {
    return library::agentElement(*ThemeHost(*s_).libraryCatalog(), id, offset, limit, &ThemeHost(*s_).libraryTranslations());
}

std::optional<std::string> Parts::librarySearchRow(size_t item, const std::string& query) const {
    const auto c = ThemeHost(*s_).libraryCatalog();
    if (item >= c->items.size()) return std::nullopt;
    return library::searchRow(c->items[item], query);
}

std::map<std::string, std::vector<bool>> Parts::libraryOptionAvailability(const std::string& packageId, const std::string& size,
                                                                              const std::string& standard) const {
    std::map<std::string, std::vector<bool>> out;
    const auto c = ThemeHost(*s_).libraryCatalog();
    const library::CatalogItem* item = c->find(packageId);
    if (!item) return out;
    const auto row = library::copyRowFor(*item, size, standard);
    if (!row) return out;
    for (const auto& o : item->package.description.options) {
        auto& v = out[o.variable];
        for (const auto& x : o.values) v.push_back(library::optionAvailable(item->package, *row, x));
    }
    return out;
}

std::optional<std::string> Parts::libraryKeptSize(const std::string& fromPackage, const std::string& size, const std::string& toPackage,
                                                      const std::vector<size_t>& rows) const {
    const auto c = ThemeHost(*s_).libraryCatalog();
    const library::CatalogItem* from = c->find(fromPackage);
    const library::CatalogItem* to = c->find(toPackage);
    if (!from || !to) return std::nullopt;
    const auto i = library::keptSize(from->package, size, to->package, rows);
    if (!i) return std::nullopt;
    return to->package.sizes.rows[*i].name;
}

Result<std::string> Parts::insertLibraryPart(const std::string& packageId, const std::string& size,
                                               const std::optional<std::array<double, 3>>& position, const std::string& standardIn,
                                               const std::map<std::string, std::string>& options) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (auto s = requireAssembly(*s_); !s) return s.error();
    ThemeHost(*s_).syncBeforeCommand();
    const auto cat = ThemeHost(*s_).libraryCatalog();
    const library::CatalogItem* item = cat->find(packageId);
    if (!item) return notFound(packageId);
    doc::LibraryPart lp = library::embed(item->package);
    ThemeHost(*s_).fillLibraryTitles(lp);
    const auto st = library::resolveStandard(lp, standardIn);
    if (!st.value) return Error("API_INVALID_ARGUMENT").with("name", std::string("standard")).with("allowed", st.allowed);
    const std::string& standard = *st.value;
    const auto row = library::copyRowFor(*item, size, standard);
    if (!row) return row.error();
    auto overrides = library::optionOverrides(item->package, *row, options);
    if (!overrides) return overrides.error();
    if (!doc::libraryStandardFits(lp, standard, *row)) return Error("API_INVALID_ARGUMENT").with("name", std::string("standard"));
    doc::Document nd = *ThemeHost(*s_).document();
    if (!nd.libraryPart(lp.id)) nd.libraryParts().push_back(lp);
    const doc::Document& copy = *nd.libraryPart(lp.id)->document;
    doc::Instance in;
    in.libraryStandard() = standard;
    in.id() = doc::allocate(nd, doc::IdKind::Instance);
    in.refFile() = doc::libraryRef(lp.id);
    in.refElement() = item->package.element;
    in.variantRows() = {{nd.libraryPart(lp.id)->sizesTable, *row}};
    in.overrides() = *overrides;
    in.flexible() = copy.elementIndex(in.refElement()) >= 0 && copy.elements()[size_t(copy.elementIndex(in.refElement()))].isAssembly();
    ThemeHost(*s_).placeNewInstance(nd.active(), in, ThemeHost(*s_).libraryText(copy.elements()[size_t(copy.elementIndex(in.refElement()))].name()), position);
    const std::string id = in.id();
    nd.active().instances().push_back(in);
    if (auto s = commitDocument(*s_, std::move(nd), "undo.insertLibraryPart", id); !s) return s.error();
    return id;
}

Status Parts::setLibraryStandard(const std::string& instance, const std::string& standardIn) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (auto s = requireAssembly(*s_); !s) return s.error();
    doc::Document nd = *ThemeHost(*s_).document();
    for (auto& in : nd.active().instances()) {
        if (in.id() != instance) continue;
        if (!doc::isLibraryRef(in.refFile())) return Error("API_NOT_LIBRARY_INSTANCE").with("id", instance);
        const doc::LibraryPart* lp = nd.libraryPart(doc::libraryRefId(in.refFile()));
        if (!lp) return Error("API_INVALID_ARGUMENT").with("name", std::string("standard"));
        const auto st = library::resolveStandard(*lp, standardIn);
        if (!st.value) return Error("API_INVALID_ARGUMENT").with("name", std::string("standard")).with("allowed", st.allowed);
        const std::string& standard = *st.value;
        if (in.libraryStandard() == standard) return okStatus();
        if (const doc::VariantTable* t = lp->document ? lp->document->variantTable(lp->sizesTable) : nullptr) {
            std::vector<std::string> all;
            for (const auto& v : t->variants) all.push_back(v.name);
            const auto allowed = lp->rowsFor(standard, all);
            auto cur = std::find_if(in.variantRows().begin(), in.variantRows().end(), [&](const auto& r) { return r.table == lp->sizesTable; });
            const std::string current = cur != in.variantRows().end() ? cur->row : t->active;
            if (!allowed.empty() && std::find(allowed.begin(), allowed.end(), current) == allowed.end()) {
                std::string next = std::find(allowed.begin(), allowed.end(), t->active) != allowed.end() ? t->active : allowed.front();
                const auto cat = ThemeHost(*s_).libraryCatalog();
                const library::CatalogItem* item = cat->find(lp->package);
                if (item && item->package.fingerprint == lp->fingerprint) {
                    const library::Package& p = item->package;
                    auto keysOf = [&](const std::string& name) {
                        std::vector<std::string> k;
                        const library::SizeRow* r = library::findRow(p, name);
                        for (const auto& kv : p.description.keyVariables)
                            if (r) {
                                const std::string& c = r->values[size_t(p.sizes.column(kv))];
                                const size_t a = c.find_first_not_of(" \t"), b = c.find_last_not_of(" \t");
                                k.push_back(a == std::string::npos ? std::string() : c.substr(a, b - a + 1));
                            }
                        return k;
                    };
                    const auto want = keysOf(current);
                    for (const auto& a : allowed)
                        if (!want.empty() && keysOf(a) == want) {
                            next = a;
                            break;
                        }
                }
                if (cur != in.variantRows().end()) cur->row = next;
                else in.variantRows().push_back({lp->sizesTable, next});
            }
        }
        if (!doc::libraryStandardFits(*lp, standard, doc::libraryInstanceRow(*lp, in)))
            return Error("API_INVALID_ARGUMENT").with("name", std::string("standard"));
        in.libraryStandard() = standard;
        if (auto s = commitDocument(*s_, std::move(nd), "undo.setLibraryStandard", instance); !s) return s.error();
        return okStatus();
    }
    return notFound(instance);
}

Status Parts::setLibraryNoSection(const std::string& instance, bool on) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (auto s = requireAssembly(*s_); !s) return s.error();
    doc::Document nd = *ThemeHost(*s_).document();
    for (const auto& in : nd.active().instances()) {
        if (in.id() != instance) continue;
        if (!doc::isLibraryRef(in.refFile())) return Error("API_NOT_LIBRARY_INSTANCE").with("id", instance);
        const std::string id = doc::libraryRefId(in.refFile());
        for (auto& lp : nd.libraryParts()) {
            if (lp.id != id) continue;
            doc::LibraryPart byDefault = lp;
            byDefault.noSection.reset();
            const std::optional<bool> want = drawing::libraryCopyNoSection(byDefault, in.refElement()) == on ? std::nullopt : std::optional<bool>(on);
            if (lp.noSection == want) return okStatus();
            lp.noSection = want;
            if (auto s = commitDocument(*s_, std::move(nd), "undo.setLibraryNoSection", instance); !s) return s.error();
            return okStatus();
        }
        return notFound(id);
    }
    return notFound(instance);
}

Result<std::string> Parts::embedLibraryProfile(const std::string& packageId) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (auto s = requireAssembly(*s_); !s) return s.error();
    const auto cat = ThemeHost(*s_).libraryCatalog();
    const library::CatalogItem* item = cat->find(packageId);
    if (!item) return notFound(packageId);
    if (item->package.description.profile.is_null()) return Error("API_INVALID_DEFINITION").with("detail", std::string("profile"));
    doc::LibraryPart lp = library::embed(item->package);
    if (ThemeHost(*s_).document()->libraryPart(lp.id)) return lp.id;
    doc::Document nd = *ThemeHost(*s_).document();
    const std::string id = lp.id;
    nd.libraryParts().push_back(std::move(lp));
    if (auto s = commitDocument(*s_, std::move(nd), "undo.embedLibraryProfile"); !s) return s.error();
    return id;
}

Result<LibraryUpdate> Parts::updateFromLibrary() {
    auto r = updateFromLibraryVersions();
    if (!r) return r.error();
    return LibraryUpdate{std::move(r->updated), std::move(r->missing)};
}

Result<LibraryUpdateVersions> Parts::updateFromLibraryVersions() {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    ThemeHost(*s_).syncBeforeCommand();
    const auto cat = ThemeHost(*s_).libraryCatalog();
    doc::Document nd = *ThemeHost(*s_).document();
    LibraryUpdateVersions out;
    for (const auto& pr : cat->problems)
        if (pr.code == "LIB_FOLDER_NOT_FOUND")
            if (const std::string* dir = pr.stringParam("dir")) out.unavailable.push_back(*dir);
    {
        const auto scat = ThemeHost(*s_).solutionCatalog();
        std::vector<doc::SolutionCopy> sols;
        for (const auto& old : nd.solutions()) {
            const solutions::CatalogItem* item = scat->find(old.package);
            if (!item) {
                out.missing.push_back(old.package);
                sols.push_back(old);
                continue;
            }
            if (item->solution.fingerprint == old.fingerprint) {
                sols.push_back(old);
                continue;
            }
            const doc::SolutionCopy sc = solutions::embed(item->solution);
            for (auto& el : nd.elements())
                for (auto& fp : el.features()) {
                    if (fp->type() != doc::FeatureType::Connection || !fp->pattern()) continue;
                    const Json& ref = fp->pattern()->def()["solution"];
                    if (!ref.is_string() || ref.get<std::string>() != old.id) continue;
                    auto f = std::make_shared<doc::Feature>(*fp);
                    std::get<doc::PatternData>(f->data()).def()["solution"] = sc.id;
                    fp = f;
                }
            out.updated.push_back(sc.id);
            if (std::none_of(sols.begin(), sols.end(), [&](const doc::SolutionCopy& x) { return x.id == sc.id; })) sols.push_back(sc);
        }
        std::set<std::string> usedSolutions;
        for (const auto& el : nd.elements())
            for (const auto& f : el.features())
                if (f->type() == doc::FeatureType::Connection && f->pattern() && f->pattern()->def()["solution"].is_string())
                    usedSolutions.insert(f->pattern()->def()["solution"].get<std::string>());
        std::erase_if(sols, [&](const doc::SolutionCopy& x) { return !usedSolutions.count(x.id); });
        nd.solutions() = std::move(sols);
    }
    std::vector<doc::LibraryPart> parts;
    for (const auto& old : nd.libraryParts()) {
        const library::CatalogItem* item = cat->find(old.package);
        if (!item) {
            out.missing.push_back(old.package);
            parts.push_back(old);
            continue;
        }
        if (item->package.fingerprint == old.fingerprint) {
            parts.push_back(old);
            continue;
        }
        const int to = item->package.description.version;
        if (old.version > 0 && to > 0 && to <= old.version) {
            (to == old.version ? out.sameVersion : out.newerCopy).push_back(old.package);
            parts.push_back(old);
            continue;
        }
        if (to > 0) out.versions.push_back({old.package, old.version, to});
        doc::LibraryPart lp = library::embed(item->package);
        ThemeHost(*s_).fillLibraryTitles(lp);
        lp.noSection = old.noSection;
        for (auto& el : nd.elements())
            for (auto& in : el.instances()) {
                if (in.refFile() != doc::libraryRef(old.id)) continue;
                in.refFile() = doc::libraryRef(lp.id);
                for (auto& r : in.variantRows())
                    if (r.table == old.sizesTable) r.table = lp.sizesTable;
            }
        for (auto& el : nd.elements())
            for (auto& fp : el.features()) {
                if (fp->type() != doc::FeatureType::Connection || !fp->pattern() || !fp->pattern()->def().contains("tables")) continue;
                bool hit = false;
                for (const auto& [k, v] : fp->pattern()->def()["tables"].items()) hit = hit || v == old.id;
                if (!hit) continue;
                auto f = std::make_shared<doc::Feature>(*fp);
                for (auto& [k, v] : std::get<doc::PatternData>(f->data()).def()["tables"].items())
                    if (v == old.id) v = lp.id;
                fp = f;
            }
        for (auto& el : nd.elements())
            for (auto& fp : el.features()) {
                if (fp->type() != doc::FeatureType::Frame || !fp->pattern()) continue;
                auto f = std::make_shared<doc::Feature>(*fp);
                bool hit = false;
                for (auto& g : std::get<doc::PatternData>(f->data()).def()["groups"]) {
                    if (g["profile"]["library"] == old.id) g["profile"]["library"] = lp.id, hit = true;
                    if (g.contains("members"))
                        for (auto& [k, m] : g["members"].items())
                            if (m.contains("profile") && m["profile"]["library"] == old.id) m["profile"]["library"] = lp.id, hit = true;
                }
                if (hit) fp = f;
            }
        out.updated.push_back(lp.id);
        if (std::none_of(parts.begin(), parts.end(), [&](const doc::LibraryPart& x) { return x.id == lp.id; })) parts.push_back(lp);
    }
    std::set<std::string> used;
    for (const auto& el : nd.elements())
        for (const auto& in : el.instances())
            if (doc::isLibraryRef(in.refFile())) used.insert(in.refFile());
    for (const auto& el : nd.elements())
        for (const auto& f : el.features())
            if (f->type() == doc::FeatureType::Connection && f->pattern() && f->pattern()->def().contains("tables"))
                for (const auto& [k, v] : f->pattern()->def()["tables"].items()) used.insert(doc::libraryRef(v.get<std::string>()));
    for (const auto& el : nd.elements())
        for (const auto& f : el.features())
            if (f->type() == doc::FeatureType::Frame && f->pattern())
                for (const auto& g : f->pattern()->def()["groups"]) {
                    used.insert(doc::libraryRef(g["profile"]["library"].get<std::string>()));
                    if (g.contains("members"))
                        for (const auto& [k, m] : g["members"].items())
                            if (m.contains("profile")) used.insert(doc::libraryRef(m["profile"]["library"].get<std::string>()));
                }
    std::erase_if(parts, [&](const doc::LibraryPart& x) { return !used.count(doc::libraryRef(x.id)); });
    nd.libraryParts() = std::move(parts);
    if (auto s = commitDocument(*s_, std::move(nd), "undo.updateFromLibrary"); !s) return s.error();
    return out;
}

Result<std::string> Parts::saveLibraryPart(const LibrarySaveDef& def0) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    const auto cur = ThemeHost(*s_).document();
    const doc::Element& el = cur->active();
    if (el.kind() != "part" && el.kind() != "assembly") return notPart(el.id());
    if (def0.parent.empty()) return badArg("parent");
    auto parent = ThemeHost(*s_).outputPath(def0.parent);
    if (!parent) return parent.error();
    LibrarySaveDef def = def0;
    def.parent = *parent;
    auto t = doc::parseTableText(def.sizesText);
    if (!t) return t.error();
    std::string csv = doc::writeTableText(*t, ',');
    const doc::Document templ = library::templateForSave(*cur, el.id(), t->header);
    library::Description d = def.description;
    d.element = el.id();
    auto dir = library::savePackage(def.parent, def.folder, d, templ, csv);
    if (!dir) return dir.error();
    ThemeHost(*s_).refreshLibrary();
    return *dir;
}

std::optional<bool> Parts::libraryNoSection(const std::string& instance) const {
    const auto cur = ThemeHost(*s_).document();
    const doc::LibraryPart* lp = instanceLibraryPart(*cur, instance);
    if (!lp) return std::nullopt;
    for (const auto& in : cur->active().instances())
        if (in.id() == instance) return drawing::libraryCopyNoSection(*lp, in.refElement());
    return std::nullopt;
}

namespace {

std::optional<PartPictureAttachment> datumAttachment(const library::Attachment& a) {
    std::string ref = a.ref;
    if (const auto slash = ref.rfind('/'); slash != std::string::npos) ref = ref.substr(slash + 1);
    PartPictureAttachment out;
    out.kind = a.kind;
    if (ref == "plane:top" || ref == "axis:y") out.dir = {0, 1, 0};
    else if (ref == "plane:front" || ref == "axis:z") out.dir = {0, 0, 1};
    else if (ref == "plane:right" || ref == "axis:x") out.dir = {1, 0, 0};
    else if (ref != "origin" && ref != "point:origin") return std::nullopt;
    return out;
}

PartPicture partPicture(const kernel::Kernel& k, const library::Package& p, const std::string& row) {
    PartPicture out;
    for (const auto& a : p.description.attachments)
        if (auto x = datumAttachment(a)) out.attachments.push_back(*x);
    const doc::LibraryPart lp = library::embed(p);
    if (!lp.document) {
        out.error = "LIB_PICTURE_FAILED";
        return out;
    }
    doc::Document pd = *lp.document;
    for (auto& vt : pd.variantTables())
        if (vt.id == lp.sizesTable) vt.active = row;
    pd.activeElement() = regen::libraryCopyElement(lp);
    regen::Rebuild rg(k);
    auto pr = rg.regenerate(pd, 0, nullptr);
    if (!pr || !pr->final) {
        out.error = "LIB_PICTURE_FAILED";
        return out;
    }
    for (const auto& [id, res] : pr->featureStatus)
        if (res.status == regen::FeatureStatus::Error && !res.messages.empty() && out.error.empty()) out.error = res.messages.front().e.code;
    std::vector<std::pair<kernel::Shape, regen::Motion3>> shapes;
    for (const auto& b : pr->final->bodies) shapes.push_back({b.shape, regen::Motion3()});
    for (const auto& part : pr->final->assemblyParts)
        if (part.local)
            for (const auto& b : part.local->bodies) shapes.push_back({b.shape, part.world});
    const kernel::TessParams params(0.05, 0.35);
    for (const auto& [shape, world] : shapes) {
        auto t = kernel::tessellation(k).tessellate(shape, params);
        if (!t) continue;
        for (const auto& f : t->faces)
            for (size_t i = 0; i + 2 < f.triangles.size(); i += 3) {
                std::array<float, 9> tri{};
                for (int v = 0; v < 3; ++v) {
                    const size_t j = size_t(f.triangles[i + size_t(v)]) * 3;
                    const Point3 q = world.apply(Point3(f.positions[j], f.positions[j + 1], f.positions[j + 2]));
                    tri[size_t(v) * 3] = float(q.x()), tri[size_t(v) * 3 + 1] = float(q.y()), tri[size_t(v) * 3 + 2] = float(q.z());
                }
                out.triangles.push_back(tri);
            }
    }
    if (out.triangles.empty() && out.error.empty()) out.error = "LIB_PICTURE_FAILED";
    if (!out.error.empty()) out.triangles.clear();
    return out;
}

}

Result<std::function<PartPicture()>> Parts::libraryPartPictureJob(const std::string& packageId, const std::string& row) const {
    const auto cat = ThemeHost(*s_).libraryCatalog();
    const library::CatalogItem* item = cat ? cat->find(packageId) : nullptr;
    if (!item) return Error("API_INVALID_ARGUMENT").with("name", std::string("package"));
    const auto& rows = item->package.sizes.rows;
    if (std::none_of(rows.begin(), rows.end(), [&](const library::SizeRow& r) { return r.name == row; }))
        return Error("API_INVALID_ARGUMENT").with("name", std::string("row"));
    const kernel::Kernel& k = ThemeHost(*s_).kernel();
    return std::function<PartPicture()>([&k, p = item->package, row] { return partPicture(k, p, row); });
}

Result<PartPicture> Parts::libraryPartPicture(const std::string& packageId, const std::string& row) const {
    auto job = libraryPartPictureJob(packageId, row);
    if (!job) return job.error();
    return (*job)();
}

}
