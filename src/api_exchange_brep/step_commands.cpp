// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_brep/brep.h"
#include "api_exchange_brep/library_recognize.h"

#include "base_util/files.h"

#include "api/errors.h"
#include "api/theme_host.h"
#include "api/export_common.h"
#include "api/model_lookup.h"
#include "rec/congruence.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "regen/names.h"
#include "regen/results.h"
#include "regen/part_model.h"
#include "regen/assembly_model.h"
#include "regen/part_queries.h"
#include "regen/rebuild.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_healing.h"
#include "kernel/kernel_topology.h"
#include "kernel/tolerances.h"

#include <Eigen/Geometry>

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>

namespace construe::api_exchange_brep {

namespace {

int sheetsOf(const kernel::Kernel& k, const kernel::Shape& s) {
    int n = 0;
    for (const auto& [part, map] : kernel::booleans(k).components(s))
        if (kernel::topology(k).counts(part).solids == 0) ++n;
    return n;
}

kernel::Motion compose(const kernel::Motion& a, const kernel::Motion& b) {
    return regen::toKernel(regen::fromKernel(a) * regen::fromKernel(b));
}

Result<kernel::StepProduct> partProduct(const kernel::Kernel& k, const regen::PartState& st, const doc::Element* el, const std::string& name,
                                        const std::optional<std::string>& color, const std::set<std::string>& bodies = {}) {
    std::vector<kernel::Shape> shapes;
    std::vector<int> picked;
    for (size_t i = 0; i < st.bodies.size(); ++i)
        if (bodies.empty() || bodies.count(st.bodies[i].id)) shapes.push_back(st.bodies[i].shape), picked.push_back(int(i));
    if (shapes.empty()) return Error("EXPORT_NO_BODIES");
    auto comb = kernel::booleans(k).combine(shapes);
    kernel::StepProduct p;
    p.name = name;
    p.shape = comb.shape;
    p.color = color;
    if (el) {
        std::map<std::pair<int, int>, int> faceOf;
        for (size_t r = 0; r < comb.history.faceOrigins.size(); ++r)
            for (const auto& o : comb.history.faceOrigins[r])
                if (o.kind == kernel::Origin::Kind::FromFace && o.input.operand >= 0 && o.input.operand < int(picked.size()))
                    faceOf[{picked[size_t(o.input.operand)], o.input.face}] = int(r);
        for (const auto& f : resolvedFaceColors(*el, st))
            if (auto it = faceOf.find({f.body, f.face}); it != faceOf.end()) p.faceColors[it->second] = f.color;
    }
    return p;
}

Result<kernel::StepModel> stepModelOf(const kernel::Kernel& k, const doc::Document& d, const regen::PartResult& r,
                                      const regen::LinkMap& links, const std::vector<std::string>& itemList = {}, bool instances = true,
                                      bool fasteners = true, bool frames = true, exchange::Report* report = nullptr,
                                      bool asShown = false) {
    kernel::StepModel m;
    const doc::Element& el = d.active();
    const std::set<std::string> items(itemList.begin(), itemList.end());
    if (!el.isAssembly()) {
        if (!r.final) return Error("API_STATE_UNAVAILABLE");
        for (const auto& it : itemList)
            if (std::none_of(r.final->bodies.begin(), r.final->bodies.end(), [&](const regen::Body& b) { return b.id == it; })) return notFound(it);
        auto p = partProduct(k, *r.final, &el, el.name(), partColor(el), items);
        if (!p) return p.error();
        m.products.push_back(std::move(*p));
        m.root = 0;
        return m;
    }
    if (!r.assembly) return Error("API_STATE_UNAVAILABLE");
    for (const auto& it : itemList)
        if (!r.assembly->find(it) || it.find('/') != std::string::npos) return notFound(it);
    const regen::AssemblyState& a = *r.assembly;
    const auto& inst = a.instances;
    const OutputFilter filter{items, instances, fasteners, frames};
    std::map<std::string, size_t> indexOf;
    for (size_t i = 0; i < inst.size(); ++i) indexOf[inst[i].path] = i;
    std::vector<std::vector<size_t>> children(inst.size());
    std::vector<size_t> roots;
    for (size_t i = 0; i < inst.size(); ++i) {
        std::string p = inst[i].path;
        bool placed = false;
        for (size_t sl = p.rfind('/'); sl != std::string::npos && !placed; sl = p.rfind('/')) {
            p.resize(sl);
            const auto it = indexOf.find(p);
            if (it == indexOf.end() || inst[it->second].kind != "assembly") continue;
            children[it->second].push_back(i);
            placed = true;
        }
        if (!placed) roots.push_back(i);
    }
    std::map<std::string, int> productOf;
    VariantKeys variants;
    int noBodies = 0;
    std::function<Result<int>(size_t)> productFor = [&](size_t idx) -> Result<int> {
        const auto& e = inst[idx];
        const doc::Element* pe = entryElement(d, &links, e);
        const std::string pname = pe ? pe->name() : instanceBaseName(e.name);
        const std::string partKey = e.file + "#" + e.element;
        kernel::StepProduct p;
        std::string key;
        if (e.kind == "assembly") {
            p.name = pname;
            key = partKey + "{";
            const regen::Motion3 parentWorld = outputWorld(a, e, asShown);
            bool unchosen = false;
            for (const size_t j : children[idx]) {
                const auto& c = inst[j];
                if (!exclusionReason(a, c).empty()) continue;
                if (!selectedForOutput(a, c, filter)) {
                    unchosen = true;
                    continue;
                }
                auto cp = productFor(j);
                if (!cp) return cp.error();
                if (*cp < 0) continue;
                const kernel::Motion rel = regen::toKernel(regen::inverse(parentWorld) * outputWorld(a, c, asShown));
                p.components.push_back({*cp, rel, c.name});
                key += std::to_string(*cp) + "@" + c.name + ";";
            }
            key += "}";
            if (p.components.empty() && unchosen) return -1;
        } else {
            std::optional<std::string> color = instanceColor(d, a, &links, e);
            if (!color && pe) color = partColor(*pe);
            key = variants.of(partKey, e.stateKey) + "|" + color.value_or("-");
            if (auto it = productOf.find(key); it != productOf.end()) return it->second;
            auto pp = partProduct(k, *e.state, pe, pname, color);
            if (!pp && pp.error().code == "EXPORT_NO_BODIES") {
                if (report) report->push_back({e.path, e.name, "instance", exchange::ReportKind::Skipped, {"noBodies"}, {}});
                ++noBodies;
                return -1;
            }
            if (!pp) return pp.error();
            p = std::move(*pp);
        }
        if (auto it = productOf.find(key); it != productOf.end()) return it->second;
        const int id = int(m.products.size());
        m.products.push_back(std::move(p));
        productOf[key] = id;
        return id;
    };
    kernel::StepProduct root;
    root.name = el.name();
    for (const size_t i : roots) {
        const auto& e = inst[i];
        if (!exclusionReason(a, e).empty()) continue;
        if (!selectedForOutput(a, e, filter)) continue;
        auto cp = productFor(i);
        if (!cp) return cp.error();
        if (*cp < 0) continue;
        root.components.push_back({*cp, regen::toKernel(outputWorld(a, e, asShown)), e.name});
    }
    if (root.components.empty() && noBodies > 0) return Error("EXPORT_NO_BODIES");
    m.root = int(m.products.size());
    m.products.push_back(std::move(root));
    return m;
}

std::string stemOrName(const std::string& name) {
    const std::string s = fileStem(name);
    return s.empty() ? name : s;
}

}

Brep::Brep(Session& s) : s_(&s) {}

Brep of(Session& s) {
    return Brep(s);
}

const Brep of(const Session& s) {
    return Brep(const_cast<Session&>(s));
}

bool isIgesPath(const std::string& path) {
    const auto e = std::filesystem::u8path(path).extension().u8string();
    std::string ext(e.begin(), e.end());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return ext == ".igs" || ext == ".iges";
}

Result<ExportId> Brep::exportStep(const std::string& p, const std::optional<std::string>& element, const std::string& csys) {
    if (element && element->empty()) return notFound(*element);
    return exportExchange(p, element.value_or(std::string()), csys, {}, true, true, true, false);
}

Result<ExportId> Brep::exportIges(const std::string& p, const IgesExportOptions& options) {
    std::set<std::string> seen;
    for (const auto& it : options.items)
        if (!seen.insert(it).second) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("items")).with("actual", options.items);
    return exportExchange(p, options.element, options.csys, options.items, options.instances, options.fasteners, options.frames, true);
}

