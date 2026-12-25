// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/settings.h"
#include "app_service/startup.h"
#include "app_service/windows.h"

#include <QTextBrowser>

#include "app_widgets/app_settings_api.h"
#include "app_widgets/messages.h"
#include "app_service/about_window.h"
#include "app_service/app_settings_window.h"
#include "app_service/basic_settings_fields.h"
#include "app_service/crash_handler.h"
#include "app_service/fcstd_report.h"
#include "app_service/hang_watchdog.h"
#include "app_service/help_content.h"
#include "app_service/help_window.h"
#include "app_service/initial_setup.h"
#include "app_service/initial_setup_window.h"
#include "app_service/problem_report.h"
#include "app_service/rec_report.h"
#include "app_service/report_window.h"
#include "app_service/settings_pages.h"
#include "app_service/settings_panel.h"
#include "app_service/update_check.h"
#include "app_service/update_window.h"

#include <QByteArray>
#include <QDateTime>
#include <QFileInfo>
#include <QIcon>
#include <QLocale>
#include <QObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QWidget>

#include <cmath>
#include <set>

#include <utility>

namespace construe::app_service {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }
std::string s(const QString& t) { return t.toStdString(); }

template <class F>
void call(const F& f) {
    if (f) f();
}

static_assert(int(app::UpdateAction::OpenPage) == int(UpdateAction::OpenPage));
static_assert(int(app::LaunchResult::Unsupported) == int(LaunchResult::Unsupported));

}

void setPortableMode(bool portable) { app::setPortableMode(portable); }
void installLogFile(const std::string& dataDir) { app::installLogFile(q(dataDir)); }
void installCrashHandler(const std::string& dataDir) { app::installCrashHandler(q(dataDir)); }
bool setReportTrustToken(app_widgets::AppSettings& settings, const std::string& token) {
    return app::setReportTrustToken(settings, q(token));
}

HangWatchdog::~HangWatchdog() = default;

namespace {

class WatchdogImpl final : public HangWatchdog {
public:
    WatchdogImpl(const std::string& dataDir, int limitMs, std::function<void()> hangEnded)
        : w_(q(dataDir), limitMs) {
        w_.onHangEnded = std::move(hangEnded);
    }
    int hangs() const override { return w_.hangs(); }

private:
    app::HangWatchdog w_;
};

}

int hangLimitMs() { return app::HANG_LIMIT_S * 1000; }
std::unique_ptr<HangWatchdog> startHangWatchdog(const std::string& dataDir, int limitMs,
                                                std::function<void()> hangEnded) {
    return std::make_unique<WatchdogImpl>(dataDir, limitMs, std::move(hangEnded));
}

StartupMarker writeStartupFailure(const std::string& dataDir, const StartupFailure& failure) {
    app::CrashMarker m;
    m.pid = failure.pid;
    m.started = q(failure.started);
    m.kind = "startup";
    m.text = q(failure.text);
    m.version = app::reportVersion();
    for (const auto& a : failure.args) m.args << q(a);
    m.file = app::failureMarkerPath(q(dataDir), "startup", m.pid);
    const bool ok = app::writeFailureMarker(q(dataDir), m);
    return {ok, s(m.file)};
}

int initialSetupVersion() { return app::initialSetupContentVersion(); }
bool initialSetupNeeded(const app_widgets::AppSettings& settings, int contentVersion) {
    return app::initialSetupNeeded(settings, contentVersion);
}
void applyInitialSetupDefaults(app_widgets::AppSettings& settings, int territory) {
    app::applyInitialSetupValues(settings, app::initialSetupValues(settings, QLocale::Territory(territory)));
}
void recordInitialSetupDone(app_widgets::AppSettings& settings, int contentVersion) {
    app::recordInitialSetupDone(settings, contentVersion);
}
std::string effectiveLengthUnit(const app_widgets::AppSettings& settings) { return s(app::effectiveLengthUnit(settings)); }
NewDrawingFields newDrawingDefinition(const std::string& standard, const std::string& projection) {
    auto f = app::newDrawingDefinition(q(standard), q(projection));
    return {std::move(f.standard), std::move(f.projection)};
}

