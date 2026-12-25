// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/report_window.h"

#include "app_widgets/confirm_why_api.h"
#include "app_widgets/messages.h"
#include "app_widgets/popup_box.h"
#include "app_service/hang_watchdog.h"
#include "app_widgets/session_log_api.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QMimeData>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPixmap>
#include <QRegularExpressionValidator>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace construe::app {

namespace {

QByteArray readFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

class CaptchaValidator : public QRegularExpressionValidator {
public:
    explicit CaptchaValidator(QObject* parent) : QRegularExpressionValidator(QRegularExpression("[A-Za-z0-9]*"), parent) {}
    State validate(QString& input, int& pos) const override {
        const State s = QRegularExpressionValidator::validate(input, pos);
        if (s == Invalid) refused = input;
        return s;
    }
    mutable QString refused;
};

bool hasLocalFiles(const QMimeData* m) { return m && m->hasUrls() && !reportLocalFiles(m->urls()).isEmpty(); }
bool attachable(const QMimeData* m) { return m && (hasLocalFiles(m) || m->hasImage()); }

bool clipboardHasImage() { return attachable(QGuiApplication::clipboard()->mimeData()); }

bool clipboardHasFiles() { return hasLocalFiles(QGuiApplication::clipboard()->mimeData()); }

bool clipboardHasText() {
    const QMimeData* m = QGuiApplication::clipboard()->mimeData();
    return m && m->hasText() && !m->text().isEmpty();
}

QIcon crossIcon() {
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(QColor(128, 128, 128), 2.0));
    p.setBrush(QColor(255, 255, 255));
    p.drawEllipse(QRectF(2, 2, 28, 28));
    p.setPen(QPen(QColor(48, 48, 48), 3.0, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(11, 11), QPointF(21, 21));
    p.drawLine(QPointF(21, 11), QPointF(11, 21));
    p.end();
    return QIcon(pm);
}

constexpr int THUMB_W = 96, THUMB_H = 72, CROSS = 18;

class ShotThumb : public QFrame {
public:
    ShotThumb(const ReportFile& f, QWidget* parent) : QFrame(parent) {
        setObjectName("reportShotThumb");
        setFrameShape(QFrame::Box);
        setFixedSize(THUMB_W + 8, THUMB_H + 8);
        const QImage img = QImage::fromData(f.data);
        auto* pic = new QLabel(this);
        pic->setAlignment(Qt::AlignCenter);
        pic->setGeometry(4, 4, THUMB_W, THUMB_H);
        if (!img.isNull()) {
            const QImage small = img.width() > THUMB_W || img.height() > THUMB_H
                                     ? img.scaled(THUMB_W, THUMB_H, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                     : img;
            pic->setPixmap(QPixmap::fromImage(small));
        }
        setToolTip(text("ui.report.shotTip", {{"name", f.name},
                                              {"width", QString::number(img.width())},
                                              {"height", QString::number(img.height())},
                                              {"kb", QString::number((f.data.size() + 1023) / 1024)}}));
        cross = new QToolButton(this);
        cross->setObjectName("reportShotRemove");
        cross->setAutoRaise(true);
        cross->setIcon(crossIcon());
        cross->setIconSize(QSize(CROSS - 2, CROSS - 2));
        cross->setFixedSize(CROSS, CROSS);
        cross->setToolTip(text("ui.report.removeShot"));
        cross->move(width() - CROSS - 1, 1);
        cross->raise();
    }
    QToolButton* cross = nullptr;
};

}

ReportWindow::ReportWindow(app_widgets::AppSettings& settings, Hooks hooks, bool testMode, QWidget* parent)
    : QWidget(parent, Qt::Window), settings_(settings), hooks_(std::move(hooks)), testMode_(testMode) {
    setObjectName("reportWindow");
    setWindowTitle(text("ui.report.title"));
    auto* col = new QVBoxLayout(this);
    intro_ = new QLabel;
    intro_->setObjectName("reportIntro");
    intro_->setWordWrap(true);
    col->addWidget(intro_);
    auto* form = new QFormLayout;
    description_ = new QPlainTextEdit;
    description_->setObjectName("reportDescription");
    form->addRow(txt("ui.report.problemDescription"), description_);
    descriptionWhy_ = app_widgets::createPanelMessage("reportDescriptionWhy");
    form->addRow(QString(), descriptionWhy_->widget());
    email_ = new QLineEdit;
    email_->setObjectName("reportEmail");
    email_->setPlaceholderText("name@example.com");
    form->addRow(txt("ui.report.eMailForReply"), email_);
    emailWhy_ = app_widgets::createPanelMessage("reportEmailWhy");
    form->addRow(QString(), emailWhy_->widget());
    col->addLayout(form);
    col->addWidget(new QLabel(txt("ui.report.screenshots")));
    shotStrip_ = new QWidget;
    shotStrip_->setObjectName("reportShots");
    shotStrip_->setMinimumHeight(THUMB_H + 8);
    auto* strip = new QHBoxLayout(shotStrip_);
    strip->setContentsMargins(0, 0, 0, 0);
    strip->addStretch(1);
    col->addWidget(shotStrip_);
    auto* shotButtons = new QHBoxLayout;
    shot_ = new QPushButton(txt("ui.report.windowSnapshot"));
    shot_->setObjectName("reportShot");
    paste_ = new QPushButton(txt("ui.report.pasteShot"));
    paste_->setObjectName("reportPasteShot");
    addFile_ = new QPushButton(txt("ui.report.addImageFile"));
    addFile_->setObjectName("reportAddShot");
    shotButtons->addWidget(shot_);
    shotButtons->addWidget(paste_);
    shotButtons->addWidget(addFile_);
    shotButtons->addStretch(1);
    col->addLayout(shotButtons);
    auto* hint = new QLabel(text("ui.report.shotsHint"));
    hint->setObjectName("reportShotsHint");
    hint->setWordWrap(true);
    col->addWidget(hint);
    attachDocument_ = new QCheckBox(txt("ui.report.attachDocumentFiles"));
    attachDocument_->setObjectName("reportAttachDocument");
    col->addWidget(attachDocument_);
    auto_ = new QLabel;
    auto_->setObjectName("reportAuto");
    auto_->setWordWrap(true);
    auto_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    col->addWidget(auto_);
    captchaBox_ = new QWidget;
    captchaBox_->setObjectName("reportCaptchaBox");
    auto* captchaRow = new QHBoxLayout(captchaBox_);
    captchaRow->setContentsMargins(0, 0, 0, 0);
    captchaRow->addWidget(new QLabel(txt("ui.report.captchaLabel")));
    captchaImage_ = new QLabel;
    captchaImage_->setObjectName("reportCaptchaImage");
    captchaImage_->setMinimumSize(200, 70);
    captchaImage_->setWordWrap(true);
    captchaRow->addWidget(captchaImage_);
    captchaAnswer_ = new QLineEdit;
    captchaAnswer_->setObjectName("reportCaptchaAnswer");
    captchaAnswer_->setMaxLength(10);
    auto* captchaValidator = new CaptchaValidator(captchaAnswer_);
    captchaAnswer_->setValidator(captchaValidator);
    captchaAnswer_->setMaximumWidth(120);
    captchaRow->addWidget(captchaAnswer_);
    captchaRefresh_ = new QPushButton(txt("ui.report.captchaRefresh"));
    captchaRefresh_->setObjectName("reportCaptchaRefresh");
    captchaRow->addWidget(captchaRefresh_);
    captchaRow->addStretch(1);
    col->addWidget(captchaBox_);
    captchaWhy_ = app_widgets::createPanelMessage("reportCaptchaWhy");
    col->addWidget(captchaWhy_->widget());
    captchaTimer_.setSingleShot(true);
    status_ = new QLabel;
    status_->setObjectName("reportStatus");
    status_->setWordWrap(true);
    col->addWidget(status_);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch(1);
    send_ = new QPushButton(txt("ui.report.send"));
    send_->setObjectName("reportSend");
    why_ = app_widgets::createConfirmWhy(send_);
    why_->setLine(description_, descriptionWhy_);
    why_->setLine(email_, emailWhy_);
    why_->setLine(captchaAnswer_, captchaWhy_);
    cancel_ = new QPushButton(txt("ui.common.cancel"));
    cancel_->setObjectName("reportCancel");
    buttons->addWidget(send_);
    buttons->addWidget(cancel_);
    col->addLayout(buttons);
    resize(560, 600);

    connect(description_, &QPlainTextEdit::textChanged, this, &ReportWindow::syncButtons);
    connect(email_, &QLineEdit::textChanged, this, &ReportWindow::syncButtons);
    connect(captchaAnswer_, &QLineEdit::textChanged, this, [this] {
        captchaRefused_ = CaptchaInputIssue::None;
        syncButtons();
    });
    connect(captchaAnswer_, &QLineEdit::inputRejected, this, [this, captchaValidator] {
        const CaptchaInputIssue issue = captchaInputIssue(captchaValidator->refused);
        captchaValidator->refused.clear();
        if (issue == CaptchaInputIssue::None) return;
        captchaRefused_ = issue;
        syncButtons();
    });
    connect(captchaRefresh_, &QPushButton::clicked, this, &ReportWindow::loadCaptcha);
    connect(&captchaTimer_, &QTimer::timeout, this, [this] {
        if (captchaAnswer_->text().trimmed().isEmpty() && !reply_) loadCaptcha();
    });
    connect(shot_, &QPushButton::clicked, this, [this] {
        if (!shotBlockers(false).isEmpty()) return;
        addPicture("screenshot", shotCounter_, hooks_.grabMainWindow ? hooks_.grabMainWindow() : QImage());
    });
    connect(paste_, &QPushButton::clicked, this, &ReportWindow::pasteImage);
    connect(addFile_, &QPushButton::clicked, this, [this] {
        if (!shotBlockers(false).isEmpty()) return;
        const QFileDialog::Options opt = testMode_ ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
        const QString path = QFileDialog::getOpenFileName(this, txt("ui.report.addScreenshot"), {}, txt("ui.report.imagesPngJpgJpeg"), nullptr, opt);
        if (path.isEmpty()) return;
        const QString name = QFileInfo(path).fileName();
        const auto f = reportImageFile(name, readFile(path));
        if (!f) {
            status_->setText(text("ui.report.notImage", {{"file", name}}));
            return;
        }
        addScreenshot(f->name, f->data);
    });
    pasteKey_ = new QShortcut(QKeySequence::Paste, this);
    connect(pasteKey_, &QShortcut::activated, this, &ReportWindow::pasteImage);
    for (QWidget* field : {static_cast<QWidget*>(description_), static_cast<QWidget*>(email_), static_cast<QWidget*>(captchaAnswer_),
                           static_cast<QWidget*>(description_->viewport())})
        field->installEventFilter(this);
    setAcceptDrops(true);
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &ReportWindow::refreshClipboard);
    connect(send_, &QPushButton::clicked, this, &ReportWindow::send);
    connect(cancel_, &QPushButton::clicked, this, &QWidget::close);
}

