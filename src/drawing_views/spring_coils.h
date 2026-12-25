// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/view_parts.h"
#include "regen/part_model.h"

#include <optional>
#include <string>
#include <vector>

namespace construe::drawing::detail {

inline constexpr int SPRING_PHASE_SAMPLES = 48;
inline constexpr int SPRING_PHASE_REFINE = 24;
inline constexpr double SPRING_PHASE_TOL = 0.02;
inline constexpr double SPRING_END_TOL = 0.01;
inline constexpr int SPRING_SECTION_SEGMENTS = 32;

struct SpringPhase {
    bool ok = false;
    double side = 0, front = 0;
    int item = -1;
};
std::vector<SpringPhase> springPhases(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                      const std::vector<regen::SpringEntry>& springs, const Frame& f);
std::vector<regen::SpringEntry> springsAsBodies(const std::vector<regen::SpringEntry>& springs, const std::vector<SpringPhase>& phases);
std::vector<kernel::PlacedShape> springCoilsRemoved(const kernel::Kernel& k, const std::vector<kernel::PlacedShape>& bodies,
                                                    const std::vector<regen::SpringEntry>& springs, const std::vector<SpringPhase>& phases);
void appendSpringCoils(const std::vector<regen::SpringEntry>& springs, const std::vector<SpringPhase>& phases, const Frame& f,
                       const ToSheet& toSheet, double scale, const std::optional<Cut>& cut, bool hiddenLines, const std::string& prefix,
                       std::vector<Primitive>& out);
void addSpringSections(const std::vector<regen::SpringEntry>& springs, const std::vector<SpringPhase>& phases, const Frame& f,
                       const std::optional<Cut>& cut, std::vector<kernel::SectionRegion>& regions);

}
