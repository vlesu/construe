// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/command_panel.h"
#include "app_library/library_api.h"
#include "app_view/place_pick.h"
#include "app_widgets/check_list.h"

#include <QAction>
#include <QComboBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QToolButton>
#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app_features {
class SlotTree;
}

namespace construe::app_widgets {
class ConfirmWhy;
class PanelMessage;
}

namespace construe::app {

class PartPictureView;

using app_library::libraryAccuracyHtml;
using app_library::librarySectionPath;
using app_library::librarySectionText;
using app_library::librarySizeLabel;
using app_library::librarySystemAvailability;
using app_library::librarySystemMark;
using app_library::librarySystemName;
using app_library::librarySystemsLines;
using app_library::librarySystemTip;
using app_library::libraryTreeLabel;
using app_library::solutionVisibleUnder;
using app_library::standardFilterOf;

class LibraryPanel final : public CommandPanel, public app_library::LibraryPanel {
    Q_OBJECT
public:
    std::vector<PickTarget::Kind> fieldKinds() const override { return placePickKinds(); }
    QString prompt() const override;
    bool showsPicks() const override { return true; }
    std::vector<std::string> selectedRefs() const override { return chosenFaces(); }
    explicit LibraryPanel(api::Session& session, QWidget* parent = nullptr);
    ~LibraryPanel() override;
    CommandPanel* commandPanel() const override { return const_cast<LibraryPanel*>(this); }
    void reset(bool canInsert) override;
    void clearSearch() override;
    void retranslate() override;
    const library::CatalogItem* current() const;
    void reload() override;
    void reloadProblems();
    void setStandards(library::StandardFilter f) override;
    library::StandardFilter standards() const { return filter_; }
    std::string packageId() const override;
    std::string size() const override;
    std::string designationStandard() const override;
    std::map<std::string, std::string> options() const override;
    bool canInsert() const override { return insertAllowed_ && !packageId().empty() && !size().empty(); }
    bool canAccept() const override { return seatIsMain() ? canSeat() : canInsert(); }
    void picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind, double diameter, bool vertex = false) override;
    const std::map<std::string, std::string>& targets() const override { return targets_; }
    std::vector<std::string> chosenFaces() const;
    bool canSeat() const override;
    bool hasAttachments() const;
    bool seatIsMain() const override;
    void startReplace(const std::string& instance, const std::string& packageId, const std::string& size,
                      const std::map<std::string, std::string>& places) override;
    const std::string& replacing() const override { return replacing_; }
    void setSeatMessage(const QString& m) override;
    void setRefLabeler(std::function<QString(const std::string&)> f) override { labeler_ = std::move(f); }
    QMetaObject::Connection onAccepted(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onInsertRequested(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onCancelled(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onRefreshRequested(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onSelectionChanged(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onSeatRequested(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onReplaceRequested(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onSeatFacesChanged(QObject* r, std::function<void()> f) override;
    app_features::SlotTree* seatSlots() const { return seatSlots_; }
    QString seatHint() const;

signals:
    void accepted();
    void insertRequested();
    void cancelled();
    void refreshRequested();
    void selectionChanged();
    void seatRequested();
    void replaceRequested();
    void seatFacesChanged();

private:
    void fillTree();
    void selectItem();
    void sizeChanged();
    void fillSizes();
    void fillOptions();
    void updateOptions();
    void fillAttachments();
    void updateInsert();
    void fillIso();
    void fillSeat();
    void slotsChanged();
    void showInsertButton();
    void retitle();

    api::Session& s_;
    std::shared_ptr<const library::Catalog> catalog_;
    bool insertAllowed_ = false;
    bool syncing_ = false;
    QLineEdit* search_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QToolButton* collapse_ = nullptr;
    QWidget* keysBox_ = nullptr;
    QFormLayout* keysForm_ = nullptr;
    QComboBox* size_ = nullptr;
    QLabel* iso_ = nullptr;
    QComboBox* desStandard_ = nullptr;
    QWidget* optionsHost_ = nullptr;
    QFormLayout* optionsForm_ = nullptr;
    std::vector<std::pair<std::string, QComboBox*>> options_;
    QLabel* problems_ = nullptr;
    QLabel* systems_ = nullptr;
    QLabel* accuracy_ = nullptr;
    QPushButton* insert_ = nullptr;
    app_widgets::ConfirmWhy* replaceWhy_ = nullptr;
    QWidget* seatBox_ = nullptr;
    app_features::SlotTree* seatSlots_ = nullptr;
    double pickedDiameter_ = 0;
    QPushButton* seat_ = nullptr;
    QToolButton* seatMenu_ = nullptr;
    QAction* insertAction_ = nullptr;
    QLabel* title_ = nullptr;
    PartPictureView* picture_ = nullptr;
    app_widgets::PanelMessage* seatMessage_ = nullptr;
    std::map<std::string, std::string> targets_;
    std::string replacing_;
    library::StandardFilter filter_;
    std::string forcedPackage_, forcedSize_;
    std::string shownPackage_, shownSize_;
    QPushButton* replace_ = nullptr;
    QPushButton* springOpen_ = nullptr;
    class SpringWizard* springWizard_ = nullptr;
    std::function<QString(const std::string&)> labeler_;
};

class LibrarySavePanel final : public QWidget, public app_library::LibrarySavePanel {
    Q_OBJECT
public:
    explicit LibrarySavePanel(api::Session& session, QWidget* parent = nullptr);
    ~LibrarySavePanel() override;
    QWidget* widget() const override { return const_cast<LibrarySavePanel*>(this); }
    void reset() override;
    api::LibrarySaveDef definition() const override;
    QString fieldsError() const;
    void setMessage(const QString& m) override;
    QMetaObject::Connection onAccepted(QObject* r, std::function<void()> f) override;
    QMetaObject::Connection onCancelled(QObject* r, std::function<void()> f) override;

signals:
    void accepted();
    void cancelled();

private:
    void syncKeys();

    api::Session& s_;
    QLineEdit* title_ = nullptr;
    QLineEdit* standard_ = nullptr;
    QLineEdit* section_ = nullptr;
    QLineEdit* designation_ = nullptr;
    QPlainTextEdit* sizes_ = nullptr;
    QPlainTextEdit* attachments_ = nullptr;
    QPlainTextEdit* cuts_ = nullptr;
    CheckList* keys_ = nullptr;
    app_widgets::PanelMessage* message_ = nullptr;
};

}
