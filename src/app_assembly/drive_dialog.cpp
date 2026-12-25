// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_assembly/drive_dialog_api.h"

#include "api/core.h"
#include "api_assembly/assembly_state.h"
#include "api_geometry/geometry.h"
#include "api_library/catalogs.h"
#include "api_variables/variables.h"
#include "app_widgets/messages.h"
#include "doc/library_standard.h"
#include "doc/model.h"
#include "drive/design.h"
#include "drive/sprocket.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

namespace construe::app_assembly {

namespace {

using app::errorText;
using app::formatNumber;
using app::text;
using app::txt;

constexpr const char* SPROCKETS = "gost-591-69.sprocket";
constexpr const char* PULLEYS = "gost-20889-88.pulley";
constexpr const char* CHAINS = "gost-13568-2017.chain-inner";

struct Table {
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> rows;
    std::string cell(size_t r, const char* c) const {
        for (size_t i = 0; i < columns.size(); ++i)
            if (columns[i] == c && i < rows[r].size()) return rows[r][i];
        return {};
    }
};

Table packageTable(api::Session& s, const char* id) {
    Table t;
    const auto cat = api_library::of(s).libraryCatalog();
    const auto* it = cat ? cat->find(id) : nullptr;
    if (!it) return t;
    t.columns = it->package.sizes.columns;
    for (const auto& r : it->package.sizes.rows) t.rows.push_back(r.values);
    return t;
}

double number(const std::string& cell) { return std::atof(cell.c_str()); }

class DriveDialog final : public QDialog {
public:
    DriveDialog(api::Session& s, std::vector<std::string> shafts, std::optional<std::string> editing, QWidget* parent)
        : QDialog(parent), s_(s), shafts_(std::move(shafts)), editing_(std::move(editing)) {
        setObjectName("driveDialog");
        setWindowTitle(txt("ui.drive.title"));
        auto* v = new QVBoxLayout(this);
        auto* form = new QFormLayout;
        v->addLayout(form);
        sprockets_ = packageTable(s_, SPROCKETS);
        pulleys_ = packageTable(s_, PULLEYS);
        kind_ = new QComboBox;
        kind_->setObjectName("driveKind");
        kind_->addItem(txt("ui.drive.kindChain"), "chain");
        kind_->addItem(txt("ui.drive.kindBelt"), "belt");
        form->addRow(txt("ui.drive.kind"), kind_);
        chain_ = new QComboBox;
        chain_->setObjectName("driveChain");
        for (size_t r = 0; r < sprockets_.rows.size(); ++r) chain_->addItem(QString::fromStdString(sprockets_.cell(r, "code")), QString::fromStdString(sprockets_.cell(r, "code")));
        chain_->setCurrentIndex(std::max(0, chain_->findData("ПР-12,7-18,2")));
        form->addRow(txt("ui.drive.chain"), chain_);
        section_ = new QComboBox;
        section_->setObjectName("driveSection");
        for (const char* sec : {"Z", "A", "B", "C", "D", "E", "EO"}) section_->addItem(sec, sec);
        section_->setCurrentIndex(1);
        form->addRow(txt("ui.drive.section"), section_);
        belts_ = new QSpinBox;
        belts_->setObjectName("driveBelts");
        belts_->setRange(1, 8);
        form->addRow(txt("ui.drive.belts"), belts_);
        if (editing_)
            if (const auto f = api::core(s_).document().document->active().find(*editing_); f && f->pattern())
                for (const auto& w : f->pattern()->def().value("wheels", Json::array())) wheelRefs_.push_back(w.value("ref", std::string()));
        for (size_t i = 0; i < (editing_ ? wheelRefs_.size() : std::max<size_t>(shafts_.size(), 2)); ++i) {
            auto* teeth = new QLineEdit(i == 0 ? "17" : "34");
            teeth->setObjectName(QString("driveTeeth%1").arg(i + 1));
            auto* dp = new QLineEdit(i == 0 ? "125" : i == 1 ? "250" : "100");
            dp->setObjectName(QString("driveDiameter%1").arg(i + 1));
            auto* row = new QHBoxLayout;
            row->addWidget(teeth);
            row->addWidget(dp);
            const char* role = i == 0 ? "ui.drive.driver" : i == 1 ? "ui.drive.driven" : "ui.drive.idler";
            form->addRow(txt(role), row);
            teeth_.push_back(teeth);
            dp_.push_back(dp);
        }
        wheelRatio_ = new QLineEdit;
        wheelRatio_->setObjectName("driveRatio");
        form->addRow(txt("ui.drive.calcRatio"), wheelRatio_);
        fixed_ = new QCheckBox(txt("ui.drive.fixedLength"));
        fixed_->setObjectName("driveFixedLength");
        length_ = new QLineEdit;
        length_->setObjectName("driveLength");
        auto* lrow = new QHBoxLayout;
        lrow->addWidget(fixed_);
        lrow->addWidget(length_, 1);
        form->addRow(txt("ui.drive.length"), lrow);
        body_ = new QComboBox;
        body_->setObjectName("driveBody");
        body_->addItem(txt("ui.drive.bodyNone"), "none");
        body_->addItem(txt("ui.drive.bodySimplified"), "simplified");
        body_->addItem(txt("ui.drive.bodyLinks"), "links");
        form->addRow(txt("ui.drive.body"), body_);
        auto* calc = new QPushButton(txt("ui.drive.calc"));
        calc->setObjectName("driveCalc");
        v->addWidget(calc);
        report_ = new QLabel;
        report_->setObjectName("driveReport");
        report_->setWordWrap(true);
        v->addWidget(report_);
        error_ = new QLabel;
        error_->setObjectName("driveError");
        error_->setWordWrap(true);
        error_->setStyleSheet("color: #b00020;");
        error_->hide();
        v->addWidget(error_);
        auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        bb->button(QDialogButtonBox::Ok)->setObjectName("driveOk");
        v->addWidget(bb);
        connect(bb, &QDialogButtonBox::accepted, this, [this] { apply(); });
        connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(kind_, &QComboBox::currentIndexChanged, this, [this] { update(); });
        connect(fixed_, &QCheckBox::toggled, this, [this] { update(); });
        connect(calc, &QPushButton::clicked, this, [this] { calculate(); });
        connect(wheelRatio_, &QLineEdit::textChanged, this, [this] { secondByRatio(); });
        if (editing_) load();
        update();
    }

private:
    bool chain() const { return kind_->currentData().toString() == "chain"; }

