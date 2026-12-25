// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "app_service/update_check.h"

#include <QCryptographicHash>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QWidget>

#include <optional>

namespace construe::app {

class CONSTRUE_APP_SERVICE_API UpdateWindow : public QWidget {
    Q_OBJECT
public:
    enum class Result { Newer, Latest, NotPublished, Failed };
    Q_ENUM(Result)
    explicit UpdateWindow(QWidget* parent);

    bool check(bool manual);
    bool checking() const { return checkReply_ != nullptr; }
    bool downloading() const { return downloadReply_ != nullptr; }
    QString status() const { return status_->text(); }
    const std::optional<UpdateInfo>& offered() const { return offered_; }
    void installNotStarted(const QString& message);

    QString downloadDir() const { return downloadDir_; }
    void setDownloadDirForTest(const QString& dir) { downloadDir_ = dir.isEmpty() ? defaultUpdateDownloadDir() : dir; }
    void setSaveDirForTest(const QString& dir) { saveDir_ = dir; }

signals:
    void checkFinished(bool manual, construe::app::UpdateWindow::Result result, const QString& message);
    void installReady(const QString& path);
    void restartRequested(const QString& path);

protected:
    void closeEvent(QCloseEvent* e) override;

private:
    void offer(const UpdateInfo& info);
    void showChecking();
    void showMessage(const QString& headline, const QString& status, bool failed);
    void checkDone();
    void startDownload();
    void downloadData();
    void downloadDone();
    void syncButtons();
    bool openPart(const QString& dir, const QString& name);

    QNetworkAccessManager net_;
    QPointer<QNetworkReply> checkReply_, downloadReply_;
    bool manual_ = false;
    bool tooLarge_ = false;
    std::optional<UpdateInfo> offered_;
    PackageFormat format_ = PackageFormat::None;
    QString downloadDir_, saveDir_;
    QString partPath_, targetPath_;
    bool inPlace_ = false;
    QString replaced_;
    QFile part_;
    QCryptographicHash hash_{QCryptographicHash::Sha256};
    qint64 received_ = 0;
    bool cancelled_ = false, overflow_ = false, writeFailed_ = false;
    QLabel *text_ = nullptr, *current_ = nullptr, *how_ = nullptr, *status_ = nullptr;
    QPlainTextEdit* notes_ = nullptr;
    QLineEdit* command_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QPushButton *install_ = nullptr, *openPage_ = nullptr, *restart_ = nullptr, *later_ = nullptr, *cancel_ = nullptr;
    QPushButton* copy_ = nullptr;
    QPushButton *retry_ = nullptr, *close_ = nullptr;
    bool message_ = false, failed_ = false;
};

}