namespace {

Result<ExportId> exportExchangePlaced(Session* s_, const std::string& p0, const std::string& element, const std::string& csys,
                                      const std::vector<std::string>& items, bool instances, bool fasteners, bool frames, bool iges,
                                      bool asShown) {
    auto out = ThemeHost(*s_).outputPath(p0);
    if (!out) return out.error();
    const std::string& p = *out;
    auto d = ThemeHost(*s_).exportDocument(element);
    if (!d) return d.error();
    if (!csys.empty()) {
        const auto f = d->active().find(csys);
        if (!f || f->type() != doc::FeatureType::Csys) return notFound(csys);
    }
    return ThemeHost(*s_).enqueueExport(std::move(*d), [kp = &ThemeHost(*s_).kernel(), p, csys, items, instances, fasteners, frames, iges, asShown](const doc::Document& snap, const regen::PartResult& pr, const regen::LinkMap& links, exchange::Report& report) -> Status {
        auto m = stepModelOf(*kp, snap, pr, links, items, instances, fasteners, frames, &report, asShown);
        if (!m) return m.error();
        if (snap.active().isAssembly() && pr.assembly)
            flattenAssembly(snap, *pr.assembly, &links, [](const OutputLeaf&) {}, &report,
                            OutputFilter{std::set<std::string>(items.begin(), items.end()), instances, fasteners, frames});
        else if (!snap.active().isAssembly())
            reportFeatureErrors(snap.active(), pr, report);
        if (!csys.empty()) {
            if (!pr.final) return Error("API_STATE_UNAVAILABLE");
            const auto mv = toCsysMotion(*pr.final, csys);
            if (!mv) return mv.error();
            kernel::StepProduct& root = m->products.at(size_t(m->root));
            if (root.shape) {
                auto moved = kernel::build(*kp).transform(*root.shape, *mv);
                if (!moved) return moved.error();
                root.shape = moved->shape;
            }
            for (auto& c : root.components) c.motion = compose(*mv, c.motion);
        }
        return iges ? kernel::exchange(*kp).writeIges(p, *m) : kernel::exchange(*kp).writeStep(p, *m);
    }, p);
}

}

