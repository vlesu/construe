// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt_exchange/kernel_occt_exchange.h"

#include "kernel_occt_exchange/occt_exchange.h"

#include "kernel/exchange.h"
#include "kernel/kernel_boolean.h"
#include "kernel/kernel_exchange.h"

#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shell.hxx>
#include <gp_Trsf.hxx>

#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace construe::kernel_occt_exchange {

namespace {

using kernel::Kernel;
using kernel::Shape;
using kernel::StepModel;

TopTools_IndexedMapOfShape facesOf(const TopoDS_Shape& compound) {
    TopTools_IndexedMapOfShape faces;
    for (TopExp_Explorer ex(compound, TopAbs_FACE); ex.More(); ex.Next()) faces.Add(ex.Current());
    return faces;
}

TopoDS_Compound bodyCompound(const TopoDS_Shape& s) {
    TopoDS_Compound c;
    BRep_Builder b;
    b.MakeCompound(c);
    for (TopExp_Explorer ex(s, TopAbs_SOLID); ex.More(); ex.Next()) b.Add(c, ex.Current());
    for (TopExp_Explorer ex(s, TopAbs_SHELL, TopAbs_SOLID); ex.More(); ex.Next()) b.Add(c, ex.Current());
    for (TopExp_Explorer ex(s, TopAbs_FACE, TopAbs_SHELL); ex.More(); ex.Next()) {
        TopoDS_Shell sh;
        b.MakeShell(sh);
        b.Add(sh, ex.Current());
        b.Add(c, sh);
    }
    return c;
}

Error occtError(const char* op, const Standard_Failure& e) {
    return Error("KERNEL_INTERNAL")
        .with("name", std::string(op))
        .with("detail", std::string("OCCT ") + e.ExceptionType() + (e.what() && *e.what() ? std::string(": ") + e.what() : ""));
}

Result<std::vector<OccStepProduct>> productsOf(const Kernel& k, const StepModel& model) {
    std::vector<OccStepProduct> ps;
    for (const auto& p : model.products) {
        OccStepProduct o;
        o.name = p.name;
        o.color = p.color;
        if (p.shape) {
            auto text = kernel::exchange(k).shapeToBrep(*p.shape);
            if (!text) return text.error();
            std::istringstream is(*text);
            BRep_Builder b;
            BRepTools::Read(o.shape, is, b);
            const TopTools_IndexedMapOfShape faces = facesOf(o.shape);
            for (const auto& [fi, col] : p.faceColors)
                if (fi >= 0 && fi < faces.Extent()) o.faceColors.push_back({faces(fi + 1), col});
        }
        for (const auto& c : p.components) {
            gp_Trsf t;
            const auto& r = c.motion.r;
            t.SetValues(r[0], r[1], r[2], c.motion.t.x(), r[3], r[4], r[5], c.motion.t.y(), r[6], r[7], r[8], c.motion.t.z());
            o.components.push_back({c.product, t, c.name});
        }
        ps.push_back(std::move(o));
    }
    return ps;
}

Result<StepModel> modelOf(const Kernel& k, const std::vector<OccStepProduct>& products, int root) {
    StepModel m;
    m.root = root;
    for (const auto& o : products) {
        kernel::StepProduct p;
        p.name = o.name;
        p.color = o.color;
        if (!o.shape.IsNull()) {
            const TopoDS_Compound solids = bodyCompound(o.shape);
            const TopTools_IndexedMapOfShape faces = facesOf(solids);
            if (!TopExp_Explorer(solids, TopAbs_FACE).More()) {
                p.shape = kernel::booleans(k).combine({}).shape;
            } else {
                std::ostringstream os;
                BRepTools::Write(solids, os);
                auto s = kernel::exchange(k).shapeFromBrep(os.str());
                if (!s) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("brep transfer"));
                p.shape = *s;
                for (const auto& [face, col] : o.faceColors)
                    if (const int fi = faces.FindIndex(face); fi > 0) p.faceColors[fi - 1] = col;
            }
        }
        for (const auto& [prod, t, name] : o.components) {
            kernel::StepComponent c;
            c.product = prod;
            c.name = name;
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j) c.motion.r[size_t(3 * i + j)] = t.Value(i + 1, j + 1);
            const gp_XYZ tr = t.TranslationPart();
            c.motion.t = Vec3(tr.X(), tr.Y(), tr.Z());
            p.components.push_back(std::move(c));
        }
        m.products.push_back(std::move(p));
    }
    return m;
}

}

Status writeStep(const Kernel& k, const std::string& path, const StepModel& model, const Cancel* cancel) {
    try {
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        auto ps = productsOf(k, model);
        if (!ps) return ps.error();
        return stepWrite(path, *ps, model.root, cancel);
    } catch (const Standard_Failure& e) {
        return occtError("writeStep", e);
    }
}

Result<StepModel> readStep(const Kernel& k, const std::string& path, const Cancel* cancel) {
    try {
        auto r = stepRead(path, cancel);
        if (!r) return r.error();
        auto m = modelOf(k, r->first, r->second);
        if (cancelled(cancel)) return Error("KERNEL_CANCELLED");
        return m;
    } catch (const Standard_Failure& e) {
        return occtError("readStep", e);
    }
}

Status writeIges(const Kernel& k, const std::string& path, const StepModel& model, const kernel::IgesWriteOptions& options) {
    try {
        auto ps = productsOf(k, model);
        if (!ps) return ps.error();
        return igesWrite(path, *ps, model.root, options.surfaces);
    } catch (const Standard_Failure& e) {
        return occtError("writeIges", e);
    }
}

Result<StepModel> readIges(const Kernel& k, const std::string& path) {
    try {
        auto r = igesRead(path);
        if (!r) return r.error();
        auto m = modelOf(k, r->products, r->root);
        if (!m) return m;
        m->sewnBodies = r->sewn;
        m->openFaces = r->openFaces;
        return m;
    } catch (const Standard_Failure& e) {
        return occtError("readIges", e);
    }
}

}
