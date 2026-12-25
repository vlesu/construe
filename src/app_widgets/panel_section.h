// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_widgets/app_widgets_export.h"

#include <QFormLayout>
#include <QPointer>
#include <QScrollArea>
#include <QWidget>

#include <functional>
#include <initializer_list>
#include <utility>
#include <vector>

class QHBoxLayout;
class QLabel;
class QToolButton;

namespace construe::app {

class CONSTRUE_APP_WIDGETS_API PanelSection : public QWidget {
    Q_OBJECT
public:
    PanelSection(const QString& name, const QString& title, QWidget* parent = nullptr);
    QFormLayout* form() const { return form_; }
    QToolButton* header() const { return header_; }
    QString title() const { return title_; }
    void setTitle(const QString& title);
    void retranslate(const QString& from, const QString& to);
    static constexpr const char* HEADER_PROPERTY = "construePanelSectionHeader";
    bool expanded() const { return expanded_; }
    void setExpanded(bool on);
    void setAvailable(bool on);
    bool available() const { return available_; }
    void setOpensWhenShown(bool on) { opensWhenShown_ = on; }
    void beginOpening() { opening_ = true; }
    void endOpening();
    void captureDefaults();
    bool defaultsCaptured() const { return captured_; }
    bool isSet() const;
    void setSetTest(std::function<bool()> test) { setTest_ = std::move(test); }
    bool hasError() const;
    void refreshMarks();
    void addHeaderWidget(QWidget* w, int stretch = 0);
    QLabel* setMark() const { return setMark_; }
    QLabel* errorMark() const { return errorMark_; }

signals:
    void expandedChanged(bool on);

protected:
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    QString title_;
    QToolButton* header_;
    QLabel* setMark_;
    QLabel* errorMark_;
    QHBoxLayout* head_;
    QWidget* body_;
    QFormLayout* form_;
    bool expanded_ = false;
    bool available_ = true;
    bool opensWhenShown_ = false;
    bool opening_ = false;
    bool captured_ = false;
    bool error_ = false;
    bool armed_ = true;
    bool refreshQueued_ = false;
    std::vector<std::pair<QPointer<QWidget>, QString>> defaults_;
    std::function<bool()> setTest_;
    std::vector<QWidget*> inputs() const;
    void watch();
    void queueRefresh();
    void updateHeader();
    void updateShown();
};

CONSTRUE_APP_WIDGETS_API QString panelInputValue(const QWidget* w);

class CONSTRUE_APP_WIDGETS_API PanelForm : public QFormLayout {
    Q_OBJECT
public:
    explicit PanelForm(QWidget* parent = nullptr);
    PanelSection* addSection(const QString& name, const QString& title, PanelSection* in = nullptr);
    void moveToSection(PanelSection* section, std::initializer_list<QWidget*> rows);
    void setRowVisible(QWidget* field, bool on);
    void setRowVisible(QLayout* field, bool on);
    void setRowVisible(int row, bool on) { QFormLayout::setRowVisible(row, on); }
    void setRowVisibleOf(QWidget* inside, bool on);
    QWidget* labelForField(QWidget* field) const;
    QWidget* labelForField(QLayout* field) const;
    QFormLayout* formOf(const QObject* field) const;
    const std::vector<PanelSection*>& sections() const { return sections_; }
    PanelSection* sectionOf(const QObject* field) const;
    void collapseSections();
    void endOpening();
    void captureSectionDefaults(bool force = true);

private:
    std::vector<PanelSection*> sections_;
    void holderOf(const QWidget* w, QFormLayout*& form, int& row, const PanelSection* skip = nullptr) const;
};

class CONSTRUE_APP_WIDGETS_API PanelScroll : public QScrollArea {
    Q_OBJECT
public:
    explicit PanelScroll(QWidget* content, QWidget* parent = nullptr);
    QSize minimumSizeHint() const override;
    QSize sizeHint() const override;
};

}
