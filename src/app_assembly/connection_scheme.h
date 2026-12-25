// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_assembly/connection_scheme_api.h"
#include "api_library/parts.h"
#include "api_solutions/solutions.h"
#include "library/catalog.h"
#include "library/package.h"
#include "library/standards.h"
#include "library/texts.h"

#include <QString>
#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace construe::api {
class Session;
}

namespace construe::app {

class ConnectionScheme : public QWidget {
    Q_OBJECT
public:
    explicit ConnectionScheme(api::Session& s, QWidget* parent = nullptr);
    ~ConnectionScheme() override;
    void setParts(std::vector<SchemePart> parts);
    void setInvalid();
    void clear();
    const std::vector<SchemePart>& parts() const { return parts_; }
    bool grey() const { return grey_; }
    bool ready() const;
    std::vector<std::pair<QString, QRectF>> items() const;

signals:
    void schemeReady();

protected:
    void paintEvent(QPaintEvent*) override;
    bool event(QEvent* e) override;
    QSize sizeHint() const override { return {200, SCHEME_PX}; }
    QSize minimumSizeHint() const override { return {60, SCHEME_PX}; }

private:
    struct Laid {
        QString label;
        QRectF rect;
        int part = -1;
    };
    std::vector<Laid> layout() const;
    void request();
    api::Session& s_;
    std::vector<SchemePart> parts_;
    bool grey_ = false;
    quint64 generation_ = 0;
};

std::shared_ptr<const api::PartPicture> cachedPartModel(const std::string& package, const std::string& row);

}
