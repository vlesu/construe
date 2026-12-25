// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt_exchange/occt_exchange.h"

#include "base_util/long_path.h"

#include <BRepBuilderAPI_Copy.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <Message_ProgressIndicator.hxx>
#include <Message_ProgressScope.hxx>
#include <Interface_Static.hxx>
#include <Quantity_Color.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <IGESCAFControl_Reader.hxx>
#include <IGESCAFControl_Writer.hxx>
#include <IGESControl_Controller.hxx>
#include <ShapeFix_Solid.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPCAFControl_Writer.hxx>
#include <Standard_Failure.hxx>
#include <TDF_Label.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDF_Tool.hxx>
#include <TDataStd_Name.hxx>
#include <TDocStd_Document.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Shell.hxx>
#include <XCAFApp_Application.hxx>
#include <XCAFDoc_ColorTool.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace construe::kernel_occt_exchange {

namespace {

Quantity_Color colorOf(const std::string& hex) {
    unsigned r = 0, g = 0, b = 0;
    std::sscanf(hex.c_str(), "#%02x%02x%02x", &r, &g, &b);
    return Quantity_Color(r / 255.0, g / 255.0, b / 255.0, Quantity_TOC_sRGB);
}

std::string hexOf(const Quantity_Color& c) {
    Standard_Real r = 0, g = 0, b = 0;
    c.Values(r, g, b, Quantity_TOC_sRGB);
    auto q = [](double v) { return unsigned(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02X%02X%02X", q(r), q(g), q(b));
    return buf;
}

TCollection_ExtendedString ext(const std::string& utf8) { return TCollection_ExtendedString(utf8.c_str(), Standard_True); }

std::string utf8Of(const TCollection_ExtendedString& s) {
    std::string out(size_t(s.LengthOfCString()) + 1, '\0');
    Standard_PCharacter p = out.data();
    s.ToUTF8CString(p);
    out.resize(std::strlen(out.c_str()));
    return out;
}

std::string nameOf(const TDF_Label& l) {
    Handle(TDataStd_Name) n;
    return l.FindAttribute(TDataStd_Name::GetID(), n) ? utf8Of(n->Get()) : std::string();
}

TopoDS_Shape solidsCompound(const TopoDS_Shape& s) {
    TopoDS_Compound c;
    BRep_Builder b;
    b.MakeCompound(c);
    for (TopExp_Explorer ex(s, TopAbs_SOLID); ex.More(); ex.Next()) b.Add(c, ex.Current());
    return c;
}

bool hasSolid(const TopoDS_Shape& s) { return !s.IsNull() && TopExp_Explorer(s, TopAbs_SOLID).More(); }

TopoDS_Shape solidOfShell(const TopoDS_Shell& sh) {
    if (!BRep_Tool::IsClosed(sh)) return {};
    BRepBuilderAPI_MakeSolid ms(sh);
    if (!ms.IsDone()) return {};
    ShapeFix_Solid fix;
    fix.Init(ms.Solid());
    fix.Perform();
    return hasSolid(fix.Shape()) ? solidsCompound(fix.Shape()) : TopoDS_Shape();
}

TopoDS_Shape sewnSurfaces(const TopoDS_Shape& s) {
    BRepBuilderAPI_Sewing sew(OCCT_IGES_SEW_TOL);
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) sew.Add(ex.Current());
    sew.Perform();
    const TopoDS_Shape sewn = sew.SewedShape();
    TopoDS_Compound c;
    BRep_Builder b;
    b.MakeCompound(c);
    for (TopExp_Explorer ex(sewn, TopAbs_SHELL); ex.More(); ex.Next()) {
        const TopoDS_Shape solid = solidOfShell(TopoDS::Shell(ex.Current()));
        b.Add(c, solid.IsNull() ? ex.Current() : solid);
    }
    for (TopExp_Explorer fx(sewn, TopAbs_FACE, TopAbs_SHELL); fx.More(); fx.Next()) b.Add(c, fx.Current());
    return c;
}

Handle(TDocStd_Document) newDoc() {
    Handle(XCAFApp_Application) app = XCAFApp_Application::GetApplication();
    Handle(TDocStd_Document) doc;
    app->NewDocument("MDTV-XCAF", doc);
    return doc;
}

}

namespace {

Handle(TDocStd_Document) productsDoc(const std::vector<OccStepProduct>& products, int root) {
    Handle(TDocStd_Document) doc = newDoc();
    Handle(XCAFDoc_ShapeTool) st = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) ct = XCAFDoc_DocumentTool::ColorTool(doc->Main());
    std::vector<TDF_Label> labels(products.size());
    std::vector<int> state(products.size(), 0);
    std::function<void(int)> make = [&](int i) {
        if (state[size_t(i)] == 2) return;
        state[size_t(i)] = 1;
        const auto& p = products[size_t(i)];
        for (const auto& c : p.components)
            if (state[size_t(std::get<0>(c))] == 0) make(std::get<0>(c));
        TDF_Label l;
        if (!p.shape.IsNull()) {
            l = st->AddShape(p.shape, Standard_False);
            if (p.color) ct->SetColor(l, colorOf(*p.color), XCAFDoc_ColorSurf);
            for (const auto& [face, color] : p.faceColors) {
                TDF_Label fl = st->AddSubShape(l, face);
                if (!fl.IsNull()) ct->SetColor(fl, colorOf(color), XCAFDoc_ColorSurf);
            }
        } else {
            l = st->NewShape();
            for (const auto& [prod, trsf, name] : p.components) {
                TDF_Label cl = st->AddComponent(l, labels[size_t(prod)], TopLoc_Location(trsf));
                if (!cl.IsNull() && !name.empty()) TDataStd_Name::Set(cl, ext(name));
            }
        }
        if (!p.name.empty()) TDataStd_Name::Set(l, ext(p.name));
        labels[size_t(i)] = l;
        state[size_t(i)] = 2;
    };
    make(root);
    st->UpdateAssemblies();
    return doc;
}

class CancelIndicator final : public Message_ProgressIndicator {
public:
    explicit CancelIndicator(const Cancel* cancel) : cancel_(cancel) {}
    bool UserBreak() override { return cancelled(cancel_); }
    void Show(const Message_ProgressScope&, const bool) override {}

private:
    const Cancel* cancel_;
};

Error cancelledError() { return Error("KERNEL_CANCELLED"); }

Status writeRenamed(const std::string& path, const char* what, const std::function<bool(const char*)>& write,
                    const Cancel* cancel = nullptr) {
    if (auto tooLong = pathTooLong(path, 4)) return *tooLong;
    const auto target = std::filesystem::u8path(path);
    auto tmp = target;
    tmp += ".tmp";
    const auto tmpU8 = tmp.u8string();
    std::error_code ec;
    if (cancelled(cancel)) return cancelledError();
    const bool written = write(std::string(tmpU8.begin(), tmpU8.end()).c_str());
    if (cancelled(cancel)) {
        std::filesystem::remove(tmp, ec);
        return cancelledError();
    }
    if (!written) {
        std::filesystem::remove(tmp, ec);
        return Error("IO_WRITE").with("detail", std::string(what)).with("file", path);
    }
    std::filesystem::rename(tmp, target, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return Error("IO_WRITE").with("detail", std::string("rename")).with("file", path);
    }
    return okStatus();
}

}