void setSettingLinkOpener(SettingLinkOpener opener, const void* owner) {
    if (!opener) {
        app::setSettingLinkOpener({}, owner);
        return;
    }
    app::setSettingLinkOpener([opener = std::move(opener)](const QString& key) { opener(s(key)); }, owner);
}
const void* settingLinkOwner() { return app::settingLinkOwner(); }
void enableSettingLinks(QLabel* label) { app::enableSettingLinks(label); }

std::string unitsStatusText(const std::string& lengthUnit, const std::string& angleUnit) {
    return s(app::unitsStatusText(lengthUnit, angleUnit));
}
std::string cleanCommandLabel(const std::string& label) { return s(app::cleanCommandLabel(q(label))); }

int updateStartDelayMs() { return app::UPDATE_START_DELAY_MS; }
bool updateUrlOverridden() { return app::updateUrlOverridden(); }
std::string runningAppImage() { return s(QString::fromLocal8Bit(qgetenv(app::APPIMAGE_ENV))); }

SettingsWindow::~SettingsWindow() = default;
InitialSetupWindow::~InitialSetupWindow() = default;
ReportWindow::~ReportWindow() = default;
AboutWindow::~AboutWindow() = default;
HelpWindow::~HelpWindow() = default;
UpdateWindow::~UpdateWindow() = default;
ExchangeReportWindow::~ExchangeReportWindow() = default;
RecReportWindow::~RecReportWindow() = default;
DocumentSettingsPanel::~DocumentSettingsPanel() = default;

