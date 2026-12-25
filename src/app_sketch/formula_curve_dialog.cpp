// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_sketch/formula_curve_dialog.h"

#include "app_widgets/messages.h"

#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace construe::app {

namespace {
QLineEdit* field(const char* name, QFormLayout* form, const QString& label) {
    auto* e = new QLineEdit;
    e->setObjectName(name);
    form->addRow(label, e);
    return e;
}
}

FormulaCurveDialog::FormulaCurveDialog(QWidget* parent) : QDialog(parent) {
    setObjectName("formulaCurveDialog");
    setWindowTitle(txt("ui.sketch.formulaCurveTitle"));
    setModal(false);
    auto* lay = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    param_ = field("formulaParam", form, txt("ui.param.parameter"));
    from_ = field("formulaFrom", form, txt("ui.param.from"));
    to_ = field("formulaTo", form, txt("ui.param.to"));
    x_ = field("formulaX", form, QStringLiteral("x"));
    y_ = field("formulaY", form, QStringLiteral("y"));
    tol_ = field("formulaTolerance", form, txt("ui.param.tolerance"));
    tol_->setPlaceholderText(txt("ui.param.defaultTolerance"));
    lay->addLayout(form);
    message_ = new QLabel;
    message_->setObjectName("formulaMessage");
    message_->setWordWrap(true);
    lay->addWidget(message_);
    auto* buttons = new QHBoxLayout;
    buttons->addStretch();
    auto* ok = new QPushButton(txt("ui.sketch.formulaOk"));
    ok->setObjectName("okButton");
    auto* cancel = new QPushButton(txt("ui.common.cancel"));
    cancel->setObjectName("cancelButton");
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    lay->addLayout(buttons);
    connect(ok, &QPushButton::clicked, this, &FormulaCurveDialog::accept);
    connect(cancel, &QPushButton::clicked, this, &FormulaCurveDialog::reject);
}

void FormulaCurveDialog::openWith(const Json& f, std::function<QString(const Json&)> check,
                                  std::function<void(const Json&)> accepted) {
    check_ = std::move(check), accepted_ = std::move(accepted);
    auto get = [&](const char* k, const char* def) { return QString::fromStdString(f.value(k, std::string(def))); };
    param_->setText(get("param", "t"));
    from_->setText(get("from", "0"));
    to_->setText(get("to", "1"));
    x_->setText(get("x", ""));
    y_->setText(get("y", ""));
    tol_->setText(get("tolerance", ""));
    message_->clear();
    show();
    raise();
    activateWindow();
    x_->setFocus();
}

Json FormulaCurveDialog::formula() const {
    Json f = Json::object();
    auto put = [&](const char* k, const QLineEdit* e) {
        const QString t = e->text().trimmed();
        if (!t.isEmpty()) f[k] = t.toStdString();
    };
    put("param", param_), put("from", from_), put("to", to_), put("x", x_), put("y", y_), put("tolerance", tol_);
    if (f.value("param", std::string()) == "t") f.erase("param");
    if (!f.contains("param") && param_->text().trimmed().isEmpty()) f.erase("param");
    return f;
}

void FormulaCurveDialog::accept() {
    const Json f = formula();
    if (check_)
        if (const QString why = check_(f); !why.isEmpty()) {
            message_->setText(why);
            return;
        }
    QDialog::accept();
    if (accepted_) accepted_(f);
}

}
