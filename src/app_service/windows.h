// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "api_reconstruct/reconstruct_types.h"
#include "app_service/app_service_export.h"
#include "io_mesh/exchange_report.h"
#include "library/standards.h"

#include <QString>

#include <functional>
#include <optional>
#include <string>
#include <vector>

class QObject;
class QWidget;

namespace construe::app_widgets {
class AppSettings;
}

namespace construe::app_service {

using AvailabilitySource = std::function<std::vector<library::SystemAvailability>()>;

class CONSTRUE_APP_SERVICE_API SettingsWindow {
public:
    enum Section { Basic = 0, General = 1, Files = 2, Drawings = 3, Library = 4, Agents = 5 };
    virtual ~SettingsWindow();
    virtual QWidget* widget() const = 0;
    virtual void showSection(int section) = 0;
    virtual bool showSetting(const std::string& key) = 0;
    virtual void resetView() = 0;
    virtual void setResetLayout(std::function<void()> requested) = 0;
    virtual void setAvailabilitySource(AvailabilitySource source) = 0;
    virtual void setAgentsPage(QWidget* page, std::function<void()> refresh) = 0;
};
CONSTRUE_APP_SERVICE_API SettingsWindow* createSettingsWindow(app_widgets::AppSettings& settings, bool testMode,
                                                              QWidget* parent);

class CONSTRUE_APP_SERVICE_API InitialSetupWindow {
public:
    virtual ~InitialSetupWindow();
    virtual QWidget* widget() const = 0;
    virtual void setAvailabilitySource(AvailabilitySource source) = 0;
    virtual void setClosed(std::function<void()> closed) = 0;
};
CONSTRUE_APP_SERVICE_API InitialSetupWindow* createInitialSetupWindow(app_widgets::AppSettings& settings, QWidget* parent);

struct ReportDocument {
    std::string name;
    std::string text;
    std::string path;
};
struct RecoveryCopy {
    std::string path;
    std::string original;
};
struct ReportHooks {
    QWidget* snapshotSource = nullptr;
    std::function<ReportDocument()> document;
    std::function<std::optional<RecoveryCopy>(const std::string& dataDir, long long pid)> recoveryCopy;
};
class CONSTRUE_APP_SERVICE_API ReportWindow {
public:
    virtual ~ReportWindow();
    virtual QWidget* widget() const = 0;
    virtual void openManual(const std::string& dataDir) = 0;
    virtual void openFailureReport(const std::string& dataDir) = 0;
    virtual void setSent(std::function<void(const std::string& id)> sent) = 0;
    virtual void setSavedZip(std::function<void(const std::string& path)> saved) = 0;
};
CONSTRUE_APP_SERVICE_API ReportWindow* createReportWindow(app_widgets::AppSettings& settings, ReportHooks hooks, bool testMode,
                                                          QWidget* parent);
CONSTRUE_APP_SERVICE_API void setFailureNotice(ReportWindow& w, std::function<void(const std::string& text)> notice);

class CONSTRUE_APP_SERVICE_API AboutWindow {
public:
    virtual ~AboutWindow();
    virtual QWidget* widget() const = 0;
    virtual void open(const std::string& glText) = 0;
};
CONSTRUE_APP_SERVICE_API AboutWindow* createAboutWindow(QWidget* parent);

struct HelpCommand {
    std::string object;
    std::string label;
    std::string tooltip;
    std::string group;
    const QObject* iconSource = nullptr;
};
class CONSTRUE_APP_SERVICE_API HelpWindow {
public:
    virtual ~HelpWindow();
    virtual QWidget* widget() const = 0;
    virtual void open(const std::string& topic = {}) = 0;
    virtual void setLanguage(const std::string& lang) = 0;
    virtual bool openGuideSection(const std::string& sectionRu) = 0;
    virtual bool openCommand(const std::string& object) = 0;
};
CONSTRUE_APP_SERVICE_API HelpWindow* createHelpWindow(QWidget* parent,
                                                      std::function<std::vector<HelpCommand>()> commands);
CONSTRUE_APP_SERVICE_API QString helpCurrentTopic(const HelpWindow& h);
CONSTRUE_APP_SERVICE_API QString helpFirstTopic(const HelpWindow& h);
CONSTRUE_APP_SERVICE_API QString helpCurrentTitle(const HelpWindow& h);
CONSTRUE_APP_SERVICE_API QString helpCurrentSubsection(const HelpWindow& h);
CONSTRUE_APP_SERVICE_API QString helpTopicHtml(const HelpWindow& h);

struct CONSTRUE_APP_SERVICE_API RecoveryEntry {
    RecoveryEntry();
    ~RecoveryEntry();
    std::string document, path, time;
    long long size = 0;
    bool old = false;
    long long pid = 0;
    int window = 0;
};
class CONSTRUE_APP_SERVICE_API RecoveryListWindow {
public:
    virtual ~RecoveryListWindow();
    virtual QWidget* widget() const = 0;
    virtual void addEntry(const RecoveryEntry& entry) = 0;
    virtual void setRestore(std::function<void(long long pid, int window)> restore) = 0;
    virtual void setRemove(std::function<void(long long pid, int window)> remove) = 0;
    virtual void setRemoveAll(std::function<void()> removeAll) = 0;
};
CONSTRUE_APP_SERVICE_API RecoveryListWindow* createRecoveryListWindow(QWidget* parent);

enum class UpdateAction { RunInstaller, OpenDiskImage, RestartAppImage, OpenPage };
enum class LaunchResult { Launched, Failed, Unsupported };
class CONSTRUE_APP_SERVICE_API UpdateWindow {
public:
    virtual ~UpdateWindow();
    virtual QWidget* widget() const = 0;
    virtual bool checkIfDue(app_widgets::AppSettings& settings) = 0;
    virtual bool checkNow(app_widgets::AppSettings& settings) = 0;
    virtual void installNotStarted(const std::string& message) = 0;
    virtual void setInstallReady(std::function<void(const std::string& path)> ready) = 0;
    virtual void setRestartRequested(std::function<void(const std::string& path)> restart) = 0;
    virtual void setDownloadDirForTest(const std::string& dir) = 0;
    virtual void setSaveDirForTest(const std::string& dir) = 0;
};
CONSTRUE_APP_SERVICE_API UpdateWindow* createUpdateWindow(QWidget* parent);
CONSTRUE_APP_SERVICE_API std::optional<UpdateAction> installAction();
CONSTRUE_APP_SERVICE_API LaunchResult runUpdateAction(UpdateAction action, const std::string& path);

class CONSTRUE_APP_SERVICE_API ExchangeReportWindow {
public:
    virtual ~ExchangeReportWindow();
    virtual QWidget* widget() const = 0;
    virtual void open(const std::string& title, const std::vector<exchange::ReportEntry>& entries) = 0;
};
CONSTRUE_APP_SERVICE_API ExchangeReportWindow* createExchangeReportWindow(QWidget* parent);

class CONSTRUE_APP_SERVICE_API RecReportWindow {
public:
    virtual ~RecReportWindow();
    virtual QWidget* widget() const = 0;
    virtual void open(const std::string& title, const api::ReconstructReport& report,
                      const std::function<std::string(const std::string&, const std::string&)>& featureName,
                      const std::function<std::string(const std::string&)>& elementName) = 0;
    virtual void setPartRequested(std::function<void(const std::string& part)> requested) = 0;
    virtual void setFacesRequested(
        std::function<void(const std::string& part, const std::vector<std::string>& faces)> requested) = 0;
};
CONSTRUE_APP_SERVICE_API RecReportWindow* createRecReportWindow(QWidget* parent);

class CONSTRUE_APP_SERVICE_API DocumentSettingsPanel {
public:
    virtual ~DocumentSettingsPanel();
    virtual QWidget* widget() const = 0;
    virtual void load(const std::string& lengthUnit, const std::string& angleUnit, double gridStepMm) = 0;
    virtual std::string lengthUnit() const = 0;
    virtual std::string angleUnit() const = 0;
    virtual std::optional<double> gridStepMm() const = 0;
    virtual void setDone(std::function<void()> accepted, std::function<void()> cancelled) = 0;
};
CONSTRUE_APP_SERVICE_API DocumentSettingsPanel* createDocumentSettingsPanel(QWidget* parent = nullptr);

}