Result<ExportId> Brep::exportExchange(const std::string& p0, const std::string& element, const std::string& csys, const std::vector<std::string>& items,
                                         bool instances, bool fasteners, bool frames, bool iges) {
    return exportExchangePlaced(s_, p0, element, csys, items, instances, fasteners, frames, iges, false);
}

Result<ExportId> Brep::exportStepAsShown(const std::string& p, const std::optional<std::string>& element, const std::string& csys) {
    if (element && element->empty()) return notFound(*element);
    return exportExchangePlaced(s_, p, element.value_or(std::string()), csys, {}, true, true, true, false, true);
}

Result<ExportId> Brep::exportIgesAsShown(const std::string& p, const IgesExportOptions& options) {
    std::set<std::string> seen;
    for (const auto& it : options.items)
        if (!seen.insert(it).second) return Error("EXPORT_INVALID_OPTIONS").with("name", std::string("items")).with("actual", options.items);
    return exportExchangePlaced(s_, p, options.element, options.csys, options.items, options.instances, options.fasteners, options.frames, true, true);
}

Result<std::vector<std::string>> Brep::importStep(const std::string& path, const StepImportOptions& options, StepImportReport* report) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (ThemeHost(*s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *ThemeHost(*s_).editContext().sketch);
    auto p = prepareImportStep(path, options);
    if (!p) return p.error();
    return applyImportStep(std::move(*p), report);
}