void ReportWindow::reset() {
    if (reply_) reply_->abort();
    why_->untouch(description_);
    why_->untouch(email_);
    description_->clear();
    clearScreenshots();
    clipImage_ = clipboardHasImage();
    status_->clear();
    if (email_->text().trimmed().isEmpty()) email_->setText(settings_.value("report/email").toString());
    applyTrust();
}

void ReportWindow::applyTrust() {
    const ReportTrust t = loadReportTrust(settings_);
    trusted_ = trustValid(t, QDateTime::currentDateTimeUtc());
    if (!trusted_ && !t.token.isEmpty()) saveReportTrust(settings_, {});
    captchaBox_->setVisible(!trusted_);
    if (!trusted_) {
        loadCaptcha();
        return;
    }
    if (captchaReply_) {
        QNetworkReply* old = captchaReply_;
        captchaReply_ = nullptr;
        old->abort();
    }
    captchaTimer_.stop();
    captchaToken_.clear();
    captchaAnswer_->clear();
    syncButtons();
}

void ReportWindow::dropTrust() {
    saveReportTrust(settings_, {});
    trusted_ = false;
    captchaBox_->setVisible(true);
    loadCaptcha();
}

void ReportWindow::loadCaptcha() {
    if (captchaReply_) {
        QNetworkReply* old = captchaReply_;
        captchaReply_ = nullptr;
        old->abort();
    }
    captchaTimer_.stop();
    captchaToken_.clear();
    captchaAnswer_->clear();
    why_->untouch(captchaAnswer_);
    captchaRefused_ = CaptchaInputIssue::None;
    captchaImage_->setPixmap(QPixmap());
    if (testMode_ && qEnvironmentVariableIsEmpty(REPORT_URL_ENV)) {
        captchaImage_->clear();
        syncButtons();
        return;
    }
    captchaImage_->setText(text("ui.report.captchaLoading"));
    QNetworkRequest req{QUrl(captchaUrl())};
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("construe/") + reportVersion().toUtf8());
    req.setTransferTimeout(REPORT_TIMEOUT_MS);
    captchaReply_ = net_.get(req);
    connect(captchaReply_, &QNetworkReply::finished, this, &ReportWindow::captchaFinished);
    syncButtons();
}

