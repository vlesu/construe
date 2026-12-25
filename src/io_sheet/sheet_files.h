// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"
#include "drawing_views/graphics.h"
#include "io_sheet/io_sheet_export.h"

#include <cstddef>
#include <string>
#include <vector>

namespace construe::exchange {

enum class SheetFileFormat { Pdf, Svg, Dxf };

struct SheetFileOptions {
    bool pdfCompress = false;
    bool dxfBinary = false;
    bool textLayer = false;
    bool dxfPaperSpace = false;
};

CONSTRUE_IO_SHEET_API Result<std::string> sheetPdf(const drawing::SheetGraphics& g);
CONSTRUE_IO_SHEET_API Result<std::string> sheetSvg(const drawing::SheetGraphics& g);
CONSTRUE_IO_SHEET_API Result<std::string> sheetSvg(const drawing::SheetGraphics& g, bool textLayer);
CONSTRUE_IO_SHEET_API Result<std::string> sheetDxf(const drawing::SheetGraphics& g);
CONSTRUE_IO_SHEET_API Result<std::string> sheetDxf(const drawing::SheetGraphics& g, bool paperSpace);
CONSTRUE_IO_SHEET_API Result<std::string> sheetsPdf(const std::vector<drawing::SheetGraphics>& pages, bool compress = false,
                                              bool textLayer = false);

CONSTRUE_IO_SHEET_API Status writeSheetFile(const std::string& path, const drawing::SheetGraphics& g, SheetFileFormat format,
                                      const SheetFileOptions& options = {});
CONSTRUE_IO_SHEET_API Status writeSheetsPdf(const std::string& path, const std::vector<drawing::SheetGraphics>& pages,
                                      const SheetFileOptions& options = {});
CONSTRUE_IO_SHEET_API Status writeSheetsDxf(const std::string& path, const std::vector<drawing::SheetGraphics>& sheets,
                                      const SheetFileOptions& options = {});
CONSTRUE_IO_SHEET_API Status writeSheetsSvg(const std::string& path, const std::vector<drawing::SheetGraphics>& sheets,
                                      const SheetFileOptions& options = {});
CONSTRUE_IO_SHEET_API std::string sheetFilePath(const std::string& path, size_t i);

}
