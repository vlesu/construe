// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/feature_tree.h"

#include "app_features/panel_model.h"

#include "app_widgets/messages.h"
#include "app_widgets/theme.h"
#include "app_features/tree_search.h"
#include "app_features/tree_search_bar.h"
#include "api/core.h"
#include "doc/document_io.h"
#include "doc/model.h"
#include "doc/naming.h"
#include "doc/unknown_fields.h"

#include <QFont>
#include <QLineEdit>
#include <QResizeEvent>
#include <QToolButton>
#include <QTreeWidgetItemIterator>

namespace construe::app {

void FeatureTree::createSearchField() {
    auto* field = new TreeSearchField(this);
    searchField_ = field;
    searchField_->setObjectName("treeSearch");
    field->setMagnifier(true);
    searchField_->setToolTip(text("ui.tree.search"));
    searchField_->setAccessibleName(text("ui.tree.search"));
    searchField_->setClearButtonEnabled(true);
    connect(searchField_, &QLineEdit::textChanged, this, [this](const QString& q) { setSearch(q); });
    collapseButton_ = createCollapseTreeButton("treeCollapseAll", this);
    connect(collapseButton_, &QToolButton::clicked, this, [this] { collapseAll(); });
    keepScrollBarInViewport(this);
    placeSearchField();
}

void FeatureTree::placeSearchField() {
    if (!searchField_ || !collapseButton_) return;
    const int h = searchField_->sizeHint().height();
    setViewportMargins(0, h + 2, 0, 0);
    const QRect r = contentsRect();
    const int b = indentation();
    collapseButton_->setGeometry(r.left(), r.top(), b, h);
    searchField_->setGeometry(r.left() + b, r.top(), r.width() - b, h);
}

int FeatureTree::collapseAll() { return collapseTreeToTopLevel(this); }

void FeatureTree::resizeEvent(QResizeEvent* e) {
    QTreeWidget::resizeEvent(e);
    placeSearchField();
}

void FeatureTree::setSearch(const QString& query) {
    if (searchField_ && searchField_->text() != query) {
        const QSignalBlocker block(searchField_);
        searchField_->setText(query);
    }
    const bool cleared = !query_.isEmpty() && query.trimmed().isEmpty();
    query_ = query.trimmed();
    if (cleared) rebuild();
    else if (!query_.isEmpty()) applySearch();
}

void FeatureTree::applySearch() {
    const auto d = api::core(model_.session()).document().document;
    const doc::Element& el = d->active();
    std::vector<QTreeWidgetItem*> matched;
    for (QTreeWidgetItemIterator i(this); *i; ++i) {
        QTreeWidgetItem* it = *i;
        TreeSearchSubject s{it->text(0), {}, {}};
        if (it->data(0, KindRole).toString() == "feature")
            if (const auto f = el.find(it->data(0, IdRole).toString().toStdString())) {
                const std::string type = doc::featureTypeName(f->type());
                s.types << QString::fromStdString(type);
                for (const QString& lang : interfaceLanguages()) s.types << textIn(lang, "name.feature." + type);
                doc::forEachExpression(*f, [&](const std::string& t, doc::ExprDim, bool) { s.identifiers << expressionIdentifiers(t); });
            }
        const bool hit = treeSearchMatches(s, query_);
        it->setData(0, SearchRole, hit);
        QFont font = it->font(0);
        font.setBold(hit);
        it->setFont(0, font);
        it->setBackground(0, hit ? QBrush(COLOR_SEARCH_MATCH_BG.color) : QBrush());
        if (!hit) it->setForeground(0, QBrush(COLOR_TREE_SEARCH_DIM.color));
        if (hit) matched.push_back(it);
    }
    for (QTreeWidgetItem* it : matched)
        for (QTreeWidgetItem* p = it->parent(); p; p = p->parent()) p->setExpanded(true);
}

}