Status stepWrite(const std::string& path, const std::vector<OccStepProduct>& products, int root, const Cancel* cancel) {
    if (cancelled(cancel)) return cancelledError();
    try {
        Handle(TDocStd_Document) doc = productsDoc(products, root);
        Interface_Static::SetCVal("write.step.unit", "MM");
        Interface_Static::SetCVal("write.step.schema", "AP214IS");
        STEPCAFControl_Writer w;
        w.SetColorMode(Standard_True);
        w.SetNameMode(Standard_True);
        CancelIndicator progress(cancel);
        const bool transferred = w.Transfer(doc, STEPControl_AsIs, nullptr, progress.Start());
        if (cancelled(cancel)) return cancelledError();
        if (!transferred) return Error("IO_WRITE").with("detail", std::string("step transfer")).with("file", path);
        return writeRenamed(path, "step write", [&](const char* f) { return w.Write(f) == IFSelect_RetDone; }, cancel);
    } catch (const Standard_Failure& e) {
        return Error("IO_WRITE").with("detail", std::string(e.GetMessageString())).with("file", path);
    }
}

Status igesWrite(const std::string& path, const std::vector<OccStepProduct>& products, int root, bool surfacesOnly) {
    try {
        Handle(TDocStd_Document) doc = productsDoc(products, root);
        IGESControl_Controller::Init();
        Interface_Static::SetIVal("write.iges.brep.mode", surfacesOnly ? 0 : 1);
        Interface_Static::SetCVal("write.iges.unit", "MM");
        IGESCAFControl_Writer w;
        w.SetColorMode(Standard_True);
        w.SetNameMode(Standard_True);
        if (!w.Transfer(doc)) return Error("IO_WRITE").with("detail", std::string("iges transfer")).with("file", path);
        return writeRenamed(path, "iges write", [&](const char* f) { return bool(w.Write(f)); });
    } catch (const Standard_Failure& e) {
        return Error("IO_WRITE").with("detail", std::string(e.GetMessageString())).with("file", path);
    }
}

