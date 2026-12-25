// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_drawing/panels.h"
#include "app_widgets/confirm_why_api.h"

#include "app_widgets/expr_field_api.h"
#include "app_widgets/check_list.h"
#include "app_widgets/choice_box.h"
#include "api_exchange_mesh/mesh.h"
#include "api_exchange_brep/brep.h"
#include "api_sheet/sheet_metal.h"
#include "doc/model.h"
#include "printprep/prepare.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QListWidget>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QAbstractButton>
#include <QWidget>

#include <optional>
#include <utility>

namespace construe::api {
class Session;
}

namespace construe::app {

bool exportableElement(const doc::Element& e);

class ExportPanel : public QWidget {
    Q_OBJECT
public:
    using Kind = app_drawing::ExportPanel::Kind;
    explicit ExportPanel(api::Session& session, QWidget* parent = nullptr);
    void reset(Kind kind = Kind::Stl);
    std::optional<std::pair<double, double>> params(QString* err = nullptr, QLineEdit** bad = nullptr) const;
    std::optional<exchange::StlOptions> options() const;
    std::optional<api_exchange_mesh::MeshExportOptions> meshOptions() const;
    bool threeMf() const { return fileIs("3mf"); }
    bool iges() const { return fileIs("iges"); }
    std::optional<api_exchange_brep::IgesExportOptions> igesOptions() const;
    void setPrinterClearance(double mm);
    bool flat() const { return fileIs("dxf"); }
    std::optional<api_sheet::FlatExportOptions> flatOptions() const;
    void setSelectedFaces(const std::string& element, std::vector<std::string> faces);
    void setCsys(const std::string& id);

signals:
    void accepted();
    void cancelled();

private:
    void update();
    void refreshOk();
    void fillItems();
    std::vector<CheckList::Item> contentRows() const;
    static constexpr const char* FASTENERS_ROW = "#fasteners";
    static constexpr const char* FRAMES_ROW = "#frames";
    struct Contents {
        std::vector<std::string> items;
        bool instances = true, fasteners = true, frames = true;
    };
    std::optional<Contents> contents() const;
    bool hasRow(const char* id) const;
    void runCheck();
    bool facesOnlyAvailable() const;
    bool assemblyAvailable() const;
    bool asShownAvailable() const;

    api::Session& session_;
    bool fileIs(const char* id) const { return file_->current() == QLatin1String(id); }
    ChoiceBox* file_ = nullptr;
    QString shownFile_;
    QCheckBox* bendLines_ = nullptr;
    QCheckBox* segments_ = nullptr;
    QCheckBox* labels_ = nullptr;
    QCheckBox* print_ = nullptr;
    QComboBox* threadExternal_ = nullptr;
    QComboBox* threadInternal_ = nullptr;
    QComboBox* printDirection_ = nullptr;
    QLabel* printReport_ = nullptr;
    void runPrintReport();
    QCheckBox* facesOnly_ = nullptr;
    std::string facesElement_;
    std::vector<std::string> faces_;
    double clearance_ = printprep::PRINT_CLEARANCE_DEFAULT;
    QFormLayout* form_ = nullptr;
    bool flatOk_ = false;
    QComboBox* object_ = nullptr;
    QComboBox* csys_ = nullptr;
    void fillCsys();
    CheckList* items_ = nullptr;
    QCheckBox* perPart_ = nullptr;
    QCheckBox* assembly_ = nullptr;
    QCheckBox* asShown_ = nullptr;
    QLabel* check_ = nullptr;
    QLabel* title_ = nullptr;
    ChoiceBox* stlFormat_ = nullptr;
    QComboBox* precision_ = nullptr;
    app_widgets::ExprField* chord_ = nullptr;
    app_widgets::ExprField* angle_ = nullptr;
    QLabel* chordLabel_ = nullptr;
    QPushButton* ok_ = nullptr;
    app_widgets::ConfirmWhy* okWhy_ = nullptr;
};

}