namespace {

template <class Api, class W>
class Impl : public QObject, public Api {
public:
    explicit Impl(W* w) : QObject(w), w_(w) {}
    QWidget* widget() const override { return w_; }

protected:
    W* w_;
};

class SettingsImpl final : public Impl<SettingsWindow, app::AppSettingsWindow> {
public:
    using Impl::Impl;
    void showSection(int section) override { w_->showSection(section); }
    bool showSetting(const std::string& key) override { return w_->showSetting(q(key)); }
    void resetView() override { w_->resetView(); }
    void setResetLayout(std::function<void()> requested) override {
        disconnect(w_, &app::AppSettingsWindow::resetLayoutRequested, this, nullptr);
        connect(w_, &app::AppSettingsWindow::resetLayoutRequested, this, [f = std::move(requested)] { call(f); });
    }
    void setAvailabilitySource(AvailabilitySource source) override {
        w_->basicFields()->setAvailabilitySource(std::move(source));
    }
    void setAgentsPage(QWidget* page, std::function<void()> refresh) override {
        w_->setAgentsPage(page, std::move(refresh));
    }
};

class InitialSetupImpl final : public Impl<InitialSetupWindow, app::InitialSetupWindow> {
public:
    using Impl::Impl;
    void setAvailabilitySource(AvailabilitySource source) override {
        w_->fields()->setAvailabilitySource(std::move(source));
    }
    void setClosed(std::function<void()> closed) override {
        disconnect(w_, &app::InitialSetupWindow::closed, this, nullptr);
        connect(w_, &app::InitialSetupWindow::closed, this, [f = std::move(closed)] { call(f); });
    }
};

constexpr int FAILURE_POLL_MS = 500;

int hangSeconds(const app::CrashMarker& m) {
    static const QRegularExpression number(R"(([0-9]+(?:\.[0-9]+)?) s\b)");
    const auto match = number.match(m.text);
    return match.hasMatch() ? int(std::lround(match.captured(1).toDouble())) : app::HANG_LIMIT_S;
}

class ReportImpl final : public Impl<ReportWindow, app::ReportWindow> {
public:
    explicit ReportImpl(app::ReportWindow* w) : Impl(w) {
        poll_.setInterval(FAILURE_POLL_MS);
        connect(&poll_, &QTimer::timeout, this, [this] { check(); });
    }
    void openManual(const std::string& dataDir) override { w_->openManual(q(dataDir)); }
    void openFailureReport(const std::string& dataDir) override {
        dataDir_ = q(dataDir);
        check();
    }
    void setNotice(std::function<void(const std::string&)> notice) { notice_ = std::move(notice); }
    void setSent(std::function<void(const std::string&)> sent) override {
        disconnect(w_, &app::ReportWindow::sent, this, nullptr);
        connect(w_, &app::ReportWindow::sent, this, [f = std::move(sent)](const QString& id) {
            if (f) f(s(id));
        });
    }
    void setSavedZip(std::function<void(const std::string&)> saved) override {
        disconnect(w_, &app::ReportWindow::savedZip, this, nullptr);
        connect(w_, &app::ReportWindow::savedZip, this, [f = std::move(saved)](const QString& p) {
            if (f) f(s(p));
        });
    }

private:
    void notice(const QString& t) {
        if (notice_) notice_(s(t));
    }
    bool failureShown() const { return w_->crashMode() && w_->isVisible(); }
    void check() {
        if (dataDir_.isEmpty()) return;
        for (const auto& r : app::takeAgentReportsSent(dataDir_)) notice(app::text("ui.report.sentByAgent", {{"id", r.id}}));
        if (failureShown() && w_->failureMarker() && !QFileInfo::exists(w_->failureMarker()->file)) w_->close();
        const QDateTime now = QDateTime::currentDateTimeUtc();
        bool waiting = false;
        for (const auto& m : app::readCrashMarkers(dataDir_)) {
            if (app::failureForPerson(m, now)) continue;
            waiting = true;
            if (announced_.insert(m.file).second)
                notice(m.kind == "hang" ? app::text("ui.report.agentHang", {{"seconds", QString::number(hangSeconds(m))}})
                                        : app::text("ui.report.agentCrash"));
        }
        if (!failureShown())
            if (auto m = app::personFailureMarker(dataDir_, now)) w_->openCrash(dataDir_, *m);
        if (waiting || failureShown()) {
            if (!poll_.isActive()) poll_.start();
        } else {
            poll_.stop();
        }
    }