void ReportWindow::captchaFinished() {
    auto* rep = qobject_cast<QNetworkReply*>(sender());
    if (!rep) return;
    rep->deleteLater();
    if (rep != captchaReply_) return;
    captchaReply_ = nullptr;
    const int code = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString netError = code == 0 && rep->error() != QNetworkReply::NoError ? rep->errorString() : QString();
    const CaptchaReply c = parseCaptchaReply(code, rep->readAll(), netError);
    QPixmap pix;
    if (c.kind == CaptchaReply::Kind::Success && pix.loadFromData(c.png, "PNG")) {
        captchaToken_ = c.token;
        captchaImage_->setPixmap(pix);
        captchaTimer_.start(std::max(1, c.expiresInSec - 5) * 1000);
    } else {
        captchaImage_->setText(c.kind == CaptchaReply::Kind::Success ? text("ui.report.captchaFailed", {{"detail", "PNG"}})
                                                                     : captchaFailureText(c));
    }
    syncButtons();
}

void ReportWindow::openManual(const QString& dataDir) {
    if (isVisible() && crash_) {
        show();
        raise();
        activateWindow();
        return;
    }
    if (!isVisible()) {
        crash_ = false;
        marker_.reset();
        dataDir_ = dataDir;
        reset();
        attachDocument_->setEnabled(true);
        attachDocument_->setChecked(true);
    }
    setWindowTitle(text("ui.report.title"));
    intro_->setText(text("ui.report.intro"));
    cancel_->setText(txt("ui.common.cancel"));
    auto_->setText(text("ui.report.auto", {{"dump", ""}, {"version", reportVersion()}, {"os", reportOs()}}));
    syncButtons();
    show();
    raise();
    activateWindow();
}

