// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_features/app_features_export.h"
#include "app_widgets/confirm_why_api.h"
#include "app_widgets/pick_target.h"

#include <QPointer>
#include <QPushButton>
#include <QString>
#include <QVector3D>
#include <QWidget>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace construe::app_widgets {
class ConfirmWhy;
}

namespace construe::app {

class CONSTRUE_APP_FEATURES_API CommandPanel : public QWidget {
    Q_OBJECT
public:
    using QWidget::QWidget;
    ~CommandPanel() override;

    enum class PickOutcome { NotTaken, Taken, Refused };

    using Picker = std::function<PickOutcome(const PickTarget&, const std::optional<QVector3D>&)>;
    virtual PickOutcome pickView(const PickTarget& t, const std::optional<QVector3D>& at);
    void setPicker(Picker p);

    virtual std::vector<PickTarget::Kind> fieldKinds() const { return {}; }
    virtual bool takesEdgeChains() const { return false; }
    virtual std::optional<bool> edgeTaken(const std::string& name) const {
        (void)name;
        return std::nullopt;
    }
    virtual QString needed() const { return prompt(); }
    virtual QString prompt() const { return {}; }
    virtual bool canAccept() const { return true; }
    virtual QString whyNotAccept() const { return needed(); }
    void setAcceptButton(QPushButton* ok, std::optional<QString> availableTip = std::nullopt);
    QPushButton* acceptButton() const;
    void refreshAccept();
    virtual std::vector<ConfirmBlocker> blockers() const { return {{nullptr, whyNotAccept()}}; }
    std::vector<ConfirmBlocker> acceptBlockers() const;
    QString notAcceptTip() const;
    void touchAllFields();
    void untouchFields();
    app_widgets::ConfirmWhy* confirmWhy() const;

    virtual bool showsPicks() const { return false; }
    virtual std::vector<PickTarget> selectedTargets() const { return {}; }
    virtual std::vector<std::string> selectedRefs() const { return {}; }
    void rememberTarget(const std::string& ref, const PickTarget& t);
    std::optional<PickTarget> rememberedTarget(const std::string& ref) const;
    virtual void left();

private:
    Picker picker_;
    QPointer<QPushButton> ok_;
    app_widgets::ConfirmWhy* why_ = nullptr;
    QPointer<QObject> whyObject_;
    std::optional<QString> availableTip_;
    std::map<std::string, PickTarget> targets_;
};

}
