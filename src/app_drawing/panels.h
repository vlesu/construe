// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_exchange_mesh/mesh.h"
#include "api_exchange_brep/brep.h"
#include "api_sheet/sheet_metal.h"
#include "app_drawing/app_drawing_export.h"
#include "app_drawing/sheet_objects.h"
#include "base_json/json.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

class QWidget;

namespace construe::api {
class Session;
}

namespace construe::app_drawing {

class CONSTRUE_APP_DRAWING_API ExportPanel {
public:
    enum class Kind { Stl, ThreeMf, FlatDxf, Obj, Gltf, Iges };
    virtual ~ExportPanel();
    virtual QWidget* widget() const = 0;
    virtual void setDone(std::function<void()> accepted, std::function<void()> cancelled) = 0;
    virtual void reset(Kind kind) = 0;
    virtual void setPrinterClearance(double mm) = 0;
    virtual void setSelectedFaces(const std::string& element, std::vector<std::string> faces) = 0;
    virtual void setCsys(const std::string& id) = 0;
    virtual std::optional<api_exchange_mesh::MeshExportOptions> meshOptions() const = 0;
    virtual bool iges() const = 0;
    virtual std::optional<api_exchange_brep::IgesExportOptions> igesOptions() const = 0;
    virtual bool flat() const = 0;
    virtual std::optional<api_sheet::FlatExportOptions> flatOptions() const = 0;
};
CONSTRUE_APP_DRAWING_API ExportPanel* createExportPanel(api::Session& session, QWidget* parent = nullptr);
CONSTRUE_APP_DRAWING_API std::vector<std::string> printReportLines(const std::vector<api_exchange_mesh::PrintReport>& reports);

class CONSTRUE_APP_DRAWING_API ImportPanel {
public:
    virtual ~ImportPanel();
    virtual QWidget* widget() const = 0;
    virtual void setDone(std::function<void()> accepted, std::function<void()> cancelled) = 0;
    virtual void reset(const std::string& file, bool mesh, double healTolerance, double roundTolerance) = 0;
    virtual bool recognize() const = 0;
    virtual double healTolerance() const = 0;
    virtual double roundTolerance() const = 0;
};
CONSTRUE_APP_DRAWING_API ImportPanel* createImportPanel(QWidget* parent = nullptr);

class CONSTRUE_APP_DRAWING_API CutNestPanel {
public:
    virtual ~CutNestPanel();
    virtual QWidget* widget() const = 0;
    virtual void refresh() = 0;
};
CONSTRUE_APP_DRAWING_API CutNestPanel* createCutNestPanel(SheetHost host, std::function<void(const std::string&)> nested,
                                                          QWidget* parent = nullptr);

class CONSTRUE_APP_DRAWING_API TitleBlockForm {
public:
    enum class Kind { Drawing, Specification };
    virtual ~TitleBlockForm();
    virtual QWidget* widget() const = 0;
    virtual void setFieldEdited(std::function<void(const std::string& key, const std::string& text)> f) = 0;
    virtual void setShownKeys(const std::vector<std::string>& keys, bool ownerLabel) = 0;
    virtual void setValues(const std::map<std::string, std::string>& values, const std::map<std::string, std::string>& defaults) = 0;
    virtual void addBelow(QWidget* w) = 0;
};
CONSTRUE_APP_DRAWING_API TitleBlockForm* createTitleBlockForm(TitleBlockForm::Kind kind, const std::string& fieldPrefix,
                                                              const std::string& labelPrefix, QWidget* parent = nullptr);
CONSTRUE_APP_DRAWING_API void setTitleBlockIso(TitleBlockForm& form, bool iso);
CONSTRUE_APP_DRAWING_API std::optional<Json> titleBlockPatch(const std::map<std::string, std::string>& titleBlock, const std::string& key,
                                                             const std::string& text);

}