void ReportWindow::openCrash(const QString& dataDir, const CrashMarker& marker) {
    crash_ = true;
    marker_ = marker;
    dataDir_ = dataDir;
    reset();
    const bool copy = hooks_.recoveryCopy && hooks_.recoveryCopy(dataDir, marker.pid).has_value();
    attachDocument_->setEnabled(copy);
    attachDocument_->setChecked(copy);
    if (marker.kind == "startup") {
        setWindowTitle(text("ui.report.startupTitle"));
        intro_->setText(text("ui.report.startupIntro", {{"text", marker.text}}));
    } else if (marker.kind == "hang") {
        setWindowTitle(text("ui.report.hangTitle"));
        intro_->setText(text("ui.report.hangIntro", {{"seconds", QString::number(HANG_LIMIT_S)}}));
    } else {
        setWindowTitle(text("ui.report.crashTitle"));
        intro_->setText(text(marker.dump ? "ui.report.crashIntro" : "ui.report.crashIntroNoDump"));
    }
    cancel_->setText(txt("ui.report.donTSend"));
    const QString dumpNote = !marker.dump ? QString() : marker.kind == "hang" ? text("ui.report.autoHangDump") : text("ui.report.autoDump");
    auto_->setText(text("ui.report.auto", {{"dump", dumpNote},
                                           {"version", reportVersion()},
                                           {"os", reportOs()}}));
    syncButtons();
    show();
    raise();
    activateWindow();
}

