// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once
#include "drawing_views/standard.h"
#include "drawing_views/standards.h"
#include "drawing_annotate/sheet.h"
#include "doc/model.h"

#include <map>
#include <optional>
#include <utility>
#include <string>
#include <vector>

namespace construe::drawing {

const std::vector<std::string>& titleBlockKeys();
inline constexpr double NAME_TWO_LINE_H = 5;
inline constexpr double NAME_TWO_LINE_OFFSET = 3.5;
std::optional<std::pair<std::string, std::string>> twoLineName(const std::string& name, double h, double fit);
std::string formatMass(double kg);

struct CalendarDate {
    int year = 1970, month = 1, day = 1;
};
CalendarDate today();
std::string expandDateTemplates(const std::string& value, const CalendarDate& date);
bool hasDateTemplate(const std::string& value);

std::map<std::string, std::string> titleBlockValues(const doc::Document& d, const doc::Element& drawing, const doc::Sheet& sheet,
                                                    const ModelProvider& models);
struct CellText {
    std::string text;
    std::vector<font::StyleSpan> styles;
};
CellText expandCellTemplates(const std::string& text, const std::vector<font::StyleSpan>& styles,
                             const std::map<std::string, std::string>* fields, const CalendarDate& date);

enum class TitleForm { Form1, Form2, Form2a };
void appendTitleFrame(double W, double H, TitleForm form, const std::map<std::string, std::string>& values, bool graph26,
                      SheetGraphics& g, const std::vector<doc::DocumentChange>& changes = {});
void appendZones(const doc::Element& drawing, const doc::Sheet& sheet, SheetGraphics& g);
std::optional<std::string> sheetZoneAt(const doc::Element& drawing, const doc::Sheet& sheet, const Point2& pt);
std::string formatLabel(const std::string& format);

void appendProjectionSymbol(const Point2& c, ProjectionMethod m, SheetGraphics& g);
const std::vector<std::string>& isoTitleBlockKeys();
void appendIsoTitleFrame(double W, double H, ProjectionMethod method, const std::map<std::string, std::string>& values,
                         SheetGraphics& g, bool first = true, bool symbol = true, const std::vector<doc::DocumentChange>& changes = {});
struct RevisionColumn {
    const char* caption;
    double width;
    std::string doc::DocumentChange::*field;
    bool left = false;
};
void appendRevisionTable(SheetGraphics& g, double x, double y, bool down, const char* title, const std::vector<RevisionColumn>& cols,
                         const std::vector<doc::DocumentChange>& changes);
void appendIsoZones(double W, double H, bool a4, SheetGraphics& g);
std::optional<std::string> isoZoneAt(double W, double H, const Point2& pt);
const std::vector<std::string>& ansiTitleBlockKeys();
void appendAnsiTitleFrame(double W, double H, const FrameMargins& m, ProjectionMethod method,
                          const std::map<std::string, std::string>& values, SheetGraphics& g, bool first = true,
                          const std::vector<doc::DocumentChange>& changes = {});
void appendAnsiZones(double W, double H, const FrameMargins& m, const std::string& format, SheetGraphics& g);
std::optional<std::string> ansiZoneAt(double W, double H, const FrameMargins& m, const std::string& format, const Point2& pt);
const std::vector<std::string>& gbTitleBlockKeys();
void appendGbTitleFrame(double W, double H, const FrameMargins& m, ProjectionMethod method,
                        const std::map<std::string, std::string>& values, SheetGraphics& g,
                        const std::vector<doc::DocumentChange>& changes = {});

}
