// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "api_exchange_mesh/mesh.h"
#include "api_exchange_mesh/mesh_library.h"
#include "library/catalog.h"
#include "library/package.h"
#include "api/theme_host.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "io_mesh/body_mesh.h"

#include "base_util/files.h"

#include "io_mesh/mesh_files.h"
#include "meshfit/solid_fit.h"
#include "kernel/kernel_build.h"
#include "kernel/kernel_exchange.h"
#include "kernel/kernel_fwd.h"
#include "kernel/kernel_topology.h"

#include <Eigen/Geometry>
#include <Eigen/SVD>

#include <algorithm>
#include <map>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <mutex>
#include <thread>

namespace construe::api_exchange_mesh {

namespace {

class ShellDeadline {
public:
    ShellDeadline(const Cancel* outer, double seconds)
        : outer_(outer),
          end_(std::chrono::steady_clock::now() +
               std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(seconds))) {
        th_ = std::thread([this] {
            const auto end = end_;
            std::unique_lock<std::mutex> l(m_);
            while (!done_) {
                if (cancelled(outer_)) break;
                const auto now = std::chrono::steady_clock::now();
                if (now >= end) {
                    expired_ = true;
                    break;
                }
                const auto left = std::chrono::duration_cast<std::chrono::steady_clock::duration>(end - now);
                cv_.wait_for(l, std::min<std::chrono::steady_clock::duration>(std::chrono::milliseconds(50), left));
            }
            if (!done_) flag_.requested = true;
        });
    }
    ~ShellDeadline() {
        {
            std::lock_guard<std::mutex> l(m_);
            done_ = true;
        }
        cv_.notify_all();
        th_.join();
    }
    const Cancel* flag() const { return &flag_; }
    bool expired() {
        std::lock_guard<std::mutex> l(m_);
        return expired_;
    }
    bool overdue() const { return std::chrono::steady_clock::now() >= end_; }

private:
    const Cancel* outer_;
    const std::chrono::steady_clock::time_point end_;
    Cancel flag_;
    std::mutex m_;
    std::condition_variable cv_;
    bool done_ = false, expired_ = false;
    std::thread th_;
};

constexpr double IMPORT_MESH_DUP_TOL = 1e-3;

std::optional<std::pair<Eigen::Matrix3d, Vec3>> equalShells(const meshfit::Mesh& a, const meshfit::Mesh& b) {
    if (a.vertices.size() != b.vertices.size() || a.triangles != b.triangles || a.vertices.empty()) return std::nullopt;
    Vec3 ca = Vec3::Zero(), cb = Vec3::Zero();
    for (size_t i = 0; i < a.vertices.size(); ++i) ca += a.vertices[i], cb += b.vertices[i];
    ca /= double(a.vertices.size());
    cb /= double(b.vertices.size());
    Eigen::Matrix3d H = Eigen::Matrix3d::Zero();
    for (size_t i = 0; i < a.vertices.size(); ++i) H += (a.vertices[i] - ca) * (b.vertices[i] - cb).transpose();
    const Eigen::JacobiSVD<Eigen::Matrix3d> svd(H, Eigen::ComputeFullU | Eigen::ComputeFullV);
    Eigen::Matrix3d D = Eigen::Matrix3d::Identity();
    D(2, 2) = (svd.matrixV() * svd.matrixU().transpose()).determinant() < 0 ? -1 : 1;
    const Eigen::Matrix3d R = svd.matrixV() * D * svd.matrixU().transpose();
    const Vec3 t = cb - R * ca;
    for (size_t i = 0; i < a.vertices.size(); ++i)
        if ((R * a.vertices[i] + t - b.vertices[i]).norm() > IMPORT_MESH_DUP_TOL) return std::nullopt;
    return std::make_pair(R, t);
}

}

Result<MeshImportReport> Meshes::importMesh(const std::string& path, const library::StandardFilter& libraryStandards) {
    auto p = prepareImportMesh(path, nullptr, 0, libraryStandards);
    if (!p) return p.error();
    return applyImportMesh(std::move(*p));
}

