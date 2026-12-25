// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include "app_widgets/pick_target.h"
#include "api/geometry_types.h"

#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

CONSTRUE_APP_WIDGETS_API std::string pickRef(const PickTarget& t);
CONSTRUE_APP_WIDGETS_API std::optional<PickTarget> pickTargetOf(const std::string& ref);
struct CsysPart {
    std::string csys;
    std::string part;
};
CONSTRUE_APP_WIDGETS_API std::optional<CsysPart> csysPartOf(const std::string& name);
CONSTRUE_APP_WIDGETS_API std::string csysPartName(const std::string& csys, const std::string& part);
CONSTRUE_APP_WIDGETS_API std::optional<std::string> paramCurveOf(const std::string& name);
CONSTRUE_APP_WIDGETS_API std::string paramCurvePickName(const std::string& id);
CONSTRUE_APP_WIDGETS_API std::optional<std::string> paramSurfaceOf(const std::string& name);
CONSTRUE_APP_WIDGETS_API std::string paramSurfacePickName(const std::string& id);
CONSTRUE_APP_WIDGETS_API std::optional<std::string> refPointOf(const std::string& name);
CONSTRUE_APP_WIDGETS_API std::string refPointPickName(const std::string& id);
CONSTRUE_APP_WIDGETS_API Json planeRefOf(const std::string& name);
CONSTRUE_APP_WIDGETS_API Json lineRefOf(const std::string& name);
CONSTRUE_APP_WIDGETS_API Json pointRefOf(const PickTarget& t);
CONSTRUE_APP_WIDGETS_API std::optional<std::string> csysPickName(const Json& ref);
CONSTRUE_APP_WIDGETS_API QString candidateLabel(const api::Session& s, const api::SelectionCandidate& c, const api::StateRef& state);

enum class SelectionFieldOutcome { Rejected, Removed, Prefix, Accepted, Pending };

}

namespace construe::app_widgets {

class CONSTRUE_APP_WIDGETS_API SelectionField {
public:
    using Outcome = app::SelectionFieldOutcome;
    virtual ~SelectionField();
    virtual const std::string& input() const = 0;
    virtual void setInput(std::string input) = 0;
    virtual void setAlwaysConfirm(bool on) = 0;
    virtual Outcome click(const std::string& ref, const api::StateRef& state, const api::SelectionFilter& filter = {}) = 0;
    virtual std::optional<api::SelectionCandidate> probe(const std::string& ref, const api::StateRef& state) const = 0;
    virtual bool pending() const = 0;
    virtual const api::SelectionCandidate* current() const = 0;
    virtual int variantCount() const = 0;
    virtual int variantIndex() const = 0;
    virtual void confirm() = 0;
    virtual void nextVariant(int step) = 0;
    virtual void reset() = 0;
    virtual void clear() = 0;
    virtual bool hasSet() const = 0;
    virtual bool extensible() const = 0;
    virtual bool hasValue() const = 0;
    virtual const Json& value() const = 0;
    virtual const std::vector<Json>& aux() const = 0;
    virtual const QString& label() const = 0;
    virtual const std::optional<api::SelectionPreview>& valuePreview() const = 0;
    virtual void setValue(const Json& value, const QString& label) = 0;
    virtual const std::vector<std::string>& picks() const = 0;
    virtual QString hint() const = 0;
};
CONSTRUE_APP_WIDGETS_API std::unique_ptr<SelectionField> createSelectionField(api::Session& s, std::string input);

}
