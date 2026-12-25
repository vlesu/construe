// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel/kernel_hlr_select.h"
#include "kernel/kernel_mesh_shell.h"
#include "kernel/kernel.h"
#include "kernel/kernel_face_copy.h"
#include "kernel/kernel_sheet.h"
#include "kernel/kernel_faults.h"
#include "kernel/tolerances.h"
#include "kernel/kernel_forming.h"
#include "kernel/kernel_helix.h"
#include "kernel/kernel_ray.h"
#include "kernel_occt/occt_kernel.h"

#include <Standard_DomainError.hxx>
#include <Standard_Failure.hxx>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <new>
#include <optional>
#include <stdexcept>
#include <type_traits>

#ifdef _MSC_VER
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <malloc.h>
#include <windows.h>
#else
#include <csetjmp>
#include <csignal>
#include <mutex>
#endif

namespace construe::kernel {

namespace {

std::string occtText(const Standard_Failure& f) {
    const std::string type = f.ExceptionType();
    const char* msg = f.what();
    return msg && *msg ? type + ": " + msg : type;
}

std::string currentText() {
    try {
        throw;
    } catch (const Standard_Failure& f) {
        return "OCCT " + occtText(f);
    } catch (const std::bad_alloc&) {
        return "out of memory";
    } catch (const std::exception& e) {
        return std::string("std::exception: ") + e.what();
    } catch (...) {
        return "unknown exception";
    }
}

template <class R>
R nullShape(const char* op) {
    return Error("KERNEL_INVALID_ARGUMENT").with("name", std::string("shape")).with("detail", std::string(op) + ": null shape");
}

[[noreturn]] void nullShapeQuery(const char* op) { throw std::invalid_argument(std::string("kernel.") + op + ": null shape"); }

bool anyNull(const std::vector<Shape>& v) {
    for (const auto& s : v)
        if (s.null()) return true;
    return false;
}

#ifdef _MSC_VER
int isHardwareFault(unsigned long code) {
    return code == EXCEPTION_ACCESS_VIOLATION || code == EXCEPTION_STACK_OVERFLOW || code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_INT_DIVIDE_BY_ZERO ||
                   code == EXCEPTION_IN_PAGE_ERROR || code == EXCEPTION_ARRAY_BOUNDS_EXCEEDED
               ? EXCEPTION_EXECUTE_HANDLER
               : EXCEPTION_CONTINUE_SEARCH;
}
template <class F>
unsigned long faultOf(F& f) {
    __try {
        f();
        return 0;
    } __except (isHardwareFault(GetExceptionCode())) {
        const unsigned long code = GetExceptionCode();
        if (code == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();
        return code;
    }
}
#else
constexpr int kFaultSignals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL};
constexpr size_t kAltStack = 64 * 1024;
struct sigaction g_previous[4];

struct FaultPoint {
    sigjmp_buf env;
};
thread_local FaultPoint* t_point = nullptr;

void onFault(int sig, siginfo_t*, void*) {
    if (FaultPoint* p = t_point) siglongjmp(p->env, sig);
    for (int i = 0; i < 4; ++i)
        if (kFaultSignals[i] == sig) sigaction(sig, &g_previous[i], nullptr);
    raise(sig);
}

void installFaultHandlers() {
    static std::once_flag once;
    std::call_once(once, [] {
        struct sigaction sa {};
        sa.sa_sigaction = onFault;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
        sigemptyset(&sa.sa_mask);
        for (int i = 0; i < 4; ++i) sigaction(kFaultSignals[i], &sa, &g_previous[i]);
    });
}

struct AltStack {
    void* mem = nullptr;
    AltStack() {
        mem = std::malloc(kAltStack);
        if (!mem) return;
        stack_t ss{};
        ss.ss_sp = mem;
        ss.ss_size = kAltStack;
        if (sigaltstack(&ss, nullptr) != 0) {
            std::free(mem);
            mem = nullptr;
        }
    }
    ~AltStack() {
        if (!mem) return;
        stack_t ss{};
        ss.ss_flags = SS_DISABLE;
        sigaltstack(&ss, nullptr);
        std::free(mem);
    }
    AltStack(const AltStack&) = delete;
    AltStack& operator=(const AltStack&) = delete;
};

struct FaultScope {
    FaultPoint point;
    FaultPoint* outer;
    FaultScope() : outer(t_point) { t_point = &point; }
    ~FaultScope() { t_point = outer; }
    FaultScope(const FaultScope&) = delete;
    FaultScope& operator=(const FaultScope&) = delete;
};

void prepareFaultHandling() {
    installFaultHandlers();
    thread_local AltStack alt;
    (void)alt;
}

template <class F>
unsigned long faultOf(F& f) {
    prepareFaultHandling();
    FaultScope scope;
    if (const int sig = sigsetjmp(scope.point.env, 0)) return static_cast<unsigned long>(sig);
    f();
    return 0;
}
#endif

std::string faultText(unsigned long code) {
    char buf[64];
#ifdef _MSC_VER
    std::snprintf(buf, sizeof buf, "hardware fault 0x%08lX", code);
#else
    const int sig = static_cast<int>(code);
    const char* name = sig == SIGSEGV ? "SIGSEGV" : sig == SIGBUS ? "SIGBUS" : sig == SIGFPE ? "SIGFPE" : sig == SIGILL ? "SIGILL" : "?";
    std::snprintf(buf, sizeof buf, "hardware fault signal %s", name);
#endif
    return buf;
}

void faultNowIfInjected(const char* name) {
    if (!takeInjectedFault(name)) return;
    volatile std::uintptr_t zero = 0;
    *reinterpret_cast<volatile int*>(zero) = 1;
}

std::string caughtFault(const char* name, unsigned long code) {
    std::string detail = faultText(code);
    noteHardwareFault(name, detail);
    return detail;
}

template <class F>
auto op(const char* name, F&& f) -> decltype(f()) {
    using R = decltype(f());
    std::optional<R> result;
    auto call = [&] {
        try {
            faultNowIfInjected(name);
            result.emplace(f());
        } catch (...) {
            result.emplace(Error("KERNEL_INTERNAL").with("name", std::string(name)).with("detail", currentText()));
        }
    };
    if (const unsigned long code = faultOf(call)) return Error("KERNEL_INTERNAL").with("name", std::string(name)).with("detail", caughtFault(name, code));
    return std::move(*result);
}

bool askedAlong(const Cancel* c) {
    for (; c; c = c->parent)
        if (c->requested.load(std::memory_order_relaxed)) return true;
    return false;
}

template <class F>
auto timedOp(const char* name, const Cancel* c, F&& f) -> decltype(f(c)) {
    Cancel limit;
    limit.parent = c;
    limit.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(KERNEL_OPERATION_TIME_MAX);
    auto r = op(name, [&] { return f(static_cast<const Cancel*>(&limit)); });
    if (!r.ok() && r.error().code == "KERNEL_CANCELLED" && !askedAlong(c) && !r.error().stringParam("reason")) {
        Error e = r.error();
        e.with("reason", std::string("timeLimit"));
        return e;
    }
    return r;
}

template <class F>
auto query(const char* name, F&& f) -> decltype(f()) {
    using R = decltype(f());
    std::exception_ptr failure;
    std::optional<std::conditional_t<std::is_void_v<R>, char, R>> result;
    auto call = [&] {
        try {
            faultNowIfInjected(name);
            if constexpr (std::is_void_v<R>) f();
            else result.emplace(f());
        } catch (...) {
            failure = std::current_exception();
        }
    };
    if (const unsigned long code = faultOf(call)) throw KernelFailure(std::string("kernel.") + name + ": " + caughtFault(name, code));
    if (failure) {
        try {
            std::rethrow_exception(failure);
        } catch (const KernelFailure&) {
            throw;
        } catch (const Standard_Failure&) {
            throw KernelFailure(std::string("kernel.") + name + ": " + currentText());
        } catch (const std::exception&) {
            throw;
        } catch (...) {
            throw KernelFailure(std::string("kernel.") + name + ": " + currentText());
        }
    }
    if constexpr (!std::is_void_v<R>) return std::move(*result);
}

class GuardedEvaluator final : public GeometryEvaluator {
public:
    explicit GuardedEvaluator(std::shared_ptr<const GeometryEvaluator> inner) : g_(std::move(inner)) {
        dim = g_->dim, lo = g_->lo, hi = g_->hi, orient = g_->orient;
    }
    bool eval(const double* prm, Point3& p, std::array<Vec3, 2>& d1, std::array<Vec3, 3>& d2) const override {
        return guarded([&] { return g_->eval(prm, p, d1, d2); });
    }
    bool nearest(const Point3& q, double* prm) const override {
        return guarded([&] { return g_->nearest(q, prm); });
    }

private:
    template <class F>
    static bool guarded(F&& f) {
        bool ok = false;
        auto call = [&] {
            try {
                ok = f();
            } catch (...) {
                ok = false;
            }
        };
        if (const unsigned long code = faultOf(call)) {
            caughtFault("evaluator", code);
            return false;
        }
        return ok;
    }
    std::shared_ptr<const GeometryEvaluator> g_;
};

class GuardedKernel final : public Kernel, public KernelHlrSelect, public KernelFaceCopy, public KernelHelix, public KernelMeshShell, public KernelSheet,
                            public KernelRay, public KernelForming {
public:
    explicit GuardedKernel(std::unique_ptr<Kernel> inner) : k_(std::move(inner)) {}

    std::optional<RayHit> rayFirstHit(const Shape& s, const Point3& p, const Vec3& d, double tMin) const override {
        const KernelRay* r = rays(*k_);
        if (!r) return std::nullopt;
        return query("rayFirstHit", [&] { return r->rayFirstHit(s, p, d, tMin); });
    }

    Result<std::vector<SilhouetteCurve>> silhouette(const Shape& s, const Vec3& dir, const Cancel* c) const override {
        if (s.null()) return nullShape<Result<std::vector<SilhouetteCurve>>>("silhouette");
        const auto* f = forming(*k_);
        if (!f) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("silhouette"));
        return timedOp("silhouette", c, [&](const Cancel* tc) { return f->silhouette(s, dir, tc); });
    }
    Result<OpResult> scale(const Shape& s, const Point3& center, const Vec3& factors, const Cancel* c) const override {
        if (s.null()) return nullShape<Result<OpResult>>("scale");
        const auto* f = forming(*k_);
        if (!f) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("scale"));
        return timedOp("scale", c, [&](const Cancel* tc) { return f->scale(s, center, factors, tc); });
    }

