// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_widgets/symbol_field.h"

#include "app_widgets/messages.h"

#include <QAction>
#include <QFocusEvent>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QTimer>
#include <QToolButton>

namespace construe::app {

const std::vector<InscriptionSymbol>& inscriptionSymbols() {
    static const std::vector<InscriptionSymbol> v = {
        {"diameter", "\xE2\x8C\x80", "ui.symbol.diameter"},
        {"radius", "R", "ui.symbol.radius"},
        {"square", "\xE2\x96\xA1", "ui.symbol.square"},
        {"arc", "\xE2\x8C\x92", "ui.symbol.arc"},
        {"sphereDiameter", "S\xE2\x8C\x80", "ui.symbol.sphereDiameter"},
        {"sphereRadius", "SR", "ui.symbol.sphereRadius"},
        {"thread", "M", "ui.symbol.thread"},
        {"degree", "\xC2\xB0", "ui.symbol.degree"},
        {"minute", "\xE2\x80\xB2", "ui.symbol.minute"},
        {"second", "\xE2\x80\xB3", "ui.symbol.second"},
        {"plusMinus", "\xC2\xB1", "ui.symbol.plusMinus"},
        {"times", "\xC3\x97", "ui.symbol.times"},
        {"slope", "\xE2\x8C\xB3", "ui.symbol.slope"},
        {"taper", "\xE2\x8C\xB2", "ui.symbol.taper"},
    };
    return v;
}

void fillSymbolMenu(QMenu* menu, const std::function<void(const QString&)>& insert) {
    const auto& table = inscriptionSymbols();
    if (menu->actions().size() == qsizetype(table.size())) {
        for (qsizetype i = 0; i < menu->actions().size(); ++i)
            menu->actions()[i]->setText(QString::fromUtf8(table[size_t(i)].text) + "\t" + QString::fromUtf8(txt(table[size_t(i)].label)));
        return;
    }
    menu->clear();
    for (const auto& s : table) {
        const QString text = QString::fromUtf8(s.text);
        QAction* a = menu->addAction(text + "\t" + QString::fromUtf8(txt(s.label)));
        a->setObjectName(QString("symbol_") + s.id);
        a->setData(text);
        QObject::connect(a, &QAction::triggered, menu, [insert, text] { insert(text); });
    }
}

namespace {

QIcon arrowIcon(const QColor& color) {
    QPixmap pm(12, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    QPainterPath path;
    path.moveTo(2, 4);
    path.lineTo(10, 4);
    path.lineTo(6, 9);
    path.closeSubpath();
    p.drawPath(path);
    return QIcon(pm);
}

}

SymbolLineEdit::SymbolLineEdit(QWidget* parent) : QLineEdit(parent) {
    setProperty(INSCRIPTION_FIELD_PROPERTY, true);
    arrow_ = addAction(arrowIcon(palette().color(QPalette::Text)), QLineEdit::TrailingPosition);
    arrow_->setObjectName(SYMBOL_ARROW_NAME);
    arrow_->setToolTip(txt("ui.symbol.insertSymbol"));
    menu_ = new QMenu(this);
    menu_->setObjectName(SYMBOL_MENU_NAME);
    if (QToolButton* b = arrowButton()) {
        b->setObjectName(SYMBOL_ARROW_NAME);
        b->setFocusPolicy(Qt::NoFocus);
    }
    fillSymbolMenu(menu_, [this](const QString& s) { insertSymbol(s); });
    connect(arrow_, &QAction::triggered, this, &SymbolLineEdit::showMenu);
}

QToolButton* SymbolLineEdit::arrowButton() const {
    for (QToolButton* b : findChildren<QToolButton*>())
        if (b->defaultAction() == arrow_) return b;
    return nullptr;
}

void SymbolLineEdit::showMenu() {
    fillSymbolMenu(menu_, [this](const QString& s) { insertSymbol(s); });
    const QSize sz = menu_->sizeHint();
    menu_->exec(mapToGlobal(QPoint(width() - sz.width(), height())));
}

void SymbolLineEdit::insertSymbol(const QString& s) {
    setFocus(Qt::OtherFocusReason);
    insert(s);
    setModified(true);
    QTimer::singleShot(0, this, [this] { setFocus(Qt::PopupFocusReason); });
}

}
