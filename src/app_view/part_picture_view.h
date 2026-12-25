// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#pragma once

#include "app_view/app_view_export.h"
#include "api_library/library_types.h"

#include <QColor>
#include <QImage>
#include <QLabel>
#include <QString>

#include <functional>
#include <string>

namespace construe::api {
class Session;
}

namespace construe::app {

inline constexpr int LIB_PICTURE_PX = 100;

struct PictureColors {
    QColor window, solid, attach, ink;
};
CONSTRUE_APP_VIEW_API PictureColors pictureColors();
CONSTRUE_APP_VIEW_API QImage renderPartPicture(const api::PartPicture& m, int px, double dpr, const PictureColors& c);
CONSTRUE_APP_VIEW_API QImage renderPartPicture(const api::PartPicture& m, int px, double dpr);

CONSTRUE_APP_VIEW_API void runPictureJob(std::function<void()> job);
CONSTRUE_APP_VIEW_API void waitPictureJobs();

class CONSTRUE_APP_VIEW_API PartPictureView : public QLabel {
    Q_OBJECT
public:
    ~PartPictureView() override;
    virtual void showPart(api::Session& s, const std::string& package, const std::string& row) = 0;
    virtual const std::string& package() const = 0;
    virtual const std::string& row() const = 0;
    virtual bool ready() const = 0;
    virtual const QImage& picture() const = 0;

signals:
    void pictureReady();

protected:
    explicit PartPictureView(QWidget* parent);
};

CONSTRUE_APP_VIEW_API PartPictureView* createPartPictureView(const QString& name, QWidget* parent = nullptr);

}