    void update() {
        const bool c = chain(), fresh = !editing_;
        chain_->setEnabled(c);
        section_->setEnabled(!c);
        belts_->setEnabled(!c);
        kind_->setEnabled(fresh);
        for (auto* t : teeth_) t->setVisible(c);
        for (auto* d : dp_) d->setVisible(!c);
        length_->setEnabled(fixed_->isChecked());
    }

    void secondByRatio() {
        const double i = wheelRatio_->text().trimmed().replace(',', '.').toDouble();
        if (!(i > 0) || teeth_.size() < 2) return;
        if (chain()) {
            const double z1 = teeth_[0]->text().trimmed().toDouble();
            if (z1 > 0) teeth_[1]->setText(QString::number(std::lround(z1 * i)));
            return;
        }
        const double want = dp_[0]->text().trimmed().replace(',', '.').toDouble() * i;
        const std::string sec = section_->currentData().toString().toStdString();
        double best = 0;
        for (size_t r = 0; r < pulleys_.rows.size(); ++r) {
            if (pulleys_.cell(r, "section") != sec) continue;
            const double d = number(pulleys_.cell(r, "dp"));
            if (best == 0 || std::abs(d - want) < std::abs(best - want)) best = d;
        }
        if (best > 0) dp_[1]->setText(formatNumber(best));
    }