namespace {

struct DocProducts {
    std::vector<OccStepProduct> products;
    std::vector<int> free;
    std::vector<TopoDS_Shape> loose;
    std::vector<int> looseProducts;
};

std::optional<std::string> shapeColor(const Handle(XCAFDoc_ColorTool)& ct, const TopoDS_Shape& s) {
    Quantity_Color c;
    if (ct->GetColor(s, XCAFDoc_ColorSurf, c) || ct->GetColor(s, XCAFDoc_ColorGen, c)) return hexOf(c);
    std::optional<std::string> common;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        if (!(ct->GetColor(ex.Current(), XCAFDoc_ColorSurf, c) || ct->GetColor(ex.Current(), XCAFDoc_ColorGen, c))) return std::nullopt;
        const std::string h = hexOf(c);
        if (common && *common != h) return std::nullopt;
        common = h;
    }
    return common;
}

void splitIges(const Handle(XCAFDoc_ShapeTool)& st, const Handle(XCAFDoc_ColorTool)& ct, OccStepProduct& p,
               std::vector<OccStepProduct>& products) {
    std::vector<TopoDS_Shape> solids;
    for (TopExp_Explorer ex(p.shape, TopAbs_SOLID); ex.More(); ex.Next()) solids.push_back(ex.Current());
    auto own = [&](const TopoDS_Shape& solid, OccStepProduct& q) {
        if (!q.color) q.color = shapeColor(ct, solid);
        for (const auto& [face, col] : p.faceColors)
            for (TopExp_Explorer ex(solid, TopAbs_FACE); ex.More(); ex.Next())
                if (ex.Current().IsSame(face) && col != q.color.value_or("")) q.faceColors.push_back({face, col});
    };
    if (solids.size() == 1) {
        OccStepProduct q;
        q.color = p.color;
        own(solids.front(), q);
        p.color = q.color;
        p.faceColors = std::move(q.faceColors);
        return;
    }
    for (const auto& solid : solids) {
        OccStepProduct q;
        TDF_Label sl;
        if (st->Search(solid, sl, Standard_False, Standard_False, Standard_True)) q.name = nameOf(sl);
        q.shape = solidsCompound(solid);
        own(solid, q);
        products.push_back(std::move(q));
        p.components.push_back({int(products.size()) - 1, gp_Trsf(), std::string()});
    }
    p.shape = TopoDS_Shape();
    p.faceColors.clear();
}