Result<MeshImportPrepared> Meshes::prepareImportMesh(const std::string& path, const Cancel* cancel, double timeLimit,
                                                     const library::StandardFilter& libraryStandards) const {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (ThemeHost(*s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *ThemeHost(*s_).editContext().sketch);
    if (cancelled(cancel)) return Error("API_CANCELLED");
    auto meshes = exchange::readMeshFile(path);
    if (!meshes) return meshes.error();
    struct Shell {
        std::string name;
        meshfit::Mesh mesh;
        std::vector<meshfit::Mesh> cavities;
        std::optional<kernel::Shape> sheet;
    };
    std::vector<Shell> shells;
    std::optional<Error> firstError;
    for (size_t mi = 0; mi < meshes->size(); ++mi) {
        const auto& im = (*meshes)[mi];
        meshfit::Mesh m;
        m.vertices = im.vertices;
        m.triangles = im.triangles;
        meshfit::MeshParts parts = meshfit::splitParts(m);
        for (const auto& nest : meshfit::nestShells(parts.shells)) {
            Shell sh{im.name, std::move(parts.shells[size_t(nest.outer)]), {}, std::nullopt};
            for (int c : nest.cavities) sh.cavities.push_back(std::move(parts.shells[size_t(c)]));
            shells.push_back(std::move(sh));
        }
        for (auto& part : parts.sheets) {
            if (cancelled(cancel)) return Error("API_CANCELLED");
            auto sheet = meshfit::buildSheet(ThemeHost(*s_).kernel(), part, cancel);
            if (!sheet && cancelled(cancel)) return Error("API_CANCELLED");
            if (!sheet) {
                if (!firstError) firstError = Error("MESHFIT_NOT_CLOSED").with("open", 1.0).with("nonManifold", 0.0);
                continue;
            }
            shells.push_back(Shell{im.name, std::move(part), {}, std::move(*sheet)});
        }
    }
    if (shells.empty()) {
        if (firstError && firstError->code == "MESHFIT_NOT_CLOSED") {
            Error e("IMPORT_MESH_NOT_CLOSED");
            e.params = firstError->params;
            return e.with("file", fileNameU8(path));
        }
        return Error("IMPORT_MESH_FORMAT").with("detail", std::string("empty"));
    }
    MeshImportPrepared out;
    out.revision = ThemeHost(*s_).revision();
    out.source = fileNameU8(path);
    const std::string stem = fileStem(path);
    out.stem = stem;
    std::vector<int> bodyOf(shells.size(), -1);
    std::vector<std::pair<Eigen::Matrix3d, Vec3>> placeOf(shells.size(), {Eigen::Matrix3d::Identity(), Vec3::Zero()});
    std::vector<size_t> reps;
    bool equal = false;
    for (size_t i = 0; i < shells.size(); ++i) {
        for (size_t r = 0; r < reps.size() && bodyOf[i] < 0; ++r)
            if (shells[i].cavities.empty() && shells[reps[r]].cavities.empty() && !shells[i].sheet && !shells[reps[r]].sheet)
                if (auto m = equalShells(shells[reps[r]].mesh, shells[i].mesh)) bodyOf[i] = int(r), placeOf[i] = *m, equal = true;
        if (bodyOf[i] < 0) bodyOf[i] = int(reps.size()), reps.push_back(i);
    }
    std::vector<std::optional<MeshLibraryMatch>> libraryOf(reps.size());
    bool library = false;
    if (const auto cat = ThemeHost(*s_).libraryCatalog()) {
        MeshLibraryRecognizer rec(ThemeHost(*s_).kernel(), cat, libraryStandards);
        for (size_t r = 0; r < reps.size(); ++r) {
            if (cancelled(cancel)) return Error("API_CANCELLED");
            if (!shells[reps[r]].cavities.empty() || shells[reps[r]].sheet) continue;
            libraryOf[r] = rec.match(shells[reps[r]].mesh, cancel);
            library = library || libraryOf[r].has_value();
        }
    }
    std::vector<int> bodyIndex(reps.size(), -1);
    {
        int b = 0;
        for (size_t r = 0; r < reps.size(); ++r)
            if (!libraryOf[r]) bodyIndex[r] = b++;
    }
    if (equal || library)
        for (size_t i = 0; i < shells.size(); ++i) {
            const size_t r = size_t(bodyOf[i]);
            Eigen::Matrix3d R = placeOf[i].first;
            Vec3 t = placeOf[i].second;
            MeshImportPrepared::Placement pl;
            if (const auto& lm = libraryOf[r]) {
                Eigen::Matrix3d Rl;
                for (int k = 0; k < 9; ++k) Rl(k / 3, k % 3) = lm->motion.r[size_t(k)];
                t = R * lm->motion.t + t;
                R = R * Rl;
                pl.body = -1;
                pl.package = lm->package;
                pl.row = lm->row;
            } else {
                pl.body = bodyIndex[r];
            }
            const Eigen::Quaterniond q(R);
            pl.position = {t.x(), t.y(), t.z()};
            pl.rotation = {q.w(), q.x(), q.y(), q.z()};
            out.instances.push_back(std::move(pl));
        }
    for (size_t i = 0; i < shells.size(); ++i) {
        reportProgress(cancel, int(i), int(shells.size()));
        if (cancelled(cancel)) return Error("API_CANCELLED");
        if (reps[size_t(bodyOf[i])] != i) continue;
        if (libraryOf[size_t(bodyOf[i])]) continue;
        const auto& sh = shells[i];
        MeshImportPrepared::Body b;
        MeshImportReport::Body& body = b.report;
        body.triangles = int(sh.mesh.triangles.size());
        kernel::Shape shape;
        Result<meshfit::FittedSolid> fitted = Error("MESHFIT_TIMEOUT");
        if (sh.sheet) {
            shape = *sh.sheet;
            body.reason = "MESHFIT_NOT_CLOSED";
        } else {
            ShellDeadline deadline(cancel, timeLimit > 0 ? timeLimit : meshfit::MESHFIT_TIME_LIMIT);
            fitted = meshfit::buildSolid(ThemeHost(*s_).kernel(), sh.mesh, {}, deadline.flag());
            if (!cancelled(cancel) && ((!fitted && deadline.expired()) || (fitted && deadline.overdue())))
                fitted = Error("MESHFIT_TIMEOUT");
        }
        if (cancelled(cancel)) return Error("API_CANCELLED");
        if (sh.sheet) {
        } else if (fitted) {
            shape = fitted->shape;
            body.fitted = true;
            body.meshFaces = fitted->fit.meshFaces;
        } else {
            body.reason = fitted.error().code;
            kernel::MeshSpec ms;
            ms.vertices = sh.mesh.vertices;
            for (const auto& t : sh.mesh.triangles) ms.triangles.push_back({int(t[0]), int(t[1]), int(t[2])});
            auto poly = kernel::build(ThemeHost(*s_).kernel()).solidFromMesh(ms, cancel);
            if (!poly && cancelled(cancel)) return Error("API_CANCELLED");
            if (!poly) return Error("KERNEL_IMPORT_FAILED").with("detail", poly.error().stringParam("detail") ? *poly.error().stringParam("detail") : poly.error().code);
            shape = *poly;
        }
        if (!sh.cavities.empty()) {
            std::vector<kernel::Shape> holes;
            for (const auto& c : sh.cavities) {
                Result<meshfit::FittedSolid> cf = Error("MESHFIT_TIMEOUT");
                {
                    ShellDeadline deadline(cancel, timeLimit > 0 ? timeLimit : meshfit::MESHFIT_TIME_LIMIT);
                    cf = meshfit::buildSolid(ThemeHost(*s_).kernel(), c, {}, deadline.flag());
                }
                if (cancelled(cancel)) return Error("API_CANCELLED");
                if (cf) {
                    holes.push_back(cf->shape);
                    body.meshFaces += cf->fit.meshFaces;
                    continue;
                }
                kernel::MeshSpec ms;
                ms.vertices = c.vertices;
                for (const auto& t : c.triangles) ms.triangles.push_back({int(t[0]), int(t[1]), int(t[2])});
                auto poly = kernel::build(ThemeHost(*s_).kernel()).solidFromMesh(ms, cancel);
                if (!poly) return Error("KERNEL_IMPORT_FAILED").with("detail", poly.error().stringParam("detail") ? *poly.error().stringParam("detail") : poly.error().code);
                holes.push_back(*poly);
                body.fitted = false;
                if (body.reason.empty()) body.reason = cf.error().code;
            }
            auto cut = meshfit::cutCavities(ThemeHost(*s_).kernel(), shape, holes, cancel);
            if (!cut && cancelled(cancel)) return Error("API_CANCELLED");
            if (!cut) return Error("KERNEL_IMPORT_FAILED").with("detail", cut.error().code);
            shape = *cut;
            for (const auto& c : sh.cavities) body.triangles += int(c.triangles.size());
        }
        body.faces = kernel::topology(ThemeHost(*s_).kernel()).counts(shape).faces;
        auto brep = kernel::exchange(ThemeHost(*s_).kernel()).shapeToBrep(shape);
        if (!brep) return brep.error();
        b.brep = std::move(*brep);
        b.name = !sh.name.empty() ? sh.name : stem;
        if (shells.size() > 1 && sh.name.empty()) b.name += " " + std::to_string(i + 1);
        out.bodies.push_back(std::move(b));
    }
    reportProgress(cancel, int(shells.size()), int(shells.size()));
    if (cancelled(cancel)) return Error("API_CANCELLED");
    return out;
}

Result<MeshImportReport> Meshes::applyImportMesh(MeshImportPrepared prepared) {
    if (auto s = ThemeHost(*s_).checkNoDrag(); !s) return s.error();
    if (ThemeHost(*s_).editContext().sketch) return Error("API_SKETCH_OPEN").with("id", *ThemeHost(*s_).editContext().sketch);
    if (prepared.revision != ThemeHost(*s_).revision()) return Error("API_STALE");
    ThemeHost(*s_).syncBeforeExport();
    doc::Document nd = (*ThemeHost(*s_).document());
    MeshImportReport rep;
    for (auto& b : prepared.bodies) {
        MeshImportReport::Body body = b.report;
        doc::Element e;
        e.id() = doc::allocate(nd, doc::IdKind::Element);
        e.kind() = "body";
        e.name() = b.name.empty() ? doc::defaultElementName(nd, "body") : doc::uniqueElementName(nd, b.name);
        auto f = std::make_shared<doc::Feature>();
        f->id() = doc::allocate(nd, doc::IdKind::Feature);
        f->type() = doc::FeatureType::Import;
        f->name() = doc::defaultFeatureName(e, doc::FeatureType::Import);
        doc::PatternData pd;
        pd.def() = Json{{"brep", std::move(b.brep)}, {"source", prepared.source}};
        f->data() = std::move(pd);
        e.features().push_back(f);
        e.rollback() = {doc::Rollback::Kind::End, {}};
        body.element = e.id();
        rep.bodies.push_back(body);
        nd.elements().push_back(std::move(e));
    }
    if (!rep.bodies.empty()) nd.activeElement() = rep.bodies.front().element;
    if (!prepared.instances.empty()) {
        doc::Element a;
        a.id() = doc::allocate(nd, doc::IdKind::Element);
        a.kind() = "assembly";
        a.name() = doc::uniqueElementName(nd, prepared.stem.empty() ? std::string("assembly") : prepared.stem);
        a.rollback() = {doc::Rollback::Kind::End, {}};
        std::map<int, int> count;
        std::map<std::string, int> libraryCount;
        const auto cat = ThemeHost(*s_).libraryCatalog();
        for (const auto& p : prepared.instances) {
            doc::Instance in;
            if (!p.package.empty()) {
                const library::CatalogItem* item = cat ? cat->find(p.package) : nullptr;
                const auto row = item ? library::copyRowOf(item->package, p.row, "") : std::nullopt;
                if (!item || !row) continue;
                doc::LibraryPart lp = library::embed(item->package);
                ThemeHost(*s_).fillLibraryTitles(lp);
                if (!nd.libraryPart(lp.id)) nd.libraryParts().push_back(lp);
                const doc::LibraryPart& copy = *nd.libraryPart(lp.id);
                in.id() = doc::allocate(nd, doc::IdKind::Instance);
                in.refFile() = doc::libraryRef(copy.id);
                in.refElement() = item->package.element;
                in.variantRows() = {{copy.sizesTable, *row}};
                const std::string refName = ThemeHost(*s_).libraryText(copy.document->elements()[size_t(copy.document->elementIndex(in.refElement()))].name());
                in.name() = refName + " <" + std::to_string(++libraryCount[refName]) + ">";
                in.position() = p.position;
                in.rotation() = p.rotation;
                in.fixed() = a.instances().empty();
                a.instances().push_back(std::move(in));
                continue;
            }
            const std::string& ref = rep.bodies.at(size_t(p.body)).element;
            in.id() = doc::allocate(nd, doc::IdKind::Instance);
            in.refElement() = ref;
            in.name() = nd.elements()[size_t(nd.elementIndex(ref))].name() + " <" + std::to_string(++count[p.body]) + ">";
            in.position() = p.position;
            in.rotation() = p.rotation;
            in.fixed() = a.instances().empty();
            a.instances().push_back(std::move(in));
        }
        rep.assembly = a.id();
        nd.activeElement() = a.id();
        nd.elements().push_back(std::move(a));
    }
    const std::string subject = !rep.bodies.empty() ? rep.bodies.front().element : rep.assembly;
    if (auto s = ThemeHost(*s_).commit(std::move(nd), "undo.importMesh", CommitOptions{.subject = subject}); !s) return s.error();
    return rep;
}

}
