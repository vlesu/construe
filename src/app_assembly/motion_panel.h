// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_assembly/motion.h"
#include "app_assembly/motion_panel_api.h"
#include "regen_assembly/motion.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QWidget>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

class QVBoxLayout;

namespace construe::app_assembly {

class MotionMarks : public QWidget {
    Q_OBJECT
public:
    explicit MotionMarks(QWidget* parent = nullptr);
    void setMarks(std::vector<std::pair<double, int>> marks, double duration);
    const std::vector<std::pair<double, int>>& marks() const { return marks_; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    std::vector<std::pair<double, int>> marks_;
    double duration_ = 1;
};

class DynamicsPlot : public QWidget {
    Q_OBJECT
public:
    struct Series {
        QString label;
        std::vector<double> t, v;
    };
    explicit DynamicsPlot(QWidget* parent = nullptr);
    void setSeries(std::vector<Series> s);
    const std::vector<Series>& series() const { return series_; }

protected:
    void paintEvent(QPaintEvent*) override;

private:
    std::vector<Series> series_;
};

class MotionPanelImpl : public app::CommandPanel, public MotionStudyPanel {
    Q_OBJECT
public:
    MotionPanelImpl(app::PanelModel& model, QWidget* parent);
    app::CommandPanel* commandPanel() override { return this; }
    QWidget* timeline() override { return timeline_; }
    void start(const std::string& id) override;
    const std::string& study() const override { return study_; }
    bool pickTracePoint(const std::string& ref) override;
    int currentFrame() const override { return frame_; }
    QMetaObject::Connection onShowFrame(QObject* r, std::function<void(const MotionPlacements&)> f) override {
        return connect(this, &MotionPanelImpl::showFrame, r, std::move(f));
    }
    void setFrameRenderer(FrameRenderer f) override { renderer_ = std::move(f); }
    QMetaObject::Connection onClosed(QObject* r, std::function<void()> f) override { return connect(this, &MotionPanelImpl::closed, r, std::move(f)); }
    QString prompt() const override;
    bool eventFilter(QObject* o, QEvent* e) override;

signals:
    void showFrame(const MotionPlacements& placements);
    void closed();

private:
    void writeRecord();
    void fillDrives(const Json& def);
    Json drivesJson() const;
    void addDriveRow(const Json& d);
    void solve(bool continueAfterCollision);
    void showResult();
    void setFrame(int k);
    void play(bool on);
    void tick();
    void checkExtremes();
    void trace();
    void saveTraceCsv();
    void traceCurve();
    void recordVideo();
    void browseVideo();

public:
    std::set<std::string> collidingAtFrame() const;
    MotionGlyphs glyphs() const;
    bool addDynamicsRow(const std::string& page, const std::string& mate);

private:
    void buildDynamics(QVBoxLayout* col);
    bool dynamicsMode() const;
    void setMode(bool dynamics);
    void fillDynamics(const Json& dyn);
    Json dynamicsJson() const;
    void writeDynamics();
    void fillMasses();
    std::vector<std::pair<std::string, QString>> coordinates() const;
    QComboBox* coordinateBox(const char* name, const std::string& mate, const std::string& coord, bool none = false);
    void addLoadRow(const Json& j);
    void addFrictionRow(const Json& j);
    void addSpringRow(const Json& j);
    void addStopRow(const Json& j);
    void solveDynamics();
    void showDynamics();
    void fillQuantities();
    std::vector<std::string> chosenColumns() const;
    void showQuantities();
    void saveDynamicsCsv();

private:
    void place();
    FrameRenderer renderer_;
    std::vector<std::pair<std::string, QString>> mates() const;

    app::PanelModel& model_;
    std::string study_;
    std::shared_ptr<const regen::MotionResult> result_;
    std::shared_ptr<const api_assembly::DynamicsResult> dynResult_;
    std::map<std::string, double> manualMass_;
    QComboBox* mode_;
    QWidget* dynBox_;
    QTabWidget* dynPages_;
    QTableWidget *masses_, *loads_, *friction_, *springs_, *stops_, *dynTable_;
    QCheckBox* gravity_;
    QComboBox* gravityDir_;
    QLineEdit *gravityValue_, *rtol_, *csvPath_;
    QDoubleSpinBox* maxStep_;
    QListWidget *summary_, *quantities_;
    DynamicsPlot* plot_;
    int frame_ = -1, dir_ = 1;
    bool cancel_ = false, loading_ = false;
    QLineEdit* name_;
    QDoubleSpinBox* duration_;
    QSpinBox* fps_;
    QTableWidget* drives_;
    QCheckBox* collisions_;
    QProgressBar* progress_;
    QPushButton *solve_, *cancelBtn_, *continue_, *keep_, *extremes_, *video_;
    QListWidget* report_;
    QTableWidget* extremeTable_;
    QComboBox *videoFormat_, *videoSize_;
    QSpinBox *videoWidth_, *videoHeight_;
    QLineEdit* videoPath_;
    QLineEdit* tracePoint_;
    QComboBox* traceRelative_;
    QTableWidget* traceTable_;
    QPushButton *traceBtn_, *traceCsv_, *traceCurve_;
    QWidget* timeline_;
    QToolButton *toStart_, *stepBack_, *play_, *stepFwd_, *toEnd_;
    QSlider* slider_;
    MotionMarks* marks_;
    QLabel* time_;
    QComboBox* speed_;
    QCheckBox *loop_, *bounce_;
    QTimer timer_;
};

}
