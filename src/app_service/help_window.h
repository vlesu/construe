// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_service/app_service_export.h"

#include "app_service/help_content.h"

#include <QComboBox>
#include <QIcon>
#include <QPushButton>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QWidget>

#include <functional>
#include <map>
#include <vector>

namespace construe::app {

class CONSTRUE_APP_SERVICE_API HelpBrowser : public QTextBrowser {
public:
    QVariant loadResource(int type, const QUrl& name) override;
    std::map<QString, QIcon> icons;
};

class CONSTRUE_APP_SERVICE_API HelpWindow : public QWidget {
    Q_OBJECT
public:
    HelpWindow(QWidget* parent, std::function<std::vector<HelpCommand>()> commands);
    void open(const QString& topic = QString());
    void setLanguage(const QString& lang);
    QString language() const;
    bool openTopic(const QString& id);
    bool openGuideSection(const QString& sectionRu);
    bool openCommand(const QString& object);
    QString currentSubsection() const { return subsection_; }
    QString currentTopic() const { return current_; }
    const std::vector<HelpTopic>& topics() const { return topics_; }
    QTreeWidget* tree() const { return tree_; }
    QTextBrowser* topicView() const { return view_; }
    QTreeWidgetItem* topicItem(const QString& id) const;

private:
    void fill();
    void showTopic(const HelpTopic& t);
    void followLink(const QUrl& url);

    std::function<std::vector<HelpCommand>()> commands_;
    std::vector<HelpTopic> topics_;
    QString current_;
    QString subsection_;
    QComboBox* lang_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    HelpBrowser* view_ = nullptr;
};

}