void ReportWindow::addScreenshot(const QString& name, const QByteArray& data) {
    if (int(shots_.size()) >= REPORT_MAX_IMAGES) return;
    const QString n = uniqueName(name, screenshotNames());
    shots_.push_back({n, data});
    auto* thumb = new ShotThumb(shots_.back(), shotStrip_);
    connect(thumb->cross, &QToolButton::clicked, this, [this, thumb] { removeScreenshot(thumb); });
    auto* strip = static_cast<QHBoxLayout*>(shotStrip_->layout());
    strip->insertWidget(strip->count() - 1, thumb);
    thumbs_.push_back(thumb);
    syncButtons();
}

void ReportWindow::addPicture(const QString& prefix, int& counter, const QImage& img) {
    const auto pic = reportImage(img);
    if (!pic) {
        if (prefix == "clipboard") status_->setText(text("ui.report.why.noClipboardImage"));
        return;
    }
    addScreenshot(prefix + "-" + QString::number(++counter) + "." + pic->ext, pic->data);
}

void ReportWindow::removeScreenshot(QWidget* thumb) {
    if (reply_) return;
    const auto it = std::find(thumbs_.begin(), thumbs_.end(), thumb);
    if (it == thumbs_.end()) return;
    const auto row = it - thumbs_.begin();
    shots_.erase(shots_.begin() + row);
    thumbs_.erase(it);
    thumb->hide();
    thumb->deleteLater();
    syncButtons();
}

void ReportWindow::clearScreenshots() {
    for (QWidget* t : thumbs_) {
        t->hide();
        t->deleteLater();
    }
    thumbs_.clear();
    shots_.clear();
    shotCounter_ = 0;
    clipCounter_ = 0;
    dropCounter_ = 0;
}

void ReportWindow::refreshClipboard() {
    clipImage_ = clipboardHasImage();
    syncButtons();
}

void ReportWindow::pasteImage() {
    clipImage_ = clipboardHasImage();
    const QStringList why = shotBlockers(true);
    if (!why.isEmpty()) {
        status_->setText(why.first());
        syncButtons();
        return;
    }
    attachMime(QGuiApplication::clipboard()->mimeData(), false);
}

void ReportWindow::attachMime(const QMimeData* m, bool drop) {
    if (!m) return;
    if (reply_) {
        status_->setText(text("ui.report.why.sending"));
        return;
    }
    const QStringList paths = reportLocalFiles(m->hasUrls() ? m->urls() : QList<QUrl>());
    if (paths.isEmpty()) {
        if (int(shots_.size()) >= REPORT_MAX_IMAGES) {
            status_->setText(text("ui.report.why.shotsFull", {{"limit", QString::number(REPORT_MAX_IMAGES)}}));
            return;
        }
        const QImage img = drop ? qvariant_cast<QImage>(m->imageData()) : QGuiApplication::clipboard()->image();
        if (drop) addPicture("drop", dropCounter_, img);
        else addPicture("clipboard", clipCounter_, img);
        return;
    }
    const ReportFilesResult r = reportFilesFromPaths(paths, REPORT_MAX_IMAGES - int(shots_.size()));
    for (const auto& f : r.files) addScreenshot(f.name, f.data);
    QStringList parts;
    if (!r.notImages.isEmpty()) parts << text("ui.report.notImages", {{"files", r.notImages.join(", ")}});
    if (!r.tooBig.isEmpty())
        parts << text("ui.report.filesTooBig", {{"files", r.tooBig.join(", ")}, {"limit", QString::number(REPORT_FILE_READ_MAX / (1024 * 1024))}});
    if (r.overLimit) parts << text("ui.report.why.shotsFull", {{"limit", QString::number(REPORT_MAX_IMAGES)}});
    if (!parts.isEmpty()) status_->setText(parts.join(' '));
}