DocProducts readDoc(const Handle(TDocStd_Document)& doc, bool collectLoose) {
    Handle(XCAFDoc_ShapeTool) st = XCAFDoc_DocumentTool::ShapeTool(doc->Main());
    Handle(XCAFDoc_ColorTool) ct = XCAFDoc_DocumentTool::ColorTool(doc->Main());
    DocProducts out;
    std::map<std::string, int> index;
    std::function<int(const TDF_Label&)> visit = [&](const TDF_Label& l) -> int {
        TCollection_AsciiString entry;
        TDF_Tool::Entry(l, entry);
        const std::string key = entry.ToCString();
        if (auto it = index.find(key); it != index.end()) return it->second;
        OccStepProduct p;
        p.name = nameOf(l);
        Quantity_Color c;
        if (ct->GetColor(l, XCAFDoc_ColorSurf, c) || ct->GetColor(l, XCAFDoc_ColorGen, c)) p.color = hexOf(c);
        bool loose = false;
        if (st->IsAssembly(l)) {
            TDF_LabelSequence comps;
            st->GetComponents(l, comps);
            std::vector<std::tuple<int, gp_Trsf, std::string>> cs;
            for (int i = 1; i <= comps.Length(); ++i) {
                TDF_Label ref;
                if (!st->GetReferredShape(comps.Value(i), ref)) continue;
                const int pi = visit(ref);
                cs.push_back({pi, st->GetLocation(comps.Value(i)).Transformation(), nameOf(comps.Value(i))});
            }
            p.components = std::move(cs);
        } else {
            const TopoDS_Shape s = st->GetShape(l);
            if (hasSolid(s)) {
                p.shape = solidsCompound(s);
                TDF_LabelSequence subs;
                st->GetSubShapes(l, subs);
                for (int i = 1; i <= subs.Length(); ++i) {
                    const TopoDS_Shape fs = st->GetShape(subs.Value(i));
                    Quantity_Color fc;
                    if (fs.ShapeType() == TopAbs_FACE && (ct->GetColor(subs.Value(i), XCAFDoc_ColorSurf, fc) || ct->GetColor(subs.Value(i), XCAFDoc_ColorGen, fc)))
                        p.faceColors.push_back({fs, hexOf(fc)});
                }
                if (collectLoose) {
                    TopoDS_Compound faces;
                    BRep_Builder b;
                    b.MakeCompound(faces);
                    bool any = false;
                    for (TopExp_Explorer ex(s, TopAbs_FACE, TopAbs_SOLID); ex.More(); ex.Next()) b.Add(faces, ex.Current()), any = true;
                    if (any) out.loose.push_back(faces);
                    splitIges(st, ct, p, out.products);
                }
            } else if (collectLoose && !s.IsNull() && TopExp_Explorer(s, TopAbs_FACE).More()) {
                out.loose.push_back(s);
                loose = true;
            } else if (!s.IsNull() && TopExp_Explorer(s, TopAbs_FACE).More()) {
                p.shape = sewnSurfaces(s);
            }
        }
        const int id = int(out.products.size());
        out.products.push_back(std::move(p));
        if (loose) out.looseProducts.push_back(id);
        index[key] = id;
        return id;
    };
    TDF_LabelSequence free;
    st->GetFreeShapes(free);
    for (int i = 1; i <= free.Length(); ++i) out.free.push_back(visit(free.Value(i)));
    return out;
}

int rootOf(std::vector<OccStepProduct>& products, const std::vector<int>& free) {
    if (free.size() == 1) return free.front();
    OccStepProduct top;
    for (int f : free) top.components.push_back({f, gp_Trsf(), std::string()});
    products.push_back(std::move(top));
    return int(products.size()) - 1;
}

std::string nativePath(const std::string& path) {
    const auto u8 = std::filesystem::u8path(path).u8string();
    return std::string(u8.begin(), u8.end());
}

}

