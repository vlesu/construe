// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_assembly/assembly_state.h"

namespace construe::api_assembly {

class AssemblyStateArea {
public:
    explicit AssemblyStateArea(Session& s) : v_(s) {}

    Status updateMate(const std::string& id, const Json& def) { return v_.updateMate(id, def); }
    Status updateWeld(const std::string& id, const Json& def) { return v_.updateWeld(id, def); }
    static regen::Motion3 motionOf(const Placement& p) { return AssemblyState::motionOf(p); }
    regen::AssemblyPtr assembly() const { return v_.assembly(); }
    regen::StatePtr assemblyVirtual() const { return v_.assemblyVirtual(); }
    const doc::LibraryPart* instanceLibraryPart(const std::string& id) const { return v_.instanceLibraryPart(id); }
    Result<InstanceInfo> instanceInfo(const std::string& path) const { return v_.instanceInfo(path); }

private:
    AssemblyState v_;
};

}
