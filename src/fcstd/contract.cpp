// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "fcstd/exchange.h"
#include "fcstd/export.h"
#include "fcstd/fcstd.h"
#include "fcstd/file.h"
#include "fcstd/import.h"
#include "fcstd/import_internal.h"
#include "fcstd/materials.h"

#include <utility>

namespace construe::fcstd {

struct FcstdFile {
    FcDocument doc;
};

void FcstdFileDeleter::operator()(FcstdFile* file) const { delete file; }

namespace {

Result<FileHandle> wrap(Result<FcDocument> r) {
    if (!r.ok()) return r.error();
    return FileHandle(new FcstdFile{std::move(*r)});
}

const Property* findProperty(const FcstdFile& file, const std::string& object, const std::string& property) {
    const Object* o = file.doc.find(object);
    return o ? o->prop(property) : nullptr;
}

ObjectInfo info(const Object& o) {
    ObjectInfo r;
    r.name = o.name;
    r.type = o.type;
    r.id = o.id;
    r.label = o.label();
    r.extensions = o.extensions;
    r.properties.reserve(o.properties.size());
    for (const auto& p : o.properties) r.properties.push_back({p.name, p.type});
    return r;
}

FcPlacement toContract(const Placement& p) { return {p.base, p.rotation}; }
Placement fromContract(const FcPlacement& p) {
    Placement r;
    r.base = p.base;
    r.rotation = p.rotation;
    return r;
}

SubLink toContract(const LinkSub& l) { return {l.object, l.subs, l.shadows}; }

SketchGeometry toContract(const SkGeometry& g) {
    SketchGeometry r;
    r.kind = static_cast<SketchGeometry::Kind>(static_cast<int>(g.kind));
    r.typeName = g.typeName;
    r.construction = g.construction;
    r.internalType = g.internalType;
    r.p1 = g.p1;
    r.p2 = g.p2;
    r.center = g.center;
    r.radius = g.radius;
    r.minorRadius = g.minorRadius;
    r.angleXU = g.angleXU;
    r.startAngle = g.startAngle;
    r.endAngle = g.endAngle;
    r.normalDown = g.normalDown;
    r.poles = g.poles;
    r.weights = g.weights;
    r.knots = g.knots;
    r.mults = g.mults;
    r.degree = g.degree;
    r.periodic = g.periodic;
    return r;
}

SketchConstraint toContract(const SkConstraint& c) {
    SketchConstraint r;
    r.type = c.type;
    r.name = c.name;
    r.value = c.value;
    r.driving = c.driving;
    r.active = c.active;
    r.first = c.first;
    r.firstPos = c.firstPos;
    r.second = c.second;
    r.secondPos = c.secondPos;
    r.third = c.third;
    r.thirdPos = c.thirdPos;
    r.alignmentType = c.alignmentType;
    r.alignmentIndex = c.alignmentIndex;
    return r;
}

Result<ImportedDocument> toContract(Result<ImportResult> r) {
    if (!r.ok()) return r.error();
    return ImportedDocument{std::move(r->document), std::move(r->report), std::move(r->elementOf)};
}

}

Result<FileHandle> openFcstd(const std::string& bytes) { return wrap(readFcstd(bytes)); }

Result<FileHandle> openFcstdFile(const std::string& path) { return wrap(readFcstdFile(path)); }

FileInfo fileInfo(const FcstdFile& file) {
    return {file.doc.programVersion, file.doc.schemaVersion, file.doc.fileVersion};
}

std::vector<ObjectInfo> objectInfos(const FcstdFile& file) {
    std::vector<ObjectInfo> r;
    r.reserve(file.doc.objects.size());
    for (const auto& o : file.doc.objects) r.push_back(info(o));
    return r;
}

std::optional<ObjectInfo> objectInfo(const FcstdFile& file, const std::string& object) {
    const Object* o = file.doc.find(object);
    if (!o) return std::nullopt;
    return info(*o);
}

std::optional<double> propertyNumber(const FcstdFile& file, const std::string& object, const std::string& property) {
    const Property* p = findProperty(file, object, property);
    return p ? p->number() : std::nullopt;
}

std::optional<bool> propertyBool(const FcstdFile& file, const std::string& object, const std::string& property) {
    const Property* p = findProperty(file, object, property);
    return p ? p->boolean() : std::nullopt;
}

std::optional<std::string> propertyString(const FcstdFile& file, const std::string& object,
                                          const std::string& property) {
    const Property* p = findProperty(file, object, property);
    return p ? p->string() : std::nullopt;
}

std::optional<Vec3> propertyVector(const FcstdFile& file, const std::string& object, const std::string& property) {
    const Property* p = findProperty(file, object, property);
    return p ? p->vector() : std::nullopt;
}

std::optional<FcPlacement> propertyPlacement(const FcstdFile& file, const std::string& object,
                                             const std::string& property) {
    const Property* p = findProperty(file, object, property);
    if (!p) return std::nullopt;
    auto v = p->placement();
    if (!v) return std::nullopt;
    return toContract(*v);
}

std::optional<std::string> propertyLink(const FcstdFile& file, const std::string& object,
                                        const std::string& property) {
    const Property* p = findProperty(file, object, property);
    if (!p) return std::nullopt;
    return p->link();
}

std::optional<std::vector<std::string>> propertyLinkList(const FcstdFile& file, const std::string& object,
                                                         const std::string& property) {
    const Property* p = findProperty(file, object, property);
    if (!p) return std::nullopt;
    return p->linkList();
}

std::optional<std::vector<SubLink>> propertySubLinks(const FcstdFile& file, const std::string& object,
                                                     const std::string& property) {
    const Property* p = findProperty(file, object, property);
    if (!p) return std::nullopt;
    std::vector<SubLink> r;
    if (p->type.find("LinkSubList") != std::string::npos) {
        for (const auto& l : p->linkSubList()) r.push_back(toContract(l));
    } else {
        LinkSub l = p->linkSub();
        if (!l.object.empty()) r.push_back(toContract(l));
    }
    return r;
}

std::optional<XLink> propertyXLink(const FcstdFile& file, const std::string& object, const std::string& property) {
    const Property* p = findProperty(file, object, property);
    if (!p) return std::nullopt;
    XLinkSub x = p->xlinkSub();
    return XLink{x.file, x.object, x.subs};
}

std::optional<std::string> propertyEnum(const FcstdFile& file, const std::string& object, const std::string& property,
                                        const std::vector<std::string>& known) {
    const Property* p = findProperty(file, object, property);
    return p ? p->enumName(known) : std::nullopt;
}

std::optional<xml::Element> propertyElement(const FcstdFile& file, const std::string& object,
                                            const std::string& property) {
    const Property* p = findProperty(file, object, property);
    if (!p || !p->node) return std::nullopt;
    return *p->node;
}

Result<SketchContent> sketchContent(const FcstdFile& file, const std::string& object) {
    const Object* o = file.doc.find(object);
    if (!o) return Error("API_NOT_FOUND").with("id", object);
    auto sd = sketchData(*o);
    if (!sd.ok()) return sd.error();
    SketchContent r;
    for (const auto& g : sd->geometry) r.geometry.push_back(toContract(g));
    for (const auto& c : sd->constraints) r.constraints.push_back(toContract(c));
    for (const auto& l : sd->external) r.external.push_back(toContract(l));
    for (const auto& g : sd->externalGeometry) r.externalGeometry.push_back(toContract(g));
    return r;
}

std::vector<std::string> linkedFcstdFiles(const FcstdFile& file) { return linkedFiles(file.doc); }

std::optional<std::pair<int, int>> parseProgramVersion(const std::string& text) { return programVersion(text); }

std::optional<std::string> shapeBrep(const FcstdFile& file, const std::string& object, const std::string& property) {
    const Object* o = file.doc.find(object);
    if (!o) return std::nullopt;
    return file.doc.shape(*o, property);
}

std::vector<std::pair<std::string, std::string>> objectExpressions(const FcstdFile& file, const std::string& object) {
    const Object* o = file.doc.find(object);
    return o ? expressions(*o) : std::vector<std::pair<std::string, std::string>>{};
}

std::vector<SheetCell> sheetCells(const FcstdFile& file, const std::string& object) {
    std::vector<SheetCell> r;
    const Object* o = file.doc.find(object);
    if (!o) return r;
    for (const auto& c : cells(*o)) r.push_back({c.address, c.content, c.alias});
    return r;
}

std::map<std::string, std::vector<uint32_t>> shapeColors(const FcstdFile& file) { return shapeAppearances(file.doc); }

std::map<std::string, uint32_t> linkOverrideColors(const FcstdFile& file) { return linkColors(file.doc); }

std::map<std::string, std::string> fileParts(const FcstdFile& file) { return file.doc.parts; }

Result<ImportedDocument> importFile(const FcstdFile& file, const kernel::Kernel& kernel, const ImportParams& params) {
    ImportOptions o;
    if (params.resolveLink)
        o.resolveLink = [resolve = params.resolveLink](const std::string& f,
                                                        const std::string& obj) -> std::optional<LinkedElement> {
            auto l = resolve(f, obj);
            if (!l) return std::nullopt;
            return LinkedElement{l->file, l->element, l->solid, fromContract(l->placement)};
        };
    return toContract(importDocument(file.doc, kernel, o));
}

Result<ImportedDocument> importFileLinked(const FcstdFile& file, const kernel::Kernel& kernel, const ImportParams& params,
                                          const LinkSourceResolver& sources) {
    ImportOptions o;
    if (params.resolveLink)
        o.resolveLink = [resolve = params.resolveLink](const std::string& f,
                                                        const std::string& obj) -> std::optional<LinkedElement> {
            auto l = resolve(f, obj);
            if (!l) return std::nullopt;
            return LinkedElement{l->file, l->element, l->solid, fromContract(l->placement)};
        };
    if (sources)
        o.linkedSource = [sources](const std::string& f) -> std::optional<std::pair<const FcDocument*, const doc::Document*>> {
            auto s = sources(f);
            if (!s || !s->file || !s->document) return std::nullopt;
            return std::make_pair(&s->file->doc, s->document);
        };
    return toContract(importDocument(file.doc, kernel, o));
}

Result<ImportedDocument> importBytes(const std::string& bytes, const kernel::Kernel& kernel) {
    return toContract(importFcstd(bytes, kernel));
}

Result<ExportedDocument> exportFile(const doc::Document& document, const kernel::Kernel& kernel,
                                    const ExportParams& params) {
    ExportOptions o;
    o.element = params.element;
    o.links = params.links;
    o.selfPath = params.selfPath;
    o.externalObject = params.externalObject;
    o.cancel = params.cancel;
    auto r = exportDocument(document, kernel, o);
    if (!r.ok()) return r.error();
    ExportedDocument x;
    x.bytes = std::move(r->bytes);
    x.report = std::move(r->report);
    for (auto& s : r->sketches) x.sketches.push_back({s.feature, s.object, s.dof, std::move(s.constraints)});
    x.bodies = std::move(r->bodies);
    for (auto& a : r->assemblies) {
        ExportedAssemblyInfo ai{a.element, a.object, {}};
        for (const auto& l : a.links) ai.links.push_back({l.object, l.placement, l.fixed, l.determined});
        x.assemblies.push_back(std::move(ai));
    }
    x.objectOfElement = std::move(r->objectOfElement);
    return x;
}

std::optional<Json> freecadLibraryCard(const std::string& uuid) {
    const Json* card = detail::freecadLibraryMaterial(uuid);
    if (!card) return std::nullopt;
    return std::optional<Json>(std::in_place, *card);
}

Json freecadCardMaterial(const Json& card) { return detail::freecadMaterialCopy(card); }

std::optional<std::string> freecadCardOf(const Json& material) { return detail::freecadMaterialUuid(material); }

}
