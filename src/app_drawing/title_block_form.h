// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_drawing/panels.h"
#include "base_json/json.h"

#include <QScrollArea>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

class QGridLayout;
class QLabel;
class QLineEdit;

namespace construe::app {

class TitleBlockForm : public QScrollArea {
    Q_OBJECT
public:
    using Kind = app_drawing::TitleBlockForm::Kind;
    TitleBlockForm(Kind kind, const QString& fieldPrefix, const QString& labelPrefix, QWidget* parent = nullptr);

    void setIso(bool iso);
    void setShownKeys(const std::vector<std::string>& keys, bool ownerLabel);
    void setValues(const std::map<std::string, std::string>& values, const std::map<std::string, std::string>& defaults);
    QLineEdit* field(const std::string& key) const;
    void addBelow(QWidget* w);
    const std::map<std::string, QLineEdit*>& fields() const { return fields_; }

    static std::optional<Json> patch(const std::map<std::string, std::string>& titleBlock, const std::string& key, const QString& text);

signals:
    void fieldEdited(const std::string& key, const QString& text);

private:
    std::map<std::string, QLineEdit*> fields_;
    std::vector<std::pair<QWidget*, std::vector<std::string>>> rows_;
    QLabel* organization_ = nullptr;
    std::vector<std::string> gostKeys_;
    QGridLayout* grid_ = nullptr;
    int nextRow_ = 0;
};

}