    static std::string instanceOf(const std::string& ref) {
        const auto slash = ref.rfind('/');
        return slash == std::string::npos ? std::string() : ref.substr(0, slash);
    }

    std::string standingWheel(const std::string& shaft) const {
        const std::string inst = shaft.substr(0, shaft.find('/'));
        const auto a = api_assembly::AssemblyState(s_).assembly();
        const auto* e = a ? a->find(inst) : nullptr;
        if (!e || !e->state) return {};
        if (chain() && !e->state->sprockets.empty()) return inst + "/" + e->state->sprockets.front().feature;
        if (!chain() && !e->state->pulleys.empty()) return inst + "/" + e->state->pulleys.front().feature;
        return {};
    }

    void load() {
        const auto d = api::core(s_).document().document;
        const auto f = d->active().find(*editing_);
        if (!f || !f->pattern()) return;
        const Json& def = f->pattern()->def();
        kind_->setCurrentIndex(std::max(0, kind_->findData(QString::fromStdString(def.value("kind", std::string("chain"))))));
        if (def.contains("length") && def["length"].value("mode", std::string()) == "fixed") {
            fixed_->setChecked(true);
            length_->setText(QString::fromStdString(def["length"].value("value", std::string())));
        }
        body_->setCurrentIndex(std::max(0, body_->findData(QString::fromStdString(def.value("body", std::string("none"))))));
        if (def.contains("standard")) chain_->setCurrentIndex(std::max(0, chain_->findData(QString::fromStdString(def.value("standard", std::string())))));
        if (def.contains("section")) section_->setCurrentIndex(std::max(0, section_->findData(QString::fromStdString(def.value("section", std::string())))));
        for (size_t i = 0; i < wheelRefs_.size(); ++i) {
            const std::string inst = instanceOf(wheelRefs_[i]);
            const doc::Instance* in = nullptr;
            for (const auto& x : d->active().instances())
                if (x.id() == inst) in = &x;
            const doc::LibraryPart* lp = api_assembly::AssemblyState(s_).instanceLibraryPart(inst);
            if (!in || !lp || !lp->document) continue;
            for (const auto& o : in->overrides())
                for (const auto& v : lp->document->variables())
                    if (v.id == o.variable && v.name == "z") teeth_[i]->setText(QString::fromStdString(o.expr));
                    else if (v.id == o.variable && v.name == "k") belts_->setValue(std::max(1, std::atoi(o.expr.c_str())));
            const std::string row = doc::libraryInstanceRow(*lp, *in);
            if (const auto dash = row.find('-'); lp->package == PULLEYS && dash != std::string::npos) dp_[i]->setText(QString::fromStdString(row.substr(dash + 1)));
        }
        showReport();
    }

    void showReport() {
        auto r = api_assembly::AssemblyState(s_).driveInfo(*editing_);
        if (!r) {
            report_->setText(errorText(r.error()));
            return;
        }
        const Json& j = *r;
        QString t = text("ui.drive.report", {{"length", formatNumber(j.value("length", 0.0))}, {"path", formatNumber(j.value("pathLength", 0.0))}});
        if (j.contains("links")) t += "\n" + text("ui.drive.reportLinks", {{"links", QString::number(j.value("links", 0))}});
        if (j.contains("wheels"))
            for (const auto& w : j["wheels"])
                t += "\n" + text("ui.drive.reportWheel", {{"ref", QString::fromStdString(w.value("ref", std::string()))},
                                                         {"wrap", formatNumber(std::round(w.value("wrap", 0.0) * 10) / 10)},
                                                         {"ratio", formatNumber(std::round(w.value("ratio", 0.0) * 1000) / 1000)}});
        report_->setText(t);
    }

    Json definition() const {
        Json d = {{"kind", chain() ? "chain" : "belt"}};
        if (chain()) d["standard"] = chain_->currentData().toString().toStdString();
        else d["section"] = section_->currentData().toString().toStdString();
        d["length"] = fixed_->isChecked() ? Json{{"mode", "fixed"}, {"value", length_->text().trimmed().toStdString()}} : Json{{"mode", "auto"}};
        const std::string body = body_->currentData().toString().toStdString();
        if (body != "none") d["body"] = body;
        return d;
    }

