// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_service/help_window.h"
#include "app_widgets/command_registry.h"

#include "app_widgets/messages.h"
#include "app_service/update_check.h"

#include <QTextCursor>
#include <QTextDocument>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QSplitter>
#include <QUrl>
#include <QVBoxLayout>

namespace construe::app {

QVariant HelpBrowser::loadResource(int type, const QUrl& name) {
    if (type == QTextDocument::ImageResource && name.scheme() == "icon") {
        auto it = icons.find(name.path());
        return it != icons.end() ? QVariant(it->second.pixmap(24, 24).toImage()) : QVariant();
    }
    return QTextBrowser::loadResource(type, name);
}

HelpWindow::HelpWindow(QWidget* parent, std::function<std::vector<HelpCommand>()> commands)
    : QWidget(parent, Qt::Window), commands_(std::move(commands)) {
    setObjectName("helpWindow");
    setWindowTitle(text("ui.help.title"));
    resize(1000, 700);
    auto* col = new QVBoxLayout(this);
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel(text("ui.help.language")));
    lang_ = new QComboBox;
    lang_->setObjectName("helpLanguage");
    lang_->addItem(QString::fromUtf8("Русский"), "ru");
    lang_->addItem("English", "en");
    setLanguage(construe::app::language());
    top->addWidget(lang_);
    top->addStretch(1);
    col->addLayout(top);
    auto* split = new QSplitter(Qt::Horizontal);
    split->setChildrenCollapsible(false);
    tree_ = new QTreeWidget;
    tree_->setObjectName("helpTree");
    tree_->setHeaderHidden(true);
    tree_->setColumnCount(1);
    view_ = new HelpBrowser;
    view_->setObjectName("helpTopic");
    view_->setOpenLinks(false);
    view_->setSearchPaths({helpDirectory()});
    split->addWidget(tree_);
    split->addWidget(view_);
    split->setStretchFactor(1, 1);
    split->setSizes({300, 700});
    col->addWidget(split, 1);
    auto* close = new QPushButton(text("ui.about.close"));
    close->setObjectName("helpClose");
    col->addWidget(close, 0, Qt::AlignRight);
    connect(close, &QPushButton::clicked, this, &QWidget::close);
    connect(lang_, &QComboBox::currentIndexChanged, this, [this] {
        fill();
        if (!openTopic(current_) && !topics_.empty()) openTopic(topics_.front().id);
    });
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it) {
        if (!it) return;
        if (it->childCount() > 0) it = it->child(0);
        openTopic(it->data(0, Qt::UserRole).toString());
    });
    connect(view_, &QTextBrowser::anchorClicked, this, &HelpWindow::followLink);
}

QString HelpWindow::language() const { return lang_->currentData().toString(); }

void HelpWindow::setLanguage(const QString& lang) {
    const int i = lang_->findData(lang);
    if (i >= 0) lang_->setCurrentIndex(i);
}

void HelpWindow::open(const QString& topic) {
    fill();
    if ((topic.isEmpty() || !openTopic(topic)) && !topics_.empty()) openTopic(topics_.front().id);
    show();
    raise();
    activateWindow();
}

bool HelpWindow::openGuideSection(const QString& sectionRu) {
    fill();
    subsection_.clear();
    const QString sec = guideSectionIn(sectionRu, language());
    const QString top = sec.section('.', 0, 0);
    const bool sub = sec.contains('.');
    for (const HelpTopic& t : topics_) {
        if (t.section != "guide" || !t.body.startsWith("## " + top + ". ")) continue;
        openTopic(t.id);
        if (sub) {
            for (const QString& line : t.body.split('\n'))
                if (line.startsWith("### " + sec + ". ")) {
                    subsection_ = line.mid(4).trimmed();
                    const QTextCursor at = view_->document()->find(subsection_);
                    if (!at.isNull()) {
                        view_->moveCursor(QTextCursor::End);
                        view_->setTextCursor(at);
                        view_->ensureCursorVisible();
                    }
                    break;
                }
        }
        show();
        raise();
        activateWindow();
        return true;
    }
    open();
    return false;
}

bool HelpWindow::openCommand(const QString& object) {
    fill();
    subsection_.clear();
    for (const HelpTopic& t : topics_) {
        if (t.section != "commands" || !t.body.contains("name=\"cmd-" + object + "\"")) continue;
        openTopic(t.id);
        view_->scrollToAnchor("cmd-" + object);
        show();
        raise();
        activateWindow();
        return true;
    }
    open();
    return false;
}

void HelpWindow::fill() {
    const QString lang = language();
    const QString md = helpGuide(lang);
    const auto cmds = commands_ ? commands_() : std::vector<HelpCommand>{};
    view_->icons.clear();
    for (const HelpCommand& c : cmds)
        if (!c.icon.isNull()) view_->icons[c.object] = c.icon;
    topics_ = helpTopics(md, cmds, lang);
    const QSignalBlocker block(tree_);
    tree_->clear();
    QTreeWidgetItem* guide = new QTreeWidgetItem(tree_, {text("ui.help.tabGuide")});
    guide->setData(0, Qt::UserRole + 1, "guide");
    QTreeWidgetItem* commands = new QTreeWidgetItem(tree_, {text("ui.help.tabCommands")});
    commands->setData(0, Qt::UserRole + 1, "commands");
    for (const HelpTopic& t : topics_) {
        auto* it = new QTreeWidgetItem(t.section == "guide" ? guide : commands, {t.title});
        it->setData(0, Qt::UserRole, t.id);
    }
    tree_->expandAll();
}

QTreeWidgetItem* HelpWindow::topicItem(const QString& id) const {
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = tree_->topLevelItem(i);
        for (int k = 0; k < top->childCount(); ++k)
            if (top->child(k)->data(0, Qt::UserRole).toString() == id) return top->child(k);
    }
    return nullptr;
}

bool HelpWindow::openTopic(const QString& id) {
    for (const HelpTopic& t : topics_) {
        if (t.id != id) continue;
        current_ = id;
        showTopic(t);
        if (QTreeWidgetItem* it = topicItem(id); it && tree_->currentItem() != it) {
            const QSignalBlocker block(tree_);
            tree_->setCurrentItem(it);
        }
        return true;
    }
    return false;
}

void HelpWindow::showTopic(const HelpTopic& t) {
    view_->document()->setBaseUrl(QUrl::fromLocalFile(helpDirectory() + "/"));
    if (t.markdown) view_->setMarkdown(t.body);
    else view_->setHtml(t.body);
}

void HelpWindow::followLink(const QUrl& url) {
    if (url.scheme() == "http" || url.scheme() == "https" || url.scheme() == "mailto") {
        openExternally(url);
        return;
    }
    const QString frag = url.fragment(QUrl::FullyDecoded);
    if (frag.isEmpty()) return;
    for (const HelpTopic& t : topics_)
        if (!t.anchor.isEmpty() && t.anchor == frag) {
            openTopic(t.id);
            return;
        }
}

}