    QString dataDir_;
    QTimer poll_;
    std::set<QString> announced_;
    std::function<void(const std::string&)> notice_;
};

class AboutImpl final : public Impl<AboutWindow, app::AboutWindow> {
public:
    using Impl::Impl;
    void open(const std::string& glText) override { w_->open(q(glText)); }
};

class HelpImpl final : public Impl<HelpWindow, app::HelpWindow> {
public:
    using Impl::Impl;
    void open(const std::string& topic) override { w_->open(q(topic)); }
    void setLanguage(const std::string& lang) override { w_->setLanguage(q(lang)); }
    bool openGuideSection(const std::string& sectionRu) override { return w_->openGuideSection(q(sectionRu)); }
    bool openCommand(const std::string& object) override { return w_->openCommand(q(object)); }
};

class UpdateImpl final : public Impl<UpdateWindow, app::UpdateWindow> {
public:
    using Impl::Impl;
    bool checkIfDue(app_widgets::AppSettings& settings) override {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        if (!app::updateCheckDue(settings.value(app::UPDATE_LAST_CHECK_KEY).toString(), now)) return false;
        return record(settings, w_->check(false), now);
    }
    bool checkNow(app_widgets::AppSettings& settings) override {
        return record(settings, w_->check(true), QDateTime::currentDateTimeUtc());
    }
    void installNotStarted(const std::string& message) override { w_->installNotStarted(q(message)); }
    void setInstallReady(std::function<void(const std::string&)> ready) override {
        disconnect(w_, &app::UpdateWindow::installReady, this, nullptr);
        connect(w_, &app::UpdateWindow::installReady, this, [f = std::move(ready)](const QString& p) {
            if (f) f(s(p));
        });
    }
    void setRestartRequested(std::function<void(const std::string&)> restart) override {
        disconnect(w_, &app::UpdateWindow::restartRequested, this, nullptr);
        connect(w_, &app::UpdateWindow::restartRequested, this, [f = std::move(restart)](const QString& p) {
            if (f) f(s(p));
        });
    }
    void setDownloadDirForTest(const std::string& dir) override { w_->setDownloadDirForTest(q(dir)); }
    void setSaveDirForTest(const std::string& dir) override { w_->setSaveDirForTest(q(dir)); }

private:
    static bool record(app_widgets::AppSettings& settings, bool started, const QDateTime& now) {
        if (started) settings.set(app::UPDATE_LAST_CHECK_KEY, app::updateCheckStamp(now));
        return started;
    }
};

class ExchangeReportImpl final : public Impl<ExchangeReportWindow, app::FcstdReportWindow> {
public:
    using Impl::Impl;
    void open(const std::string& title, const std::vector<exchange::ReportEntry>& entries) override {
        w_->open(q(title), entries);
    }
};

class RecReportImpl final : public Impl<RecReportWindow, app::RecReportWindow> {
public:
    using Impl::Impl;
    void open(const std::string& title, const api::ReconstructReport& report,
              const std::function<std::string(const std::string&, const std::string&)>& featureName,
              const std::function<std::string(const std::string&)>& elementName) override {
        const auto feature = [&](const std::string& part, const std::string& id) {
            return featureName ? q(featureName(part, id)) : q(id);
        };
        const auto element = [&](const std::string& id) { return elementName ? q(elementName(id)) : q(id); };
        w_->open(q(title), app::recReportRows(report, feature, element));
    }
    void setPartRequested(std::function<void(const std::string&)> requested) override {
        disconnect(w_, &app::RecReportWindow::partRequested, this, nullptr);
        connect(w_, &app::RecReportWindow::partRequested, this, [f = std::move(requested)](const QString& part) {
            if (f) f(s(part));
        });
    }
    void setFacesRequested(
        std::function<void(const std::string&, const std::vector<std::string>&)> requested) override {
        disconnect(w_, &app::RecReportWindow::facesRequested, this, nullptr);
        connect(w_, &app::RecReportWindow::facesRequested, this,
                [f = std::move(requested)](const QString& part, const std::vector<std::string>& faces) {
                    if (f) f(s(part), faces);
                });
    }
};

class DocumentSettingsImpl final : public Impl<DocumentSettingsPanel, app::SettingsPanel> {
public:
    using Impl::Impl;
    void load(const std::string& lengthUnit, const std::string& angleUnit, double gridStepMm) override {
        w_->load(lengthUnit, angleUnit, gridStepMm);
    }
    std::string lengthUnit() const override { return w_->lengthUnit(); }
    std::string angleUnit() const override { return w_->angleUnit(); }
    std::optional<double> gridStepMm() const override { return w_->gridStepMm(); }
    void setDone(std::function<void()> accepted, std::function<void()> cancelled) override {
        disconnect(w_, &app::SettingsPanel::accepted, this, nullptr);
        disconnect(w_, &app::SettingsPanel::cancelled, this, nullptr);
        connect(w_, &app::SettingsPanel::accepted, this, [f = std::move(accepted)] { call(f); });
        connect(w_, &app::SettingsPanel::cancelled, this, [f = std::move(cancelled)] { call(f); });
    }
};

}

SettingsWindow* createSettingsWindow(app_widgets::AppSettings& settings, bool testMode, QWidget* parent) {
    return new SettingsImpl(new app::AppSettingsWindow(settings, testMode, parent));
}

InitialSetupWindow* createInitialSetupWindow(app_widgets::AppSettings& settings, QWidget* parent) {
    return new InitialSetupImpl(new app::InitialSetupWindow(settings, parent));
}

