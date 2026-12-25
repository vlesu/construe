// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_features/appearance_block.h"

#include "app_features/panel_model.h"
#include "app_widgets/messages.h"
#include "api/core.h"
#include "appearance/appearance.h"
#include "api_appearance/appearance.h"

#include <QBuffer>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QStandardItemModel>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

namespace construe::app {

namespace {

QString appearanceName(const Json& a) {
    const std::string n = a.value("name", std::string());
    if (!n.empty()) {
        for (const auto& la : api_appearance::Appearance::appearanceLibrary(language().toStdString()))
            if (la.id == n) return QString::fromStdString(la.name);
        return QString::fromStdString(n);
    }
    return QString::fromStdString(a.value("baseColor", std::string("#C3CCD6")));
}

}

AppearanceBlock::AppearanceBlock(PanelModel& model, const char* prefix, QWidget* parent) : QWidget(parent), model_(model) {
    setObjectName(QString(prefix) + "Appearance");
    auto* col = new QVBoxLayout(this);
    col->setContentsMargins(0, 0, 0, 0);
    auto* row = new QHBoxLayout;
    list_ = new QComboBox;
    list_->setObjectName("appearanceList");
    row->addWidget(list_, 1);
    replace_ = new QToolButton;
    replace_->setObjectName("appearanceReplaceAll");
    replace_->setText(txt("ui.props.appearanceReplaceAll"));
    row->addWidget(replace_);
    col->addLayout(row);
    source_ = new QLabel;
    source_->setObjectName("appearanceSource");
    col->addWidget(source_);
    warning_ = new QLabel;
    warning_->setObjectName("appearanceWarning");
    warning_->setWordWrap(true);
    warning_->hide();
    col->addWidget(warning_);
    connect(list_, &QComboBox::activated, this, [this](int i) { choose(i); });
    connect(replace_, &QToolButton::clicked, this, [this] { replaceAll(); });
}

void AppearanceBlock::setTarget(const api_appearance::AppearanceTarget& t) {
    target_ = t;
    refresh();
}

void AppearanceBlock::refresh() {
    loading_ = true;
    auto& s = model_.session();
    list_->clear();
    palette_.clear();
    list_->addItem(txt("ui.props.appearanceNone"), QString("none"));
    std::string category;
    for (const auto& la : api_appearance::Appearance::appearanceLibrary(language().toStdString())) {
        if (la.category != category) {
            category = la.category;
            list_->insertSeparator(list_->count());
        }
        QImage preview;
        preview.loadFromData(reinterpret_cast<const uchar*>(la.preview.data()), int(la.preview.size()), "PNG");
        list_->addItem(QIcon(QPixmap::fromImage(preview)), QString::fromStdString(la.name), QString::fromStdString("lib:" + la.id));
    }
    const auto pal = api_appearance::of(s).documentAppearances();
    if (!pal.empty()) {
        list_->insertSeparator(list_->count());
        list_->addItem(txt("ui.props.appearanceInDocument"), QString("header"));
        if (auto* m = qobject_cast<QStandardItemModel*>(list_->model())) m->item(list_->count() - 1)->setEnabled(false);
        for (const auto& p : pal) {
            palette_.push_back(p.appearance);
            list_->addItem(text("ui.props.appearancePlaces", {{"name", appearanceName(p.appearance)}, {"n", QString::number(p.places)}}),
                           QString("doc:%1").arg(palette_.size() - 1));
        }
    }
    list_->insertSeparator(list_->count());
    list_->addItem(txt("ui.props.appearanceCustom"), QString("custom"));
    current_.reset();
    auto src = api_appearance::of(s).appearanceSource(target_);
    int at = 0;
    if (src) {
        static const std::map<std::string, const char*> levels = {
            {"instance", "ui.props.appearanceFromInstance"}, {"face", "ui.props.appearanceFromFace"}, {"body", "ui.props.appearanceFromBody"},
            {"part", "ui.props.appearanceFromPart"}, {"material", "ui.props.appearanceFromMaterial"}, {"default", "ui.props.appearanceFromDefault"}};
        auto lv = levels.find(src->level);
        source_->setText(text("ui.props.appearanceSource", {{"level", txt(lv == levels.end() ? "ui.props.appearanceFromDefault" : lv->second)}}));
        const bool own = (src->level == "instance" && (!target_.instance.empty() || !target_.path.empty())) ||
                         (src->level == "face" && !target_.face.empty()) || (src->level == "body" && !target_.body.empty() && target_.face.empty()) ||
                         (src->level == "part" && target_.body.empty() && target_.face.empty() && target_.instance.empty() && target_.path.empty());
        if (own) {
            current_ = src->appearance;
            const auto key = appearance::fromJson(src->appearance);
            for (size_t i = 0; i < palette_.size() && key; ++i)
                if (const auto p = appearance::fromJson(palette_[i]); p && appearance::canonical(*p) == appearance::canonical(*key))
                    at = list_->findData(QString("doc:%1").arg(i));
        }
    } else {
        source_->clear();
    }
    list_->setCurrentIndex(std::max(0, at));
    replace_->setEnabled(current_.has_value());
    QStringList warn;
    for (const auto& e : api_appearance::of(s).appearanceWarnings()) warn << errorText(e);
    warning_->setText(warn.join("\n"));
    warning_->setVisible(!warn.isEmpty());
    loading_ = false;
}

void AppearanceBlock::apply(const Json& a) {
    if (auto r = api_appearance::of(model_.session()).setAppearance(target_, a); !r) emit commandFailed(r.error());
    refresh();
}

void AppearanceBlock::choose(int index) {
    if (loading_) return;
    const QString d = list_->itemData(index).toString();
    if (d == "none") apply(Json(nullptr));
    else if (d.startsWith("lib:")) {
        for (const auto& la : api_appearance::Appearance::appearanceLibrary(language().toStdString()))
            if (QString::fromStdString("lib:" + la.id) == d) {
                Json j = la.appearance;
                j["library"] = Json{{"id", la.id}, {"version", la.version}};
                apply(j);
            }
    } else if (d.startsWith("doc:")) {
        const size_t i = d.mid(4).toULong();
        if (i < palette_.size()) apply(palette_[i]);
    } else if (d == "custom") {
        openEditor();
    }
}

void AppearanceBlock::replaceAll() {
    if (!current_) return;
    QMenu menu(this);
    menu.setObjectName("appearanceReplaceMenu");
    for (size_t i = 0; i < palette_.size(); ++i) {
        QAction* a = menu.addAction(appearanceName(palette_[i]));
        a->setData(QString("doc:%1").arg(i));
    }
    menu.addSeparator();
    for (const auto& la : api_appearance::Appearance::appearanceLibrary(language().toStdString())) {
        QAction* a = menu.addAction(QString::fromStdString(la.name));
        a->setData(QString::fromStdString("lib:" + la.id));
    }
    QAction* chosen = menu.exec(replace_->mapToGlobal(QPoint(0, replace_->height())));
    if (chosen) replaceWith(chosen->data().toString());
}

void AppearanceBlock::replaceWith(const QString& d) {
    if (!current_) return;
    Json next;
    if (d.startsWith("doc:")) {
        const size_t i = d.mid(4).toULong();
        if (i >= palette_.size()) return;
        next = palette_[i];
        next.erase("projection");
    } else {
        for (const auto& la : api_appearance::Appearance::appearanceLibrary(language().toStdString()))
            if (QString::fromStdString("lib:" + la.id) == d) {
                next = la.appearance;
                next["library"] = Json{{"id", la.id}, {"version", la.version}};
            }
    }
    if (auto r = api_appearance::of(model_.session()).replaceAppearance(*current_, next); !r) emit commandFailed(r.error());
    refresh();
}

Result<std::string> AppearanceBlock::loadImage(const QString& path, const std::string& role, const std::string& source, const std::string& license) {
    QImageReader reader(path);
    QImage img = reader.read();
    if (img.isNull()) return Error("APPEARANCE_IMAGE_FORMAT").with("detail", reader.errorString().toStdString());
    const int side = appearance::IMAGE_MAX_SIDE;
    if (img.width() > side || img.height() > side) img = img.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    img = img.convertToFormat(QImage::Format_RGBA8888);
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return api_appearance::of(model_.session()).addImage(png.toStdString(), "image/png", QFileInfo(path).fileName().toStdString(),
                                                     source.empty() ? path.toStdString() : source, license, role);
}

void AppearanceBlock::openEditor() {
    Json a = current_ ? *current_ : Json();
    if (!current_)
        if (auto src = api_appearance::of(model_.session()).appearanceSource(target_)) a = src->appearance;
    if (!a.is_object()) a = Json::object();
    a.erase("library");
    a.erase("name");
    QDialog dlg(this);
    dlg.setObjectName("appearanceEditor");
    dlg.setWindowTitle(txt("ui.props.appearanceEditor"));
    auto* form = new QFormLayout(&dlg);
    auto* color = new QLineEdit(QString::fromStdString(a.value("baseColor", std::string("#C3CCD6"))));
    color->setObjectName("appearanceColor");
    auto* colorRow = new QHBoxLayout;
    colorRow->addWidget(color, 1);
    auto* pick = new QToolButton;
    pick->setText(QString::fromUtf8("…"));
    pick->setToolTip(txt("ui.props.chooseColor"));
    colorRow->addWidget(pick);
    connect(pick, &QToolButton::clicked, &dlg, [&] {
        const QColor c = QColorDialog::getColor(QColor(color->text()), &dlg);
        if (c.isValid()) color->setText(c.name().toUpper());
    });
    form->addRow(txt("ui.props.appearanceColor"), colorRow);
    auto* origin = new QLineEdit;
    origin->setObjectName("appearanceImageSource");
    form->addRow(txt("ui.props.appearanceImageSource"), origin);
    struct Map {
        const char* key;
        const char* role;
        const char* label;
        QLabel* name = nullptr;
    };
    std::vector<Map> maps = {{"baseTexture", "color", "ui.props.appearanceTexture"},
                             {"normalMap", "normal", "ui.props.appearanceNormalMap"},
                             {"roughnessMap", "roughness", "ui.props.appearanceRoughnessMap"},
                             {"roughnessMap", "gloss", "ui.props.appearanceGlossMap"}};
    for (auto& m : maps) {
        auto* r = new QHBoxLayout;
        m.name = new QLabel(a.contains(m.key) ? QString::fromStdString(a[m.key]["image"].get<std::string>()) : QString::fromUtf8("—"));
        m.name->setObjectName(QString("appearanceMap_") + m.role);
        r->addWidget(m.name, 1);
        auto* load = new QPushButton(txt("ui.props.appearanceLoad"));
        load->setObjectName(QString("appearanceLoad_") + m.role);
        auto* clear = new QPushButton(txt("ui.props.appearanceClear"));
        clear->setObjectName(QString("appearanceClear_") + m.role);
        r->addWidget(load);
        r->addWidget(clear);
        form->addRow(txt(m.label), r);
        const char* key = m.key;
        const std::string role = m.role;
        connect(load, &QPushButton::clicked, &dlg, [&, key, role] {
            const QFileDialog::Options opt = testMode ? QFileDialog::DontUseNativeDialog : QFileDialog::Options();
            const QString path = QFileDialog::getOpenFileName(&dlg, txt("ui.props.appearanceLoad"), {}, txt("ui.props.appearanceImages"), nullptr, opt);
            if (path.isEmpty()) return;
            auto id = loadImage(path, role, origin->text().toStdString(), "");
            if (!id) {
                emit commandFailed(id.error());
                return;
            }
            a[key] = Json{{"image", *id}};
            for (auto& x : maps)
                if (std::string(x.key) == key) x.name->setText(QString::fromStdString(*id));
        });
        connect(clear, &QPushButton::clicked, &dlg, [&, key] {
            a.erase(key);
            for (auto& x : maps)
                if (std::string(x.key) == key) x.name->setText(QString::fromUtf8("—"));
        });
    }
    auto slider = [&](const char* name, const char* label, double value, int max) {
        auto* sl = new QSlider(Qt::Horizontal);
        sl->setObjectName(name);
        sl->setRange(0, max);
        sl->setValue(int(std::lround(value * 100)));
        form->addRow(txt(label), sl);
        return sl;
    };
    auto* metallic = slider("appearanceMetallic", "ui.props.appearanceMetallic", a.value("metallic", 0.0), 100);
    auto* rough = slider("appearanceRoughness", "ui.props.appearanceRoughness", a.value("roughness", appearance::DEFAULT_ROUGHNESS), 100);
    auto* opacity = slider("appearanceOpacity", "ui.props.appearanceOpacity", a.value("opacity", 1.0), 100);
    auto* strength = slider("appearanceNormalStrength", "ui.props.appearanceNormalStrength", a.value("normalStrength", 1.0), 200);
    const Json pr = a.contains("projection") ? a["projection"] : Json::object();
    auto* kind = new QComboBox;
    kind->setObjectName("appearanceProjection");
    kind->addItem(txt("ui.props.appearanceBox"), QString("box"));
    kind->addItem(txt("ui.props.appearancePlanar"), QString("planar"));
    kind->addItem(txt("ui.props.appearanceCylindrical"), QString("cylindrical"));
    kind->setCurrentIndex(std::max(0, kind->findData(QString::fromStdString(pr.value("kind", std::string("box"))))));
    form->addRow(txt("ui.props.appearanceProjection"), kind);
    auto spin = [&](const char* name, const char* label, double value, double lo, double hi) {
        auto* sp = new QDoubleSpinBox;
        sp->setObjectName(name);
        sp->setRange(lo, hi);
        sp->setDecimals(2);
        sp->setValue(value);
        form->addRow(txt(label), sp);
        return sp;
    };
    const Json off = pr.contains("offset") ? pr["offset"] : Json::array({0, 0});
    auto* scale = spin("appearanceScale", "ui.props.appearanceScale", pr.value("scale", appearance::TEXTURE_DEFAULT_SCALE_MM), 0.01, 1e6);
    auto* rot = spin("appearanceRotation", "ui.props.appearanceRotation", pr.value("rotation", 0.0), -360, 360);
    auto* du = spin("appearanceOffsetU", "ui.props.appearanceOffsetU", off[0].get<double>(), -1e6, 1e6);
    auto* dv = spin("appearanceOffsetV", "ui.props.appearanceOffsetV", off[1].get<double>(), -1e6, 1e6);
    auto* buttons = new QDialogButtonBox;
    auto* ok = buttons->addButton(txt("ui.props.appearanceApply"), QDialogButtonBox::AcceptRole);
    ok->setObjectName("appearanceApply");
    buttons->addButton(QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    a["baseColor"] = color->text().trimmed().toUpper().toStdString();
    a["metallic"] = metallic->value() / 100.0;
    a["roughness"] = rough->value() / 100.0;
    a["opacity"] = opacity->value() / 100.0;
    if (strength->value() != 100) a["normalStrength"] = strength->value() / 100.0;
    else a.erase("normalStrength");
    Json p = pr;
    if (p.value("kind", std::string()) != kind->currentData().toString().toStdString()) p = Json::object();
    p["kind"] = kind->currentData().toString().toStdString();
    p["scale"] = scale->value();
    p["rotation"] = rot->value();
    p["offset"] = Json::array({du->value(), dv->value()});
    a["projection"] = p;
    apply(a);
}

}
