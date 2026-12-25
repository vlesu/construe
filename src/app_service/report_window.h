// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "app_widgets/app_settings_api.h"
#include "app_widgets/panel_message_api.h"
#include "app_service/problem_report.h"

#include <QCheckBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QTimer>
#include <QWidget>

class QDragEnterEvent;
class QDragMoveEvent;
class QDropEvent;
class QMimeData;

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace construe::app_widgets {
class ConfirmWhy;
class PanelMessage;
}

namespace construe::app {

class CONSTRUE_APP_SERVICE_API ReportWindow : public QWidget {
    Q_OBJECT
public:
    struct Hooks {
        std::function<QImage()> grabMainWindow;
        std::function<std::vector<ReportFile>(int room)> documentFiles;
        std::function<std::optional<std::pair<QString, QString>>(const QString& dataDir, qint64 pid)> recoveryCopy;
    };
    ReportWindow(app_widgets::AppSettings& settings, Hooks hooks, bool testMode, QWidget* parent);

    void openManual(const QString& dataDir);
    void openCrash(const QString& dataDir, const CrashMarker& marker);

    bool crashMode() const { return crash_; }
    const std::optional<CrashMarker>& failureMarker() const { return marker_; }
    bool sending() const { return reply_ != nullptr; }
    QString status() const { return status_->text(); }
    QString captchaToken() const { return captchaToken_; }
    bool captchaLoading() const { return captchaReply_ != nullptr; }
    bool trusted() const { return trusted_; }
    ProblemReport currentReport() const;
    ReportBlockers blockers() const;
    QStringList screenshotNames() const;
    QStringList shotBlockers(bool paste) const;

signals:
    void sent(const QString& id);
    void savedZip(const QString& path);

protected:
    void closeEvent(QCloseEvent* e) override;
    void changeEvent(QEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void reset();
    void syncButtons();
    void addScreenshot(const QString& name, const QByteArray& data);
    void addPicture(const QString& prefix, int& counter, const QImage& img);
    void removeScreenshot(QWidget* thumb);
    void pasteImage();
    void attachMime(const QMimeData* m, bool drop);
    void clearScreenshots();
    void refreshClipboard();
    void send();
    void finished();
    void offerZip(const QString& reason);
    void loadCaptcha();
    void captchaFinished();
    void applyTrust();
    void dropTrust();
    void done();
    void offerNextFailure();

    app_widgets::AppSettings& settings_;
    Hooks hooks_;
    bool testMode_;
    bool crash_ = false;
    QString dataDir_;
    std::optional<CrashMarker> marker_;
    std::vector<ReportFile> shots_;
    std::vector<QWidget*> thumbs_;
    int shotCounter_ = 0, clipCounter_ = 0, dropCounter_ = 0;
    QNetworkAccessManager net_;
    QPointer<QNetworkReply> reply_;
    QLabel* intro_ = nullptr;
    QPlainTextEdit* description_ = nullptr;
    QLineEdit* email_ = nullptr;
    QWidget* shotStrip_ = nullptr;
    QPushButton *shot_ = nullptr, *paste_ = nullptr, *addFile_ = nullptr;
    QShortcut* pasteKey_ = nullptr;
    bool clipImage_ = false;
    QCheckBox* attachDocument_ = nullptr;
    QLabel* auto_ = nullptr;
    QPointer<QNetworkReply> captchaReply_;
    QString captchaToken_;
    QTimer captchaTimer_;
    QLabel* captchaImage_ = nullptr;
    QLineEdit* captchaAnswer_ = nullptr;
    QPushButton* captchaRefresh_ = nullptr;
    QWidget* captchaBox_ = nullptr;
    bool trusted_ = false;
    QLabel* status_ = nullptr;
    app_widgets::PanelMessage *descriptionWhy_ = nullptr, *emailWhy_ = nullptr, *captchaWhy_ = nullptr;
    app_widgets::ConfirmWhy* why_ = nullptr;
    CaptchaInputIssue captchaRefused_ = CaptchaInputIssue::None;
    QPushButton *send_ = nullptr, *cancel_ = nullptr;
};

}
