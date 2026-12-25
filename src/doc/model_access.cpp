// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "doc/model_impl.h"

#include <memory>
#include <utility>

namespace construe::doc {

Profiles::Profiles() = default;
Profiles::Profiles(const Profiles& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
Profiles::Profiles(Profiles&& o) noexcept = default;
Profiles& Profiles::operator=(const Profiles& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
Profiles& Profiles::operator=(Profiles&& o) noexcept = default;
Profiles::~Profiles() = default;
Profiles::Impl& Profiles::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const Profiles::Impl& Profiles::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto Profiles::all() & -> bool& { return impl().all; }
auto Profiles::all() const& -> const bool& { return impl().all; }
auto Profiles::all() && -> bool { return std::move(impl().all); }
auto Profiles::regions() & -> std::vector<std::string>& { return impl().regions; }
auto Profiles::regions() const& -> const std::vector<std::string>& { return impl().regions; }
auto Profiles::regions() && -> std::vector<std::string> { return std::move(impl().regions); }

ExtrudeData::ExtrudeData() = default;
ExtrudeData::ExtrudeData(const ExtrudeData& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
ExtrudeData::ExtrudeData(ExtrudeData&& o) noexcept = default;
ExtrudeData& ExtrudeData::operator=(const ExtrudeData& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
ExtrudeData& ExtrudeData::operator=(ExtrudeData&& o) noexcept = default;
ExtrudeData::~ExtrudeData() = default;
ExtrudeData::Impl& ExtrudeData::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const ExtrudeData::Impl& ExtrudeData::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto ExtrudeData::sketch() & -> std::string& { return impl().sketch; }
auto ExtrudeData::sketch() const& -> const std::string& { return impl().sketch; }
auto ExtrudeData::sketch() && -> std::string { return std::move(impl().sketch); }
auto ExtrudeData::profiles() & -> Profiles& { return impl().profiles; }
auto ExtrudeData::profiles() const& -> const Profiles& { return impl().profiles; }
auto ExtrudeData::profiles() && -> Profiles { return std::move(impl().profiles); }
auto ExtrudeData::reverse() & -> bool& { return impl().reverse; }
auto ExtrudeData::reverse() const& -> const bool& { return impl().reverse; }
auto ExtrudeData::reverse() && -> bool { return std::move(impl().reverse); }
auto ExtrudeData::endType() & -> std::string& { return impl().endType; }
auto ExtrudeData::endType() const& -> const std::string& { return impl().endType; }
auto ExtrudeData::endType() && -> std::string { return std::move(impl().endType); }
auto ExtrudeData::depth() & -> std::string& { return impl().depth; }
auto ExtrudeData::depth() const& -> const std::string& { return impl().depth; }
auto ExtrudeData::depth() && -> std::string { return std::move(impl().depth); }
auto ExtrudeData::operation() & -> std::string& { return impl().operation; }
auto ExtrudeData::operation() const& -> const std::string& { return impl().operation; }
auto ExtrudeData::operation() && -> std::string { return std::move(impl().operation); }
auto ExtrudeData::targets() & -> std::vector<std::string>& { return impl().targets; }
auto ExtrudeData::targets() const& -> const std::vector<std::string>& { return impl().targets; }
auto ExtrudeData::targets() && -> std::vector<std::string> { return std::move(impl().targets); }
auto ExtrudeData::tabLeft() & -> std::string& { return impl().tabLeft; }
auto ExtrudeData::tabLeft() const& -> const std::string& { return impl().tabLeft; }
auto ExtrudeData::tabLeft() && -> std::string { return std::move(impl().tabLeft); }
auto ExtrudeData::tabRight() & -> std::string& { return impl().tabRight; }
auto ExtrudeData::tabRight() const& -> const std::string& { return impl().tabRight; }
auto ExtrudeData::tabRight() && -> std::string { return std::move(impl().tabRight); }
auto ExtrudeData::sheetCut() & -> std::string& { return impl().sheetCut; }
auto ExtrudeData::sheetCut() const& -> const std::string& { return impl().sheetCut; }
auto ExtrudeData::sheetCut() && -> std::string { return std::move(impl().sheetCut); }
auto ExtrudeData::thinThickness() & -> std::string& { return impl().thinThickness; }
auto ExtrudeData::thinThickness() const& -> const std::string& { return impl().thinThickness; }
auto ExtrudeData::thinThickness() && -> std::string { return std::move(impl().thinThickness); }
auto ExtrudeData::thinSide() & -> std::string& { return impl().thinSide; }
auto ExtrudeData::thinSide() const& -> const std::string& { return impl().thinSide; }
auto ExtrudeData::thinSide() && -> std::string { return std::move(impl().thinSide); }
auto ExtrudeData::upTo() & -> Json& { return impl().upTo; }
auto ExtrudeData::upTo() const& -> const Json& { return impl().upTo; }
auto ExtrudeData::upTo() && -> Json { return std::move(impl().upTo); }
auto ExtrudeData::upToOffset() & -> std::string& { return impl().upToOffset; }
auto ExtrudeData::upToOffset() const& -> const std::string& { return impl().upToOffset; }
auto ExtrudeData::upToOffset() && -> std::string { return std::move(impl().upToOffset); }
auto ExtrudeData::startFrom() & -> Json& { return impl().startFrom; }
auto ExtrudeData::startFrom() const& -> const Json& { return impl().startFrom; }
auto ExtrudeData::startFrom() && -> Json { return std::move(impl().startFrom); }
auto ExtrudeData::startOffset() & -> std::string& { return impl().startOffset; }
auto ExtrudeData::startOffset() const& -> const std::string& { return impl().startOffset; }
auto ExtrudeData::startOffset() && -> std::string { return std::move(impl().startOffset); }
auto ExtrudeData::end2Type() & -> std::string& { return impl().end2Type; }
auto ExtrudeData::end2Type() const& -> const std::string& { return impl().end2Type; }
auto ExtrudeData::end2Type() && -> std::string { return std::move(impl().end2Type); }
auto ExtrudeData::end2Depth() & -> std::string& { return impl().end2Depth; }
auto ExtrudeData::end2Depth() const& -> const std::string& { return impl().end2Depth; }
auto ExtrudeData::end2Depth() && -> std::string { return std::move(impl().end2Depth); }
auto ExtrudeData::end2Offset() & -> std::string& { return impl().end2Offset; }
auto ExtrudeData::end2Offset() const& -> const std::string& { return impl().end2Offset; }
auto ExtrudeData::end2Offset() && -> std::string { return std::move(impl().end2Offset); }
auto ExtrudeData::end2UpTo() & -> Json& { return impl().end2UpTo; }
auto ExtrudeData::end2UpTo() const& -> const Json& { return impl().end2UpTo; }
auto ExtrudeData::end2UpTo() && -> Json { return std::move(impl().end2UpTo); }
auto ExtrudeData::draftAngle() & -> std::string& { return impl().draftAngle; }
auto ExtrudeData::draftAngle() const& -> const std::string& { return impl().draftAngle; }
auto ExtrudeData::draftAngle() && -> std::string { return std::move(impl().draftAngle); }
auto ExtrudeData::draftOutward() & -> bool& { return impl().draftOutward; }
auto ExtrudeData::draftOutward() const& -> const bool& { return impl().draftOutward; }
auto ExtrudeData::draftOutward() && -> bool { return std::move(impl().draftOutward); }
auto ExtrudeData::draft2Angle() & -> std::string& { return impl().draft2Angle; }
auto ExtrudeData::draft2Angle() const& -> const std::string& { return impl().draft2Angle; }
auto ExtrudeData::draft2Angle() && -> std::string { return std::move(impl().draft2Angle); }
auto ExtrudeData::draft2Outward() & -> bool& { return impl().draft2Outward; }
auto ExtrudeData::draft2Outward() const& -> const bool& { return impl().draft2Outward; }
auto ExtrudeData::draft2Outward() && -> bool { return std::move(impl().draft2Outward); }

RevolveData::RevolveData() = default;
RevolveData::RevolveData(const RevolveData& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
RevolveData::RevolveData(RevolveData&& o) noexcept = default;
RevolveData& RevolveData::operator=(const RevolveData& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
RevolveData& RevolveData::operator=(RevolveData&& o) noexcept = default;
RevolveData::~RevolveData() = default;
RevolveData::Impl& RevolveData::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const RevolveData::Impl& RevolveData::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto RevolveData::sketch() & -> std::string& { return impl().sketch; }
auto RevolveData::sketch() const& -> const std::string& { return impl().sketch; }
auto RevolveData::sketch() && -> std::string { return std::move(impl().sketch); }
auto RevolveData::profiles() & -> Profiles& { return impl().profiles; }
auto RevolveData::profiles() const& -> const Profiles& { return impl().profiles; }
auto RevolveData::profiles() && -> Profiles { return std::move(impl().profiles); }
auto RevolveData::axisSketchLine() & -> std::string& { return impl().axisSketchLine; }
auto RevolveData::axisSketchLine() const& -> const std::string& { return impl().axisSketchLine; }
auto RevolveData::axisSketchLine() && -> std::string { return std::move(impl().axisSketchLine); }
auto RevolveData::axisDatum() & -> std::string& { return impl().axisDatum; }
auto RevolveData::axisDatum() const& -> const std::string& { return impl().axisDatum; }
auto RevolveData::axisDatum() && -> std::string { return std::move(impl().axisDatum); }
auto RevolveData::axisFeature() & -> std::string& { return impl().axisFeature; }
auto RevolveData::axisFeature() const& -> const std::string& { return impl().axisFeature; }
auto RevolveData::axisFeature() && -> std::string { return std::move(impl().axisFeature); }
auto RevolveData::axisRef() & -> Json& { return impl().axisRef; }
auto RevolveData::axisRef() const& -> const Json& { return impl().axisRef; }
auto RevolveData::axisRef() && -> Json { return std::move(impl().axisRef); }
auto RevolveData::angleType() & -> std::string& { return impl().angleType; }
auto RevolveData::angleType() const& -> const std::string& { return impl().angleType; }
auto RevolveData::angleType() && -> std::string { return std::move(impl().angleType); }
auto RevolveData::angleValue() & -> std::string& { return impl().angleValue; }
auto RevolveData::angleValue() const& -> const std::string& { return impl().angleValue; }
auto RevolveData::angleValue() && -> std::string { return std::move(impl().angleValue); }
auto RevolveData::angleValue2() & -> std::string& { return impl().angleValue2; }
auto RevolveData::angleValue2() const& -> const std::string& { return impl().angleValue2; }
auto RevolveData::angleValue2() && -> std::string { return std::move(impl().angleValue2); }
auto RevolveData::reverse() & -> bool& { return impl().reverse; }
auto RevolveData::reverse() const& -> const bool& { return impl().reverse; }
auto RevolveData::reverse() && -> bool { return std::move(impl().reverse); }
auto RevolveData::operation() & -> std::string& { return impl().operation; }
auto RevolveData::operation() const& -> const std::string& { return impl().operation; }
auto RevolveData::operation() && -> std::string { return std::move(impl().operation); }
auto RevolveData::targets() & -> std::vector<std::string>& { return impl().targets; }
auto RevolveData::targets() const& -> const std::vector<std::string>& { return impl().targets; }
auto RevolveData::targets() && -> std::vector<std::string> { return std::move(impl().targets); }
auto RevolveData::thinThickness() & -> std::string& { return impl().thinThickness; }
auto RevolveData::thinThickness() const& -> const std::string& { return impl().thinThickness; }
auto RevolveData::thinThickness() && -> std::string { return std::move(impl().thinThickness); }
auto RevolveData::thinSide() & -> std::string& { return impl().thinSide; }
auto RevolveData::thinSide() const& -> const std::string& { return impl().thinSide; }
auto RevolveData::thinSide() && -> std::string { return std::move(impl().thinSide); }

EdgeFeatureData::EdgeFeatureData() = default;
EdgeFeatureData::EdgeFeatureData(const EdgeFeatureData& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
EdgeFeatureData::EdgeFeatureData(EdgeFeatureData&& o) noexcept = default;
EdgeFeatureData& EdgeFeatureData::operator=(const EdgeFeatureData& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
EdgeFeatureData& EdgeFeatureData::operator=(EdgeFeatureData&& o) noexcept = default;
EdgeFeatureData::~EdgeFeatureData() = default;
EdgeFeatureData::Impl& EdgeFeatureData::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const EdgeFeatureData::Impl& EdgeFeatureData::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto EdgeFeatureData::edges() & -> std::vector<std::string>& { return impl().edges; }
auto EdgeFeatureData::edges() const& -> const std::vector<std::string>& { return impl().edges; }
auto EdgeFeatureData::edges() && -> std::vector<std::string> { return std::move(impl().edges); }
auto EdgeFeatureData::faces() & -> std::vector<std::string>& { return impl().faces; }
auto EdgeFeatureData::faces() const& -> const std::vector<std::string>& { return impl().faces; }
auto EdgeFeatureData::faces() && -> std::vector<std::string> { return std::move(impl().faces); }
auto EdgeFeatureData::excludeEdges() & -> std::vector<std::string>& { return impl().excludeEdges; }
auto EdgeFeatureData::excludeEdges() const& -> const std::vector<std::string>& { return impl().excludeEdges; }
auto EdgeFeatureData::excludeEdges() && -> std::vector<std::string> { return std::move(impl().excludeEdges); }
auto EdgeFeatureData::size() & -> std::string& { return impl().size; }
auto EdgeFeatureData::size() const& -> const std::string& { return impl().size; }
auto EdgeFeatureData::size() && -> std::string { return std::move(impl().size); }
auto EdgeFeatureData::mode() & -> std::string& { return impl().mode; }
auto EdgeFeatureData::mode() const& -> const std::string& { return impl().mode; }
auto EdgeFeatureData::mode() && -> std::string { return std::move(impl().mode); }
auto EdgeFeatureData::size2() & -> std::string& { return impl().size2; }
auto EdgeFeatureData::size2() const& -> const std::string& { return impl().size2; }
auto EdgeFeatureData::size2() && -> std::string { return std::move(impl().size2); }
auto EdgeFeatureData::flip() & -> bool& { return impl().flip; }
auto EdgeFeatureData::flip() const& -> const bool& { return impl().flip; }
auto EdgeFeatureData::flip() && -> bool { return std::move(impl().flip); }
auto EdgeFeatureData::variable() & -> std::vector<VariableEdge>& { return impl().variable; }
auto EdgeFeatureData::variable() const& -> const std::vector<VariableEdge>& { return impl().variable; }
auto EdgeFeatureData::variable() && -> std::vector<VariableEdge> { return std::move(impl().variable); }
auto EdgeFeatureData::transition() & -> std::string& { return impl().transition; }
auto EdgeFeatureData::transition() const& -> const std::string& { return impl().transition; }
auto EdgeFeatureData::transition() && -> std::string { return std::move(impl().transition); }
auto EdgeFeatureData::autoRound() & -> bool& { return impl().autoRound; }
auto EdgeFeatureData::autoRound() const& -> const bool& { return impl().autoRound; }
auto EdgeFeatureData::autoRound() && -> bool { return std::move(impl().autoRound); }
auto EdgeFeatureData::reduce() & -> bool& { return impl().reduce; }
auto EdgeFeatureData::reduce() const& -> const bool& { return impl().reduce; }
auto EdgeFeatureData::reduce() && -> bool { return std::move(impl().reduce); }
auto EdgeFeatureData::side1() & -> std::vector<std::string>& { return impl().side1; }
auto EdgeFeatureData::side1() const& -> const std::vector<std::string>& { return impl().side1; }
auto EdgeFeatureData::side1() && -> std::vector<std::string> { return std::move(impl().side1); }
auto EdgeFeatureData::side2() & -> std::vector<std::string>& { return impl().side2; }
auto EdgeFeatureData::side2() const& -> const std::vector<std::string>& { return impl().side2; }
auto EdgeFeatureData::side2() && -> std::vector<std::string> { return std::move(impl().side2); }
auto EdgeFeatureData::middle() & -> std::vector<std::string>& { return impl().middle; }
auto EdgeFeatureData::middle() const& -> const std::vector<std::string>& { return impl().middle; }
auto EdgeFeatureData::middle() && -> std::vector<std::string> { return std::move(impl().middle); }

RefGeomData::RefGeomData() = default;
RefGeomData::RefGeomData(Json def) { impl().def = std::move(def); }
RefGeomData::RefGeomData(const RefGeomData& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
RefGeomData::RefGeomData(RefGeomData&& o) noexcept = default;
RefGeomData& RefGeomData::operator=(const RefGeomData& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
RefGeomData& RefGeomData::operator=(RefGeomData&& o) noexcept = default;
RefGeomData::~RefGeomData() = default;
RefGeomData::Impl& RefGeomData::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const RefGeomData::Impl& RefGeomData::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto RefGeomData::def() & -> Json& { return impl().def; }
auto RefGeomData::def() const& -> const Json& { return impl().def; }
auto RefGeomData::def() && -> Json { return std::move(impl().def); }

PatternData::PatternData() = default;
PatternData::PatternData(Json def) { impl().def = std::move(def); }
PatternData::PatternData(const PatternData& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
PatternData::PatternData(PatternData&& o) noexcept = default;
PatternData& PatternData::operator=(const PatternData& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
PatternData& PatternData::operator=(PatternData&& o) noexcept = default;
PatternData::~PatternData() = default;
PatternData::Impl& PatternData::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const PatternData::Impl& PatternData::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto PatternData::def() & -> Json& { return impl().def; }
auto PatternData::def() const& -> const Json& { return impl().def; }
auto PatternData::def() && -> Json { return std::move(impl().def); }

Feature::Feature() = default;
Feature::Feature(const Feature& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
Feature::Feature(Feature&& o) noexcept = default;
Feature& Feature::operator=(const Feature& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
Feature& Feature::operator=(Feature&& o) noexcept = default;
Feature::~Feature() = default;
Feature::Impl& Feature::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const Feature::Impl& Feature::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto Feature::id() & -> std::string& { return impl().id; }
auto Feature::id() const& -> const std::string& { return impl().id; }
auto Feature::id() && -> std::string { return std::move(impl().id); }
auto Feature::type() & -> FeatureType& { return impl().type; }
auto Feature::type() const& -> const FeatureType& { return impl().type; }
auto Feature::type() && -> FeatureType { return std::move(impl().type); }
auto Feature::name() & -> std::string& { return impl().name; }
auto Feature::name() const& -> const std::string& { return impl().name; }
auto Feature::name() && -> std::string { return std::move(impl().name); }
auto Feature::suppressed() & -> bool& { return impl().suppressed; }
auto Feature::suppressed() const& -> const bool& { return impl().suppressed; }
auto Feature::suppressed() && -> bool { return std::move(impl().suppressed); }
auto Feature::suppressedBy() & -> std::string& { return impl().suppressedBy; }
auto Feature::suppressedBy() const& -> const std::string& { return impl().suppressedBy; }
auto Feature::suppressedBy() && -> std::string { return std::move(impl().suppressedBy); }
auto Feature::data() & -> FeatureData& { return impl().data; }
auto Feature::data() const& -> const FeatureData& { return impl().data; }
auto Feature::data() && -> FeatureData { return std::move(impl().data); }
auto Feature::tolerances() & -> std::optional<Json>& { return impl().tolerances; }
auto Feature::tolerances() const& -> const std::optional<Json>& { return impl().tolerances; }
auto Feature::tolerances() && -> std::optional<Json> { return std::move(impl().tolerances); }
auto Feature::refHints() & -> std::optional<Json>& { return impl().refHints; }
auto Feature::refHints() const& -> const std::optional<Json>& { return impl().refHints; }
auto Feature::refHints() && -> std::optional<Json> { return std::move(impl().refHints); }

Instance::Instance() = default;
Instance::Instance(const Instance& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
Instance::Instance(Instance&& o) noexcept = default;
Instance& Instance::operator=(const Instance& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
Instance& Instance::operator=(Instance&& o) noexcept = default;
Instance::~Instance() = default;
Instance::Impl& Instance::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const Instance::Impl& Instance::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool Instance::operator==(const Instance& o) const { return impl() == o.impl(); }
auto Instance::id() & -> std::string& { return impl().id; }
auto Instance::id() const& -> const std::string& { return impl().id; }
auto Instance::id() && -> std::string { return std::move(impl().id); }
auto Instance::name() & -> std::string& { return impl().name; }
auto Instance::name() const& -> const std::string& { return impl().name; }
auto Instance::name() && -> std::string { return std::move(impl().name); }
auto Instance::refElement() & -> std::string& { return impl().refElement; }
auto Instance::refElement() const& -> const std::string& { return impl().refElement; }
auto Instance::refElement() && -> std::string { return std::move(impl().refElement); }
auto Instance::refFile() & -> std::string& { return impl().refFile; }
auto Instance::refFile() const& -> const std::string& { return impl().refFile; }
auto Instance::refFile() && -> std::string { return std::move(impl().refFile); }
auto Instance::position() & -> std::array<double, 3>& { return impl().position; }
auto Instance::position() const& -> const std::array<double, 3>& { return impl().position; }
auto Instance::position() && -> std::array<double, 3> { return std::move(impl().position); }
auto Instance::rotation() & -> std::array<double, 4>& { return impl().rotation; }
auto Instance::rotation() const& -> const std::array<double, 4>& { return impl().rotation; }
auto Instance::rotation() && -> std::array<double, 4> { return std::move(impl().rotation); }
auto Instance::fixed() & -> bool& { return impl().fixed; }
auto Instance::fixed() const& -> const bool& { return impl().fixed; }
auto Instance::fixed() && -> bool { return std::move(impl().fixed); }
auto Instance::suppressed() & -> bool& { return impl().suppressed; }
auto Instance::suppressed() const& -> const bool& { return impl().suppressed; }
auto Instance::suppressed() && -> bool { return std::move(impl().suppressed); }
auto Instance::hidden() & -> bool& { return impl().hidden; }
auto Instance::hidden() const& -> const bool& { return impl().hidden; }
auto Instance::hidden() && -> bool { return std::move(impl().hidden); }
auto Instance::transparent() & -> bool& { return impl().transparent; }
auto Instance::transparent() const& -> const bool& { return impl().transparent; }
auto Instance::transparent() && -> bool { return std::move(impl().transparent); }
auto Instance::color() & -> std::optional<std::string>& { return impl().color; }
auto Instance::color() const& -> const std::optional<std::string>& { return impl().color; }
auto Instance::color() && -> std::optional<std::string> { return std::move(impl().color); }
auto Instance::appearance() & -> std::optional<Json>& { return impl().appearance; }
auto Instance::appearance() const& -> const std::optional<Json>& { return impl().appearance; }
auto Instance::appearance() && -> std::optional<Json> { return std::move(impl().appearance); }
auto Instance::flex() & -> std::optional<Json>& { return impl().flex; }
auto Instance::flex() const& -> const std::optional<Json>& { return impl().flex; }
auto Instance::flex() && -> std::optional<Json> { return std::move(impl().flex); }
auto Instance::variantRows() & -> std::vector<VariantRow>& { return impl().variantRows; }
auto Instance::variantRows() const& -> const std::vector<VariantRow>& { return impl().variantRows; }
auto Instance::variantRows() && -> std::vector<VariantRow> { return std::move(impl().variantRows); }
auto Instance::overrides() & -> std::vector<Override>& { return impl().overrides; }
auto Instance::overrides() const& -> const std::vector<Override>& { return impl().overrides; }
auto Instance::overrides() && -> std::vector<Override> { return std::move(impl().overrides); }
auto Instance::libraryStandard() & -> std::string& { return impl().libraryStandard; }
auto Instance::libraryStandard() const& -> const std::string& { return impl().libraryStandard; }
auto Instance::libraryStandard() && -> std::string { return std::move(impl().libraryStandard); }
auto Instance::followCuts() & -> bool& { return impl().followCuts; }
auto Instance::followCuts() const& -> const bool& { return impl().followCuts; }
auto Instance::followCuts() && -> bool { return std::move(impl().followCuts); }
auto Instance::cutPlaces() & -> std::map<std::string, std::string>& { return impl().cutPlaces; }
auto Instance::cutPlaces() const& -> const std::map<std::string, std::string>& { return impl().cutPlaces; }
auto Instance::cutPlaces() && -> std::map<std::string, std::string> { return std::move(impl().cutPlaces); }
auto Instance::form() & -> std::vector<FormPlacement>& { return impl().form; }
auto Instance::form() const& -> const std::vector<FormPlacement>& { return impl().form; }
auto Instance::form() && -> std::vector<FormPlacement> { return std::move(impl().form); }
auto Instance::flexible() & -> bool& { return impl().flexible; }
auto Instance::flexible() const& -> const bool& { return impl().flexible; }
auto Instance::flexible() && -> bool { return std::move(impl().flexible); }

LocalSection::LocalSection() = default;
LocalSection::LocalSection(const LocalSection& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
LocalSection::LocalSection(LocalSection&& o) noexcept = default;
LocalSection& LocalSection::operator=(const LocalSection& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
LocalSection& LocalSection::operator=(LocalSection&& o) noexcept = default;
LocalSection::~LocalSection() = default;
LocalSection::Impl& LocalSection::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const LocalSection::Impl& LocalSection::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool LocalSection::operator==(const LocalSection& o) const { return impl() == o.impl(); }
auto LocalSection::contour() & -> std::vector<std::array<double, 2>>& { return impl().contour; }
auto LocalSection::contour() const& -> const std::vector<std::array<double, 2>>& { return impl().contour; }
auto LocalSection::contour() && -> std::vector<std::array<double, 2>> { return std::move(impl().contour); }
auto LocalSection::offset() & -> double& { return impl().offset; }
auto LocalSection::offset() const& -> const double& { return impl().offset; }
auto LocalSection::offset() && -> double { return std::move(impl().offset); }
auto LocalSection::smooth() & -> bool& { return impl().smooth; }
auto LocalSection::smooth() const& -> const bool& { return impl().smooth; }
auto LocalSection::smooth() && -> bool { return std::move(impl().smooth); }
auto LocalSection::style() & -> std::string& { return impl().style; }
auto LocalSection::style() const& -> const std::string& { return impl().style; }
auto LocalSection::style() && -> std::string { return std::move(impl().style); }

ViewBreak::ViewBreak() = default;
ViewBreak::ViewBreak(const ViewBreak& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
ViewBreak::ViewBreak(ViewBreak&& o) noexcept = default;
ViewBreak& ViewBreak::operator=(const ViewBreak& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
ViewBreak& ViewBreak::operator=(ViewBreak&& o) noexcept = default;
ViewBreak::~ViewBreak() = default;
ViewBreak::Impl& ViewBreak::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const ViewBreak::Impl& ViewBreak::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool ViewBreak::operator==(const ViewBreak& o) const { return impl() == o.impl(); }
auto ViewBreak::dir() & -> std::string& { return impl().dir; }
auto ViewBreak::dir() const& -> const std::string& { return impl().dir; }
auto ViewBreak::dir() && -> std::string { return std::move(impl().dir); }
auto ViewBreak::from() & -> double& { return impl().from; }
auto ViewBreak::from() const& -> const double& { return impl().from; }
auto ViewBreak::from() && -> double { return std::move(impl().from); }
auto ViewBreak::to() & -> double& { return impl().to; }
auto ViewBreak::to() const& -> const double& { return impl().to; }
auto ViewBreak::to() && -> double { return std::move(impl().to); }
auto ViewBreak::style() & -> std::string& { return impl().style; }
auto ViewBreak::style() const& -> const std::string& { return impl().style; }
auto ViewBreak::style() && -> std::string { return std::move(impl().style); }

CutItem::CutItem() = default;
CutItem::CutItem(const CutItem& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
CutItem::CutItem(CutItem&& o) noexcept = default;
CutItem& CutItem::operator=(const CutItem& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
CutItem& CutItem::operator=(CutItem&& o) noexcept = default;
CutItem::~CutItem() = default;
CutItem::Impl& CutItem::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const CutItem::Impl& CutItem::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool CutItem::operator==(const CutItem& o) const { return impl() == o.impl(); }
auto CutItem::key() & -> std::string& { return impl().key; }
auto CutItem::key() const& -> const std::string& { return impl().key; }
auto CutItem::key() && -> std::string { return std::move(impl().key); }
auto CutItem::position() & -> std::array<double, 2>& { return impl().position; }
auto CutItem::position() const& -> const std::array<double, 2>& { return impl().position; }
auto CutItem::position() && -> std::array<double, 2> { return std::move(impl().position); }

DrawingView::DrawingView() = default;
DrawingView::DrawingView(const DrawingView& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
DrawingView::DrawingView(DrawingView&& o) noexcept = default;
DrawingView& DrawingView::operator=(const DrawingView& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
DrawingView& DrawingView::operator=(DrawingView&& o) noexcept = default;
DrawingView::~DrawingView() = default;
DrawingView::Impl& DrawingView::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const DrawingView::Impl& DrawingView::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool DrawingView::operator==(const DrawingView& o) const { return impl() == o.impl(); }
auto DrawingView::id() & -> std::string& { return impl().id; }
auto DrawingView::id() const& -> const std::string& { return impl().id; }
auto DrawingView::id() && -> std::string { return std::move(impl().id); }
auto DrawingView::name() & -> std::string& { return impl().name; }
auto DrawingView::name() const& -> const std::string& { return impl().name; }
auto DrawingView::name() && -> std::string { return std::move(impl().name); }
auto DrawingView::kind() & -> std::string& { return impl().kind; }
auto DrawingView::kind() const& -> const std::string& { return impl().kind; }
auto DrawingView::kind() && -> std::string { return std::move(impl().kind); }
auto DrawingView::refElement() & -> std::string& { return impl().refElement; }
auto DrawingView::refElement() const& -> const std::string& { return impl().refElement; }
auto DrawingView::refElement() && -> std::string { return std::move(impl().refElement); }
auto DrawingView::refFile() & -> std::string& { return impl().refFile; }
auto DrawingView::refFile() const& -> const std::string& { return impl().refFile; }
auto DrawingView::refFile() && -> std::string { return std::move(impl().refFile); }
auto DrawingView::orientation() & -> std::string& { return impl().orientation; }
auto DrawingView::orientation() const& -> const std::string& { return impl().orientation; }
auto DrawingView::orientation() && -> std::string { return std::move(impl().orientation); }
auto DrawingView::parent() & -> std::string& { return impl().parent; }
auto DrawingView::parent() const& -> const std::string& { return impl().parent; }
auto DrawingView::parent() && -> std::string { return std::move(impl().parent); }
auto DrawingView::direction() & -> std::string& { return impl().direction; }
auto DrawingView::direction() const& -> const std::string& { return impl().direction; }
auto DrawingView::direction() && -> std::string { return std::move(impl().direction); }
auto DrawingView::line() & -> std::array<std::array<double, 2>, 2>& { return impl().line; }
auto DrawingView::line() const& -> const std::array<std::array<double, 2>, 2>& { return impl().line; }
auto DrawingView::line() && -> std::array<std::array<double, 2>, 2> { return std::move(impl().line); }
auto DrawingView::lineBind() & -> std::optional<Json>& { return impl().lineBind; }
auto DrawingView::lineBind() const& -> const std::optional<Json>& { return impl().lineBind; }
auto DrawingView::lineBind() && -> std::optional<Json> { return std::move(impl().lineBind); }
auto DrawingView::pathBind() & -> std::optional<Json>& { return impl().pathBind; }
auto DrawingView::pathBind() const& -> const std::optional<Json>& { return impl().pathBind; }
auto DrawingView::pathBind() && -> std::optional<Json> { return std::move(impl().pathBind); }
auto DrawingView::path() & -> std::vector<std::array<double, 2>>& { return impl().path; }
auto DrawingView::path() const& -> const std::vector<std::array<double, 2>>& { return impl().path; }
auto DrawingView::path() && -> std::vector<std::array<double, 2>> { return std::move(impl().path); }
auto DrawingView::flip() & -> bool& { return impl().flip; }
auto DrawingView::flip() const& -> const bool& { return impl().flip; }
auto DrawingView::flip() && -> bool { return std::move(impl().flip); }
auto DrawingView::sectionOnly() & -> bool& { return impl().sectionOnly; }
auto DrawingView::sectionOnly() const& -> const bool& { return impl().sectionOnly; }
auto DrawingView::sectionOnly() && -> bool { return std::move(impl().sectionOnly); }
auto DrawingView::noDesignation() & -> bool& { return impl().noDesignation; }
auto DrawingView::noDesignation() const& -> const bool& { return impl().noDesignation; }
auto DrawingView::noDesignation() && -> bool { return std::move(impl().noDesignation); }
auto DrawingView::noRotate() & -> bool& { return impl().noRotate; }
auto DrawingView::noRotate() const& -> const bool& { return impl().noRotate; }
auto DrawingView::noRotate() && -> bool { return std::move(impl().noRotate); }
auto DrawingView::noLetters() & -> bool& { return impl().noLetters; }
auto DrawingView::noLetters() const& -> const bool& { return impl().noLetters; }
auto DrawingView::noLetters() && -> bool { return std::move(impl().noLetters); }
auto DrawingView::superimposed() & -> bool& { return impl().superimposed; }
auto DrawingView::superimposed() const& -> const bool& { return impl().superimposed; }
auto DrawingView::superimposed() && -> bool { return std::move(impl().superimposed); }
auto DrawingView::showAngle() & -> bool& { return impl().showAngle; }
auto DrawingView::showAngle() const& -> const bool& { return impl().showAngle; }
auto DrawingView::showAngle() && -> bool { return std::move(impl().showAngle); }
auto DrawingView::letter() & -> std::string& { return impl().letter; }
auto DrawingView::letter() const& -> const std::string& { return impl().letter; }
auto DrawingView::letter() && -> std::string { return std::move(impl().letter); }
auto DrawingView::assignedLetter() & -> std::string& { return impl().assignedLetter; }
auto DrawingView::assignedLetter() const& -> const std::string& { return impl().assignedLetter; }
auto DrawingView::assignedLetter() && -> std::string { return std::move(impl().assignedLetter); }
auto DrawingView::center() & -> std::array<double, 2>& { return impl().center; }
auto DrawingView::center() const& -> const std::array<double, 2>& { return impl().center; }
auto DrawingView::center() && -> std::array<double, 2> { return std::move(impl().center); }
auto DrawingView::centerBind() & -> std::optional<Json>& { return impl().centerBind; }
auto DrawingView::centerBind() const& -> const std::optional<Json>& { return impl().centerBind; }
auto DrawingView::centerBind() && -> std::optional<Json> { return std::move(impl().centerBind); }
auto DrawingView::radius() & -> double& { return impl().radius; }
auto DrawingView::radius() const& -> const double& { return impl().radius; }
auto DrawingView::radius() && -> double { return std::move(impl().radius); }
auto DrawingView::position() & -> std::array<double, 2>& { return impl().position; }
auto DrawingView::position() const& -> const std::array<double, 2>& { return impl().position; }
auto DrawingView::position() && -> std::array<double, 2> { return std::move(impl().position); }
auto DrawingView::localSections() & -> std::vector<LocalSection>& { return impl().localSections; }
auto DrawingView::localSections() const& -> const std::vector<LocalSection>& { return impl().localSections; }
auto DrawingView::localSections() && -> std::vector<LocalSection> { return std::move(impl().localSections); }
auto DrawingView::breaks() & -> std::vector<ViewBreak>& { return impl().breaks; }
auto DrawingView::breaks() const& -> const std::vector<ViewBreak>& { return impl().breaks; }
auto DrawingView::breaks() && -> std::vector<ViewBreak> { return std::move(impl().breaks); }
auto DrawingView::face() & -> std::string& { return impl().face; }
auto DrawingView::face() const& -> const std::string& { return impl().face; }
auto DrawingView::face() && -> std::string { return std::move(impl().face); }
auto DrawingView::edge() & -> std::string& { return impl().edge; }
auto DrawingView::edge() const& -> const std::string& { return impl().edge; }
auto DrawingView::edge() && -> std::string { return std::move(impl().edge); }
auto DrawingView::rotated() & -> bool& { return impl().rotated; }
auto DrawingView::rotated() const& -> const bool& { return impl().rotated; }
auto DrawingView::rotated() && -> bool { return std::move(impl().rotated); }
auto DrawingView::freePlace() & -> bool& { return impl().freePlace; }
auto DrawingView::freePlace() const& -> const bool& { return impl().freePlace; }
auto DrawingView::freePlace() && -> bool { return std::move(impl().freePlace); }
auto DrawingView::clip() & -> std::vector<std::array<double, 2>>& { return impl().clip; }
auto DrawingView::clip() const& -> const std::vector<std::array<double, 2>>& { return impl().clip; }
auto DrawingView::clip() && -> std::vector<std::array<double, 2>> { return std::move(impl().clip); }
auto DrawingView::half() & -> std::string& { return impl().half; }
auto DrawingView::half() const& -> const std::string& { return impl().half; }
auto DrawingView::half() && -> std::string { return std::move(impl().half); }
auto DrawingView::halfExtra() & -> double& { return impl().halfExtra; }
auto DrawingView::halfExtra() const& -> const double& { return impl().halfExtra; }
auto DrawingView::halfExtra() && -> double { return std::move(impl().halfExtra); }
auto DrawingView::flatMarks() & -> std::vector<std::string>& { return impl().flatMarks; }
auto DrawingView::flatMarks() const& -> const std::vector<std::string>& { return impl().flatMarks; }
auto DrawingView::flatMarks() && -> std::vector<std::string> { return std::move(impl().flatMarks); }
auto DrawingView::quarters() & -> std::map<std::string, double>& { return impl().quarters; }
auto DrawingView::quarters() const& -> const std::map<std::string, double>& { return impl().quarters; }
auto DrawingView::quarters() && -> std::map<std::string, double> { return std::move(impl().quarters); }
auto DrawingView::contourOf() & -> std::vector<std::string>& { return impl().contourOf; }
auto DrawingView::contourOf() const& -> const std::vector<std::string>& { return impl().contourOf; }
auto DrawingView::contourOf() && -> std::vector<std::string> { return std::move(impl().contourOf); }
auto DrawingView::patternShow() & -> std::string& { return impl().patternShow; }
auto DrawingView::patternShow() const& -> const std::string& { return impl().patternShow; }
auto DrawingView::patternShow() && -> std::string { return std::move(impl().patternShow); }
auto DrawingView::overlay() & -> bool& { return impl().overlay; }
auto DrawingView::overlay() const& -> const bool& { return impl().overlay; }
auto DrawingView::overlay() && -> bool { return std::move(impl().overlay); }
auto DrawingView::rotateHoles() & -> bool& { return impl().rotateHoles; }
auto DrawingView::rotateHoles() const& -> const bool& { return impl().rotateHoles; }
auto DrawingView::rotateHoles() && -> bool { return std::move(impl().rotateHoles); }
auto DrawingView::posLabel() & -> bool& { return impl().posLabel; }
auto DrawingView::posLabel() const& -> const bool& { return impl().posLabel; }
auto DrawingView::posLabel() && -> bool { return std::move(impl().posLabel); }
auto DrawingView::scale() & -> std::optional<std::string>& { return impl().scale; }
auto DrawingView::scale() const& -> const std::optional<std::string>& { return impl().scale; }
auto DrawingView::scale() && -> std::optional<std::string> { return std::move(impl().scale); }
auto DrawingView::hiddenLines() & -> bool& { return impl().hiddenLines; }
auto DrawingView::hiddenLines() const& -> const bool& { return impl().hiddenLines; }
auto DrawingView::hiddenLines() && -> bool { return std::move(impl().hiddenLines); }
auto DrawingView::tangentEdges() & -> bool& { return impl().tangentEdges; }
auto DrawingView::tangentEdges() const& -> const bool& { return impl().tangentEdges; }
auto DrawingView::tangentEdges() && -> bool { return std::move(impl().tangentEdges); }
auto DrawingView::centerLines() & -> bool& { return impl().centerLines; }
auto DrawingView::centerLines() const& -> const bool& { return impl().centerLines; }
auto DrawingView::centerLines() && -> bool { return std::move(impl().centerLines); }
auto DrawingView::pmi() & -> bool& { return impl().pmi; }
auto DrawingView::pmi() const& -> const bool& { return impl().pmi; }
auto DrawingView::pmi() && -> bool { return std::move(impl().pmi); }
auto DrawingView::plane() & -> std::optional<Json>& { return impl().plane; }
auto DrawingView::plane() const& -> const std::optional<Json>& { return impl().plane; }
auto DrawingView::plane() && -> std::optional<Json> { return std::move(impl().plane); }
auto DrawingView::normal() & -> std::optional<std::array<double, 3>>& { return impl().normal; }
auto DrawingView::normal() const& -> const std::optional<std::array<double, 3>>& { return impl().normal; }
auto DrawingView::normal() && -> std::optional<std::array<double, 3>> { return std::move(impl().normal); }
auto DrawingView::up() & -> std::optional<std::array<double, 3>>& { return impl().up; }
auto DrawingView::up() const& -> const std::optional<std::array<double, 3>>& { return impl().up; }
auto DrawingView::up() && -> std::optional<std::array<double, 3>> { return std::move(impl().up); }
auto DrawingView::display() & -> std::string& { return impl().display; }
auto DrawingView::display() const& -> const std::string& { return impl().display; }
auto DrawingView::display() && -> std::string { return std::move(impl().display); }
auto DrawingView::textures() & -> bool& { return impl().textures; }
auto DrawingView::textures() const& -> const bool& { return impl().textures; }
auto DrawingView::textures() && -> bool { return std::move(impl().textures); }
auto DrawingView::flat() & -> bool& { return impl().flat; }
auto DrawingView::flat() const& -> const bool& { return impl().flat; }
auto DrawingView::flat() && -> bool { return std::move(impl().flat); }
auto DrawingView::flatOverlay() & -> std::string& { return impl().flatOverlay; }
auto DrawingView::flatOverlay() const& -> const std::string& { return impl().flatOverlay; }
auto DrawingView::flatOverlay() && -> std::string { return std::move(impl().flatOverlay); }
auto DrawingView::exploded() & -> bool& { return impl().exploded; }
auto DrawingView::exploded() const& -> const bool& { return impl().exploded; }
auto DrawingView::exploded() && -> bool { return std::move(impl().exploded); }
auto DrawingView::explodedView() & -> std::string& { return impl().explodedView; }
auto DrawingView::explodedView() const& -> const std::string& { return impl().explodedView; }
auto DrawingView::explodedView() && -> std::string { return std::move(impl().explodedView); }
auto DrawingView::fullImage() & -> bool& { return impl().fullImage; }
auto DrawingView::fullImage() const& -> const bool& { return impl().fullImage; }
auto DrawingView::fullImage() && -> bool { return std::move(impl().fullImage); }
auto DrawingView::simplified() & -> bool& { return impl().simplified; }
auto DrawingView::simplified() const& -> const bool& { return impl().simplified; }
auto DrawingView::simplified() && -> bool { return std::move(impl().simplified); }
auto DrawingView::omit() & -> std::vector<std::string>& { return impl().omit; }
auto DrawingView::omit() const& -> const std::vector<std::string>& { return impl().omit; }
auto DrawingView::omit() && -> std::vector<std::string> { return std::move(impl().omit); }
auto DrawingView::environment() & -> std::vector<std::string>& { return impl().environment; }
auto DrawingView::environment() const& -> const std::vector<std::string>& { return impl().environment; }
auto DrawingView::environment() && -> std::vector<std::string> { return std::move(impl().environment); }
auto DrawingView::extreme() & -> std::optional<DrawingView::Extreme>& { return impl().extreme; }
auto DrawingView::extreme() const& -> const std::optional<DrawingView::Extreme>& { return impl().extreme; }
auto DrawingView::extreme() && -> std::optional<DrawingView::Extreme> { return std::move(impl().extreme); }
auto DrawingView::frameScheme() & -> bool& { return impl().frameScheme; }
auto DrawingView::frameScheme() const& -> const bool& { return impl().frameScheme; }
auto DrawingView::frameScheme() && -> bool { return std::move(impl().frameScheme); }
auto DrawingView::kinematicScheme() & -> bool& { return impl().kinematicScheme; }
auto DrawingView::kinematicScheme() const& -> const bool& { return impl().kinematicScheme; }
auto DrawingView::kinematicScheme() && -> bool { return std::move(impl().kinematicScheme); }
auto DrawingView::sections() & -> std::optional<std::vector<std::string>>& { return impl().sections; }
auto DrawingView::sections() const& -> const std::optional<std::vector<std::string>>& { return impl().sections; }
auto DrawingView::sections() && -> std::optional<std::vector<std::string>> { return std::move(impl().sections); }
auto DrawingView::cutThickness() & -> std::optional<double>& { return impl().cutThickness; }
auto DrawingView::cutThickness() const& -> const std::optional<double>& { return impl().cutThickness; }
auto DrawingView::cutThickness() && -> std::optional<double> { return std::move(impl().cutThickness); }
auto DrawingView::cutQuantity() & -> std::string& { return impl().cutQuantity; }
auto DrawingView::cutQuantity() const& -> const std::string& { return impl().cutQuantity; }
auto DrawingView::cutQuantity() && -> std::string { return std::move(impl().cutQuantity); }
auto DrawingView::cutItems() & -> std::vector<CutItem>& { return impl().cutItems; }
auto DrawingView::cutItems() const& -> const std::vector<CutItem>& { return impl().cutItems; }
auto DrawingView::cutItems() && -> std::vector<CutItem> { return std::move(impl().cutItems); }
auto DrawingView::cutAngle() & -> double& { return impl().cutAngle; }
auto DrawingView::cutAngle() const& -> const double& { return impl().cutAngle; }
auto DrawingView::cutAngle() && -> double { return std::move(impl().cutAngle); }

SheetText::SheetText() = default;
SheetText::SheetText(const SheetText& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
SheetText::SheetText(SheetText&& o) noexcept = default;
SheetText& SheetText::operator=(const SheetText& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
SheetText& SheetText::operator=(SheetText&& o) noexcept = default;
SheetText::~SheetText() = default;
SheetText::Impl& SheetText::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const SheetText::Impl& SheetText::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool SheetText::operator==(const SheetText& o) const { return impl() == o.impl(); }
auto SheetText::id() & -> std::string& { return impl().id; }
auto SheetText::id() const& -> const std::string& { return impl().id; }
auto SheetText::id() && -> std::string { return std::move(impl().id); }
auto SheetText::position() & -> std::array<double, 2>& { return impl().position; }
auto SheetText::position() const& -> const std::array<double, 2>& { return impl().position; }
auto SheetText::position() && -> std::array<double, 2> { return std::move(impl().position); }
auto SheetText::text() & -> std::string& { return impl().text; }
auto SheetText::text() const& -> const std::string& { return impl().text; }
auto SheetText::text() && -> std::string { return std::move(impl().text); }
auto SheetText::height() & -> double& { return impl().height; }
auto SheetText::height() const& -> const double& { return impl().height; }
auto SheetText::height() && -> double { return std::move(impl().height); }
auto SheetText::angle() & -> double& { return impl().angle; }
auto SheetText::angle() const& -> const double& { return impl().angle; }
auto SheetText::angle() && -> double { return std::move(impl().angle); }
auto SheetText::font() & -> std::string& { return impl().font; }
auto SheetText::font() const& -> const std::string& { return impl().font; }
auto SheetText::font() && -> std::string { return std::move(impl().font); }
auto SheetText::styles() & -> std::vector<font::StyleSpan>& { return impl().styles; }
auto SheetText::styles() const& -> const std::vector<font::StyleSpan>& { return impl().styles; }
auto SheetText::styles() && -> std::vector<font::StyleSpan> { return std::move(impl().styles); }
auto SheetText::boxWidth() & -> double& { return impl().boxWidth; }
auto SheetText::boxWidth() const& -> const double& { return impl().boxWidth; }
auto SheetText::boxWidth() && -> double { return std::move(impl().boxWidth); }
auto SheetText::boxHeight() & -> double& { return impl().boxHeight; }
auto SheetText::boxHeight() const& -> const double& { return impl().boxHeight; }
auto SheetText::boxHeight() && -> double { return std::move(impl().boxHeight); }
auto SheetText::aligns() & -> std::vector<std::string>& { return impl().aligns; }
auto SheetText::aligns() const& -> const std::vector<std::string>& { return impl().aligns; }
auto SheetText::aligns() && -> std::vector<std::string> { return std::move(impl().aligns); }
auto SheetText::kerning() & -> bool& { return impl().kerning; }
auto SheetText::kerning() const& -> const bool& { return impl().kerning; }
auto SheetText::kerning() && -> bool { return std::move(impl().kerning); }
auto SheetText::styleFiles() & -> bool& { return impl().styleFiles; }
auto SheetText::styleFiles() const& -> const bool& { return impl().styleFiles; }
auto SheetText::styleFiles() && -> bool { return std::move(impl().styleFiles); }
auto SheetText::anchor() & -> std::string& { return impl().anchor; }
auto SheetText::anchor() const& -> const std::string& { return impl().anchor; }
auto SheetText::anchor() && -> std::string { return std::move(impl().anchor); }
auto SheetText::frame() & -> bool& { return impl().frame; }
auto SheetText::frame() const& -> const bool& { return impl().frame; }
auto SheetText::frame() && -> bool { return std::move(impl().frame); }
auto SheetText::view() & -> std::string& { return impl().view; }
auto SheetText::view() const& -> const std::string& { return impl().view; }
auto SheetText::view() && -> std::string { return std::move(impl().view); }
auto SheetText::target() & -> std::optional<std::array<double, 2>>& { return impl().target; }
auto SheetText::target() const& -> const std::optional<std::array<double, 2>>& { return impl().target; }
auto SheetText::target() && -> std::optional<std::array<double, 2>> { return std::move(impl().target); }
auto SheetText::ligatures() & -> bool& { return impl().ligatures; }
auto SheetText::ligatures() const& -> const bool& { return impl().ligatures; }
auto SheetText::ligatures() && -> bool { return std::move(impl().ligatures); }

SheetTable::SheetTable() = default;
SheetTable::SheetTable(const SheetTable& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
SheetTable::SheetTable(SheetTable&& o) noexcept = default;
SheetTable& SheetTable::operator=(const SheetTable& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
SheetTable& SheetTable::operator=(SheetTable&& o) noexcept = default;
SheetTable::~SheetTable() = default;
SheetTable::Impl& SheetTable::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const SheetTable::Impl& SheetTable::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool SheetTable::operator==(const SheetTable& o) const { return impl() == o.impl(); }
auto SheetTable::id() & -> std::string& { return impl().id; }
auto SheetTable::id() const& -> const std::string& { return impl().id; }
auto SheetTable::id() && -> std::string { return std::move(impl().id); }
auto SheetTable::position() & -> std::array<double, 2>& { return impl().position; }
auto SheetTable::position() const& -> const std::array<double, 2>& { return impl().position; }
auto SheetTable::position() && -> std::array<double, 2> { return std::move(impl().position); }
auto SheetTable::view() & -> std::string& { return impl().view; }
auto SheetTable::view() const& -> const std::string& { return impl().view; }
auto SheetTable::view() && -> std::string { return std::move(impl().view); }
auto SheetTable::columns() & -> std::vector<double>& { return impl().columns; }
auto SheetTable::columns() const& -> const std::vector<double>& { return impl().columns; }
auto SheetTable::columns() && -> std::vector<double> { return std::move(impl().columns); }
auto SheetTable::rows() & -> std::vector<double>& { return impl().rows; }
auto SheetTable::rows() const& -> const std::vector<double>& { return impl().rows; }
auto SheetTable::rows() && -> std::vector<double> { return std::move(impl().rows); }
auto SheetTable::height() & -> double& { return impl().height; }
auto SheetTable::height() const& -> const double& { return impl().height; }
auto SheetTable::height() && -> double { return std::move(impl().height); }
auto SheetTable::font() & -> std::string& { return impl().font; }
auto SheetTable::font() const& -> const std::string& { return impl().font; }
auto SheetTable::font() && -> std::string { return std::move(impl().font); }
auto SheetTable::thinBorder() & -> bool& { return impl().thinBorder; }
auto SheetTable::thinBorder() const& -> const bool& { return impl().thinBorder; }
auto SheetTable::thinBorder() && -> bool { return std::move(impl().thinBorder); }
auto SheetTable::mainGrid() & -> bool& { return impl().mainGrid; }
auto SheetTable::mainGrid() const& -> const bool& { return impl().mainGrid; }
auto SheetTable::mainGrid() && -> bool { return std::move(impl().mainGrid); }
auto SheetTable::cells() & -> std::vector<SheetTableCell>& { return impl().cells; }
auto SheetTable::cells() const& -> const std::vector<SheetTableCell>& { return impl().cells; }
auto SheetTable::cells() && -> std::vector<SheetTableCell> { return std::move(impl().cells); }
auto SheetTable::bends() & -> std::string& { return impl().bends; }
auto SheetTable::bends() const& -> const std::string& { return impl().bends; }
auto SheetTable::bends() && -> std::string { return std::move(impl().bends); }
auto SheetTable::cutList() & -> std::string& { return impl().cutList; }
auto SheetTable::cutList() const& -> const std::string& { return impl().cutList; }
auto SheetTable::cutList() && -> std::string { return std::move(impl().cutList); }
auto SheetTable::weldList() & -> std::string& { return impl().weldList; }
auto SheetTable::weldList() const& -> const std::string& { return impl().weldList; }
auto SheetTable::weldList() && -> std::string { return std::move(impl().weldList); }
auto SheetTable::holes() & -> std::string& { return impl().holes; }
auto SheetTable::holes() const& -> const std::string& { return impl().holes; }
auto SheetTable::holes() && -> std::string { return std::move(impl().holes); }
auto SheetTable::holeOrigin() & -> std::string& { return impl().holeOrigin; }
auto SheetTable::holeOrigin() const& -> const std::string& { return impl().holeOrigin; }
auto SheetTable::holeOrigin() && -> std::string { return std::move(impl().holeOrigin); }

Sheet::Sheet() = default;
Sheet::Sheet(const Sheet& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
Sheet::Sheet(Sheet&& o) noexcept = default;
Sheet& Sheet::operator=(const Sheet& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
Sheet& Sheet::operator=(Sheet&& o) noexcept = default;
Sheet::~Sheet() = default;
Sheet::Impl& Sheet::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const Sheet::Impl& Sheet::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool Sheet::operator==(const Sheet& o) const { return impl() == o.impl(); }
auto Sheet::id() & -> std::string& { return impl().id; }
auto Sheet::id() const& -> const std::string& { return impl().id; }
auto Sheet::id() && -> std::string { return std::move(impl().id); }
auto Sheet::name() & -> std::string& { return impl().name; }
auto Sheet::name() const& -> const std::string& { return impl().name; }
auto Sheet::name() && -> std::string { return std::move(impl().name); }
auto Sheet::format() & -> std::string& { return impl().format; }
auto Sheet::format() const& -> const std::string& { return impl().format; }
auto Sheet::format() && -> std::string { return std::move(impl().format); }
auto Sheet::orientation() & -> std::string& { return impl().orientation; }
auto Sheet::orientation() const& -> const std::string& { return impl().orientation; }
auto Sheet::orientation() && -> std::string { return std::move(impl().orientation); }
auto Sheet::scale() & -> std::string& { return impl().scale; }
auto Sheet::scale() const& -> const std::string& { return impl().scale; }
auto Sheet::scale() && -> std::string { return std::move(impl().scale); }
auto Sheet::scaleManual() & -> bool& { return impl().scaleManual; }
auto Sheet::scaleManual() const& -> const bool& { return impl().scaleManual; }
auto Sheet::scaleManual() && -> bool { return std::move(impl().scaleManual); }
auto Sheet::cutSize() & -> std::optional<std::array<double, 2>>& { return impl().cutSize; }
auto Sheet::cutSize() const& -> const std::optional<std::array<double, 2>>& { return impl().cutSize; }
auto Sheet::cutSize() && -> std::optional<std::array<double, 2>> { return std::move(impl().cutSize); }
auto Sheet::titleBlock() & -> std::map<std::string, std::string>& { return impl().titleBlock; }
auto Sheet::titleBlock() const& -> const std::map<std::string, std::string>& { return impl().titleBlock; }
auto Sheet::titleBlock() && -> std::map<std::string, std::string> { return std::move(impl().titleBlock); }
auto Sheet::views() & -> std::vector<DrawingView>& { return impl().views; }
auto Sheet::views() const& -> const std::vector<DrawingView>& { return impl().views; }
auto Sheet::views() && -> std::vector<DrawingView> { return std::move(impl().views); }
auto Sheet::dimensions() & -> std::vector<SheetDimension>& { return impl().dimensions; }
auto Sheet::dimensions() const& -> const std::vector<SheetDimension>& { return impl().dimensions; }
auto Sheet::dimensions() && -> std::vector<SheetDimension> { return std::move(impl().dimensions); }
auto Sheet::texts() & -> std::vector<SheetText>& { return impl().texts; }
auto Sheet::texts() const& -> const std::vector<SheetText>& { return impl().texts; }
auto Sheet::texts() && -> std::vector<SheetText> { return std::move(impl().texts); }
auto Sheet::marks() & -> std::vector<SheetMark>& { return impl().marks; }
auto Sheet::marks() const& -> const std::vector<SheetMark>& { return impl().marks; }
auto Sheet::marks() && -> std::vector<SheetMark> { return std::move(impl().marks); }
auto Sheet::constructions() & -> std::vector<SheetConstruction>& { return impl().constructions; }
auto Sheet::constructions() const& -> const std::vector<SheetConstruction>& { return impl().constructions; }
auto Sheet::constructions() && -> std::vector<SheetConstruction> { return std::move(impl().constructions); }
auto Sheet::tables() & -> std::vector<SheetTable>& { return impl().tables; }
auto Sheet::tables() const& -> const std::vector<SheetTable>& { return impl().tables; }
auto Sheet::tables() && -> std::vector<SheetTable> { return std::move(impl().tables); }

Mate::Mate() = default;
Mate::Mate(const Mate& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
Mate::Mate(Mate&& o) noexcept = default;
Mate& Mate::operator=(const Mate& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
Mate& Mate::operator=(Mate&& o) noexcept = default;
Mate::~Mate() = default;
Mate::Impl& Mate::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const Mate::Impl& Mate::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool Mate::operator==(const Mate& o) const { return impl() == o.impl(); }
auto Mate::id() & -> std::string& { return impl().id; }
auto Mate::id() const& -> const std::string& { return impl().id; }
auto Mate::id() && -> std::string { return std::move(impl().id); }
auto Mate::name() & -> std::string& { return impl().name; }
auto Mate::name() const& -> const std::string& { return impl().name; }
auto Mate::name() && -> std::string { return std::move(impl().name); }
auto Mate::type() & -> std::string& { return impl().type; }
auto Mate::type() const& -> const std::string& { return impl().type; }
auto Mate::type() && -> std::string { return std::move(impl().type); }
auto Mate::refs() & -> std::vector<std::string>& { return impl().refs; }
auto Mate::refs() const& -> const std::vector<std::string>& { return impl().refs; }
auto Mate::refs() && -> std::vector<std::string> { return std::move(impl().refs); }
auto Mate::refModes() & -> std::array<std::string, 2>& { return impl().refModes; }
auto Mate::refModes() const& -> const std::array<std::string, 2>& { return impl().refModes; }
auto Mate::refModes() && -> std::array<std::string, 2> { return std::move(impl().refModes); }
auto Mate::value() & -> std::optional<std::string>& { return impl().value; }
auto Mate::value() const& -> const std::optional<std::string>& { return impl().value; }
auto Mate::value() && -> std::optional<std::string> { return std::move(impl().value); }
auto Mate::flip() & -> bool& { return impl().flip; }
auto Mate::flip() const& -> const bool& { return impl().flip; }
auto Mate::flip() && -> bool { return std::move(impl().flip); }
auto Mate::relative() & -> std::optional<std::array<double, 7>>& { return impl().relative; }
auto Mate::relative() const& -> const std::optional<std::array<double, 7>>& { return impl().relative; }
auto Mate::relative() && -> std::optional<std::array<double, 7>> { return std::move(impl().relative); }
auto Mate::angles() & -> std::optional<std::array<double, 2>>& { return impl().angles; }
auto Mate::angles() const& -> const std::optional<std::array<double, 2>>& { return impl().angles; }
auto Mate::angles() && -> std::optional<std::array<double, 2>> { return std::move(impl().angles); }
auto Mate::gearKind() & -> std::string& { return impl().gearKind; }
auto Mate::gearKind() const& -> const std::string& { return impl().gearKind; }
auto Mate::gearKind() && -> std::string { return std::move(impl().gearKind); }
auto Mate::pitchCenter() & -> bool& { return impl().pitchCenter; }
auto Mate::pitchCenter() const& -> const bool& { return impl().pitchCenter; }
auto Mate::pitchCenter() && -> bool { return std::move(impl().pitchCenter); }
auto Mate::starts() & -> std::optional<int>& { return impl().starts; }
auto Mate::starts() const& -> const std::optional<int>& { return impl().starts; }
auto Mate::starts() && -> std::optional<int> { return std::move(impl().starts); }
auto Mate::side() & -> std::optional<int>& { return impl().side; }
auto Mate::side() const& -> const std::optional<int>& { return impl().side; }
auto Mate::side() && -> std::optional<int> { return std::move(impl().side); }
auto Mate::nonParallel() & -> bool& { return impl().nonParallel; }
auto Mate::nonParallel() const& -> const bool& { return impl().nonParallel; }
auto Mate::nonParallel() && -> bool { return std::move(impl().nonParallel); }
auto Mate::contact() & -> std::string& { return impl().contact; }
auto Mate::contact() const& -> const std::string& { return impl().contact; }
auto Mate::contact() && -> std::string { return std::move(impl().contact); }
auto Mate::noRotation() & -> bool& { return impl().noRotation; }
auto Mate::noRotation() const& -> const bool& { return impl().noRotation; }
auto Mate::noRotation() && -> bool { return std::move(impl().noRotation); }
auto Mate::rotationAngle() & -> std::optional<double>& { return impl().rotationAngle; }
auto Mate::rotationAngle() const& -> const std::optional<double>& { return impl().rotationAngle; }
auto Mate::rotationAngle() && -> std::optional<double> { return std::move(impl().rotationAngle); }
auto Mate::angleBranch() & -> std::string& { return impl().angleBranch; }
auto Mate::angleBranch() const& -> const std::string& { return impl().angleBranch; }
auto Mate::angleBranch() && -> std::string { return std::move(impl().angleBranch); }
auto Mate::tolerances() & -> std::optional<Json>& { return impl().tolerances; }
auto Mate::tolerances() const& -> const std::optional<Json>& { return impl().tolerances; }
auto Mate::tolerances() && -> std::optional<Json> { return std::move(impl().tolerances); }
auto Mate::suppressed() & -> bool& { return impl().suppressed; }
auto Mate::suppressed() const& -> const bool& { return impl().suppressed; }
auto Mate::suppressed() && -> bool { return std::move(impl().suppressed); }
auto Mate::kind() & -> std::string& { return impl().kind; }
auto Mate::kind() const& -> const std::string& { return impl().kind; }
auto Mate::kind() && -> std::string { return std::move(impl().kind); }
auto Mate::limits() & -> std::optional<Json>& { return impl().limits; }
auto Mate::limits() const& -> const std::optional<Json>& { return impl().limits; }
auto Mate::limits() && -> std::optional<Json> { return std::move(impl().limits); }

Exploded::Exploded() = default;
Exploded::Exploded(const Exploded& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
Exploded::Exploded(Exploded&& o) noexcept = default;
Exploded& Exploded::operator=(const Exploded& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
Exploded& Exploded::operator=(Exploded&& o) noexcept = default;
Exploded::~Exploded() = default;
Exploded::Impl& Exploded::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const Exploded::Impl& Exploded::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool Exploded::operator==(const Exploded& o) const { return impl() == o.impl(); }
auto Exploded::id() & -> std::string& { return impl().id; }
auto Exploded::id() const& -> const std::string& { return impl().id; }
auto Exploded::id() && -> std::string { return std::move(impl().id); }
auto Exploded::name() & -> std::string& { return impl().name; }
auto Exploded::name() const& -> const std::string& { return impl().name; }
auto Exploded::name() && -> std::string { return std::move(impl().name); }
auto Exploded::active() & -> bool& { return impl().active; }
auto Exploded::active() const& -> const bool& { return impl().active; }
auto Exploded::active() && -> bool { return std::move(impl().active); }
auto Exploded::placements() & -> std::optional<std::vector<ExplodedPlacement>>& { return impl().placements; }
auto Exploded::placements() const& -> const std::optional<std::vector<ExplodedPlacement>>& { return impl().placements; }
auto Exploded::placements() && -> std::optional<std::vector<ExplodedPlacement>> { return std::move(impl().placements); }
auto Exploded::suppressedMates() & -> std::vector<std::string>& { return impl().suppressedMates; }
auto Exploded::suppressedMates() const& -> const std::vector<std::string>& { return impl().suppressedMates; }
auto Exploded::suppressedMates() && -> std::vector<std::string> { return std::move(impl().suppressedMates); }
auto Exploded::knownMates() & -> std::optional<std::vector<std::string>>& { return impl().knownMates; }
auto Exploded::knownMates() const& -> const std::optional<std::vector<std::string>>& { return impl().knownMates; }
auto Exploded::knownMates() && -> std::optional<std::vector<std::string>> { return std::move(impl().knownMates); }
auto Exploded::lines() & -> bool& { return impl().lines; }
auto Exploded::lines() const& -> const bool& { return impl().lines; }
auto Exploded::lines() && -> bool { return std::move(impl().lines); }
auto Exploded::linePoints() & -> std::vector<ExplodeLinePoints>& { return impl().linePoints; }
auto Exploded::linePoints() const& -> const std::vector<ExplodeLinePoints>& { return impl().linePoints; }
auto Exploded::linePoints() && -> std::vector<ExplodeLinePoints> { return std::move(impl().linePoints); }

MotionStudy::MotionStudy() = default;
MotionStudy::MotionStudy(const MotionStudy& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
MotionStudy::MotionStudy(MotionStudy&& o) noexcept = default;
MotionStudy& MotionStudy::operator=(const MotionStudy& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
MotionStudy& MotionStudy::operator=(MotionStudy&& o) noexcept = default;
MotionStudy::~MotionStudy() = default;
MotionStudy::Impl& MotionStudy::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const MotionStudy::Impl& MotionStudy::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool MotionStudy::operator==(const MotionStudy& o) const { return impl() == o.impl(); }
auto MotionStudy::id() & -> std::string& { return impl().id; }
auto MotionStudy::id() const& -> const std::string& { return impl().id; }
auto MotionStudy::id() && -> std::string { return std::move(impl().id); }
auto MotionStudy::name() & -> std::string& { return impl().name; }
auto MotionStudy::name() const& -> const std::string& { return impl().name; }
auto MotionStudy::name() && -> std::string { return std::move(impl().name); }
auto MotionStudy::def() & -> Json& { return impl().def; }
auto MotionStudy::def() const& -> const Json& { return impl().def; }
auto MotionStudy::def() && -> Json { return std::move(impl().def); }

InstancePattern::InstancePattern() = default;
InstancePattern::InstancePattern(const InstancePattern& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
InstancePattern::InstancePattern(InstancePattern&& o) noexcept = default;
InstancePattern& InstancePattern::operator=(const InstancePattern& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
InstancePattern& InstancePattern::operator=(InstancePattern&& o) noexcept = default;
InstancePattern::~InstancePattern() = default;
InstancePattern::Impl& InstancePattern::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const InstancePattern::Impl& InstancePattern::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool InstancePattern::operator==(const InstancePattern& o) const { return impl() == o.impl(); }
auto InstancePattern::id() & -> std::string& { return impl().id; }
auto InstancePattern::id() const& -> const std::string& { return impl().id; }
auto InstancePattern::id() && -> std::string { return std::move(impl().id); }
auto InstancePattern::name() & -> std::string& { return impl().name; }
auto InstancePattern::name() const& -> const std::string& { return impl().name; }
auto InstancePattern::name() && -> std::string { return std::move(impl().name); }
auto InstancePattern::def() & -> Json& { return impl().def; }
auto InstancePattern::def() const& -> const Json& { return impl().def; }
auto InstancePattern::def() && -> Json { return std::move(impl().def); }

PartContext::PartContext() = default;
PartContext::PartContext(const PartContext& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
PartContext::PartContext(PartContext&& o) noexcept = default;
PartContext& PartContext::operator=(const PartContext& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
PartContext& PartContext::operator=(PartContext&& o) noexcept = default;
PartContext::~PartContext() = default;
PartContext::Impl& PartContext::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const PartContext::Impl& PartContext::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
bool PartContext::operator==(const PartContext& o) const { return impl() == o.impl(); }
auto PartContext::assembly() & -> std::string& { return impl().assembly; }
auto PartContext::assembly() const& -> const std::string& { return impl().assembly; }
auto PartContext::assembly() && -> std::string { return std::move(impl().assembly); }
auto PartContext::instance() & -> std::string& { return impl().instance; }
auto PartContext::instance() const& -> const std::string& { return impl().instance; }
auto PartContext::instance() && -> std::string { return std::move(impl().instance); }
auto PartContext::frozen() & -> std::optional<std::vector<FrozenInstance>>& { return impl().frozen; }
auto PartContext::frozen() const& -> const std::optional<std::vector<FrozenInstance>>& { return impl().frozen; }
auto PartContext::frozen() && -> std::optional<std::vector<FrozenInstance>> { return std::move(impl().frozen); }
auto PartContext::detached() & -> bool& { return impl().detached; }
auto PartContext::detached() const& -> const bool& { return impl().detached; }
auto PartContext::detached() && -> bool { return std::move(impl().detached); }

Element::Element() = default;
Element::Element(const Element& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
Element::Element(Element&& o) noexcept = default;
Element& Element::operator=(const Element& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
Element& Element::operator=(Element&& o) noexcept = default;
Element::~Element() = default;
Element::Impl& Element::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const Element::Impl& Element::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto Element::id() & -> std::string& { return impl().id; }
auto Element::id() const& -> const std::string& { return impl().id; }
auto Element::id() && -> std::string { return std::move(impl().id); }
auto Element::kind() & -> std::string& { return impl().kind; }
auto Element::kind() const& -> const std::string& { return impl().kind; }
auto Element::kind() && -> std::string { return std::move(impl().kind); }
auto Element::name() & -> std::string& { return impl().name; }
auto Element::name() const& -> const std::string& { return impl().name; }
auto Element::name() && -> std::string { return std::move(impl().name); }
auto Element::group() & -> std::string& { return impl().group; }
auto Element::group() const& -> const std::string& { return impl().group; }
auto Element::group() && -> std::string { return std::move(impl().group); }
auto Element::designation() & -> std::optional<std::string>& { return impl().designation; }
auto Element::designation() const& -> const std::optional<std::string>& { return impl().designation; }
auto Element::designation() && -> std::optional<std::string> { return std::move(impl().designation); }
auto Element::material() & -> std::optional<Json>& { return impl().material; }
auto Element::material() const& -> const std::optional<Json>& { return impl().material; }
auto Element::material() && -> std::optional<Json> { return std::move(impl().material); }
auto Element::elastic() & -> std::optional<Json>& { return impl().elastic; }
auto Element::elastic() const& -> const std::optional<Json>& { return impl().elastic; }
auto Element::elastic() && -> std::optional<Json> { return std::move(impl().elastic); }
auto Element::sheetStock() & -> std::optional<Json>& { return impl().sheetStock; }
auto Element::sheetStock() const& -> const std::optional<Json>& { return impl().sheetStock; }
auto Element::sheetStock() && -> std::optional<Json> { return std::move(impl().sheetStock); }
auto Element::color() & -> std::optional<std::string>& { return impl().color; }
auto Element::color() const& -> const std::optional<std::string>& { return impl().color; }
auto Element::color() && -> std::optional<std::string> { return std::move(impl().color); }
auto Element::faceColors() & -> std::vector<std::pair<std::string, std::string>>& { return impl().faceColors; }
auto Element::faceColors() const& -> const std::vector<std::pair<std::string, std::string>>& { return impl().faceColors; }
auto Element::faceColors() && -> std::vector<std::pair<std::string, std::string>> { return std::move(impl().faceColors); }
auto Element::appearance() & -> std::optional<Json>& { return impl().appearance; }
auto Element::appearance() const& -> const std::optional<Json>& { return impl().appearance; }
auto Element::appearance() && -> std::optional<Json> { return std::move(impl().appearance); }
auto Element::bodyAppearances() & -> std::vector<std::pair<std::string, Json>>& { return impl().bodyAppearances; }
auto Element::bodyAppearances() const& -> const std::vector<std::pair<std::string, Json>>& { return impl().bodyAppearances; }
auto Element::bodyAppearances() && -> std::vector<std::pair<std::string, Json>> { return std::move(impl().bodyAppearances); }
auto Element::faceAppearances() & -> std::vector<std::pair<std::string, Json>>& { return impl().faceAppearances; }
auto Element::faceAppearances() const& -> const std::vector<std::pair<std::string, Json>>& { return impl().faceAppearances; }
auto Element::faceAppearances() && -> std::vector<std::pair<std::string, Json>> { return std::move(impl().faceAppearances); }
auto Element::instanceAppearances() & -> std::vector<std::pair<std::vector<std::string>, Json>>& { return impl().instanceAppearances; }
auto Element::instanceAppearances() const& -> const std::vector<std::pair<std::vector<std::string>, Json>>& { return impl().instanceAppearances; }
auto Element::instanceAppearances() && -> std::vector<std::pair<std::vector<std::string>, Json>> { return std::move(impl().instanceAppearances); }
auto Element::rollback() & -> Rollback& { return impl().rollback; }
auto Element::rollback() const& -> const Rollback& { return impl().rollback; }
auto Element::rollback() && -> Rollback { return std::move(impl().rollback); }
auto Element::features() & -> std::vector<FeaturePtr>& { return impl().features; }
auto Element::features() const& -> const std::vector<FeaturePtr>& { return impl().features; }
auto Element::features() && -> std::vector<FeaturePtr> { return std::move(impl().features); }
auto Element::sections() & -> std::vector<Section>& { return impl().sections; }
auto Element::sections() const& -> const std::vector<Section>& { return impl().sections; }
auto Element::sections() && -> std::vector<Section> { return std::move(impl().sections); }
auto Element::transparent() & -> bool& { return impl().transparent; }
auto Element::transparent() const& -> const bool& { return impl().transparent; }
auto Element::transparent() && -> bool { return std::move(impl().transparent); }
auto Element::noSection() & -> bool& { return impl().noSection; }
auto Element::noSection() const& -> const bool& { return impl().noSection; }
auto Element::noSection() && -> bool { return std::move(impl().noSection); }
auto Element::sheetMetal() & -> std::optional<bool>& { return impl().sheetMetal; }
auto Element::sheetMetal() const& -> const std::optional<bool>& { return impl().sheetMetal; }
auto Element::sheetMetal() && -> std::optional<bool> { return std::move(impl().sheetMetal); }
auto Element::instances() & -> std::vector<Instance>& { return impl().instances; }
auto Element::instances() const& -> const std::vector<Instance>& { return impl().instances; }
auto Element::instances() && -> std::vector<Instance> { return std::move(impl().instances); }
auto Element::mates() & -> std::vector<Mate>& { return impl().mates; }
auto Element::mates() const& -> const std::vector<Mate>& { return impl().mates; }
auto Element::mates() && -> std::vector<Mate> { return std::move(impl().mates); }
auto Element::welds() & -> std::vector<Json>& { return impl().welds; }
auto Element::welds() const& -> const std::vector<Json>& { return impl().welds; }
auto Element::welds() && -> std::vector<Json> { return std::move(impl().welds); }
auto Element::patterns() & -> std::vector<InstancePattern>& { return impl().patterns; }
auto Element::patterns() const& -> const std::vector<InstancePattern>& { return impl().patterns; }
auto Element::patterns() && -> std::vector<InstancePattern> { return std::move(impl().patterns); }
auto Element::motions() & -> std::vector<MotionStudy>& { return impl().motions; }
auto Element::motions() const& -> const std::vector<MotionStudy>& { return impl().motions; }
auto Element::motions() && -> std::vector<MotionStudy> { return std::move(impl().motions); }
auto Element::explodedViews() & -> std::vector<Exploded>& { return impl().explodedViews; }
auto Element::explodedViews() const& -> const std::vector<Exploded>& { return impl().explodedViews; }
auto Element::explodedViews() && -> std::vector<Exploded> { return std::move(impl().explodedViews); }
auto Element::context() & -> std::optional<PartContext>& { return impl().context; }
auto Element::context() const& -> const std::optional<PartContext>& { return impl().context; }
auto Element::context() && -> std::optional<PartContext> { return std::move(impl().context); }
auto Element::generated() & -> std::optional<Json>& { return impl().generated; }
auto Element::generated() const& -> const std::optional<Json>& { return impl().generated; }
auto Element::generated() && -> std::optional<Json> { return std::move(impl().generated); }
auto Element::generatedBy() & -> std::optional<Json>& { return impl().generatedBy; }
auto Element::generatedBy() const& -> const std::optional<Json>& { return impl().generatedBy; }
auto Element::generatedBy() && -> std::optional<Json> { return std::move(impl().generatedBy); }
auto Element::mirrorOf() & -> std::optional<Json>& { return impl().mirrorOf; }
auto Element::mirrorOf() const& -> const std::optional<Json>& { return impl().mirrorOf; }
auto Element::mirrorOf() && -> std::optional<Json> { return std::move(impl().mirrorOf); }
auto Element::origin() & -> std::optional<Json>& { return impl().origin; }
auto Element::origin() const& -> const std::optional<Json>& { return impl().origin; }
auto Element::origin() && -> std::optional<Json> { return std::move(impl().origin); }
auto Element::replacements() & -> std::vector<Element::Replacement>& { return impl().replacements; }
auto Element::replacements() const& -> const std::vector<Element::Replacement>& { return impl().replacements; }
auto Element::replacements() && -> std::vector<Element::Replacement> { return std::move(impl().replacements); }
auto Element::sheets() & -> std::vector<Sheet>& { return impl().sheets; }
auto Element::sheets() const& -> const std::vector<Sheet>& { return impl().sheets; }
auto Element::sheets() && -> std::vector<Sheet> { return std::move(impl().sheets); }
auto Element::standard() & -> std::optional<std::string>& { return impl().standard; }
auto Element::standard() const& -> const std::optional<std::string>& { return impl().standard; }
auto Element::standard() && -> std::optional<std::string> { return std::move(impl().standard); }
auto Element::projection() & -> std::optional<std::string>& { return impl().projection; }
auto Element::projection() const& -> const std::optional<std::string>& { return impl().projection; }
auto Element::projection() && -> std::optional<std::string> { return std::move(impl().projection); }
auto Element::nameManual() & -> bool& { return impl().nameManual; }
auto Element::nameManual() const& -> const bool& { return impl().nameManual; }
auto Element::nameManual() && -> bool { return std::move(impl().nameManual); }
auto Element::sameWelds() & -> bool& { return impl().sameWelds; }
auto Element::sameWelds() const& -> const bool& { return impl().sameWelds; }
auto Element::sameWelds() && -> bool { return std::move(impl().sameWelds); }
auto Element::weldStandardInNotes() & -> bool& { return impl().weldStandardInNotes; }
auto Element::weldStandardInNotes() const& -> const bool& { return impl().weldStandardInNotes; }
auto Element::weldStandardInNotes() && -> bool { return std::move(impl().weldStandardInNotes); }
auto Element::weldMassInNotes() & -> bool& { return impl().weldMassInNotes; }
auto Element::weldMassInNotes() const& -> const bool& { return impl().weldMassInNotes; }
auto Element::weldMassInNotes() && -> bool { return std::move(impl().weldMassInNotes); }
auto Element::hatchNarrow() & -> bool& { return impl().hatchNarrow; }
auto Element::hatchNarrow() const& -> const bool& { return impl().hatchNarrow; }
auto Element::hatchNarrow() && -> bool { return std::move(impl().hatchNarrow); }
auto Element::hatchEdges() & -> bool& { return impl().hatchEdges; }
auto Element::hatchEdges() const& -> const bool& { return impl().hatchEdges; }
auto Element::hatchEdges() && -> bool { return std::move(impl().hatchEdges); }
auto Element::weldedSeparate() & -> bool& { return impl().weldedSeparate; }
auto Element::weldedSeparate() const& -> const bool& { return impl().weldedSeparate; }
auto Element::weldedSeparate() && -> bool { return std::move(impl().weldedSeparate); }
auto Element::cutSubassemblies() & -> bool& { return impl().cutSubassemblies; }
auto Element::cutSubassemblies() const& -> const bool& { return impl().cutSubassemblies; }
auto Element::cutSubassemblies() && -> bool { return std::move(impl().cutSubassemblies); }
auto Element::threadToStop() & -> bool& { return impl().threadToStop; }
auto Element::threadToStop() const& -> const bool& { return impl().threadToStop; }
auto Element::threadToStop() && -> bool { return std::move(impl().threadToStop); }
auto Element::weldsInNotes() & -> bool& { return impl().weldsInNotes; }
auto Element::weldsInNotes() const& -> const bool& { return impl().weldsInNotes; }
auto Element::weldsInNotes() && -> bool { return std::move(impl().weldsInNotes); }
auto Element::weldsUnnumbered() & -> bool& { return impl().weldsUnnumbered; }
auto Element::weldsUnnumbered() const& -> const bool& { return impl().weldsUnnumbered; }
auto Element::weldsUnnumbered() && -> bool { return std::move(impl().weldsUnnumbered); }
auto Element::bearingsFull() & -> bool& { return impl().bearingsFull; }
auto Element::bearingsFull() const& -> const bool& { return impl().bearingsFull; }
auto Element::bearingsFull() && -> bool { return std::move(impl().bearingsFull); }
auto Element::zones() & -> bool& { return impl().zones; }
auto Element::zones() const& -> const bool& { return impl().zones; }
auto Element::zones() && -> bool { return std::move(impl().zones); }
auto Element::binding() & -> bool& { return impl().binding; }
auto Element::binding() const& -> const bool& { return impl().binding; }
auto Element::binding() && -> bool { return std::move(impl().binding); }
auto Element::dismissedMarks() & -> std::vector<DismissedMark>& { return impl().dismissedMarks; }
auto Element::dismissedMarks() const& -> const std::vector<DismissedMark>& { return impl().dismissedMarks; }
auto Element::dismissedMarks() && -> std::vector<DismissedMark> { return std::move(impl().dismissedMarks); }
auto Element::annotations() & -> std::vector<Json>& { return impl().annotations; }
auto Element::annotations() const& -> const std::vector<Json>& { return impl().annotations; }
auto Element::annotations() && -> std::vector<Json> { return std::move(impl().annotations); }
auto Element::studies() & -> std::vector<Json>& { return impl().studies; }
auto Element::studies() const& -> const std::vector<Json>& { return impl().studies; }
auto Element::studies() && -> std::vector<Json> { return std::move(impl().studies); }
auto Element::restRoughness() & -> std::optional<Json>& { return impl().restRoughness; }
auto Element::restRoughness() const& -> const std::optional<Json>& { return impl().restRoughness; }
auto Element::restRoughness() && -> std::optional<Json> { return std::move(impl().restRoughness); }
auto Element::generalTolerances() & -> std::optional<Json>& { return impl().generalTolerances; }
auto Element::generalTolerances() const& -> const std::optional<Json>& { return impl().generalTolerances; }
auto Element::generalTolerances() && -> std::optional<Json> { return std::move(impl().generalTolerances); }
auto Element::specAssembly() & -> std::string& { return impl().specAssembly; }
auto Element::specAssembly() const& -> const std::string& { return impl().specAssembly; }
auto Element::specAssembly() && -> std::string { return std::move(impl().specAssembly); }
auto Element::specTitleBlock() & -> std::map<std::string, std::string>& { return impl().specTitleBlock; }
auto Element::specTitleBlock() const& -> const std::map<std::string, std::string>& { return impl().specTitleBlock; }
auto Element::specTitleBlock() && -> std::map<std::string, std::string> { return std::move(impl().specTitleBlock); }
auto Element::changes() & -> std::vector<DocumentChange>& { return impl().changes; }
auto Element::changes() const& -> const std::vector<DocumentChange>& { return impl().changes; }
auto Element::changes() && -> std::vector<DocumentChange> { return std::move(impl().changes); }
auto Element::specRows() & -> std::vector<Json>& { return impl().specRows; }
auto Element::specRows() const& -> const std::vector<Json>& { return impl().specRows; }
auto Element::specRows() && -> std::vector<Json> { return std::move(impl().specRows); }
auto Element::specExtraRows() & -> std::vector<Json>& { return impl().specExtraRows; }
auto Element::specExtraRows() const& -> const std::vector<Json>& { return impl().specExtraRows; }
auto Element::specExtraRows() && -> std::vector<Json> { return std::move(impl().specExtraRows); }
auto Element::specLanguage() & -> std::string& { return impl().specLanguage; }
auto Element::specLanguage() const& -> const std::string& { return impl().specLanguage; }
auto Element::specLanguage() && -> std::string { return std::move(impl().specLanguage); }
auto Element::specChangeLog() & -> bool& { return impl().specChangeLog; }
auto Element::specChangeLog() const& -> const bool& { return impl().specChangeLog; }
auto Element::specChangeLog() && -> bool { return std::move(impl().specChangeLog); }
auto Element::visibility() & -> std::map<std::string, bool>& { return impl().visibility; }
auto Element::visibility() const& -> const std::map<std::string, bool>& { return impl().visibility; }
auto Element::visibility() && -> std::map<std::string, bool> { return std::move(impl().visibility); }
auto Element::folders() & -> std::vector<TreeFolder>& { return impl().folders; }
auto Element::folders() const& -> const std::vector<TreeFolder>& { return impl().folders; }
auto Element::folders() && -> std::vector<TreeFolder> { return std::move(impl().folders); }
auto Element::machining() & -> std::optional<Json>& { return impl().machining; }
auto Element::machining() const& -> const std::optional<Json>& { return impl().machining; }
auto Element::machining() && -> std::optional<Json> { return std::move(impl().machining); }

Document::Document() = default;
Document::Document(const Document& o) : p_(o.p_ ? std::make_unique<Impl>(*o.p_) : nullptr) {}
Document::Document(Document&& o) noexcept = default;
Document& Document::operator=(const Document& o) {
    if (this == &o) return *this;
    if (!o.p_) p_.reset();
    else if (p_) *p_ = *o.p_;
    else p_ = std::make_unique<Impl>(*o.p_);
    return *this;
}
Document& Document::operator=(Document&& o) noexcept = default;
Document::~Document() = default;
Document::Impl& Document::impl() {
    if (!p_) p_ = std::make_unique<Impl>();
    return *p_;
}
const Document::Impl& Document::impl() const {
    static const Impl empty;
    return p_ ? *p_ : empty;
}
auto Document::schemaRevision() & -> int& { return impl().schemaRevision; }
auto Document::schemaRevision() const& -> const int& { return impl().schemaRevision; }
auto Document::schemaRevision() && -> int { return std::move(impl().schemaRevision); }
auto Document::savedBy() & -> std::optional<SavedBy>& { return impl().savedBy; }
auto Document::savedBy() const& -> const std::optional<SavedBy>& { return impl().savedBy; }
auto Document::savedBy() && -> std::optional<SavedBy> { return std::move(impl().savedBy); }
auto Document::lengthUnit() & -> std::string& { return impl().lengthUnit; }
auto Document::lengthUnit() const& -> const std::string& { return impl().lengthUnit; }
auto Document::lengthUnit() && -> std::string { return std::move(impl().lengthUnit); }
auto Document::angleUnit() & -> std::string& { return impl().angleUnit; }
auto Document::angleUnit() const& -> const std::string& { return impl().angleUnit; }
auto Document::angleUnit() && -> std::string { return std::move(impl().angleUnit); }
auto Document::sketchGridStep() & -> std::optional<double>& { return impl().sketchGridStep; }
auto Document::sketchGridStep() const& -> const std::optional<double>& { return impl().sketchGridStep; }
auto Document::sketchGridStep() && -> std::optional<double> { return std::move(impl().sketchGridStep); }
auto Document::counters() & -> Counters& { return impl().counters; }
auto Document::counters() const& -> const Counters& { return impl().counters; }
auto Document::counters() && -> Counters { return std::move(impl().counters); }
auto Document::variables() & -> std::vector<Variable>& { return impl().variables; }
auto Document::variables() const& -> const std::vector<Variable>& { return impl().variables; }
auto Document::variables() && -> std::vector<Variable> { return std::move(impl().variables); }
auto Document::variantTables() & -> std::vector<VariantTable>& { return impl().variantTables; }
auto Document::variantTables() const& -> const std::vector<VariantTable>& { return impl().variantTables; }
auto Document::variantTables() && -> std::vector<VariantTable> { return std::move(impl().variantTables); }
auto Document::elementGroups() & -> std::vector<ElementGroup>& { return impl().elementGroups; }
auto Document::elementGroups() const& -> const std::vector<ElementGroup>& { return impl().elementGroups; }
auto Document::elementGroups() && -> std::vector<ElementGroup> { return std::move(impl().elementGroups); }
auto Document::elements() & -> std::vector<Element>& { return impl().elements; }
auto Document::elements() const& -> const std::vector<Element>& { return impl().elements; }
auto Document::elements() && -> std::vector<Element> { return std::move(impl().elements); }
auto Document::libraryParts() & -> std::vector<LibraryPart>& { return impl().libraryParts; }
auto Document::libraryParts() const& -> const std::vector<LibraryPart>& { return impl().libraryParts; }
auto Document::libraryParts() && -> std::vector<LibraryPart> { return std::move(impl().libraryParts); }
auto Document::solutions() & -> std::vector<SolutionCopy>& { return impl().solutions; }
auto Document::solutions() const& -> const std::vector<SolutionCopy>& { return impl().solutions; }
auto Document::solutions() && -> std::vector<SolutionCopy> { return std::move(impl().solutions); }
auto Document::images() & -> std::vector<DocImage>& { return impl().images; }
auto Document::images() const& -> const std::vector<DocImage>& { return impl().images; }
auto Document::images() && -> std::vector<DocImage> { return std::move(impl().images); }
auto Document::geometryCache() & -> std::optional<std::string>& { return impl().geometryCache; }
auto Document::geometryCache() const& -> const std::optional<std::string>& { return impl().geometryCache; }
auto Document::geometryCache() && -> std::optional<std::string> { return std::move(impl().geometryCache); }
auto Document::unknownFields() & -> std::vector<UnknownField>& { return impl().unknownFields; }
auto Document::unknownFields() const& -> const std::vector<UnknownField>& { return impl().unknownFields; }
auto Document::unknownFields() && -> std::vector<UnknownField> { return std::move(impl().unknownFields); }
auto Document::activeElement() & -> std::string& { return impl().activeElement; }
auto Document::activeElement() const& -> const std::string& { return impl().activeElement; }
auto Document::activeElement() && -> std::string { return std::move(impl().activeElement); }

}