    void apply() {
        error_->hide();
        Status st = okStatus();
        if (editing_) {
            Json d = definition();
            d.erase("kind");
            if (!d.contains("body")) d["body"] = nullptr;
            std::vector<api::DriveShaft> wheels;
            for (size_t i = 0; i < wheelRefs_.size() && i < teeth_.size(); ++i) wheels.push_back(wheelOf(i));
            st = api_assembly::AssemblyState(s_).updateDriveFromShafts(*editing_, wheels, d);
        } else {
            std::vector<api::DriveShaft> wheels;
            for (size_t i = 0; i < shafts_.size() && i < teeth_.size(); ++i) {
                api::DriveShaft w = wheelOf(i);
                w.shaft = shafts_[i];
                w.wheel = standingWheel(shafts_[i]);
                w.role = i == 0 ? "driver" : i == 1 ? "driven" : "idler";
                if (!chain() && i >= 2) w.side = "inner";
                wheels.push_back(std::move(w));
            }
            auto r = api_assembly::AssemblyState(s_).createDriveFromShafts(wheels, definition());
            if (!r) st = r.error();
        }
        if (!st) {
            error_->setText(errorText(st.error()));
            error_->show();
            return;
        }
        accept();
    }

    api::DriveShaft wheelOf(size_t i) const {
        api::DriveShaft w;
        if (chain()) {
            w.package = SPROCKETS;
            w.size = chain_->currentData().toString().toStdString();
            w.variables["z"] = teeth_[i]->text().trimmed().toStdString();
        } else {
            w.package = PULLEYS;
            w.size = section_->currentData().toString().toStdString() + "-" + dp_[i]->text().trimmed().toStdString();
            w.variables["k"] = std::to_string(belts_->value());
        }
        return w;
    }

    void calculate() {
        if (calc_) {
            calc_->show();
            calc_->raise();
            return;
        }
        calc_ = new QDialog(this);
        calc_->setObjectName("driveCalcDialog");
        calc_->setWindowTitle(txt("ui.drive.calc"));
        auto* v = new QVBoxLayout(calc_);
        auto* form = new QFormLayout;
        v->addLayout(form);
        power_ = new QLineEdit("3");
        power_->setObjectName("driveCalcPower");
        speed_ = new QLineEdit("500");
        speed_->setObjectName("driveCalcSpeed");
        ratio_ = new QLineEdit("2");
        ratio_->setObjectName("driveCalcRatio");
        form->addRow(txt("ui.drive.calcPower"), power_);
        form->addRow(txt("ui.drive.calcSpeed"), speed_);
        form->addRow(txt("ui.drive.calcRatio"), ratio_);
        result_ = new QLabel;
        result_->setObjectName("driveCalcResult");
        result_->setWordWrap(true);
        v->addWidget(result_);
        auto* run = new QPushButton(txt("ui.drive.calcRun"));
        run->setObjectName("driveCalcRun");
        v->addWidget(run);
        applyCalc_ = new QPushButton(txt("ui.drive.calcApply"));
        applyCalc_->setObjectName("driveCalcApply");
        applyCalc_->setEnabled(false);
        v->addWidget(applyCalc_);
        connect(run, &QPushButton::clicked, calc_, [this] { runDesign(); });
        connect(applyCalc_, &QPushButton::clicked, calc_, [this] {
            applyDesign();
            calc_->hide();
        });
        calc_->show();
    }