void ReportWindow::dragEnterEvent(QDragEnterEvent* e) {
    if (attachable(e->mimeData())) e->acceptProposedAction();
}

void ReportWindow::dragMoveEvent(QDragMoveEvent* e) {
    if (attachable(e->mimeData())) e->acceptProposedAction();
}

void ReportWindow::dropEvent(QDropEvent* e) {
    if (!attachable(e->mimeData())) return;
    e->acceptProposedAction();
    attachMime(e->mimeData(), true);
}

QStringList ReportWindow::screenshotNames() const {
    QStringList names;
    for (const auto& s : shots_) names << s.name;
    return names;
}

QStringList ReportWindow::shotBlockers(bool paste) const {
    QStringList why;
    if (int(shots_.size()) >= REPORT_MAX_IMAGES) why << text("ui.report.why.shotsFull", {{"limit", QString::number(REPORT_MAX_IMAGES)}});
    if (reply_) why << text("ui.report.why.sending");
    if (paste && !clipImage_) why << text("ui.report.why.noClipboardImage");
    return why;
}

bool ReportWindow::eventFilter(QObject* o, QEvent* e) {
    if (e->type() == QEvent::KeyPress && static_cast<QKeyEvent*>(e)->matches(QKeySequence::Paste) && (!clipboardHasText() || clipboardHasFiles())) {
        pasteImage();
        return true;
    }
    if (e->type() == QEvent::DragEnter || e->type() == QEvent::DragMove) {
        auto* d = static_cast<QDragMoveEvent*>(e);
        if (attachable(d->mimeData())) {
            d->acceptProposedAction();
            return true;
        }
    } else if (e->type() == QEvent::Drop) {
        auto* d = static_cast<QDropEvent*>(e);
        if (attachable(d->mimeData())) {
            d->acceptProposedAction();
            attachMime(d->mimeData(), true);
            return true;
        }
    }
    return QWidget::eventFilter(o, e);
}

void ReportWindow::changeEvent(QEvent* e) {
    if (e->type() == QEvent::ActivationChange && isActiveWindow()) refreshClipboard();
    QWidget::changeEvent(e);
}

void ReportWindow::syncButtons() {
    const bool busy = reply_ != nullptr;
    const QStringList general = shotBlockers(false), pasteWhy = shotBlockers(true);
    for (QPushButton* b : {shot_, addFile_}) {
        b->setEnabled(general.isEmpty());
        b->setToolTip(confirmWhyTooltip(text("ui.report.shotTipHead"), general));
    }
    paste_->setEnabled(pasteWhy.isEmpty());
    paste_->setToolTip(confirmWhyTooltip(text("ui.report.shotTipHead"), pasteWhy));
    for (QWidget* t : thumbs_) static_cast<ShotThumb*>(t)->cross->setEnabled(!busy);
    captchaRefresh_->setEnabled(!busy);
    const ReportBlockers b = blockers();
    send_->setText(busy ? txt("ui.report.sendingButton") : txt("ui.report.send"));
    why_->setNote(captchaAnswer_, captchaRefused_ == CaptchaInputIssue::Layout    ? text("ui.report.why.captchaLayout")
                                  : captchaRefused_ == CaptchaInputIssue::BadChar ? text("ui.report.why.captchaChar")
                                                                                  : QString());
    why_->update({{description_, b.description}, {email_, b.email}, {captchaAnswer_, b.captcha}, {nullptr, b.sending}},
                 text("ui.report.sendTip"));
}