Result<std::pair<std::vector<OccStepProduct>, int>> stepRead(const std::string& path, const Cancel* cancel) {
    if (auto tooLong = pathTooLong(path)) return *tooLong;
    if (cancelled(cancel)) return cancelledError();
    std::error_code ec;
    if (!std::filesystem::is_regular_file(std::filesystem::u8path(path), ec))
        return Error("IO_READ").with("detail", std::string("cannot open")).with("file", path);
    try {
        Handle(TDocStd_Document) doc = newDoc();
        STEPCAFControl_Reader r;
        r.SetColorMode(Standard_True);
        r.SetNameMode(Standard_True);
        if (r.ReadFile(nativePath(path).c_str()) != IFSelect_RetDone) {
            if (cancelled(cancel)) return cancelledError();
            return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("not a STEP file"));
        }
        if (cancelled(cancel)) return cancelledError();
        CancelIndicator progress(cancel);
        const bool transferred = r.Transfer(doc, progress.Start());
        if (cancelled(cancel)) return cancelledError();
        if (!transferred) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("transfer"));
        DocProducts d = readDoc(doc, false);
        if (d.free.empty()) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("empty"));
        const int root = rootOf(d.products, d.free);
        return std::make_pair(std::move(d.products), root);
    } catch (const Standard_Failure& e) {
        return Error("KERNEL_IMPORT_FAILED").with("detail", std::string(e.GetMessageString()));
    }
}

Result<OccIgesRead> igesRead(const std::string& path) {
    if (auto tooLong = pathTooLong(path)) return *tooLong;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(std::filesystem::u8path(path), ec))
        return Error("IO_READ").with("detail", std::string("cannot open")).with("file", path);
    try {
        Handle(TDocStd_Document) doc = newDoc();
        IGESControl_Controller::Init();
        IGESCAFControl_Reader r;
        r.SetColorMode(Standard_True);
        r.SetNameMode(Standard_True);
        if (r.ReadFile(nativePath(path).c_str()) != IFSelect_RetDone)
            return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("not an IGES file"));
        if (!r.Transfer(doc)) return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("transfer"));
        DocProducts d = readDoc(doc, true);
        OccIgesRead out;
        std::vector<int> free;
        for (int f : d.free)
            if (std::find(d.looseProducts.begin(), d.looseProducts.end(), f) == d.looseProducts.end()) free.push_back(f);
        if (!d.loose.empty()) {
            BRepBuilderAPI_Sewing sew(OCCT_IGES_SEW_TOL);
            for (const auto& s : d.loose)
                for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) sew.Add(ex.Current());
            sew.Perform();
            const TopoDS_Shape sewn = sew.SewedShape();
            for (TopExp_Explorer ex(sewn, TopAbs_SHELL); ex.More(); ex.Next()) {
                const TopoDS_Shell sh = TopoDS::Shell(ex.Current());
                auto sheet = [&](const TopoDS_Shape& shape) {
                    OccStepProduct p;
                    p.shape = shape;
                    free.push_back(int(d.products.size()));
                    d.products.push_back(std::move(p));
                    ++out.sheets;
                };
                const TopoDS_Shape solid = solidOfShell(sh);
                if (solid.IsNull()) {
                    sheet(sh);
                    continue;
                }
                OccStepProduct p;
                p.shape = solid;
                free.push_back(int(d.products.size()));
                d.products.push_back(std::move(p));
                ++out.sewn;
            }
            for (TopExp_Explorer fx(sewn, TopAbs_FACE, TopAbs_SHELL); fx.More(); fx.Next()) {
                OccStepProduct p;
                p.shape = fx.Current();
                free.push_back(int(d.products.size()));
                d.products.push_back(std::move(p));
                ++out.sheets;
            }
        }
        if (free.empty())
            return Error("KERNEL_IMPORT_FAILED").with("detail", std::string("empty"));
        out.root = rootOf(d.products, free);
        out.products = std::move(d.products);
        return out;
    } catch (const Standard_Failure& e) {
        return Error("KERNEL_IMPORT_FAILED").with("detail", std::string(e.GetMessageString()));
    }
}

}