Result<StepImportPrepared> Brep::prepareImportStep(const std::string& path, const StepImportOptions& options, const Cancel* cancel) const {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (ThemeHost(*s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *ThemeHost(*s_).editContext().sketch);
    StepImportPrepared out;
    out.revision = ThemeHost(*s_).revision();
    out.source = fileNameU8(path);
    out.dedupe = options.dedupe;
    if (cancelled(cancel)) return Error("API_CANCELLED");
    auto m = isIgesPath(path) ? kernel::exchange(ThemeHost(*s_).kernel()).readIges(path) : kernel::exchange(ThemeHost(*s_).kernel()).readStep(path, cancel);
    if (!m) return m.error().code == "KERNEL_CANCELLED" && cancelled(cancel) ? Error("API_CANCELLED") : m.error();
    out.model = std::move(*m);
    out.nameByFile = options.nameByFile;
    if (options.singlePart) {
        int cur = out.model.root;
        kernel::Motion acc;
        while (cur >= 0 && cur < int(out.model.products.size()) && !out.model.products[size_t(cur)].shape &&
               out.model.products[size_t(cur)].components.size() == 1) {
            const auto& c = out.model.products[size_t(cur)].components.front();
            acc = compose(acc, c.motion);
            cur = c.product;
        }
        if (cur != out.model.root && cur >= 0 && cur < int(out.model.products.size()) && out.model.products[size_t(cur)].shape) {
            auto& p = out.model.products[size_t(cur)];
            if (auto moved = kernel::build(ThemeHost(*s_).kernel()).transform(*p.shape, acc)) p.shape = moved->shape;
            out.single = cur;
        }
    }
    const int n = int(out.model.products.size());
    out.bodies.resize(size_t(n));
    for (int i = 0; i < n; ++i) {
        reportProgress(cancel, i, n);
        if (cancelled(cancel)) return Error("API_CANCELLED");
        const kernel::StepProduct& p = out.model.products[size_t(i)];
        if (!p.shape || (out.single >= 0 && i != out.single)) continue;
        kernel::Shape shape = *p.shape;
        StepImportPrepared::Body body;
        if (auto h = kernel::healing(ThemeHost(*s_).kernel()).healShape(shape, options.healTolerance, cancel); h && h->toleranceBefore > kernel::KERNEL_MAX_ENTITY_TOL) {
            body.heal = StepImportReport::Body{{}, h->toleranceBefore, h->healed, h->toleranceAfter};
            if (h->healed) shape = h->shape;
        }
        auto brep = kernel::exchange(ThemeHost(*s_).kernel()).shapeToBrep(shape);
        if (!brep) continue;
        body.brep = std::move(*brep);
        out.bodies[size_t(i)] = std::move(body);
    }
    if (options.library && out.single < 0) {
        std::vector<bool> used(size_t(n), false);
        for (const auto& p : out.model.products)
            for (const auto& c : p.components)
                if (c.product >= 0 && c.product < n) used[size_t(c.product)] = true;
        LibraryRecognizer rec(ThemeHost(*s_).kernel(), ThemeHost(*s_).libraryCatalog(), options.libraryStandards);
        out.library.resize(size_t(n));
        for (int i = 0; i < n; ++i) {
            if (cancelled(cancel)) return Error("API_CANCELLED");
            const kernel::StepProduct& p = out.model.products[size_t(i)];
            if (!p.shape || i == out.model.root || !used[size_t(i)] || !out.bodies[size_t(i)] || sheetsOf(ThemeHost(*s_).kernel(), *p.shape) > 0) continue;
            out.library[size_t(i)] = rec.match(*p.shape, cancel);
        }
    }
    reportProgress(cancel, n, n);
    if (cancelled(cancel)) return Error("API_CANCELLED");
    return out;
}

Result<std::vector<std::string>> Brep::applyImportStep(StepImportPrepared prepared, StepImportReport* report) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (ThemeHost(*s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *ThemeHost(*s_).editContext().sketch);
    if (prepared.revision != ThemeHost(*s_).revision()) return Error("API_STALE");
    const kernel::StepModel* m = &prepared.model;
    ThemeHost(*s_).syncBeforeExport();
    doc::Document nd = (*ThemeHost(*s_).document());
    const std::string& source = prepared.source;
    std::vector<std::string> elemOf(m->products.size());
    std::vector<std::string> created;
    std::vector<StepImportReport::Body> healed;
    std::map<int, std::pair<int, kernel::Motion>> alias;
    if (prepared.dedupe) {
        std::map<std::string, std::vector<int>> buckets;
        for (size_t i = 0; i < m->products.size(); ++i) {
            const auto& p = m->products[i];
            if (!p.shape || int(i) == m->root || sheetsOf(ThemeHost(*s_).kernel(), *p.shape) > 0) continue;
            std::vector<std::string> fc;
            for (const auto& [fi, c] : p.faceColors) fc.push_back(c);
            std::sort(fc.begin(), fc.end());
            std::string key = p.color.value_or("-");
            for (const auto& c : fc) key += "," + c;
            buckets[key].push_back(int(i));
        }
        for (const auto& [key, idx] : buckets) {
            if (idx.size() < 2) continue;
            std::vector<kernel::Shape> shapes;
            for (int i : idx) shapes.push_back(*m->products[size_t(i)].shape);
            const auto groups = rec::groupCongruent(ThemeHost(*s_).kernel(), shapes);
            for (size_t g = 0; g < idx.size(); ++g)
                if (groups[g].group != int(g)) alias[idx[g]] = {idx[size_t(groups[g].group)], groups[g].motion};
        }
    }
    const std::string stem = stemOrName(source);
    const int rootProduct = prepared.single >= 0 ? prepared.single : m->root;
    auto nameOf = [&](int i, const std::string& kind) {
        const std::string& pn = m->products[size_t(i)].name;
        std::string n = pn.empty() ? doc::defaultElementName(nd, kind) : pn;
        if (prepared.nameByFile) n = i == rootProduct ? stem : stem + " - " + n;
        return doc::uniqueElementName(nd, n);
    };
    auto libraryOf = [&](int i) -> const LibraryMatch* {
        return size_t(i) < prepared.library.size() && prepared.library[size_t(i)] ? &*prepared.library[size_t(i)] : nullptr;
    };
    const auto cat = ThemeHost(*s_).libraryCatalog();
    int libraryInstances = 0;
    int surfaceBodies = 0;
    std::function<void(int)> make = [&](int i) {
        if (!elemOf[size_t(i)].empty() || alias.count(i) || libraryOf(i)) return;
        const kernel::StepProduct& p = m->products[size_t(i)];
        if (p.shape) {
            const auto& prep = prepared.bodies[size_t(i)];
            if (!prep) return;
            std::optional<StepImportReport::Body> heal = prep->heal;
            const std::string* brep = &prep->brep;
            doc::Element e;
            e.id() = doc::allocate(nd, doc::IdKind::Element);
            e.kind() = "body";
            e.name() = nameOf(i, "body");
            e.color() = p.color;
            auto f = std::make_shared<doc::Feature>();
            f->id() = doc::allocate(nd, doc::IdKind::Feature);
            f->type() = doc::FeatureType::Import;
            f->name() = doc::defaultFeatureName(e, doc::FeatureType::Import);
            doc::PatternData pd;
            pd.def() = Json{{"brep", *brep}, {"source", source}};
            f->data() = std::move(pd);
            for (const auto& [fi, color] : p.faceColors) e.faceColors().push_back({f->id() + ".face(" + std::to_string(fi + 1) + ")", color});
            std::sort(e.faceColors().begin(), e.faceColors().end());
            e.features().push_back(f);
            e.rollback() = {doc::Rollback::Kind::End, {}};
            surfaceBodies += sheetsOf(ThemeHost(*s_).kernel(), *p.shape);
            elemOf[size_t(i)] = e.id();
            created.push_back(e.id());
            if (heal) {
                heal->element = e.id();
                healed.push_back(*heal);
            }
            nd.elements().push_back(std::move(e));
            return;
        }
        if (p.components.empty()) return;
        for (const auto& c : p.components) make(alias.count(c.product) ? alias.at(c.product).first : c.product);
        doc::Element a;
        a.id() = doc::allocate(nd, doc::IdKind::Element);
        a.kind() = "assembly";
        a.name() = nameOf(i, "assembly");
        a.rollback() = {doc::Rollback::Kind::End, {}};
        std::set<std::string> taken;
        for (const auto& comp : p.components) {
            kernel::StepComponent c = comp;
            if (auto al = alias.find(c.product); al != alias.end()) {
                c.product = al->second.first;
                c.motion = compose(comp.motion, al->second.second);
            }
            doc::Instance in;
            std::string refName;
            const LibraryMatch* lm = libraryOf(c.product);
            const library::CatalogItem* item = lm ? cat->find(lm->package) : nullptr;
            const auto row = item ? library::copyRowOf(item->package, lm->row, "") : std::nullopt;
            if (item && row) {
                doc::LibraryPart lp = library::embed(item->package);
                ThemeHost(*s_).fillLibraryTitles(lp);
                if (!nd.libraryPart(lp.id)) nd.libraryParts().push_back(lp);
                const doc::LibraryPart& copy = *nd.libraryPart(lp.id);
                in.id() = doc::allocate(nd, doc::IdKind::Instance);
                in.refFile() = doc::libraryRef(copy.id);
                in.refElement() = item->package.element;
                in.variantRows() = {{copy.sizesTable, *row}};
                refName = ThemeHost(*s_).libraryText(copy.document->elements()[size_t(copy.document->elementIndex(in.refElement()))].name());
                c.motion = compose(c.motion, lm->motion);
                ++libraryInstances;
            } else {
                const std::string ref = elemOf[size_t(c.product)];
                if (ref.empty()) continue;
                in.id() = doc::allocate(nd, doc::IdKind::Instance);
                in.refElement() = ref;
                for (const auto& x : nd.elements())
                    if (x.id() == ref) refName = x.name();
            }
            in.name() = c.name;
            for (int n = 1; in.name().empty() || taken.count(in.name()); ++n) in.name() = refName + " <" + std::to_string(n) + ">";
            taken.insert(in.name());
            const Eigen::Quaterniond q(regen::rotationOf(c.motion));
            in.position() = {c.motion.t.x(), c.motion.t.y(), c.motion.t.z()};
            in.rotation() = {q.w(), q.x(), q.y(), q.z()};
            in.fixed() = a.instances().empty();
            a.instances().push_back(in);
        }
        elemOf[size_t(i)] = a.id();
        created.push_back(a.id());
        nd.elements().push_back(std::move(a));
    };
    if (prepared.single >= 0) make(prepared.single);
    else
        for (size_t i = 0; i < m->products.size(); ++i) make(int(i));
    if (created.empty()) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("empty"));
    const std::string root = elemOf[size_t(rootProduct)].empty() ? created.back() : elemOf[size_t(rootProduct)];
    nd.activeElement() = root;
    if (auto s = ThemeHost(*s_).commit(std::move(nd), "undo.importStep", CommitOptions{.subject = root}); !s) return s.error();
    if (report) {
        report->bodies = std::move(healed);
        report->sewnBodies = m->sewnBodies;
        report->libraryInstances = libraryInstances;
        report->openFaces = m->openFaces;
        report->surfaceBodies = surfaceBodies;
    }
    return created;
}

}