ReportBlockers ReportWindow::blockers() const {
    return reportBlockers({description_->toPlainText(), email_->text(), captchaAnswer_->text(), !trusted_ && !captchaToken_.isEmpty(), reply_ != nullptr});
}

ProblemReport ReportWindow::currentReport() const {
    ProblemReport r;
    r.description = description_->toPlainText().trimmed();
    r.email = email_->text().trimmed();
    r.version = reportVersion();
    r.os = reportOs();
    r.kind = crash_ ? "crash" : "manual";
    r.screenshots = shots_;
    QStringList names;
    auto attach = [&](const QString& name, const QByteArray& data) {
        const QString n = uniqueName(name, names);
        names << n;
        r.attachments.push_back({n, data});
    };
    const bool ownSession = crash_ && marker_ && marker_->pid == QCoreApplication::applicationPid();
    if (!dataDir_.isEmpty()) {
        const QString log = crash_ && !ownSession ? previousLogPath(dataDir_) : logPath(dataDir_);
        if (QFileInfo::exists(log)) attach("construe.log", readFile(log));
        if (crash_ && !ownSession && QFileInfo::exists(previousActionsLogPath(dataDir_))) attach("actions.log", readFile(previousActionsLogPath(dataDir_)));
    }
    if (!crash_ || ownSession) {
        const QByteArray trace = app_widgets::actionTrace().text();
        if (!trace.isEmpty()) attach("actions.log", trace);
    }
    if (!dataDir_.isEmpty()) {
        if (crash_ && marker_ && marker_->dump && QFileInfo::exists(marker_->dumpFile))
            attach(marker_->kind == "crash" ? QString("crash.dmp") : QFileInfo(marker_->dumpFile).fileName(), readFile(marker_->dumpFile));
        if (crash_ && marker_ && marker_->kind != "crash" && QFileInfo::exists(marker_->file)) attach("failure.json", readFile(marker_->file));
    }
    if (attachDocument_->isEnabled() && attachDocument_->isChecked()) {
        const int room = REPORT_MAX_FILES - static_cast<int>(r.attachments.size());
        std::vector<ReportFile> files;
        if (crash_ && marker_) {
            if (const auto copy = hooks_.recoveryCopy ? hooks_.recoveryCopy(dataDir_, marker_->pid) : std::nullopt) {
                const QString original = copy->second.isEmpty() ? QString() : QFileInfo(copy->second).absoluteFilePath();
                files = reportDocumentFiles("document.construe", readFile(copy->first), original, room);
            }
        } else if (hooks_.documentFiles) {
            files = hooks_.documentFiles(room);
        }
        for (const auto& f : files) attach(f.name, f.data);
    }
    return r;
}

void ReportWindow::send() {
    if (reply_ || !send_->isEnabled()) return;
    if (trusted_ && !trustValid(loadReportTrust(settings_), QDateTime::currentDateTimeUtc())) {
        status_->setText(text("ui.report.serverError", {{"message", text("ui.report.err.trustInvalid")}}));
        dropTrust();
        return;
    }
    const ProblemReport r = currentReport();
    const QByteArray boundary = newBoundary();
    const QByteArray body = reportBody(r, boundary);
    if (body.size() > REPORT_MAX_BYTES) {
        offerZip(text("ui.report.tooLarge"));
        return;
    }
    QNetworkRequest req{QUrl(reportUrl())};
    req.setHeader(QNetworkRequest::ContentTypeHeader, reportContentType(boundary));
    req.setHeader(QNetworkRequest::UserAgentHeader, QByteArray("construe/") + reportVersion().toUtf8());
    req.setTransferTimeout(REPORT_TIMEOUT_MS);
    req.setRawHeader(INSTALLATION_HEADER, reportInstallation(settings_).toLatin1());
    if (trusted_) {
        req.setRawHeader(TRUST_HEADER, loadReportTrust(settings_).token.toLatin1());
    } else if (!captchaToken_.isEmpty()) {
        req.setRawHeader(CAPTCHA_HEADER, captchaToken_.toLatin1());
        req.setRawHeader(CAPTCHA_ANSWER_HEADER, captchaAnswer_->text().trimmed().toLatin1());
    }
    captchaTimer_.stop();
    status_->setText(text("ui.report.sending"));
    reply_ = net_.post(req, body);
    connect(reply_, &QNetworkReply::finished, this, &ReportWindow::finished);
    syncButtons();
}

