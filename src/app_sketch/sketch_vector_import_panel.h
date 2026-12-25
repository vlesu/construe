// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "base_error/error.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace construe::api {
class Session;
}

namespace construe::api_sketch {
struct VectorImportOptions;
}

namespace construe::app {

class SketchEditor;

class VectorImportPanel : public QDialog {
    Q_OBJECT
public:
    VectorImportPanel(api::Session& session, SketchEditor& editor, bool testMode, QWidget* parent = nullptr);
    bool setFile(const QString& path);
    bool options(api_sketch::VectorImportOptions& o) const;
    void preview();
    void accept() override;

protected:
    void hideEvent(QHideEvent* e) override;

signals:
    void notice(const QString& text);
    void failed(const construe::Error& e);

private:
    api::Session& session_;
    SketchEditor& editor_;
    bool testMode_;
    QString path_;
    QLabel *file_, *unitHint_, *summary_;
    QPushButton *open_, *ok_, *cancel_;
    QListWidget* layers_;
    QLineEdit *unit_, *scale_, *rotation_, *tolerance_;
    QComboBox* anchor_;
    QCheckBox *construction_, *fix_, *tangents_;
    bool updating_ = false;
    QDialog* report_ = nullptr;
    void chooseFile();
    void showReport(const QString& text);
};

}
