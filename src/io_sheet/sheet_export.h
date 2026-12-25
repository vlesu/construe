// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "io_sheet/sheet_files.h"

#include <string>

namespace construe::exchange {

Result<std::string> sheetDxfFile(const drawing::SheetGraphics& g, bool binary, bool paperSpace = false);

std::string sheetNumber(double x);

}

namespace construe::io {
using construe::exchange::SheetFileFormat;
using construe::exchange::SheetFileOptions;
using construe::exchange::sheetPdf;
using construe::exchange::sheetSvg;
using construe::exchange::sheetDxf;
using construe::exchange::sheetDxfFile;
using construe::exchange::writeSheetFile;
using construe::exchange::sheetsPdf;
using construe::exchange::writeSheetsPdf;
using construe::exchange::sheetFilePath;
using construe::exchange::writeSheetsDxf;
using construe::exchange::writeSheetsSvg;
using construe::exchange::sheetNumber;
}