    Result<Shape> faceCopy(const Shape& s, int f) const override {
        if (s.null()) return nullShape<Result<Shape>>("faceCopy");
        const auto* fc = faceCopies(*k_);
        if (!fc) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("faceCopy"));
        return op("faceCopy", [&] { return fc->faceCopy(s, f); });
    }
    Result<Shape> faceFromBrep(const std::string& t) const override {
        const auto* fc = faceCopies(*k_);
        if (!fc) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("faceFromBrep"));
        return op("faceFromBrep", [&] { return fc->faceFromBrep(t); });
    }
    Result<Shape> facePrism(const Shape& f, const Vec3& v) const override {
        if (f.null()) return nullShape<Result<Shape>>("facePrism");
        const auto* fc = faceCopies(*k_);
        if (!fc) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("facePrism"));
        return op("facePrism", [&] { return fc->facePrism(f, v); });
    }

    Result<OpResult> extrude(const Profile& p, const Extent& e, bool r, const Cancel* c = nullptr) const override {
        return timedOp("extrude", c, [&](const Cancel* tc) { return k_->extrude(p, e, r, tc); });
    }
    Result<OpResult> revolve(const Profile& p, const Axis& a, const RevolveExtent& e, const Cancel* c = nullptr) const override {
        return timedOp("revolve", c, [&](const Cancel* tc) { return k_->revolve(p, a, e, tc); });
    }
    Result<OpResult> boolean(BoolKind kind, const Shape& t, const Shape& tool, const Cancel* c) const override {
        if (t.null() || tool.null()) return nullShape<Result<OpResult>>("boolean");
        return timedOp("boolean", c, [&](const Cancel* tc) { return k_->boolean(kind, t, tool, tc); });
    }
    Result<OpResult> transform(const Shape& s, const Motion& m, const Cancel* c = nullptr) const override {
        if (s.null()) return nullShape<Result<OpResult>>("transform");
        return timedOp("transform", c, [&](const Cancel* tc) { return k_->transform(s, m, tc); });
    }
    Result<OpResult> shell(const Shape& b, const std::vector<int>& f, double t, bool o, const Cancel* c) const override {
        if (b.null()) return nullShape<Result<OpResult>>("shell");
        return timedOp("shell", c, [&](const Cancel* tc) { return k_->shell(b, f, t, o, tc); });
    }
    Result<OpResult> draft(const Shape& b, const std::vector<int>& f, const Point3& p, const Vec3& d, double a, const Cancel* c) const override {
        if (b.null()) return nullShape<Result<OpResult>>("draft");
        return timedOp("draft", c, [&](const Cancel* tc) { return k_->draft(b, f, p, d, a, tc); });
    }
    Result<OpResult> loft(const std::vector<Profile>& s, const Cancel* c) const override {
        return timedOp("loft", c, [&](const Cancel* tc) { return k_->loft(s, tc); });
    }
    Result<OpResult> helicalSweep(const Profile& p, const Axis& a, double pitch, double turns, const Cancel* c) const override {
        return timedOp("helicalSweep", c, [&](const Cancel* tc) { return k_->helicalSweep(p, a, pitch, turns, tc); });
    }
    Result<OpResult> taperedHelicalSweep(const Profile& p, const Axis& a, double pitch, double turns, double taper, const Cancel* c) const override {
        const KernelHelix* h = helix(*k_);
        if (!h) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("taperedHelicalSweep"));
        return op("taperedHelicalSweep", [&] { return h->taperedHelicalSweep(p, a, pitch, turns, taper, c); });
    }
    Result<OpResult> pipeSweep(const Profile& p, const std::vector<PathSegment>& path, const Cancel* c) const override {
        return timedOp("pipeSweep", c, [&](const Cancel* tc) { return k_->pipeSweep(p, path, tc); });
    }
    Result<OpResult> pipeSweepWith(const Profile& p, const std::vector<PathSegment>& path, const SweepOptions& o, const Cancel* c) const override {
        return timedOp("pipeSweepWith", c, [&](const Cancel* tc) { return k_->pipeSweepWith(p, path, o, tc); });
    }
    Result<OpResult> loftAlong(const std::vector<Profile>& s, const std::vector<PathSegment>& path, const SweepOptions& o, const Cancel* c) const override {
        return timedOp("loftAlong", c, [&](const Cancel* tc) { return k_->loftAlong(s, path, o, tc); });
    }
    Result<OpResult> fillet(const Shape& b, const std::vector<EdgeRef>& e, double r, const Cancel* c) const override {
        if (b.null()) return nullShape<Result<OpResult>>("fillet");
        return timedOp("fillet", c, [&](const Cancel* tc) { return k_->fillet(b, e, r, tc); });
    }
    Result<OpResult> chamfer(const Shape& b, const std::vector<EdgeRef>& e, double d, const Cancel* c) const override {
        if (b.null()) return nullShape<Result<OpResult>>("chamfer");
        return timedOp("chamfer", c, [&](const Cancel* tc) { return k_->chamfer(b, e, d, tc); });
    }
    Result<Tessellation> tessellate(const Shape& b, const TessParams& p, const Cancel* c) const override {
        if (b.null()) return nullShape<Result<Tessellation>>("tessellate");
        return timedOp("tessellate", c, [&](const Cancel* tc) { return k_->tessellate(b, p, tc); });
    }

    Counts counts(const Shape& s) const override {
        if (s.null()) nullShapeQuery("counts");
        return query("counts", [&] { return k_->counts(s); });
    }
    std::vector<int> solidFaces(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("solidFaces");
        return query("solidFaces", [&] { return k_->solidFaces(s, i); });
    }
    std::vector<int> faceEdges(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("faceEdges");
        return query("faceEdges", [&] { return k_->faceEdges(s, i); });
    }
    std::pair<int, int> edgeFaces(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("edgeFaces");
        return query("edgeFaces", [&] { return k_->edgeFaces(s, i); });
    }
    std::pair<int, int> edgeVertices(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("edgeVertices");
        return query("edgeVertices", [&] { return k_->edgeVertices(s, i); });
    }
    std::vector<int> vertexFaces(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("vertexFaces");
        return query("vertexFaces", [&] { return k_->vertexFaces(s, i); });
    }
    std::vector<int> vertexEdges(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("vertexEdges");
        return query("vertexEdges", [&] { return k_->vertexEdges(s, i); });
    }

    MassProperties massProperties(const Shape& s) const override {
        if (s.null()) nullShapeQuery("massProperties");
        return query("massProperties", [&] { return k_->massProperties(s); });
    }
    double volume(const Shape& s) const override {
        if (s.null()) nullShapeQuery("volume");
        return query("volume", [&] { return k_->volume(s); });
    }
    BBox3 bbox(const Shape& s) const override {
        if (s.null()) nullShapeQuery("bbox");
        return query("bbox", [&] { return k_->bbox(s); });
    }
    double faceArea(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("faceArea");
        return query("faceArea", [&] { return k_->faceArea(s, i); });
    }
    Point3 faceCentroid(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("faceCentroid");
        return query("faceCentroid", [&] { return k_->faceCentroid(s, i); });
    }
    double edgeLength(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("edgeLength");
        return query("edgeLength", [&] { return k_->edgeLength(s, i); });
    }
    Point3 edgeCentroid(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("edgeCentroid");
        return query("edgeCentroid", [&] { return k_->edgeCentroid(s, i); });
    }
    Point3 edgeMidpoint(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("edgeMidpoint");
        return query("edgeMidpoint", [&] { return k_->edgeMidpoint(s, i); });
    }
    Point3 vertexPoint(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("vertexPoint");
        return query("vertexPoint", [&] { return k_->vertexPoint(s, i); });
    }
    Vec3 faceNormalAt(const Shape& s, int i, const Point3& p) const override {
        if (s.null()) nullShapeQuery("faceNormalAt");
        return query("faceNormalAt", [&] { return k_->faceNormalAt(s, i, p); });
    }
    double distanceToFace(const Shape& s, int i, const Point3& p) const override {
        if (s.null()) nullShapeQuery("distanceToFace");
        return query("distanceToFace", [&] { return k_->distanceToFace(s, i, p); });
    }
    Point3 closestPointOnFace(const Shape& s, int i, const Point3& p) const override {
        if (s.null()) nullShapeQuery("closestPointOnFace");
        return query("closestPointOnFace", [&] { return k_->closestPointOnFace(s, i, p); });
    }
    double distanceToEdge(const Shape& s, int i, const Point3& p) const override {
        if (s.null()) nullShapeQuery("distanceToEdge");
        return query("distanceToEdge", [&] { return k_->distanceToEdge(s, i, p); });
    }
    bool rayHitsShape(const Shape& s, const Point3& p, const Vec3& d, double tMin) const override {
        return query("rayHitsShape", [&] { return k_->rayHitsShape(s, p, d, tMin); });
    }
    SurfaceInfo faceSurface(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("faceSurface");
        return query("faceSurface", [&] { return k_->faceSurface(s, i); });
    }
    CurveInfo edgeCurve(const Shape& s, int i) const override {
        if (s.null()) nullShapeQuery("edgeCurve");
        return query("edgeCurve", [&] { return k_->edgeCurve(s, i); });
    }
    Result<std::shared_ptr<const GeometryEvaluator>> faceEvaluator(const Shape& s, int i) const override {
        using R = Result<std::shared_ptr<const GeometryEvaluator>>;
        if (s.null()) return nullShape<R>("faceEvaluator");
        R r = op("faceEvaluator", [&] { return k_->faceEvaluator(s, i); });
        if (!r) return r;
        return std::shared_ptr<const GeometryEvaluator>(std::make_shared<GuardedEvaluator>(*r));
    }
    Result<std::shared_ptr<const GeometryEvaluator>> edgeEvaluator(const Shape& s, int i) const override {
        using R = Result<std::shared_ptr<const GeometryEvaluator>>;
        if (s.null()) return nullShape<R>("edgeEvaluator");
        R r = op("edgeEvaluator", [&] { return k_->edgeEvaluator(s, i); });
        if (!r) return r;
        return std::shared_ptr<const GeometryEvaluator>(std::make_shared<GuardedEvaluator>(*r));
    }
    Result<Curve2> projectEdge(const Shape& s, int i, const Plane& p, bool ellipses = false) const override {
        if (s.null()) return nullShape<Result<Curve2>>("projectEdge");
        return op("projectEdge", [&] { return k_->projectEdge(s, i, p, ellipses); });
    }
    Result<Point3> extremePoint(const Shape& s, const CurveSet& q, const Vec3& d) const override {
        if (s.null()) return nullShape<Result<Point3>>("extremePoint");
        return op("extremePoint", [&] { return k_->extremePoint(s, q, d); });
    }
    Result<std::vector<std::vector<Point3>>> curvePoints(const Shape& s, const CurveSet& q, double deflection) const override {
        if (s.null()) return nullShape<Result<std::vector<std::vector<Point3>>>>("curvePoints");
        return op("curvePoints", [&] { return k_->curvePoints(s, q, deflection); });
    }
    double distanceToShape(const Shape& s, const Point3& p) const override {
        return query("distanceToShape", [&] { return k_->distanceToShape(s, p); });
    }
    ShapeDistance shapeDistance(const Shape& a, const SubShapeRef& ra, const Shape& b, const SubShapeRef& rb) const override {
        return query("shapeDistance", [&] { return k_->shapeDistance(a, ra, b, rb); });
    }

    Result<HlrProjection> hiddenLineProjection(const std::vector<PlacedShape>& items, const ViewDirection& v, const HlrParams& p,
                                               const Cancel* c) const override {
        return timedOp("hiddenLineProjection", c, [&](const Cancel* tc) { return k_->hiddenLineProjection(items, v, p, tc); });
    }
    Result<HlrProjection> hiddenLineProjectionOf(const std::vector<PlacedShape>& items, const std::vector<int>& selected, const ViewDirection& v,
                                                 const HlrParams& p, const Cancel* c) const override {
        const KernelHlrSelect* inner = hlrSelectOps(*k_);
        if (!inner) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("hiddenLineProjectionOf"));
        return op("hiddenLineProjectionOf", [&] { return inner->hiddenLineProjectionOf(items, selected, v, p, c); });
    }
    Result<SectionCut> sectionCut(const std::vector<PlacedShape>& items, const ViewDirection& v, const Point3& o, const HlrParams& p,
                                  const Cancel* c) const override {
        return timedOp("sectionCut", c, [&](const Cancel* tc) { return k_->sectionCut(items, v, o, p, tc); });
    }

    Result<OpResult> removeFaces(const Shape& b, const std::vector<int>& f, const Cancel* c) const override {
        if (b.null()) return nullShape<Result<OpResult>>("removeFaces");
        return timedOp("removeFaces", c, [&](const Cancel* tc) { return k_->removeFaces(b, f, tc); });
    }
    Result<std::vector<Curve2>> planeSection(const Shape& s, const Plane& p, bool splines) const override {
        return op("planeSection", [&] { return k_->planeSection(s, p, splines); });
    }
    Result<Shape> solidFromFaces(const SolidSpec& s, const Cancel* c) const override {
        return timedOp("solidFromFaces", c, [&](const Cancel* tc) { return k_->solidFromFaces(s, tc); });
    }
    Result<Shape> solidFromSurface(const BSplineSurfaceSpec& s, const Cancel* c) const override {
        return timedOp("solidFromSurface", c, [&](const Cancel* tc) { return k_->solidFromSurface(s, tc); });
    }
    Result<OpResult> thickenSheet(const SheetSpec& s, double t, SheetSide side, const Cancel* c) const override {
        return op("thickenSheet", [&] { return kernel::thickenSheet(*k_, s, t, side, c); });
    }
    Result<OpResult> trimBySheet(const Shape& b, const SheetSpec& s, bool keep, const Cancel* c) const override {
        return op("trimBySheet", [&] { return kernel::trimBySheet(*k_, b, s, keep, c); });
    }
    Result<OpResult> knurlCut(const Shape& t, const Shape& tools, const KnurlSpec& spec, const Cancel* c) const override {
        if (t.null() || tools.null()) return nullShape<Result<OpResult>>("knurlCut");
        return timedOp("knurlCut", c, [&](const Cancel* tc) { return k_->knurlCut(t, tools, spec, tc); });
    }
    Result<FaceBlend> faceBlendTool(const Shape& b, const std::vector<int>& f1, const std::vector<int>& f2, double r,
                                    const Cancel* c, int corner = 0) const override {
        if (b.null()) return nullShape<Result<FaceBlend>>("faceBlendTool");
        return timedOp("faceBlendTool", c, [&](const Cancel* tc) { return k_->faceBlendTool(b, f1, f2, r, tc, corner); });
    }
    Result<FaceBlend> edgeBlendTool(const Shape& b, int e, const std::vector<std::pair<double, double>>& law, bool chamfer,
                                    const Cancel* c) const override {
        if (b.null()) return nullShape<Result<FaceBlend>>("edgeBlendTool");
        return timedOp("edgeBlendTool", c, [&](const Cancel* tc) { return k_->edgeBlendTool(b, e, law, chamfer, tc); });
    }
    Result<std::vector<std::pair<double, double>>> edgeBlendLimits(const Shape& b, int e, double size, int samples, bool chamfer,
                                                                   const Cancel* c) const override {
        if (b.null()) return nullShape<Result<std::vector<std::pair<double, double>>>>("edgeBlendLimits");
        return timedOp("edgeBlendLimits", c, [&](const Cancel* tc) { return k_->edgeBlendLimits(b, e, size, samples, chamfer, tc); });
    }
    Result<FaceBlend> fullRoundTool(const Shape& b, int spine, int s1, int s2, int m, const Cancel* c) const override {
        if (b.null()) return nullShape<Result<FaceBlend>>("fullRoundTool");
        return timedOp("fullRoundTool", c, [&](const Cancel* tc) { return k_->fullRoundTool(b, spine, s1, s2, m, tc); });
    }
    Result<OpResult> developedSolid(const DevelopedSpec& s, const Cancel* c) const override {
        return timedOp("developedSolid", c, [&](const Cancel* tc) { return k_->developedSolid(s, tc); });
    }
    Result<Developability> faceDevelopability(const Shape& s, int f) const override {
        if (s.null()) return nullShape<Result<Developability>>("faceDevelopability");
        return op("faceDevelopability", [&] { return k_->faceDevelopability(s, f); });
    }
    Result<std::vector<DevelopedSection>> sectionCurvesOnFace(const Shape& t, const DevelopMap& m, const Profile& r, const Cancel* c) const override {
        if (t.null()) return nullShape<Result<std::vector<DevelopedSection>>>("sectionCurvesOnFace");
        return timedOp("sectionCurvesOnFace", c, [&](const Cancel* tc) { return k_->sectionCurvesOnFace(t, m, r, tc); });
    }
    Result<RuledDevelopment> developRuled(const Shape& s, int f, double t, const Cancel* c) const override {
        if (s.null()) return nullShape<Result<RuledDevelopment>>("developRuled");
        return timedOp("developRuled", c, [&](const Cancel* tc) { return k_->developRuled(s, f, t, tc); });
    }
    Result<OpResult> splitFace(const Shape& s, int f, const std::vector<Segment3>& cuts, const Cancel* c) const override {
        if (s.null()) return nullShape<Result<OpResult>>("splitFace");
        return timedOp("splitFace", c, [&](const Cancel* tc) { return k_->splitFace(s, f, cuts, tc); });
    }
    Result<Shape> prismFromSurface(const BSplineSurfaceSpec& s, const Vec3& d, const Cancel* c) const override {
        return timedOp("prismFromSurface", c, [&](const Cancel* tc) { return k_->prismFromSurface(s, d, tc); });
    }
    Result<Shape> solidFromMesh(const MeshSpec& m, const Cancel* c) const override {
        return timedOp("solidFromMesh", c, [&](const Cancel* tc) { return k_->solidFromMesh(m, tc); });
    }
    Result<Shape> shellFromMesh(const MeshSpec& m, const Cancel* c) const override {
        const KernelMeshShell* inner = meshShell(*k_);
        if (!inner) return Error("KERNEL_NOT_SUPPORTED").with("name", std::string("shellFromMesh"));
        return op("shellFromMesh", [&] { return inner->shellFromMesh(m, c); });
    }

    ValidityReport checkValidity(const Shape& s) const override {
        if (s.null()) nullShapeQuery("checkValidity");
        return query("checkValidity", [&] { return k_->checkValidity(s); });
    }
    Result<Shape> unifyFaces(const Shape& s) const override {
        if (s.null()) return nullShape<Result<Shape>>("unifyFaces");
        return op("unifyFaces", [&] { return k_->unifyFaces(s); });
    }
    Result<CanonicalFaces> canonicalFaces(const Shape& s, double tolerance) const override {
        if (s.null()) return nullShape<Result<CanonicalFaces>>("canonicalFaces");
        return op("canonicalFaces", [&] { return k_->canonicalFaces(s, tolerance); });
    }
    Result<std::vector<ShapeDefect>> analyzeShape(const Shape& s) const override {
        if (s.null()) return nullShape<Result<std::vector<ShapeDefect>>>("analyzeShape");
        return op("analyzeShape", [&] { return k_->analyzeShape(s); });
    }
    Result<std::optional<ShapeDefect>> selfIntersection(const Shape& s, const Cancel* c) const override {
        if (s.null()) return nullShape<Result<std::optional<ShapeDefect>>>("selfIntersection");
        return timedOp("selfIntersection", c, [&](const Cancel* tc) { return k_->selfIntersection(s, tc); });
    }
    Result<HealResult> healShape(const Shape& s, double t, const Cancel* c = nullptr) const override {
        if (s.null()) return nullShape<Result<HealResult>>("healShape");
        return timedOp("healShape", c, [&](const Cancel* tc) { return k_->healShape(s, t, tc); });
    }
    OpResult combine(const std::vector<Shape>& shapes) const override {
        if (anyNull(shapes)) nullShapeQuery("combine");
        return query("combine", [&] { return k_->combine(shapes); });
    }
    std::vector<std::pair<Shape, std::vector<int>>> components(const Shape& s) const override {
        if (s.null()) nullShapeQuery("components");
        return query("components", [&] { return k_->components(s); });
    }
    KernelInfo info() const override { return query("info", [&] { return k_->info(); }); }

    Result<std::string> shapeToBrep(const Shape& s) const override {
        if (s.null()) return nullShape<Result<std::string>>("shapeToBrep");
        return op("shapeToBrep", [&] { return k_->shapeToBrep(s); });
    }
    Result<Shape> shapeFromBrep(const std::string& text) const override {
        return op("shapeFromBrep", [&] { return k_->shapeFromBrep(text); });
    }
    Result<std::string> shapesToBlob(const std::vector<Shape>& shapes) const override {
        if (anyNull(shapes)) return nullShape<Result<std::string>>("shapesToBlob");
        return op("shapesToBlob", [&] { return k_->shapesToBlob(shapes); });
    }
    Result<std::vector<Shape>> shapesFromBlob(const std::string& blob) const override {
        return op("shapesFromBlob", [&] { return k_->shapesFromBlob(blob); });
    }
    Status writeStep(const std::string& path, const StepModel& model, const Cancel* c = nullptr) const override {
        for (const auto& p : model.products)
            if (p.shape && p.shape->null()) return nullShape<Status>("writeStep");
        return timedOp("writeStep", c, [&](const Cancel* tc) { return k_->writeStep(path, model, tc); });
    }
    Result<StepModel> readStep(const std::string& path, const Cancel* c = nullptr) const override {
        return timedOp("readStep", c, [&](const Cancel* tc) { return k_->readStep(path, tc); });
    }
    Status writeIges(const std::string& path, const StepModel& model, const IgesWriteOptions& options) const override {
        for (const auto& p : model.products)
            if (p.shape && p.shape->null()) return nullShape<Status>("writeIges");
        return op("writeIges", [&] { return k_->writeIges(path, model, options); });
    }
    Result<StepModel> readIges(const std::string& path) const override {
        return op("readIges", [&] { return k_->readIges(path); });
    }

private:
    std::unique_ptr<Kernel> k_;
};

}

void throwOcctFailure(const std::string& message) { throw Standard_DomainError(message.c_str()); }

std::unique_ptr<Kernel> guardKernel(std::unique_ptr<Kernel> inner) { return std::make_unique<GuardedKernel>(std::move(inner)); }

}