    void runDesign() {
        api_geometry::DriveDesignInput in;
        in.kind = chain() ? "chain" : "vBelt";
        const double p = power_->text().toDouble(), n = speed_->text().toDouble(), ratio = ratio_->text().toDouble();
        std::vector<std::string> names;
        if (chain()) {
            in.chain.P = p, in.chain.n1 = n, in.chain.i = ratio;
            const Table chains = packageTable(s_, CHAINS);
            for (size_t r = 0; r < chains.rows.size(); ++r) {
                drive::ChainCandidate c;
                c.name = chains.cell(r, "code");
                c.chain = drive::Chain{number(chains.cell(r, "t")), number(chains.cell(r, "d1")), number(chains.cell(r, "b1")),
                                       number(chains.cell(r, "h")), number(chains.cell(r, "A")), int(number(chains.cell(r, "n")))};
                c.d2 = number(chains.cell(r, "d2")), c.Q = number(chains.cell(r, "Q")) * 1000, c.q = number(chains.cell(r, "massPerM"));
                names.push_back(c.name);
                in.candidates.push_back(std::move(c));
            }
        } else {
            in.vBelt.P = p, in.vBelt.n1 = n, in.vBelt.i = ratio;
            in.vBelt.section = section_->currentData().toString().toStdString();
        }
        auto r = api_geometry::Geometry::driveDesign(in);
        design_.reset();
        if (!r) {
            result_->setText(errorText(r.error()));
        } else {
            design_ = *r;
            if (r->chain) {
                const auto& c = *r->chain;
                chainName_ = c.candidate >= 0 && size_t(c.candidate) < names.size() ? names[size_t(c.candidate)] : std::string();
                result_->setText(text("ui.drive.calcChain", {{"chain", QString::fromStdString(chainName_)}, {"z1", QString::number(c.z1)},
                                                             {"z2", QString::number(c.z2)}, {"links", QString::number(c.links)},
                                                             {"a", formatNumber(std::round(c.a * 10) / 10)}}));
            } else if (r->vBelt) {
                const auto& b = *r->vBelt;
                result_->setText(text("ui.drive.calcBelt", {{"section", QString::fromStdString(b.section)}, {"d1", formatNumber(b.d1)},
                                                            {"d2", formatNumber(b.d2)}, {"L", formatNumber(b.Lp)}, {"belts", QString::number(b.belts)}}));
            }
        }
        applyCalc_->setEnabled(design_.has_value());
    }

    void applyDesign() {
        if (!design_) return;
        if (design_->chain) {
            chain_->setCurrentIndex(std::max(0, chain_->findData(QString::fromStdString(chainName_))));
            if (teeth_.size() >= 2) teeth_[0]->setText(QString::number(design_->chain->z1)), teeth_[1]->setText(QString::number(design_->chain->z2));
        } else if (design_->vBelt) {
            section_->setCurrentIndex(std::max(0, section_->findData(QString::fromStdString(design_->vBelt->section))));
            if (dp_.size() >= 2) dp_[0]->setText(formatNumber(design_->vBelt->d1)), dp_[1]->setText(formatNumber(std::round(design_->vBelt->d2)));
            belts_->setValue(std::max(1, design_->vBelt->belts));
        }
    }

    api::Session& s_;
    std::vector<std::string> shafts_;
    std::optional<std::string> editing_;
    Table sprockets_, pulleys_;
    std::string chainName_;
    QComboBox *kind_, *chain_, *section_, *body_;
    QSpinBox* belts_;
    std::vector<QLineEdit*> teeth_, dp_;
    std::vector<std::string> wheelRefs_;
    QLineEdit* wheelRatio_ = nullptr;
    QCheckBox* fixed_;
    QLineEdit* length_;
    QLabel *report_, *error_;
    QDialog* calc_ = nullptr;
    QLineEdit *power_ = nullptr, *speed_ = nullptr, *ratio_ = nullptr;
    QLabel* result_ = nullptr;
    QPushButton* applyCalc_ = nullptr;
    std::optional<api_geometry::DriveDesign> design_;
};

}

QDialog* createDriveDialog(api::Session& s, const std::vector<std::string>& shafts, const std::optional<std::string>& editing, QWidget* parent) {
    return new DriveDialog(s, shafts, editing, parent);
}

}
