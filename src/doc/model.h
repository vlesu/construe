// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "base_ids/ids.h"
#include "base_json/json.h"
#include "doc/doc_export.h"
#include "doc/sheet_objects.h"
#include "doc/types.h"
#include "doc/variants.h"
#include "font/font.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace construe::sketch {
struct Constraint;
struct Entity;
struct Group;
struct SketchData;
}

namespace construe::doc {

CONSTRUE_DOC_API int currentSchemaRevision();

struct UnknownStep {
    enum class Kind { Key, Id, Index };
    Kind kind = Kind::Key;
    std::string key;
    size_t index = 0;
    size_t size = 0;
    bool operator==(const UnknownStep&) const = default;
};

struct UnknownField {
    std::vector<UnknownStep> anchor;
    std::string key;
    Json value;
    bool operator==(const UnknownField& o) const = default;
};

struct Feature;
CONSTRUE_DOC_API bool isHelicalSweep(const Feature& f);

struct CONSTRUE_DOC_API Profiles {
    Profiles();
    Profiles(const Profiles& o);
    Profiles(Profiles&& o) noexcept;
    Profiles& operator=(const Profiles& o);
    Profiles& operator=(Profiles&& o) noexcept;
    ~Profiles();

    bool& all() &;
    const bool& all() const&;
    bool all() &&;
    bool all() const&& = delete;
    std::vector<std::string>& regions() &;
    const std::vector<std::string>& regions() const&;
    std::vector<std::string> regions() &&;
    std::vector<std::string> regions() const&& = delete;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API ExtrudeData {
    ExtrudeData();
    ExtrudeData(const ExtrudeData& o);
    ExtrudeData(ExtrudeData&& o) noexcept;
    ExtrudeData& operator=(const ExtrudeData& o);
    ExtrudeData& operator=(ExtrudeData&& o) noexcept;
    ~ExtrudeData();

    std::string& sketch() &;
    const std::string& sketch() const&;
    std::string sketch() &&;
    std::string sketch() const&& = delete;
    Profiles& profiles() &;
    const Profiles& profiles() const&;
    Profiles profiles() &&;
    Profiles profiles() const&& = delete;
    bool& reverse() &;
    const bool& reverse() const&;
    bool reverse() &&;
    bool reverse() const&& = delete;
    std::string& endType() &;
    const std::string& endType() const&;
    std::string endType() &&;
    std::string endType() const&& = delete;
    std::string& depth() &;
    const std::string& depth() const&;
    std::string depth() &&;
    std::string depth() const&& = delete;
    std::string& operation() &;
    const std::string& operation() const&;
    std::string operation() &&;
    std::string operation() const&& = delete;
    std::vector<std::string>& targets() &;
    const std::vector<std::string>& targets() const&;
    std::vector<std::string> targets() &&;
    std::vector<std::string> targets() const&& = delete;
    std::string& tabLeft() &;
    const std::string& tabLeft() const&;
    std::string tabLeft() &&;
    std::string tabLeft() const&& = delete;
    std::string& tabRight() &;
    const std::string& tabRight() const&;
    std::string tabRight() &&;
    std::string tabRight() const&& = delete;
    std::string& sheetCut() &;
    const std::string& sheetCut() const&;
    std::string sheetCut() &&;
    std::string sheetCut() const&& = delete;
    std::string& thinThickness() &;
    const std::string& thinThickness() const&;
    std::string thinThickness() &&;
    std::string thinThickness() const&& = delete;
    std::string& thinSide() &;
    const std::string& thinSide() const&;
    std::string thinSide() &&;
    std::string thinSide() const&& = delete;
    Json& upTo() &;
    const Json& upTo() const&;
    Json upTo() &&;
    Json upTo() const&& = delete;
    std::string& upToOffset() &;
    const std::string& upToOffset() const&;
    std::string upToOffset() &&;
    std::string upToOffset() const&& = delete;
    Json& startFrom() &;
    const Json& startFrom() const&;
    Json startFrom() &&;
    Json startFrom() const&& = delete;
    std::string& startOffset() &;
    const std::string& startOffset() const&;
    std::string startOffset() &&;
    std::string startOffset() const&& = delete;
    std::string& end2Type() &;
    const std::string& end2Type() const&;
    std::string end2Type() &&;
    std::string end2Type() const&& = delete;
    std::string& end2Depth() &;
    const std::string& end2Depth() const&;
    std::string end2Depth() &&;
    std::string end2Depth() const&& = delete;
    std::string& end2Offset() &;
    const std::string& end2Offset() const&;
    std::string end2Offset() &&;
    std::string end2Offset() const&& = delete;
    Json& end2UpTo() &;
    const Json& end2UpTo() const&;
    Json end2UpTo() &&;
    Json end2UpTo() const&& = delete;
    std::string& draftAngle() &;
    const std::string& draftAngle() const&;
    std::string draftAngle() &&;
    std::string draftAngle() const&& = delete;
    bool& draftOutward() &;
    const bool& draftOutward() const&;
    bool draftOutward() &&;
    bool draftOutward() const&& = delete;
    std::string& draft2Angle() &;
    const std::string& draft2Angle() const&;
    std::string draft2Angle() &&;
    std::string draft2Angle() const&& = delete;
    bool& draft2Outward() &;
    const bool& draft2Outward() const&;
    bool draft2Outward() &&;
    bool draft2Outward() const&& = delete;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API RevolveData {
    RevolveData();
    RevolveData(const RevolveData& o);
    RevolveData(RevolveData&& o) noexcept;
    RevolveData& operator=(const RevolveData& o);
    RevolveData& operator=(RevolveData&& o) noexcept;
    ~RevolveData();

    std::string& sketch() &;
    const std::string& sketch() const&;
    std::string sketch() &&;
    std::string sketch() const&& = delete;
    Profiles& profiles() &;
    const Profiles& profiles() const&;
    Profiles profiles() &&;
    Profiles profiles() const&& = delete;
    std::string& axisSketchLine() &;
    const std::string& axisSketchLine() const&;
    std::string axisSketchLine() &&;
    std::string axisSketchLine() const&& = delete;
    std::string& axisDatum() &;
    const std::string& axisDatum() const&;
    std::string axisDatum() &&;
    std::string axisDatum() const&& = delete;
    std::string& axisFeature() &;
    const std::string& axisFeature() const&;
    std::string axisFeature() &&;
    std::string axisFeature() const&& = delete;
    Json& axisRef() &;
    const Json& axisRef() const&;
    Json axisRef() &&;
    Json axisRef() const&& = delete;
    std::string& angleType() &;
    const std::string& angleType() const&;
    std::string angleType() &&;
    std::string angleType() const&& = delete;
    std::string& angleValue() &;
    const std::string& angleValue() const&;
    std::string angleValue() &&;
    std::string angleValue() const&& = delete;
    std::string& angleValue2() &;
    const std::string& angleValue2() const&;
    std::string angleValue2() &&;
    std::string angleValue2() const&& = delete;
    bool& reverse() &;
    const bool& reverse() const&;
    bool reverse() &&;
    bool reverse() const&& = delete;
    std::string& operation() &;
    const std::string& operation() const&;
    std::string operation() &&;
    std::string operation() const&& = delete;
    std::vector<std::string>& targets() &;
    const std::vector<std::string>& targets() const&;
    std::vector<std::string> targets() &&;
    std::vector<std::string> targets() const&& = delete;
    std::string& thinThickness() &;
    const std::string& thinThickness() const&;
    std::string thinThickness() &&;
    std::string thinThickness() const&& = delete;
    std::string& thinSide() &;
    const std::string& thinSide() const&;
    std::string thinSide() &&;
    std::string thinSide() const&& = delete;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API EdgeFeatureData {
    EdgeFeatureData();
    EdgeFeatureData(const EdgeFeatureData& o);
    EdgeFeatureData(EdgeFeatureData&& o) noexcept;
    EdgeFeatureData& operator=(const EdgeFeatureData& o);
    EdgeFeatureData& operator=(EdgeFeatureData&& o) noexcept;
    ~EdgeFeatureData();

    std::vector<std::string>& edges() &;
    const std::vector<std::string>& edges() const&;
    std::vector<std::string> edges() &&;
    std::vector<std::string> edges() const&& = delete;
    std::vector<std::string>& faces() &;
    const std::vector<std::string>& faces() const&;
    std::vector<std::string> faces() &&;
    std::vector<std::string> faces() const&& = delete;
    std::vector<std::string>& excludeEdges() &;
    const std::vector<std::string>& excludeEdges() const&;
    std::vector<std::string> excludeEdges() &&;
    std::vector<std::string> excludeEdges() const&& = delete;
    std::string& size() &;
    const std::string& size() const&;
    std::string size() &&;
    std::string size() const&& = delete;
    std::string& mode() &;
    const std::string& mode() const&;
    std::string mode() &&;
    std::string mode() const&& = delete;
    std::string& size2() &;
    const std::string& size2() const&;
    std::string size2() &&;
    std::string size2() const&& = delete;
    bool& flip() &;
    const bool& flip() const&;
    bool flip() &&;
    bool flip() const&& = delete;
    struct VariablePoint {
        double at = 0;
        std::string radius;
    };
    struct VariableEdge {
        std::string edge;
        std::vector<VariablePoint> points;
    };
    std::vector<VariableEdge>& variable() &;
    const std::vector<VariableEdge>& variable() const&;
    std::vector<VariableEdge> variable() &&;
    std::vector<VariableEdge> variable() const&& = delete;
    std::string& transition() &;
    const std::string& transition() const&;
    std::string transition() &&;
    std::string transition() const&& = delete;
    bool& autoRound() &;
    const bool& autoRound() const&;
    bool autoRound() &&;
    bool autoRound() const&& = delete;
    bool& reduce() &;
    const bool& reduce() const&;
    bool reduce() &&;
    bool reduce() const&& = delete;
    std::vector<std::string>& side1() &;
    const std::vector<std::string>& side1() const&;
    std::vector<std::string> side1() &&;
    std::vector<std::string> side1() const&& = delete;
    std::vector<std::string>& side2() &;
    const std::vector<std::string>& side2() const&;
    std::vector<std::string> side2() &&;
    std::vector<std::string> side2() const&& = delete;
    std::vector<std::string>& middle() &;
    const std::vector<std::string>& middle() const&;
    std::vector<std::string> middle() &&;
    std::vector<std::string> middle() const&& = delete;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API RefGeomData {
    RefGeomData();
    explicit RefGeomData(Json def);
    RefGeomData(const RefGeomData& o);
    RefGeomData(RefGeomData&& o) noexcept;
    RefGeomData& operator=(const RefGeomData& o);
    RefGeomData& operator=(RefGeomData&& o) noexcept;
    ~RefGeomData();

    Json& def() &;
    const Json& def() const&;
    Json def() &&;
    Json def() const&& = delete;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API PatternData {
    PatternData();
    explicit PatternData(Json def);
    PatternData(const PatternData& o);
    PatternData(PatternData&& o) noexcept;
    PatternData& operator=(const PatternData& o);
    PatternData& operator=(PatternData&& o) noexcept;
    ~PatternData();

    Json& def() &;
    const Json& def() const&;
    Json def() &&;
    Json def() const&& = delete;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

class CONSTRUE_DOC_API SketchBox {
public:
    SketchBox();
    SketchBox(const sketch::SketchData& s);
    SketchBox(sketch::SketchData&& s);
    SketchBox(const SketchBox& o);
    SketchBox(SketchBox&& o) noexcept;
    SketchBox& operator=(const SketchBox& o);
    SketchBox& operator=(SketchBox&& o) noexcept;
    ~SketchBox();

    sketch::SketchData* get() { return p_.get(); }
    const sketch::SketchData* get() const { return p_.get(); }
    sketch::SketchData& operator*() { return *p_; }
    const sketch::SketchData& operator*() const { return *p_; }
    sketch::SketchData* operator->() { return p_.get(); }
    const sketch::SketchData* operator->() const { return p_.get(); }

private:
    struct Deleter {
        void operator()(sketch::SketchData* p) const noexcept;
    };
    std::unique_ptr<sketch::SketchData, Deleter> p_;
};

using FeatureData = std::variant<SketchBox, ExtrudeData, RevolveData, EdgeFeatureData, RefGeomData, PatternData>;

struct FeatureRefInDef {
    std::string id;
    std::string expected;
    std::string path;
};
CONSTRUE_DOC_API std::vector<FeatureRefInDef> refGeomFeatureRefs(const Json& def);
CONSTRUE_DOC_API void csysFeatureRefs(const Json& j, const std::string& prefix, std::vector<FeatureRefInDef>& out);

struct CONSTRUE_DOC_API Feature {
    Feature();
    Feature(const Feature& o);
    Feature(Feature&& o) noexcept;
    Feature& operator=(const Feature& o);
    Feature& operator=(Feature&& o) noexcept;
    ~Feature();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    FeatureType& type() &;
    const FeatureType& type() const&;
    FeatureType type() &&;
    FeatureType type() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    bool& suppressed() &;
    const bool& suppressed() const&;
    bool suppressed() &&;
    bool suppressed() const&& = delete;
    std::string& suppressedBy() &;
    const std::string& suppressedBy() const&;
    std::string suppressedBy() &&;
    std::string suppressedBy() const&& = delete;
    FeatureData& data() &;
    const FeatureData& data() const&;
    FeatureData data() &&;
    FeatureData data() const&& = delete;
    std::optional<Json>& tolerances() &;
    const std::optional<Json>& tolerances() const&;
    std::optional<Json> tolerances() &&;
    std::optional<Json> tolerances() const&& = delete;
    std::optional<Json>& refHints() &;
    const std::optional<Json>& refHints() const&;
    std::optional<Json> refHints() &&;
    std::optional<Json> refHints() const&& = delete;

    const sketch::SketchData* sketchData() const {
        const SketchBox* b = std::get_if<SketchBox>(&data());
        return b ? b->get() : nullptr;
    }
    sketch::SketchData* sketchData() {
        SketchBox* b = std::get_if<SketchBox>(&data());
        return b ? b->get() : nullptr;
    }
    const ExtrudeData* extrude() const { return std::get_if<ExtrudeData>(&data()); }
    const RevolveData* revolve() const { return std::get_if<RevolveData>(&data()); }
    const EdgeFeatureData* edgeFeature() const { return std::get_if<EdgeFeatureData>(&data()); }
    const RefGeomData* refGeom() const { return std::get_if<RefGeomData>(&data()); }
    const PatternData* pattern() const { return std::get_if<PatternData>(&data()); }

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

CONSTRUE_DOC_API void forEachExpression(Feature& feature, const std::function<void(std::string& text, ExprDim dim, bool driving)>& fn);
CONSTRUE_DOC_API void forEachExpression(const Feature& feature, const std::function<void(const std::string& text, ExprDim dim, bool driving)>& fn);
struct ExprField {
    std::string text;
    ExprDim dim;
    bool driving;
};
CONSTRUE_DOC_API std::vector<ExprField> expressionFields(const Feature& feature);
CONSTRUE_DOC_API const Json* featureTolerance(const Feature& feature, const std::string& param);

CONSTRUE_DOC_API std::vector<FeatureRefInDef> patternFeatureRefs(const Json& def);
CONSTRUE_DOC_API std::vector<FeatureRefInDef> frameFeatureRefs(const Json& def);
CONSTRUE_DOC_API Json revolveAxisJson(const RevolveData& r);

CONSTRUE_DOC_API std::set<std::string, IdLess> featureDependencies(const Feature& feature);
CONSTRUE_DOC_API void featureIdsInName(const std::string& name, std::set<std::string, IdLess>& out);

struct Rollback {
    enum class Kind { End, Start, After };
    Kind kind = Kind::End;
    std::string feature;
    bool operator==(const Rollback&) const = default;
};

struct Section {
    std::string id;
    std::string name;
    std::optional<Json> plane;
    std::string offset;
    std::string sketch;
    bool flip = false;
    bool hidden = false;
    std::vector<std::string> exclude;
    bool operator==(const Section&) const = default;
};

struct CONSTRUE_DOC_API Instance {
    Instance();
    Instance(const Instance& o);
    Instance(Instance&& o) noexcept;
    Instance& operator=(const Instance& o);
    Instance& operator=(Instance&& o) noexcept;
    ~Instance();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    std::string& refElement() &;
    const std::string& refElement() const&;
    std::string refElement() &&;
    std::string refElement() const&& = delete;
    std::string& refFile() &;
    const std::string& refFile() const&;
    std::string refFile() &&;
    std::string refFile() const&& = delete;
    std::array<double, 3>& position() &;
    const std::array<double, 3>& position() const&;
    std::array<double, 3> position() &&;
    std::array<double, 3> position() const&& = delete;
    std::array<double, 4>& rotation() &;
    const std::array<double, 4>& rotation() const&;
    std::array<double, 4> rotation() &&;
    std::array<double, 4> rotation() const&& = delete;
    bool& fixed() &;
    const bool& fixed() const&;
    bool fixed() &&;
    bool fixed() const&& = delete;
    bool& suppressed() &;
    const bool& suppressed() const&;
    bool suppressed() &&;
    bool suppressed() const&& = delete;
    bool& hidden() &;
    const bool& hidden() const&;
    bool hidden() &&;
    bool hidden() const&& = delete;
    bool& transparent() &;
    const bool& transparent() const&;
    bool transparent() &&;
    bool transparent() const&& = delete;
    std::optional<std::string>& color() &;
    const std::optional<std::string>& color() const&;
    std::optional<std::string> color() &&;
    std::optional<std::string> color() const&& = delete;
    std::optional<Json>& appearance() &;
    const std::optional<Json>& appearance() const&;
    std::optional<Json> appearance() &&;
    std::optional<Json> appearance() const&& = delete;
    std::optional<Json>& flex() &;
    const std::optional<Json>& flex() const&;
    std::optional<Json> flex() &&;
    std::optional<Json> flex() const&& = delete;
    using VariantRow = InstanceVariantRow;
    using Override = InstanceOverride;
    std::vector<VariantRow>& variantRows() &;
    const std::vector<VariantRow>& variantRows() const&;
    std::vector<VariantRow> variantRows() &&;
    std::vector<VariantRow> variantRows() const&& = delete;
    std::vector<Override>& overrides() &;
    const std::vector<Override>& overrides() const&;
    std::vector<Override> overrides() &&;
    std::vector<Override> overrides() const&& = delete;
    std::string& libraryStandard() &;
    const std::string& libraryStandard() const&;
    std::string libraryStandard() &&;
    std::string libraryStandard() const&& = delete;
    bool& followCuts() &;
    const bool& followCuts() const&;
    bool followCuts() &&;
    bool followCuts() const&& = delete;
    std::map<std::string, std::string>& cutPlaces() &;
    const std::map<std::string, std::string>& cutPlaces() const&;
    std::map<std::string, std::string> cutPlaces() &&;
    std::map<std::string, std::string> cutPlaces() const&& = delete;
    struct FormPlacement {
        std::string path;
        std::array<double, 3> position{0, 0, 0};
        std::array<double, 4> rotation{1, 0, 0, 0};
        bool operator==(const FormPlacement&) const = default;
    };
    std::vector<FormPlacement>& form() &;
    const std::vector<FormPlacement>& form() const&;
    std::vector<FormPlacement> form() &&;
    std::vector<FormPlacement> form() const&& = delete;
    bool& flexible() &;
    const bool& flexible() const&;
    bool flexible() &&;
    bool flexible() const&& = delete;
    bool operator==(const Instance& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API LocalSection {
    LocalSection();
    LocalSection(const LocalSection& o);
    LocalSection(LocalSection&& o) noexcept;
    LocalSection& operator=(const LocalSection& o);
    LocalSection& operator=(LocalSection&& o) noexcept;
    ~LocalSection();

    std::vector<std::array<double, 2>>& contour() &;
    const std::vector<std::array<double, 2>>& contour() const&;
    std::vector<std::array<double, 2>> contour() &&;
    std::vector<std::array<double, 2>> contour() const&& = delete;
    double& offset() &;
    const double& offset() const&;
    double offset() &&;
    double offset() const&& = delete;
    bool& smooth() &;
    const bool& smooth() const&;
    bool smooth() &&;
    bool smooth() const&& = delete;
    std::string& style() &;
    const std::string& style() const&;
    std::string style() &&;
    std::string style() const&& = delete;
    bool operator==(const LocalSection& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API ViewBreak {
    ViewBreak();
    ViewBreak(const ViewBreak& o);
    ViewBreak(ViewBreak&& o) noexcept;
    ViewBreak& operator=(const ViewBreak& o);
    ViewBreak& operator=(ViewBreak&& o) noexcept;
    ~ViewBreak();

    std::string& dir() &;
    const std::string& dir() const&;
    std::string dir() &&;
    std::string dir() const&& = delete;
    double& from() &;
    const double& from() const&;
    double from() &&;
    double from() const&& = delete;
    double& to() &;
    const double& to() const&;
    double to() &&;
    double to() const&& = delete;
    std::string& style() &;
    const std::string& style() const&;
    std::string style() &&;
    std::string style() const&& = delete;
    bool operator==(const ViewBreak& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API CutItem {
    CutItem();
    CutItem(const CutItem& o);
    CutItem(CutItem&& o) noexcept;
    CutItem& operator=(const CutItem& o);
    CutItem& operator=(CutItem&& o) noexcept;
    ~CutItem();

    std::string& key() &;
    const std::string& key() const&;
    std::string key() &&;
    std::string key() const&& = delete;
    std::array<double, 2>& position() &;
    const std::array<double, 2>& position() const&;
    std::array<double, 2> position() &&;
    std::array<double, 2> position() const&& = delete;
    bool operator==(const CutItem& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API DrawingView {
    DrawingView();
    DrawingView(const DrawingView& o);
    DrawingView(DrawingView&& o) noexcept;
    DrawingView& operator=(const DrawingView& o);
    DrawingView& operator=(DrawingView&& o) noexcept;
    ~DrawingView();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    std::string& kind() &;
    const std::string& kind() const&;
    std::string kind() &&;
    std::string kind() const&& = delete;
    std::string& refElement() &;
    const std::string& refElement() const&;
    std::string refElement() &&;
    std::string refElement() const&& = delete;
    std::string& refFile() &;
    const std::string& refFile() const&;
    std::string refFile() &&;
    std::string refFile() const&& = delete;
    std::string& orientation() &;
    const std::string& orientation() const&;
    std::string orientation() &&;
    std::string orientation() const&& = delete;
    std::string& parent() &;
    const std::string& parent() const&;
    std::string parent() &&;
    std::string parent() const&& = delete;
    std::string& direction() &;
    const std::string& direction() const&;
    std::string direction() &&;
    std::string direction() const&& = delete;
    std::array<std::array<double, 2>, 2>& line() &;
    const std::array<std::array<double, 2>, 2>& line() const&;
    std::array<std::array<double, 2>, 2> line() &&;
    std::array<std::array<double, 2>, 2> line() const&& = delete;
    std::optional<Json>& lineBind() &;
    const std::optional<Json>& lineBind() const&;
    std::optional<Json> lineBind() &&;
    std::optional<Json> lineBind() const&& = delete;
    std::optional<Json>& pathBind() &;
    const std::optional<Json>& pathBind() const&;
    std::optional<Json> pathBind() &&;
    std::optional<Json> pathBind() const&& = delete;
    std::vector<std::array<double, 2>>& path() &;
    const std::vector<std::array<double, 2>>& path() const&;
    std::vector<std::array<double, 2>> path() &&;
    std::vector<std::array<double, 2>> path() const&& = delete;
    bool& flip() &;
    const bool& flip() const&;
    bool flip() &&;
    bool flip() const&& = delete;
    bool& sectionOnly() &;
    const bool& sectionOnly() const&;
    bool sectionOnly() &&;
    bool sectionOnly() const&& = delete;
    bool& noDesignation() &;
    const bool& noDesignation() const&;
    bool noDesignation() &&;
    bool noDesignation() const&& = delete;
    bool& noRotate() &;
    const bool& noRotate() const&;
    bool noRotate() &&;
    bool noRotate() const&& = delete;
    bool& noLetters() &;
    const bool& noLetters() const&;
    bool noLetters() &&;
    bool noLetters() const&& = delete;
    bool& superimposed() &;
    const bool& superimposed() const&;
    bool superimposed() &&;
    bool superimposed() const&& = delete;
    bool& showAngle() &;
    const bool& showAngle() const&;
    bool showAngle() &&;
    bool showAngle() const&& = delete;
    std::string& letter() &;
    const std::string& letter() const&;
    std::string letter() &&;
    std::string letter() const&& = delete;
    std::string& assignedLetter() &;
    const std::string& assignedLetter() const&;
    std::string assignedLetter() &&;
    std::string assignedLetter() const&& = delete;
    std::array<double, 2>& center() &;
    const std::array<double, 2>& center() const&;
    std::array<double, 2> center() &&;
    std::array<double, 2> center() const&& = delete;
    std::optional<Json>& centerBind() &;
    const std::optional<Json>& centerBind() const&;
    std::optional<Json> centerBind() &&;
    std::optional<Json> centerBind() const&& = delete;
    double& radius() &;
    const double& radius() const&;
    double radius() &&;
    double radius() const&& = delete;
    std::array<double, 2>& position() &;
    const std::array<double, 2>& position() const&;
    std::array<double, 2> position() &&;
    std::array<double, 2> position() const&& = delete;
    std::vector<LocalSection>& localSections() &;
    const std::vector<LocalSection>& localSections() const&;
    std::vector<LocalSection> localSections() &&;
    std::vector<LocalSection> localSections() const&& = delete;
    std::vector<ViewBreak>& breaks() &;
    const std::vector<ViewBreak>& breaks() const&;
    std::vector<ViewBreak> breaks() &&;
    std::vector<ViewBreak> breaks() const&& = delete;
    std::string& face() &;
    const std::string& face() const&;
    std::string face() &&;
    std::string face() const&& = delete;
    std::string& edge() &;
    const std::string& edge() const&;
    std::string edge() &&;
    std::string edge() const&& = delete;
    bool& rotated() &;
    const bool& rotated() const&;
    bool rotated() &&;
    bool rotated() const&& = delete;
    bool& freePlace() &;
    const bool& freePlace() const&;
    bool freePlace() &&;
    bool freePlace() const&& = delete;
    std::vector<std::array<double, 2>>& clip() &;
    const std::vector<std::array<double, 2>>& clip() const&;
    std::vector<std::array<double, 2>> clip() &&;
    std::vector<std::array<double, 2>> clip() const&& = delete;
    std::string& half() &;
    const std::string& half() const&;
    std::string half() &&;
    std::string half() const&& = delete;
    double& halfExtra() &;
    const double& halfExtra() const&;
    double halfExtra() &&;
    double halfExtra() const&& = delete;
    std::vector<std::string>& flatMarks() &;
    const std::vector<std::string>& flatMarks() const&;
    std::vector<std::string> flatMarks() &&;
    std::vector<std::string> flatMarks() const&& = delete;
    std::map<std::string, double>& quarters() &;
    const std::map<std::string, double>& quarters() const&;
    std::map<std::string, double> quarters() &&;
    std::map<std::string, double> quarters() const&& = delete;
    std::vector<std::string>& contourOf() &;
    const std::vector<std::string>& contourOf() const&;
    std::vector<std::string> contourOf() &&;
    std::vector<std::string> contourOf() const&& = delete;
    std::string& patternShow() &;
    const std::string& patternShow() const&;
    std::string patternShow() &&;
    std::string patternShow() const&& = delete;
    bool& overlay() &;
    const bool& overlay() const&;
    bool overlay() &&;
    bool overlay() const&& = delete;
    bool& rotateHoles() &;
    const bool& rotateHoles() const&;
    bool rotateHoles() &&;
    bool rotateHoles() const&& = delete;
    bool& posLabel() &;
    const bool& posLabel() const&;
    bool posLabel() &&;
    bool posLabel() const&& = delete;
    std::optional<std::string>& scale() &;
    const std::optional<std::string>& scale() const&;
    std::optional<std::string> scale() &&;
    std::optional<std::string> scale() const&& = delete;
    bool& hiddenLines() &;
    const bool& hiddenLines() const&;
    bool hiddenLines() &&;
    bool hiddenLines() const&& = delete;
    bool& tangentEdges() &;
    const bool& tangentEdges() const&;
    bool tangentEdges() &&;
    bool tangentEdges() const&& = delete;
    bool& centerLines() &;
    const bool& centerLines() const&;
    bool centerLines() &&;
    bool centerLines() const&& = delete;
    bool& pmi() &;
    const bool& pmi() const&;
    bool pmi() &&;
    bool pmi() const&& = delete;
    std::optional<Json>& plane() &;
    const std::optional<Json>& plane() const&;
    std::optional<Json> plane() &&;
    std::optional<Json> plane() const&& = delete;
    std::optional<std::array<double, 3>>& normal() &;
    const std::optional<std::array<double, 3>>& normal() const&;
    std::optional<std::array<double, 3>> normal() &&;
    std::optional<std::array<double, 3>> normal() const&& = delete;
    std::optional<std::array<double, 3>>& up() &;
    const std::optional<std::array<double, 3>>& up() const&;
    std::optional<std::array<double, 3>> up() &&;
    std::optional<std::array<double, 3>> up() const&& = delete;
    std::string& display() &;
    const std::string& display() const&;
    std::string display() &&;
    std::string display() const&& = delete;
    bool& textures() &;
    const bool& textures() const&;
    bool textures() &&;
    bool textures() const&& = delete;
    bool& flat() &;
    const bool& flat() const&;
    bool flat() &&;
    bool flat() const&& = delete;
    std::string& flatOverlay() &;
    const std::string& flatOverlay() const&;
    std::string flatOverlay() &&;
    std::string flatOverlay() const&& = delete;
    bool& exploded() &;
    const bool& exploded() const&;
    bool exploded() &&;
    bool exploded() const&& = delete;
    std::string& explodedView() &;
    const std::string& explodedView() const&;
    std::string explodedView() &&;
    std::string explodedView() const&& = delete;
    bool& fullImage() &;
    const bool& fullImage() const&;
    bool fullImage() &&;
    bool fullImage() const&& = delete;
    bool& simplified() &;
    const bool& simplified() const&;
    bool simplified() &&;
    bool simplified() const&& = delete;
    std::vector<std::string>& omit() &;
    const std::vector<std::string>& omit() const&;
    std::vector<std::string> omit() &&;
    std::vector<std::string> omit() const&& = delete;
    std::vector<std::string>& environment() &;
    const std::vector<std::string>& environment() const&;
    std::vector<std::string> environment() &&;
    std::vector<std::string> environment() const&& = delete;
    struct Extreme {
        std::string mate, value;
        bool operator==(const Extreme&) const = default;
    };
    std::optional<Extreme>& extreme() &;
    const std::optional<Extreme>& extreme() const&;
    std::optional<Extreme> extreme() &&;
    std::optional<Extreme> extreme() const&& = delete;
    bool& frameScheme() &;
    const bool& frameScheme() const&;
    bool frameScheme() &&;
    bool frameScheme() const&& = delete;
    bool& kinematicScheme() &;
    const bool& kinematicScheme() const&;
    bool kinematicScheme() &&;
    bool kinematicScheme() const&& = delete;
    std::optional<std::vector<std::string>>& sections() &;
    const std::optional<std::vector<std::string>>& sections() const&;
    std::optional<std::vector<std::string>> sections() &&;
    std::optional<std::vector<std::string>> sections() const&& = delete;
    std::optional<double>& cutThickness() &;
    const std::optional<double>& cutThickness() const&;
    std::optional<double> cutThickness() &&;
    std::optional<double> cutThickness() const&& = delete;
    std::string& cutQuantity() &;
    const std::string& cutQuantity() const&;
    std::string cutQuantity() &&;
    std::string cutQuantity() const&& = delete;
    std::vector<CutItem>& cutItems() &;
    const std::vector<CutItem>& cutItems() const&;
    std::vector<CutItem> cutItems() &&;
    std::vector<CutItem> cutItems() const&& = delete;
    double& cutAngle() &;
    const double& cutAngle() const&;
    double cutAngle() &&;
    double cutAngle() const&& = delete;
    bool operator==(const DrawingView& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API SheetText {
    SheetText();
    SheetText(const SheetText& o);
    SheetText(SheetText&& o) noexcept;
    SheetText& operator=(const SheetText& o);
    SheetText& operator=(SheetText&& o) noexcept;
    ~SheetText();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::array<double, 2>& position() &;
    const std::array<double, 2>& position() const&;
    std::array<double, 2> position() &&;
    std::array<double, 2> position() const&& = delete;
    std::string& text() &;
    const std::string& text() const&;
    std::string text() &&;
    std::string text() const&& = delete;
    double& height() &;
    const double& height() const&;
    double height() &&;
    double height() const&& = delete;
    double& angle() &;
    const double& angle() const&;
    double angle() &&;
    double angle() const&& = delete;
    std::string& font() &;
    const std::string& font() const&;
    std::string font() &&;
    std::string font() const&& = delete;
    std::vector<font::StyleSpan>& styles() &;
    const std::vector<font::StyleSpan>& styles() const&;
    std::vector<font::StyleSpan> styles() &&;
    std::vector<font::StyleSpan> styles() const&& = delete;
    double& boxWidth() &;
    const double& boxWidth() const&;
    double boxWidth() &&;
    double boxWidth() const&& = delete;
    double& boxHeight() &;
    const double& boxHeight() const&;
    double boxHeight() &&;
    double boxHeight() const&& = delete;
    std::vector<std::string>& aligns() &;
    const std::vector<std::string>& aligns() const&;
    std::vector<std::string> aligns() &&;
    std::vector<std::string> aligns() const&& = delete;
    bool& kerning() &;
    const bool& kerning() const&;
    bool kerning() &&;
    bool kerning() const&& = delete;
    bool& styleFiles() &;
    const bool& styleFiles() const&;
    bool styleFiles() &&;
    bool styleFiles() const&& = delete;
    std::string& anchor() &;
    const std::string& anchor() const&;
    std::string anchor() &&;
    std::string anchor() const&& = delete;
    bool& frame() &;
    const bool& frame() const&;
    bool frame() &&;
    bool frame() const&& = delete;
    std::string& view() &;
    const std::string& view() const&;
    std::string view() &&;
    std::string view() const&& = delete;
    std::optional<std::array<double, 2>>& target() &;
    const std::optional<std::array<double, 2>>& target() const&;
    std::optional<std::array<double, 2>> target() &&;
    std::optional<std::array<double, 2>> target() const&& = delete;
    bool& ligatures() &;
    const bool& ligatures() const&;
    bool ligatures() &&;
    bool ligatures() const&& = delete;
    bool operator==(const SheetText& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct SheetTableCell {
    int row = 0, col = 0;
    int rowSpan = 1, colSpan = 1;
    std::string text;
    std::vector<font::StyleSpan> styles;
    std::string align;
    bool operator==(const SheetTableCell&) const = default;
};

struct CONSTRUE_DOC_API SheetTable {
    SheetTable();
    SheetTable(const SheetTable& o);
    SheetTable(SheetTable&& o) noexcept;
    SheetTable& operator=(const SheetTable& o);
    SheetTable& operator=(SheetTable&& o) noexcept;
    ~SheetTable();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::array<double, 2>& position() &;
    const std::array<double, 2>& position() const&;
    std::array<double, 2> position() &&;
    std::array<double, 2> position() const&& = delete;
    std::string& view() &;
    const std::string& view() const&;
    std::string view() &&;
    std::string view() const&& = delete;
    std::vector<double>& columns() &;
    const std::vector<double>& columns() const&;
    std::vector<double> columns() &&;
    std::vector<double> columns() const&& = delete;
    std::vector<double>& rows() &;
    const std::vector<double>& rows() const&;
    std::vector<double> rows() &&;
    std::vector<double> rows() const&& = delete;
    double& height() &;
    const double& height() const&;
    double height() &&;
    double height() const&& = delete;
    std::string& font() &;
    const std::string& font() const&;
    std::string font() &&;
    std::string font() const&& = delete;
    bool& thinBorder() &;
    const bool& thinBorder() const&;
    bool thinBorder() &&;
    bool thinBorder() const&& = delete;
    bool& mainGrid() &;
    const bool& mainGrid() const&;
    bool mainGrid() &&;
    bool mainGrid() const&& = delete;
    std::vector<SheetTableCell>& cells() &;
    const std::vector<SheetTableCell>& cells() const&;
    std::vector<SheetTableCell> cells() &&;
    std::vector<SheetTableCell> cells() const&& = delete;
    std::string& bends() &;
    const std::string& bends() const&;
    std::string bends() &&;
    std::string bends() const&& = delete;
    std::string& cutList() &;
    const std::string& cutList() const&;
    std::string cutList() &&;
    std::string cutList() const&& = delete;
    std::string& weldList() &;
    const std::string& weldList() const&;
    std::string weldList() &&;
    std::string weldList() const&& = delete;
    std::string& holes() &;
    const std::string& holes() const&;
    std::string holes() &&;
    std::string holes() const&& = delete;
    std::string& holeOrigin() &;
    const std::string& holeOrigin() const&;
    std::string holeOrigin() &&;
    std::string holeOrigin() const&& = delete;
    bool computed() const { return !bends().empty() || !cutList().empty() || !weldList().empty() || !holes().empty(); }
    bool operator==(const SheetTable& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API Sheet {
    Sheet();
    Sheet(const Sheet& o);
    Sheet(Sheet&& o) noexcept;
    Sheet& operator=(const Sheet& o);
    Sheet& operator=(Sheet&& o) noexcept;
    ~Sheet();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    std::string& format() &;
    const std::string& format() const&;
    std::string format() &&;
    std::string format() const&& = delete;
    std::string& orientation() &;
    const std::string& orientation() const&;
    std::string orientation() &&;
    std::string orientation() const&& = delete;
    std::string& scale() &;
    const std::string& scale() const&;
    std::string scale() &&;
    std::string scale() const&& = delete;
    bool& scaleManual() &;
    const bool& scaleManual() const&;
    bool scaleManual() &&;
    bool scaleManual() const&& = delete;
    std::optional<std::array<double, 2>>& cutSize() &;
    const std::optional<std::array<double, 2>>& cutSize() const&;
    std::optional<std::array<double, 2>> cutSize() &&;
    std::optional<std::array<double, 2>> cutSize() const&& = delete;
    std::map<std::string, std::string>& titleBlock() &;
    const std::map<std::string, std::string>& titleBlock() const&;
    std::map<std::string, std::string> titleBlock() &&;
    std::map<std::string, std::string> titleBlock() const&& = delete;
    std::vector<DrawingView>& views() &;
    const std::vector<DrawingView>& views() const&;
    std::vector<DrawingView> views() &&;
    std::vector<DrawingView> views() const&& = delete;
    std::vector<SheetDimension>& dimensions() &;
    const std::vector<SheetDimension>& dimensions() const&;
    std::vector<SheetDimension> dimensions() &&;
    std::vector<SheetDimension> dimensions() const&& = delete;
    std::vector<SheetText>& texts() &;
    const std::vector<SheetText>& texts() const&;
    std::vector<SheetText> texts() &&;
    std::vector<SheetText> texts() const&& = delete;
    std::vector<SheetMark>& marks() &;
    const std::vector<SheetMark>& marks() const&;
    std::vector<SheetMark> marks() &&;
    std::vector<SheetMark> marks() const&& = delete;
    std::vector<SheetConstruction>& constructions() &;
    const std::vector<SheetConstruction>& constructions() const&;
    std::vector<SheetConstruction> constructions() &&;
    std::vector<SheetConstruction> constructions() const&& = delete;
    std::vector<SheetTable>& tables() &;
    const std::vector<SheetTable>& tables() const&;
    std::vector<SheetTable> tables() &&;
    std::vector<SheetTable> tables() const&& = delete;
    bool operator==(const Sheet& o) const;
    int viewIndex(const std::string& viewId) const;
    int dimensionIndex(const std::string& id) const;
    int textIndex(const std::string& id) const;
    int markIndex(const std::string& id) const;
    int constructionIndex(const std::string& id) const;
    int tableIndex(const std::string& id) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API Mate {
    Mate();
    Mate(const Mate& o);
    Mate(Mate&& o) noexcept;
    Mate& operator=(const Mate& o);
    Mate& operator=(Mate&& o) noexcept;
    ~Mate();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    std::string& type() &;
    const std::string& type() const&;
    std::string type() &&;
    std::string type() const&& = delete;
    std::vector<std::string>& refs() &;
    const std::vector<std::string>& refs() const&;
    std::vector<std::string> refs() &&;
    std::vector<std::string> refs() const&& = delete;
    std::array<std::string, 2>& refModes() &;
    const std::array<std::string, 2>& refModes() const&;
    std::array<std::string, 2> refModes() &&;
    std::array<std::string, 2> refModes() const&& = delete;
    std::optional<std::string>& value() &;
    const std::optional<std::string>& value() const&;
    std::optional<std::string> value() &&;
    std::optional<std::string> value() const&& = delete;
    bool& flip() &;
    const bool& flip() const&;
    bool flip() &&;
    bool flip() const&& = delete;
    std::optional<std::array<double, 7>>& relative() &;
    const std::optional<std::array<double, 7>>& relative() const&;
    std::optional<std::array<double, 7>> relative() &&;
    std::optional<std::array<double, 7>> relative() const&& = delete;
    std::optional<std::array<double, 2>>& angles() &;
    const std::optional<std::array<double, 2>>& angles() const&;
    std::optional<std::array<double, 2>> angles() &&;
    std::optional<std::array<double, 2>> angles() const&& = delete;
    std::string& gearKind() &;
    const std::string& gearKind() const&;
    std::string gearKind() &&;
    std::string gearKind() const&& = delete;
    bool& pitchCenter() &;
    const bool& pitchCenter() const&;
    bool pitchCenter() &&;
    bool pitchCenter() const&& = delete;
    std::optional<int>& starts() &;
    const std::optional<int>& starts() const&;
    std::optional<int> starts() &&;
    std::optional<int> starts() const&& = delete;
    std::optional<int>& side() &;
    const std::optional<int>& side() const&;
    std::optional<int> side() &&;
    std::optional<int> side() const&& = delete;
    bool& nonParallel() &;
    const bool& nonParallel() const&;
    bool nonParallel() &&;
    bool nonParallel() const&& = delete;
    std::string& contact() &;
    const std::string& contact() const&;
    std::string contact() &&;
    std::string contact() const&& = delete;
    bool& noRotation() &;
    const bool& noRotation() const&;
    bool noRotation() &&;
    bool noRotation() const&& = delete;
    std::optional<double>& rotationAngle() &;
    const std::optional<double>& rotationAngle() const&;
    std::optional<double> rotationAngle() &&;
    std::optional<double> rotationAngle() const&& = delete;
    std::string& angleBranch() &;
    const std::string& angleBranch() const&;
    std::string angleBranch() &&;
    std::string angleBranch() const&& = delete;
    std::optional<Json>& tolerances() &;
    const std::optional<Json>& tolerances() const&;
    std::optional<Json> tolerances() &&;
    std::optional<Json> tolerances() const&& = delete;
    bool& suppressed() &;
    const bool& suppressed() const&;
    bool suppressed() &&;
    bool suppressed() const&& = delete;
    std::string& kind() &;
    const std::string& kind() const&;
    std::string kind() &&;
    std::string kind() const&& = delete;
    std::optional<Json>& limits() &;
    const std::optional<Json>& limits() const&;
    std::optional<Json> limits() &&;
    std::optional<Json> limits() const&& = delete;
    bool operator==(const Mate& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct ExplodedPlacement {
    std::string instance;
    std::array<double, 3> position{0, 0, 0};
    std::array<double, 4> rotation{1, 0, 0, 0};
    bool operator==(const ExplodedPlacement&) const = default;
};
struct ExplodeLinePoints {
    std::string instance;
    std::vector<std::array<double, 3>> points;
    bool operator==(const ExplodeLinePoints&) const = default;
};
struct CONSTRUE_DOC_API Exploded {
    Exploded();
    Exploded(const Exploded& o);
    Exploded(Exploded&& o) noexcept;
    Exploded& operator=(const Exploded& o);
    Exploded& operator=(Exploded&& o) noexcept;
    ~Exploded();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    bool& active() &;
    const bool& active() const&;
    bool active() &&;
    bool active() const&& = delete;
    std::optional<std::vector<ExplodedPlacement>>& placements() &;
    const std::optional<std::vector<ExplodedPlacement>>& placements() const&;
    std::optional<std::vector<ExplodedPlacement>> placements() &&;
    std::optional<std::vector<ExplodedPlacement>> placements() const&& = delete;
    std::vector<std::string>& suppressedMates() &;
    const std::vector<std::string>& suppressedMates() const&;
    std::vector<std::string> suppressedMates() &&;
    std::vector<std::string> suppressedMates() const&& = delete;
    std::optional<std::vector<std::string>>& knownMates() &;
    const std::optional<std::vector<std::string>>& knownMates() const&;
    std::optional<std::vector<std::string>> knownMates() &&;
    std::optional<std::vector<std::string>> knownMates() const&& = delete;
    bool& lines() &;
    const bool& lines() const&;
    bool lines() &&;
    bool lines() const&& = delete;
    std::vector<ExplodeLinePoints>& linePoints() &;
    const std::vector<ExplodeLinePoints>& linePoints() const&;
    std::vector<ExplodeLinePoints> linePoints() &&;
    std::vector<ExplodeLinePoints> linePoints() const&& = delete;
    bool operator==(const Exploded& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API MotionStudy {
    MotionStudy();
    MotionStudy(const MotionStudy& o);
    MotionStudy(MotionStudy&& o) noexcept;
    MotionStudy& operator=(const MotionStudy& o);
    MotionStudy& operator=(MotionStudy&& o) noexcept;
    ~MotionStudy();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    Json& def() &;
    const Json& def() const&;
    Json def() &&;
    Json def() const&& = delete;
    bool operator==(const MotionStudy& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct CONSTRUE_DOC_API InstancePattern {
    InstancePattern();
    InstancePattern(const InstancePattern& o);
    InstancePattern(InstancePattern&& o) noexcept;
    InstancePattern& operator=(const InstancePattern& o);
    InstancePattern& operator=(InstancePattern&& o) noexcept;
    ~InstancePattern();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    Json& def() &;
    const Json& def() const&;
    Json def() &&;
    Json def() const&& = delete;
    std::string source() const { return def().value("source", std::string()); }
    std::string mode() const { return def().value("mode", std::string()); }
    bool suppressed() const { return def().value("suppressed", false); }
    bool operator==(const InstancePattern& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct FrozenInstance {
    std::string instance;
    std::array<double, 3> position{0, 0, 0};
    std::array<double, 4> rotation{1, 0, 0, 0};
    Json element;
    std::vector<Instance::VariantRow> variantRows;
    std::vector<Instance::Override> overrides;
    bool operator==(const FrozenInstance&) const = default;
};

struct CONSTRUE_DOC_API PartContext {
    PartContext();
    PartContext(const PartContext& o);
    PartContext(PartContext&& o) noexcept;
    PartContext& operator=(const PartContext& o);
    PartContext& operator=(PartContext&& o) noexcept;
    ~PartContext();

    std::string& assembly() &;
    const std::string& assembly() const&;
    std::string assembly() &&;
    std::string assembly() const&& = delete;
    std::string& instance() &;
    const std::string& instance() const&;
    std::string instance() &&;
    std::string instance() const&& = delete;
    std::optional<std::vector<FrozenInstance>>& frozen() &;
    const std::optional<std::vector<FrozenInstance>>& frozen() const&;
    std::optional<std::vector<FrozenInstance>> frozen() &&;
    std::optional<std::vector<FrozenInstance>> frozen() const&& = delete;
    bool& detached() &;
    const bool& detached() const&;
    bool detached() &&;
    bool detached() const&& = delete;
    bool operator==(const PartContext& o) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct TreeFolder {
    std::string id, name;
    bool collapsed = false;
    std::vector<std::string> members;
    bool operator==(const TreeFolder&) const = default;
};

struct CONSTRUE_DOC_API Element {
    Element();
    Element(const Element& o);
    Element(Element&& o) noexcept;
    Element& operator=(const Element& o);
    Element& operator=(Element&& o) noexcept;
    ~Element();

    std::string& id() &;
    const std::string& id() const&;
    std::string id() &&;
    std::string id() const&& = delete;
    std::string& kind() &;
    const std::string& kind() const&;
    std::string kind() &&;
    std::string kind() const&& = delete;
    std::string& name() &;
    const std::string& name() const&;
    std::string name() &&;
    std::string name() const&& = delete;
    std::string& group() &;
    const std::string& group() const&;
    std::string group() &&;
    std::string group() const&& = delete;
    std::optional<std::string>& designation() &;
    const std::optional<std::string>& designation() const&;
    std::optional<std::string> designation() &&;
    std::optional<std::string> designation() const&& = delete;
    std::optional<Json>& material() &;
    const std::optional<Json>& material() const&;
    std::optional<Json> material() &&;
    std::optional<Json> material() const&& = delete;
    std::optional<Json>& elastic() &;
    const std::optional<Json>& elastic() const&;
    std::optional<Json> elastic() &&;
    std::optional<Json> elastic() const&& = delete;
    std::optional<Json>& sheetStock() &;
    const std::optional<Json>& sheetStock() const&;
    std::optional<Json> sheetStock() &&;
    std::optional<Json> sheetStock() const&& = delete;
    std::optional<std::string>& color() &;
    const std::optional<std::string>& color() const&;
    std::optional<std::string> color() &&;
    std::optional<std::string> color() const&& = delete;
    std::vector<std::pair<std::string, std::string>>& faceColors() &;
    const std::vector<std::pair<std::string, std::string>>& faceColors() const&;
    std::vector<std::pair<std::string, std::string>> faceColors() &&;
    std::vector<std::pair<std::string, std::string>> faceColors() const&& = delete;
    std::optional<Json>& appearance() &;
    const std::optional<Json>& appearance() const&;
    std::optional<Json> appearance() &&;
    std::optional<Json> appearance() const&& = delete;
    std::vector<std::pair<std::string, Json>>& bodyAppearances() &;
    const std::vector<std::pair<std::string, Json>>& bodyAppearances() const&;
    std::vector<std::pair<std::string, Json>> bodyAppearances() &&;
    std::vector<std::pair<std::string, Json>> bodyAppearances() const&& = delete;
    std::vector<std::pair<std::string, Json>>& faceAppearances() &;
    const std::vector<std::pair<std::string, Json>>& faceAppearances() const&;
    std::vector<std::pair<std::string, Json>> faceAppearances() &&;
    std::vector<std::pair<std::string, Json>> faceAppearances() const&& = delete;
    std::vector<std::pair<std::vector<std::string>, Json>>& instanceAppearances() &;
    const std::vector<std::pair<std::vector<std::string>, Json>>& instanceAppearances() const&;
    std::vector<std::pair<std::vector<std::string>, Json>> instanceAppearances() &&;
    std::vector<std::pair<std::vector<std::string>, Json>> instanceAppearances() const&& = delete;
    Rollback& rollback() &;
    const Rollback& rollback() const&;
    Rollback rollback() &&;
    Rollback rollback() const&& = delete;
    std::vector<FeaturePtr>& features() &;
    const std::vector<FeaturePtr>& features() const&;
    std::vector<FeaturePtr> features() &&;
    std::vector<FeaturePtr> features() const&& = delete;
    std::vector<Section>& sections() &;
    const std::vector<Section>& sections() const&;
    std::vector<Section> sections() &&;
    std::vector<Section> sections() const&& = delete;
    bool& transparent() &;
    const bool& transparent() const&;
    bool transparent() &&;
    bool transparent() const&& = delete;
    bool& noSection() &;
    const bool& noSection() const&;
    bool noSection() &&;
    bool noSection() const&& = delete;
    std::optional<bool>& sheetMetal() &;
    const std::optional<bool>& sheetMetal() const&;
    std::optional<bool> sheetMetal() &&;
    std::optional<bool> sheetMetal() const&& = delete;
    bool isSheetPart() const;
    std::vector<Instance>& instances() &;
    const std::vector<Instance>& instances() const&;
    std::vector<Instance> instances() &&;
    std::vector<Instance> instances() const&& = delete;
    std::vector<Mate>& mates() &;
    const std::vector<Mate>& mates() const&;
    std::vector<Mate> mates() &&;
    std::vector<Mate> mates() const&& = delete;
    std::vector<Json>& welds() &;
    const std::vector<Json>& welds() const&;
    std::vector<Json> welds() &&;
    std::vector<Json> welds() const&& = delete;
    std::vector<InstancePattern>& patterns() &;
    const std::vector<InstancePattern>& patterns() const&;
    std::vector<InstancePattern> patterns() &&;
    std::vector<InstancePattern> patterns() const&& = delete;
    std::vector<MotionStudy>& motions() &;
    const std::vector<MotionStudy>& motions() const&;
    std::vector<MotionStudy> motions() &&;
    std::vector<MotionStudy> motions() const&& = delete;
    std::vector<Exploded>& explodedViews() &;
    const std::vector<Exploded>& explodedViews() const&;
    std::vector<Exploded> explodedViews() &&;
    std::vector<Exploded> explodedViews() const&& = delete;
    std::optional<PartContext>& context() &;
    const std::optional<PartContext>& context() const&;
    std::optional<PartContext> context() &&;
    std::optional<PartContext> context() const&& = delete;
    std::optional<Json>& generated() &;
    const std::optional<Json>& generated() const&;
    std::optional<Json> generated() &&;
    std::optional<Json> generated() const&& = delete;
    std::optional<Json>& generatedBy() &;
    const std::optional<Json>& generatedBy() const&;
    std::optional<Json> generatedBy() &&;
    std::optional<Json> generatedBy() const&& = delete;
    std::optional<Json>& mirrorOf() &;
    const std::optional<Json>& mirrorOf() const&;
    std::optional<Json> mirrorOf() &&;
    std::optional<Json> mirrorOf() const&& = delete;
    std::optional<Json>& origin() &;
    const std::optional<Json>& origin() const&;
    std::optional<Json> origin() &&;
    std::optional<Json> origin() const&& = delete;
    struct Replacement {
        std::string element;
        std::map<std::string, std::string> names;
        bool operator==(const Replacement&) const = default;
    };
    std::vector<Replacement>& replacements() &;
    const std::vector<Replacement>& replacements() const&;
    std::vector<Replacement> replacements() &&;
    std::vector<Replacement> replacements() const&& = delete;
    std::vector<Sheet>& sheets() &;
    const std::vector<Sheet>& sheets() const&;
    std::vector<Sheet> sheets() &&;
    std::vector<Sheet> sheets() const&& = delete;
    std::optional<std::string>& standard() &;
    const std::optional<std::string>& standard() const&;
    std::optional<std::string> standard() &&;
    std::optional<std::string> standard() const&& = delete;
    std::optional<std::string>& projection() &;
    const std::optional<std::string>& projection() const&;
    std::optional<std::string> projection() &&;
    std::optional<std::string> projection() const&& = delete;
    bool& nameManual() &;
    const bool& nameManual() const&;
    bool nameManual() &&;
    bool nameManual() const&& = delete;
    bool& sameWelds() &;
    const bool& sameWelds() const&;
    bool sameWelds() &&;
    bool sameWelds() const&& = delete;
    bool& weldStandardInNotes() &;
    const bool& weldStandardInNotes() const&;
    bool weldStandardInNotes() &&;
    bool weldStandardInNotes() const&& = delete;
    bool& weldMassInNotes() &;
    const bool& weldMassInNotes() const&;
    bool weldMassInNotes() &&;
    bool weldMassInNotes() const&& = delete;
    bool& hatchNarrow() &;
    const bool& hatchNarrow() const&;
    bool hatchNarrow() &&;
    bool hatchNarrow() const&& = delete;
    bool& hatchEdges() &;
    const bool& hatchEdges() const&;
    bool hatchEdges() &&;
    bool hatchEdges() const&& = delete;
    bool& weldedSeparate() &;
    const bool& weldedSeparate() const&;
    bool weldedSeparate() &&;
    bool weldedSeparate() const&& = delete;
    bool& cutSubassemblies() &;
    const bool& cutSubassemblies() const&;
    bool cutSubassemblies() &&;
    bool cutSubassemblies() const&& = delete;
    bool& threadToStop() &;
    const bool& threadToStop() const&;
    bool threadToStop() &&;
    bool threadToStop() const&& = delete;
    bool& weldsInNotes() &;
    const bool& weldsInNotes() const&;
    bool weldsInNotes() &&;
    bool weldsInNotes() const&& = delete;
    bool& weldsUnnumbered() &;
    const bool& weldsUnnumbered() const&;
    bool weldsUnnumbered() &&;
    bool weldsUnnumbered() const&& = delete;
    bool& bearingsFull() &;
    const bool& bearingsFull() const&;
    bool bearingsFull() &&;
    bool bearingsFull() const&& = delete;
    bool& zones() &;
    const bool& zones() const&;
    bool zones() &&;
    bool zones() const&& = delete;
    bool& binding() &;
    const bool& binding() const&;
    bool binding() &&;
    bool binding() const&& = delete;
    std::vector<DismissedMark>& dismissedMarks() &;
    const std::vector<DismissedMark>& dismissedMarks() const&;
    std::vector<DismissedMark> dismissedMarks() &&;
    std::vector<DismissedMark> dismissedMarks() const&& = delete;
    std::vector<Json>& annotations() &;
    const std::vector<Json>& annotations() const&;
    std::vector<Json> annotations() &&;
    std::vector<Json> annotations() const&& = delete;
    std::vector<Json>& studies() &;
    const std::vector<Json>& studies() const&;
    std::vector<Json> studies() &&;
    std::vector<Json> studies() const&& = delete;
    std::optional<Json>& restRoughness() &;
    const std::optional<Json>& restRoughness() const&;
    std::optional<Json> restRoughness() &&;
    std::optional<Json> restRoughness() const&& = delete;
    std::optional<Json>& generalTolerances() &;
    const std::optional<Json>& generalTolerances() const&;
    std::optional<Json> generalTolerances() &&;
    std::optional<Json> generalTolerances() const&& = delete;
    std::string& specAssembly() &;
    const std::string& specAssembly() const&;
    std::string specAssembly() &&;
    std::string specAssembly() const&& = delete;
    std::map<std::string, std::string>& specTitleBlock() &;
    const std::map<std::string, std::string>& specTitleBlock() const&;
    std::map<std::string, std::string> specTitleBlock() &&;
    std::map<std::string, std::string> specTitleBlock() const&& = delete;
    std::vector<DocumentChange>& changes() &;
    const std::vector<DocumentChange>& changes() const&;
    std::vector<DocumentChange> changes() &&;
    std::vector<DocumentChange> changes() const&& = delete;
    std::vector<Json>& specRows() &;
    const std::vector<Json>& specRows() const&;
    std::vector<Json> specRows() &&;
    std::vector<Json> specRows() const&& = delete;
    std::vector<Json>& specExtraRows() &;
    const std::vector<Json>& specExtraRows() const&;
    std::vector<Json> specExtraRows() &&;
    std::vector<Json> specExtraRows() const&& = delete;
    std::string& specLanguage() &;
    const std::string& specLanguage() const&;
    std::string specLanguage() &&;
    std::string specLanguage() const&& = delete;
    bool& specChangeLog() &;
    const bool& specChangeLog() const&;
    bool specChangeLog() &&;
    bool specChangeLog() const&& = delete;
    std::map<std::string, bool>& visibility() &;
    const std::map<std::string, bool>& visibility() const&;
    std::map<std::string, bool> visibility() &&;
    std::map<std::string, bool> visibility() const&& = delete;
    std::vector<TreeFolder>& folders() &;
    const std::vector<TreeFolder>& folders() const&;
    std::vector<TreeFolder> folders() &&;
    std::vector<TreeFolder> folders() const&& = delete;
    std::optional<Json>& machining() &;
    const std::optional<Json>& machining() const&;
    std::optional<Json> machining() &&;
    std::optional<Json> machining() const&& = delete;
    bool isAssembly() const { return kind() == "assembly"; }
    bool isSpecification() const { return kind() == "specification"; }
    bool isDrawing() const { return kind() == "drawing"; }
    int sheetIndex(const std::string& sheetId) const;
    bool isBody() const { return kind() == "body"; }
    bool isMachining() const { return kind() == "machining"; }

    int indexOf(const std::string& featureId) const;
    int annotationIndex(const std::string& id) const;
    int weldIndex(const std::string& id) const;
    int patternIndex(const std::string& id) const;
    bool mateSuppressedShown(const Mate& m) const;
    bool explodedActive() const;
    const Exploded* explodedView() const;
    Exploded* explodedView();
    int explodedViewIndex(const std::string& id) const;
    FeaturePtr find(const std::string& featureId) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

struct Counters {
    int64_t element = 1, feature = 1, entity = 1, constraint = 1, variable = 1, instance = 1, mate = 1, sheet = 1, view = 1,
            annotation = 1, dimension = 1, group = 1, table = 1, weld = 1, text = 1, pattern = 1, mark = 1,
            elementGroup = 1,
            explodedView = 1;
    int64_t construction = 1;
    int64_t sheetTable = 1;
    int64_t study = 1;
    int64_t motion = 1;
};

struct SavedBy {
    std::string app;
    std::string version;
    bool operator==(const SavedBy&) const = default;
};

struct CONSTRUE_DOC_API LibraryPart {
    std::string id;
    std::string package;
    std::string fingerprint;
    int version = 0;
    std::string title;
    std::string standard;
    std::string designation;
    struct Designation {
        std::string standard, designation;
        std::vector<std::string> rows = {};
        bool operator==(const Designation&) const = default;
    };
    std::vector<Designation> designations;
    std::map<std::string, std::string> titles;
    std::string sizesTable;
    std::string kind;
    Json profile;
    std::optional<bool> noSection;
    bool kit = false;
    struct PlaceDiameter {
        std::string variable, min, max;
        bool operator==(const PlaceDiameter&) const = default;
    };
    PlaceDiameter placeDiameter;
    std::shared_ptr<const Document> document;
    const std::string& titleIn(const std::string& language) const;
    const std::string& ruleFor(const std::string& standard) const;
    std::vector<std::string> rowsFor(const std::string& standard, const std::vector<std::string>& all) const;
};

struct SolutionTable {
    std::string id;
    std::vector<std::string> columns;
    std::vector<VariantRow> rows;
    bool operator==(const SolutionTable&) const = default;
};
struct SolutionCopy {
    std::string id;
    std::string package;
    std::string fingerprint;
    std::string title;
    Json definition;
    std::vector<SolutionTable> tables;
    bool operator==(const SolutionCopy&) const = default;
};

struct ElementGroup {
    std::string id;
    std::string name;
    bool operator==(const ElementGroup&) const = default;
};

struct DocImage {
    std::string id;
    std::string data;
    int width = 0, height = 0;
    std::string name, source, license;
    bool operator==(const DocImage&) const = default;
};

struct CONSTRUE_DOC_API Document {
    Document();
    Document(const Document& o);
    Document(Document&& o) noexcept;
    Document& operator=(const Document& o);
    Document& operator=(Document&& o) noexcept;
    ~Document();

    int& schemaRevision() &;
    const int& schemaRevision() const&;
    int schemaRevision() &&;
    int schemaRevision() const&& = delete;
    std::optional<SavedBy>& savedBy() &;
    const std::optional<SavedBy>& savedBy() const&;
    std::optional<SavedBy> savedBy() &&;
    std::optional<SavedBy> savedBy() const&& = delete;
    std::string& lengthUnit() &;
    const std::string& lengthUnit() const&;
    std::string lengthUnit() &&;
    std::string lengthUnit() const&& = delete;
    std::string& angleUnit() &;
    const std::string& angleUnit() const&;
    std::string angleUnit() &&;
    std::string angleUnit() const&& = delete;
    std::optional<double>& sketchGridStep() &;
    const std::optional<double>& sketchGridStep() const&;
    std::optional<double> sketchGridStep() &&;
    std::optional<double> sketchGridStep() const&& = delete;
    Counters& counters() &;
    const Counters& counters() const&;
    Counters counters() &&;
    Counters counters() const&& = delete;
    std::vector<Variable>& variables() &;
    const std::vector<Variable>& variables() const&;
    std::vector<Variable> variables() &&;
    std::vector<Variable> variables() const&& = delete;
    std::vector<VariantTable>& variantTables() &;
    const std::vector<VariantTable>& variantTables() const&;
    std::vector<VariantTable> variantTables() &&;
    std::vector<VariantTable> variantTables() const&& = delete;
    std::vector<ElementGroup>& elementGroups() &;
    const std::vector<ElementGroup>& elementGroups() const&;
    std::vector<ElementGroup> elementGroups() &&;
    std::vector<ElementGroup> elementGroups() const&& = delete;
    std::vector<Element>& elements() &;
    const std::vector<Element>& elements() const&;
    std::vector<Element> elements() &&;
    std::vector<Element> elements() const&& = delete;
    std::vector<LibraryPart>& libraryParts() &;
    const std::vector<LibraryPart>& libraryParts() const&;
    std::vector<LibraryPart> libraryParts() &&;
    std::vector<LibraryPart> libraryParts() const&& = delete;
    std::vector<SolutionCopy>& solutions() &;
    const std::vector<SolutionCopy>& solutions() const&;
    std::vector<SolutionCopy> solutions() &&;
    std::vector<SolutionCopy> solutions() const&& = delete;
    std::vector<DocImage>& images() &;
    const std::vector<DocImage>& images() const&;
    std::vector<DocImage> images() &&;
    std::vector<DocImage> images() const&& = delete;
    std::optional<std::string>& geometryCache() &;
    const std::optional<std::string>& geometryCache() const&;
    std::optional<std::string> geometryCache() &&;
    std::optional<std::string> geometryCache() const&& = delete;
    std::vector<UnknownField>& unknownFields() &;
    const std::vector<UnknownField>& unknownFields() const&;
    std::vector<UnknownField> unknownFields() &&;
    std::vector<UnknownField> unknownFields() const&& = delete;
    std::string& activeElement() &;
    const std::string& activeElement() const&;
    std::string activeElement() &&;
    std::string activeElement() const&& = delete;

    int activeIndex() const;
    Element& active() { return elements()[static_cast<size_t>(activeIndex())]; }
    const Element& active() const { return elements()[static_cast<size_t>(activeIndex())]; }
    int elementIndex(const std::string& id) const;
    const Variable* variable(const std::string& id) const;
    const VariantTable* variantTable(const std::string& id) const;
    const LibraryPart* libraryPart(const std::string& id) const;
    const SolutionCopy* solution(const std::string& id) const;
    const ElementGroup* elementGroup(const std::string& id) const;
    const VariantTable* tableOfVariable(const std::string& variableId) const;
    std::string effectiveExpr(const Variable& v, const std::string& row = {}) const;

private:
    struct Impl;
    Impl& impl();
    const Impl& impl() const;
    std::unique_ptr<Impl> p_;
};

CONSTRUE_DOC_API void normalizeElementGroups(Document& doc);

CONSTRUE_DOC_API bool isFolderObject(const Element& e, const std::string& id);
CONSTRUE_DOC_API const TreeFolder* folderOf(const Element& e, const std::string& id);
CONSTRUE_DOC_API bool featuresConsecutive(const Element& e, const std::vector<std::string>& ids);
CONSTRUE_DOC_API std::string newFolderId(const Element& e);
CONSTRUE_DOC_API void normalizeTreeFolders(Document& doc);

CONSTRUE_DOC_API void visitExpressions(Document& d, const std::function<void(std::string& text, ExprDim dim)>& fn);
CONSTRUE_DOC_API void visitExpressions(const Document& d, const std::function<void(const std::string& text, ExprDim dim)>& fn);

CONSTRUE_DOC_API size_t mateRefCount(const std::string& type);
CONSTRUE_DOC_API std::vector<std::string> mateCoordinates(const std::string& type, const std::string& kind = {});

CONSTRUE_DOC_API std::optional<double> scaleValue(const std::string& text);
CONSTRUE_DOC_API void forEachAppearance(const Document& d, const std::function<void(const Json& appearance, const std::string& path)>& fn);

CONSTRUE_DOC_API std::vector<std::string> effectiveViewSections(const Element& model, const std::optional<std::vector<std::string>>& sections);
CONSTRUE_DOC_API std::optional<std::vector<std::string>> viewSectionsList(const Sheet& sheet, const std::string& viewId);
CONSTRUE_DOC_API const DrawingView* chainBaseView(const Sheet& sheet, const std::string& viewId);

}
