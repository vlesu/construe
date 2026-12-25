// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/study_panel_api.h"
#include "app_view/result_view.h"
#include "base_json/json.h"

#include <QFrame>
#include <QTimer>

#include <optional>
#include <string>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QTableWidget;
class QToolButton;

namespace construe::app {

inline constexpr int STUDY_PANEL_WIDTH_PX = 380;
inline constexpr int STUDY_PANEL_MARGIN_PX = 8;
inline constexpr int STUDY_POLL_MS = 150;
inline constexpr int STUDY_VALUE_DIGITS = 4;

class StudyPanelImpl : public QFrame, public app_features::StudyPanel {
    Q_OBJECT
public:
    StudyPanelImpl(PanelModel& model, View* view);

    QWidget* widget() override { return this; }
    void open(const std::string& id, bool results) override;
    std::string study() const override { return isVisible() ? id_ : std::string(); }
    void close() override;
    const std::vector<DrawBody>& resultBodies() const override { return bodies_; }
    void setFileChooser(std::function<QString(const QString&, const QString&, const QString&)> f) override { chooser_ = std::move(f); }
    QMetaObject::Connection onSceneChanged(QObject* receiver, std::function<void()> slot) override {
        return connect(this, &StudyPanelImpl::sceneChanged, receiver, std::move(slot));
    }
    QMetaObject::Connection onMaterialRequested(QObject* receiver, std::function<void(const QString&)> slot) override {
        return connect(this, &StudyPanelImpl::materialRequested, receiver, std::move(slot));
    }
    QMetaObject::Connection onStateChanged(QObject* receiver, std::function<void()> slot) override {
        return connect(this, &StudyPanelImpl::stateChanged, receiver, std::move(slot));
    }

signals:
    void sceneChanged();
    void materialRequested(const QString& element);
    void stateChanged();

protected:
    void hideEvent(QHideEvent*) override;
    void keyPressEvent(QKeyEvent* e) override;

private:
    Json record() const;
    bool update(const Json& patch);
    void showError(const QString& text);
    void refreshDefinition();
    void refreshState();
    void refreshResults();
    void rebuildMap();
    void addFixture(const std::string& kind);
    void addLoad();
    std::vector<std::string> selectedFaces() const;
    QString valueText(double v) const;
    double shownFactor() const;
    QString shownUnit() const;
    void probeAt(const QPoint& at);
    void saveCsv();
    void saveImage();
    void paintOverlay(QPainter& p);

    PanelModel& model_;
    View* view_;
    std::string id_;
    QWidget* overlay_;
    QLabel* title_;
    QToolButton* close_;
    QTabWidget* tabs_;
    QLabel* materials_;
    QComboBox* meshSize_;
    QLineEdit* meshLength_;
    QLabel* meshInfo_;
    QCheckBox* pinAxial_;
    QCheckBox* pinRotation_;
    QListWidget* fixtures_;
    QComboBox* loadKind_;
    QLineEdit* loadValue_;
    QComboBox* loadDir_;
    QCheckBox* loadReverse_;
    QLineEdit* loadPoint_;
    QListWidget* loads_;
    QListWidget* contacts_;
    QPushButton* run_;
    QPushButton* cancel_;
    QProgressBar* progress_;
    QLabel* state_;
    QLabel* error_;
    QComboBox* quantity_;
    QComboBox* stressUnit_;
    QComboBox* forceUnit_;
    QCheckBox* bands_;
    QLineEdit* min_;
    QLineEdit* max_;
    QComboBox* deform_;
    QLineEdit* deformScale_;
    QCheckBox* showMesh_;
    QCheckBox* outline_;
    QCheckBox* section_;
    QComboBox* sectionAxis_;
    QLineEdit* sectionOffset_;
    QListWidget* probes_;
    QLabel* summary_;
    QTableWidget* report_;
    QLabel* resultError_;
    QTimer poll_;
    std::string lastState_;
    std::vector<DrawBody> bodies_;
    std::optional<ResultScene> scene_;
    std::vector<ResultMark> defMarks_;
    std::vector<Point3> probePoints_;
    std::function<QString(const QString&, const QString&, const QString&)> chooser_;
};

}
