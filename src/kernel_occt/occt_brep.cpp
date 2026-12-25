// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "kernel_occt/occt_brep.h"

#include <BRepBuilderAPI_Copy.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Compound.hxx>

#include <sstream>

namespace construe::kernel::occt {

Result<std::string> brepWrite(const TopoDS_Shape& s) {
    BRepBuilderAPI_Copy copier(s,  true,  false);
    TopoDS_Shape copy = copier.Shape();
    BRepTools::Clean(copy);
    std::ostringstream os;
    BRepTools::Write(copy, os);
    return os.str();
}

Result<TopoDS_Shape> brepRead(const std::string& text) {
    try {
        std::istringstream is(text);
        TopoDS_Shape s;
        BRep_Builder b;
        BRepTools::Read(s, is, b);
        if (s.IsNull() || !TopExp_Explorer(s, TopAbs_FACE).More())
            return Error("KERNEL_IMPORT_FAILED").with("detail", std::string(s.IsNull() ? "brep parse" : "no solids"));
        return s;
    } catch (const Standard_Failure& e) {
        return Error("KERNEL_IMPORT_FAILED").with("detail", std::string(e.GetMessageString()));
    }
}

}