void ReportWindow::finished() {
    QNetworkReply* rep = reply_;
    reply_ = nullptr;
    if (!rep) return;
    rep->deleteLater();
    if (rep->error() == QNetworkReply::OperationCanceledError) return;
    const int code = rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString netError = code == 0 && rep->error() != QNetworkReply::NoError ? rep->errorString() : QString();
    const ReportReply r = parseReportReply(code, rep->readAll(), netError);
    syncButtons();
    switch (r.kind) {
        case ReportReply::Kind::Success: {
            settings_.set("report/email", email_->text().trimmed());
            if (!r.trust.isEmpty())
                saveReportTrust(settings_, trustOfReply(r, QDateTime::currentDateTimeUtc()));
            const QString id = r.id;
            status_->setText(text("ui.report.sent", {{"id", id}}));
            done();
            description_->clear();
            clearScreenshots();
            emit sent(id);
            break;
        }
        case ReportReply::Kind::Refused:
            status_->setText(text("ui.report.serverError", {{"message", reportErrorText(r)}}));
            if (trusted_ && trustRefused(r))
                dropTrust();
            else if (!trusted_)
                loadCaptcha();
            break;
        case ReportReply::Kind::Offline: offerZip(text("ui.report.offline", {{"detail", r.detail}})); break;
    }
}

void ReportWindow::offerZip(const QString& reason) {
    status_->setText(reason);
    const QFileDialog::Options opt = testMode_ ? (QFileDialog::DontUseNativeDialog | QFileDialog::DontConfirmOverwrite) : QFileDialog::Options();
    const QDateTime now = QDateTime::currentDateTime();
    QString path = QFileDialog::getSaveFileName(this, txt("ui.report.saveReport"), "construe-report-" + now.toString("yyyyMMdd-HHmmss") + ".zip",
                                                txt("ui.report.zipArchiveZip"), nullptr, opt);
    if (path.isEmpty()) return;
    if (!path.endsWith(".zip", Qt::CaseInsensitive)) path += ".zip";
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(reportZip(currentReport(), now)) < 0) {
        status_->setText(text("ui.report.saveFailed", {{"path", path}}));
        return;
    }
    f.close();
    status_->setText(text("ui.report.savedZip", {{"path", path}}));
    done();
    emit savedZip(path);
}

void ReportWindow::done() {
    const bool wasCrash = crash_;
    if (crash_ && marker_) clearCrashMarker(*marker_);
    marker_.reset();
    hide();
    crash_ = false;
    if (wasCrash) offerNextFailure();
}

void ReportWindow::offerNextFailure() {
    const QString dir = dataDir_;
    QTimer::singleShot(0, this, [this, dir] {
        if (crash_ || isVisible()) return;
        if (auto m = personFailureMarker(dir, QDateTime::currentDateTimeUtc())) openCrash(dir, *m);
    });
}

void ReportWindow::closeEvent(QCloseEvent* e) {
    const bool wasCrash = crash_;
    if (crash_ && marker_) clearCrashMarker(*marker_);
    crash_ = false;
    marker_.reset();
    if (wasCrash) offerNextFailure();
    if (reply_) reply_->abort();
    if (captchaReply_) {
        QNetworkReply* pending = captchaReply_;
        captchaReply_ = nullptr;
        pending->abort();
    }
    captchaTimer_.stop();
    QWidget::closeEvent(e);
}

}
