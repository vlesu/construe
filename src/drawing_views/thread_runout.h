// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/build.h"
#include "drawing_views/view_parts.h"
#include "regen/part_model.h"

#include <string>
#include <vector>

namespace construe::doc {
struct Document;
struct DrawingView;
struct Element;
}

namespace construe::drawing::detail {

double threadRunoutOf(const doc::Document& d, const std::string& element, const std::string& feature, double length);
std::vector<double> viewThreadRunouts(const doc::Document& d, const doc::DrawingView& base, const regen::PartState& st,
                                      const ModelProvider& models, const std::vector<regen::ThreadEntry>& threads);
std::vector<double> drawnRunouts(const doc::Element& drawing, const std::vector<double>& runouts);
std::vector<regen::ThreadEntry> fullProfileThreads(const std::vector<regen::ThreadEntry>& threads, const std::vector<double>& runouts,
                                                   const Frame& f);
void appendThreadRunouts(const std::vector<regen::ThreadEntry>& threads, const std::vector<double>& runouts, const Frame& f,
                         const ToSheet& toSheet, double scale, const std::optional<Cut>& cut, bool hiddenLines, const std::string& role,
                         std::vector<Primitive>& out);

}