ReportWindow* createReportWindow(app_widgets::AppSettings& settings, ReportHooks hooks, bool testMode, QWidget* parent) {
    app::ReportWindow::Hooks h;
    if (QWidget* source = hooks.snapshotSource) h.grabMainWindow = [source] { return source->grab().toImage(); };
    if (hooks.document)
        h.documentFiles = [document = std::move(hooks.document)](int room) {
            const ReportDocument d = document();
            return app::reportDocumentFiles(q(d.name), QByteArray::fromStdString(d.text), q(d.path), room);
        };
    if (hooks.recoveryCopy)
        h.recoveryCopy = [copy = std::move(hooks.recoveryCopy)](const QString& dataDir,
                                                                 qint64 pid) -> std::optional<std::pair<QString, QString>> {
            const auto c = copy(s(dataDir), pid);
            if (!c) return std::nullopt;
            return std::pair{q(c->path), q(c->original)};
        };
    return new ReportImpl(new app::ReportWindow(settings, std::move(h), testMode, parent));
}

void setFailureNotice(ReportWindow& w, std::function<void(const std::string&)> notice) {
    if (auto* r = dynamic_cast<ReportImpl*>(&w)) r->setNotice(std::move(notice));
}

AboutWindow* createAboutWindow(QWidget* parent) { return new AboutImpl(new app::AboutWindow(parent)); }

HelpWindow* createHelpWindow(QWidget* parent, std::function<std::vector<HelpCommand>()> commands) {
    auto list = [commands = std::move(commands)] {
        std::vector<app::HelpCommand> out;
        if (!commands) return out;
        for (const HelpCommand& c : commands()) {
            const QIcon icon = c.iconSource ? c.iconSource->property("icon").value<QIcon>() : QIcon();
            out.push_back({q(c.object), q(c.label), q(c.tooltip), icon, q(c.group)});
        }
        return out;
    };
    return new HelpImpl(new app::HelpWindow(parent, std::move(list)));
}

namespace {
const app::HelpWindow* helpImpl(const HelpWindow& h) { return qobject_cast<const app::HelpWindow*>(h.widget()); }
}

QString helpCurrentTopic(const HelpWindow& h) {
    const auto* w = helpImpl(h);
    return w ? w->currentTopic() : QString();
}
QString helpFirstTopic(const HelpWindow& h) {
    const auto* w = helpImpl(h);
    return w && !w->topics().empty() ? w->topics().front().id : QString();
}
QString helpCurrentTitle(const HelpWindow& h) {
    const auto* w = helpImpl(h);
    if (!w) return {};
    for (const auto& t : w->topics())
        if (t.id == w->currentTopic()) return t.title;
    return {};
}
QString helpCurrentSubsection(const HelpWindow& h) {
    const auto* w = helpImpl(h);
    return w ? w->currentSubsection() : QString();
}
QString helpTopicHtml(const HelpWindow& h) {
    const auto* w = helpImpl(h);
    return w && w->topicView() ? w->topicView()->toHtml() : QString();
}

UpdateWindow* createUpdateWindow(QWidget* parent) { return new UpdateImpl(new app::UpdateWindow(parent)); }

std::optional<UpdateAction> installAction() {
    const auto a = app::installAction(app::packageFormat());
    if (!a) return std::nullopt;
    return UpdateAction(int(*a));
}

LaunchResult runUpdateAction(UpdateAction action, const std::string& path) {
    return LaunchResult(int(app::runUpdateAction(app::UpdateAction(int(action)), q(path))));
}

ExchangeReportWindow* createExchangeReportWindow(QWidget* parent) {
    return new ExchangeReportImpl(new app::FcstdReportWindow(parent));
}

RecReportWindow* createRecReportWindow(QWidget* parent) {
    return new RecReportImpl(new app::RecReportWindow(parent));
}

DocumentSettingsPanel* createDocumentSettingsPanel(QWidget* parent) {
    return new DocumentSettingsImpl(new app::SettingsPanel(parent));
}

}
