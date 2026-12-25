// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/part_picture_view.h"
#include "api_library/library_types.h"

#include <QColor>
#include <QLabel>

#include <functional>
#include <string>

namespace construe::api {
class Session;
}

namespace construe::app {

class PartPictureLabel : public PartPictureView {
    Q_OBJECT
public:
    PartPictureLabel(const QString& name, QWidget* parent = nullptr);
    ~PartPictureLabel() override;
    void showPart(api::Session& s, const std::string& package, const std::string& row) override;
    const std::string& package() const override { return package_; }
    const std::string& row() const override { return row_; }
    bool ready() const override { return ready_; }
    const QImage& picture() const override { return image_; }

protected:
    void changeEvent(QEvent* e) override;

private:
    void request();
    api::Session* s_ = nullptr;
    std::string package_, row_;
    bool ready_ = false;
    QImage image_;
    quint64 generation_ = 0;
};

}
