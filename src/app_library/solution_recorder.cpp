// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_library/solution_recorder.h"

#include "api/core.h"
#include "api_library/catalogs.h"
#include "api_solutions/commands.h"
#include "api_solutions/solutions.h"
#include "app_features/slot_tree_api.h"
#include "app_library/library_panel.h"
#include "app_library/solution_wizard.h"
#include "app_widgets/messages.h"
#include "app_widgets/panel_message_api.h"
#include "app_widgets/theme.h"
#include "solutions/solutions.h"

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <cstring>

namespace construe::app {

namespace {

QString q(const std::string& s) { return QString::fromStdString(s); }

QString number(double v) { return QString::number(v, 'g', 6); }

QPushButton* button(const QString& label, const char* name) {
    auto* b = new QPushButton(label);
    b->setObjectName(name);
    return b;
}

QListWidget* list(const char* name, int height = 80) {
    auto* l = new QListWidget;
    l->setObjectName(name);
    l->setMaximumHeight(height);
    return l;
}

template <class C, class F>
std::string freeId(const std::string& prefix, const C& items, F idOf) {
    for (int n = 1;; ++n) {
        const std::string id = prefix + std::to_string(n);
        if (std::none_of(items.begin(), items.end(), [&](const auto& x) { return idOf(x) == id; })) return id;
    }
}

const char* HOLES_SOURCE = "builtin:holes";
const char* DRILLS_SOURCE = "builtin:tapDrills";
const char* CSV_SOURCE = "file:csv";

std::vector<QString> parts(const QString& text, QChar sep) {
    std::vector<QString> out;
    for (const auto& x : text.split(sep, Qt::SkipEmptyParts))
        if (!x.trimmed().isEmpty()) out.push_back(x.trimmed());
    return out;
}

std::optional<std::vector<solutions::RecordedWhen>> parseWhen(const QString& text) {
    std::vector<solutions::RecordedWhen> out;
    for (const auto& c : parts(text, ';')) {
        const bool ne = c.contains("!=");
        const auto ab = c.split(ne ? "!=" : "=");
        if (ab.size() != 2 || ab[0].trimmed().isEmpty() || ab[1].trimmed().isEmpty()) return std::nullopt;
        out.push_back({ab[0].trimmed().toStdString(), ne ? "!=" : "=", ab[1].trimmed().toStdString()});
    }
    return out;
}
QString whenText(const std::vector<solutions::RecordedWhen>& w) {
    QStringList out;
    for (const auto& c : w) out << q(c.choice) + " " + q(c.op) + " " + q(c.value);
    return out.join("; ");
}

std::optional<std::vector<solutions::RecordedWhere>> parseWhere(const QString& text) {
    std::vector<solutions::RecordedWhere> out;
    for (const auto& c : parts(text, ';')) {
        bool found = false;
        for (const char* op : {"<=", ">=", "!=", "=", "<", ">"}) {
            const int i = c.indexOf(op);
            if (i <= 0) continue;
            const QString a = c.left(i).trimmed(), b = c.mid(i + int(std::strlen(op))).trimmed();
            if (a.isEmpty() || b.isEmpty()) return std::nullopt;
            out.push_back({a.toStdString(), op, b.toStdString()});
            found = true;
            break;
        }
        if (!found) return std::nullopt;
    }
    return out;
}

std::optional<std::vector<solutions::ChoiceDef::Query>> parseQuery(const QString& text) {
    std::vector<solutions::ChoiceDef::Query> out;
    static const QRegularExpression sep("[\\s,]+");
    for (const auto& entry : parts(text, ';')) {
        const QStringList f = entry.split('|');
        if (f.size() > 3) return std::nullopt;
        solutions::ChoiceDef::Query qd;
        for (const auto& k : f[0].split(sep, Qt::SkipEmptyParts)) qd.kinds.push_back(k.toStdString());
        if (qd.kinds.empty()) return std::nullopt;
        if (f.size() > 1)
            for (const auto& c : f[1].split(sep, Qt::SkipEmptyParts)) qd.columns.push_back(c.toStdString());
        if (f.size() > 2) {
            QString when = f[2];
            auto w = parseWhen(when.replace(',', ';'));
            if (!w) return std::nullopt;
            for (const auto& c : *w) qd.when.push_back(Json::array({c.choice, c.op, c.value}));
        }
        out.push_back(std::move(qd));
    }
    return out;
}
QString queryText(const std::vector<solutions::ChoiceDef::Query>& query) {
    QStringList out;
    for (const auto& qd : query) {
        QStringList k, c, w;
        for (const auto& x : qd.kinds) k << q(x);
        for (const auto& x : qd.columns) c << q(x);
        for (const auto& x : qd.when)
            w << q(x[0].get<std::string>()) + " " + q(x[1].get<std::string>()) + " " +
                     (x[2].is_boolean() ? QString(x[2].get<bool>() ? "true" : "false") : q(x[2].get<std::string>()));
        QString e = k.join(" ");
        if (!c.isEmpty() || !w.isEmpty()) e += " | " + c.join(" ");
        if (!w.isEmpty()) e += " | " + w.join(", ");
        out << e;
    }
    return out.join("; ");
}

}

QString SolutionRecorder::prompt() const { return text("ui.wait.record"); }

SolutionRecorder::SolutionRecorder(api::Session& session, QWidget* parent) : CommandPanel(parent), s_(session) {
    setObjectName("solutionRecorder");
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* scroll = new QScrollArea;
    scroll->setObjectName("recScroll");
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll);
    auto* body = new QWidget;
    scroll->setWidget(body);
    auto* v = new QVBoxLayout(body);
    v->addWidget(new QLabel("<b>" + text("ui.record.title") + "</b>"));
    auto* head = new QFormLayout;
    title_ = new QLineEdit;
    title_->setObjectName("recTitle");
    section_ = new QLineEdit;
    section_->setObjectName("recSection");
    description_ = new QLineEdit;
    description_->setObjectName("recDescription");
    head->addRow(txt("ui.common.name"), title_);
    head->addRow(txt("ui.common.section2"), section_);
    head->addRow(txt("ui.record.description"), description_);
    v->addLayout(head);
    auto* editRow = new QHBoxLayout;
    saved_ = new QComboBox;
    saved_->setObjectName("recSaved");
    auto* openSavedB = button(txt("ui.record.openSaved"), "recOpenSaved");
    editRow->addWidget(saved_, 1);
    editRow->addWidget(openSavedB);
    v->addLayout(editRow);
    editing_ = new QLabel;
    editing_->setObjectName("recEditing");
    editing_->setWordWrap(true);
    v->addWidget(editing_);
    v->addWidget(new QLabel(text("ui.record.inputs")));
    inputsList_ = list("recInputs");
    v->addWidget(inputsList_);
    auto* inForm = new QFormLayout;
    inputKind_ = new QComboBox;
    inputKind_->setObjectName("recInputKind");
    inputKind_->addItem(txt("ui.record.planarFace"), "face");
    inputKind_->addItem(txt("ui.record.cylindricalFace"), "cylinder");
    inputKind_->addItem(txt("ui.record.pointOnFace"), "point");
    inputTitle_ = new QLineEdit;
    inputTitle_->setObjectName("recInputTitle");
    inForm->addRow(txt("ui.record.inputType"), inputKind_);
    inForm->addRow(txt("ui.record.inputName"), inputTitle_);
    inputOptional_ = new QCheckBox(txt("ui.record.optionalInput"));
    inputOptional_->setObjectName("recInputOptional");
    inForm->addRow(QString(), inputOptional_);
    v->addLayout(inForm);
    auto* inButtons = new QHBoxLayout;
    auto* addInputB = button(txt("ui.record.addInput"), "recAddInput");
    auto* removeInputB = button(txt("ui.record.removeInput"), "recRemoveInput");
    inButtons->addWidget(addInputB);
    inButtons->addWidget(removeInputB);
    inButtons->addStretch(1);
    v->addLayout(inButtons);
    auto* packRow = new QHBoxLayout;
    pack_ = new QCheckBox(txt("ui.record.measureThePartStackProbe"));
    pack_->setObjectName("recPack");
    probe_ = new QLineEdit("1 mm");
    probe_->setObjectName("recProbe");
    packRow->addWidget(pack_);
    packRow->addWidget(probe_, 1);
    v->addLayout(packRow);
    auto* packEndForm = new QFormLayout;
    packEnd_ = new QComboBox;
    packEnd_->setObjectName("recPackEnd");
    packEndForm->addRow(txt("ui.record.packEnd"), packEnd_);
    v->addLayout(packEndForm);
    v->addWidget(new QLabel(text("ui.record.tables")));
    tablesList_ = list("recTables", 60);
    v->addWidget(tablesList_);
    auto* tRow = new QHBoxLayout;
    tableSource_ = new QComboBox;
    tableSource_->setObjectName("recTableSource");
    auto* addTableB = button(txt("ui.record.addTable"), "recAddTable");
    auto* removeTableB = button(txt("ui.record.removeTable"), "recRemoveTable");
    tRow->addWidget(tableSource_, 1);
    tRow->addWidget(addTableB);
    tRow->addWidget(removeTableB);
    v->addLayout(tRow);
    tableCsv_ = new QPlainTextEdit;
    tableCsv_->setObjectName("recTableCsv");
    tableCsv_->setMaximumHeight(80);
    tableCsv_->setPlaceholderText(txt("ui.record.csvPlaceholder"));
    v->addWidget(tableCsv_);
    v->addWidget(new QLabel(text("ui.record.choices")));
    choicesList_ = list("recChoices", 60);
    v->addWidget(choicesList_);
    auto* chForm = new QFormLayout;
    choiceKind_ = new QComboBox;
    choiceKind_->setObjectName("recChoiceKind");
    choiceKind_->addItem(txt("ui.record.choiceList"), "list");
    choiceKind_->addItem(txt("ui.record.choiceBool"), "bool");
    choiceKind_->addItem(txt("ui.record.choiceLength"), "length");
    choiceKind_->addItem(txt("ui.record.choiceValue"), "value");
    choiceKind_->addItem(txt("ui.record.choiceTable"), "table");
    choiceTitle_ = new QLineEdit;
    choiceTitle_->setObjectName("recChoiceTitle");
    choiceOptions_ = new QLineEdit;
    choiceOptions_->setObjectName("recChoiceOptions");
    choiceOptions_->setPlaceholderText(txt("ui.record.choiceOptionsHint"));
    choiceDefault_ = new QLineEdit;
    choiceDefault_->setObjectName("recChoiceDefault");
    chForm->addRow(txt("ui.record.choiceType"), choiceKind_);
    chForm->addRow(txt("ui.common.name3"), choiceTitle_);
    chForm->addRow(txt("ui.record.choiceOptions"), choiceOptions_);
    chForm->addRow(txt("ui.record.choiceDefault"), choiceDefault_);
    choiceQuery_ = new QLineEdit;
    choiceQuery_->setObjectName("recChoiceQuery");
    choiceQuery_->setPlaceholderText(txt("ui.record.choiceQueryHint"));
    choiceVariants_ = new QLineEdit;
    choiceVariants_->setObjectName("recChoiceVariants");
    choiceAuto_ = new QLineEdit;
    choiceAuto_->setObjectName("recChoiceAuto");
    choiceAuto_->setPlaceholderText(txt("ui.record.choiceAutoHint"));
    chForm->addRow(txt("ui.record.choiceQuery"), choiceQuery_);
    chForm->addRow(txt("ui.record.choiceVariants"), choiceVariants_);
    chForm->addRow(txt("ui.record.choiceAuto"), choiceAuto_);
    v->addLayout(chForm);
    auto* chButtons = new QHBoxLayout;
    auto* addChoiceB = button(txt("ui.record.addChoice"), "recAddChoice");
    auto* removeChoiceB = button(txt("ui.record.removeChoice"), "recRemoveChoice");
    chButtons->addWidget(addChoiceB);
    chButtons->addWidget(removeChoiceB);
    chButtons->addStretch(1);
    v->addLayout(chButtons);
    v->addWidget(new QLabel(text("ui.record.rules")));
    rulesList_ = list("recRules");
    v->addWidget(rulesList_);
    names_ = new QLabel;
    names_->setObjectName("recNames");
    names_->setWordWrap(true);
    names_->setTextFormat(Qt::PlainText);
    v->addWidget(names_);
    ruleForm_ = new QFormLayout;
    ruleKind_ = new QComboBox;
    ruleKind_->setObjectName("recRuleKind");
    ruleKind_->addItem(txt("ui.record.formula"), "let");
    ruleKind_->addItem(txt("ui.record.tableRowLookup"), "select");
    ruleName_ = new QLineEdit;
    ruleName_->setObjectName("recRuleName");
    ruleTable_ = new QComboBox;
    ruleTable_->setObjectName("recRuleTable");
    ruleColumn_ = new QComboBox;
    ruleColumn_->setObjectName("recRuleColumn");
    ruleOp_ = new QComboBox;
    ruleOp_->setObjectName("recRuleOp");
    for (const char* op : {"=", "!=", "<", "<=", ">", ">="}) ruleOp_->addItem(op, op);
    ruleExpr_ = new QLineEdit;
    ruleExpr_->setObjectName("recRuleExpr");
    ruleOrder_ = new QComboBox;
    ruleOrder_->setObjectName("recRuleOrder");
    ruleOrder_->addItem(txt("ui.record.asInTable"), "");
    ruleOrder_->addItem(txt("ui.record.ascending"), "asc");
    ruleOrder_->addItem(txt("ui.record.descending"), "desc");
    ruleForm_->addRow(txt("ui.record.ruleType"), ruleKind_);
    ruleForm_->addRow(txt("ui.common.name3"), ruleName_);
    ruleForm_->addRow(txt("ui.record.table"), ruleTable_);
    ruleForm_->addRow(txt("ui.record.column"), ruleColumn_);
    ruleForm_->addRow(txt("ui.record.condition"), ruleOp_);
    ruleForm_->addRow(txt("ui.common.expression"), ruleExpr_);
    ruleForm_->addRow(txt("ui.record.order"), ruleOrder_);
    ruleWhere_ = new QLineEdit;
    ruleWhere_->setObjectName("recRuleWhere");
    ruleWhere_->setPlaceholderText(txt("ui.record.whereHint"));
    ruleWhen_ = new QLineEdit;
    ruleWhen_->setObjectName("recRuleWhen");
    ruleWhen_->setPlaceholderText(txt("ui.record.whenHint"));
    ruleForm_->addRow(txt("ui.record.moreConditions"), ruleWhere_);
    ruleNearest_ = new QCheckBox(txt("ui.record.nearest"));
    ruleNearest_->setObjectName("recRuleNearest");
    ruleForm_->addRow(QString(), ruleNearest_);
    ruleForm_->addRow(txt("ui.record.when"), ruleWhen_);
    selectFields_ = {ruleTable_, ruleColumn_, ruleOp_, ruleOrder_, ruleWhere_, ruleNearest_};
    v->addLayout(ruleForm_);
    auto* rButtons = new QHBoxLayout;
    auto* addRuleB = button(txt("ui.record.addRule"), "recAddRule");
    auto* removeRuleB = button(txt("ui.record.removeRule"), "recRemoveRule");
    rButtons->addWidget(addRuleB);
    rButtons->addWidget(removeRuleB);
    rButtons->addStretch(1);
    v->addLayout(rButtons);
    v->addWidget(new QLabel(text("ui.record.outputs")));
    outputsList_ = list("recOutputs");
    v->addWidget(outputsList_);
    outputForm_ = new QFormLayout;
    outputKind_ = new QComboBox;
    outputKind_->setObjectName("recOutputKind");
    outputKind_->addItem(txt("ui.record.cutByRevolvedBody"), "revolve");
    outputKind_->addItem(txt("ui.record.cutByBlock"), "box");
    outputKind_->addItem(txt("ui.record.cutByDisc"), "disc");
    outputKind_->addItem(txt("ui.record.cutByPrism"), "prism");
    outputKind_->addItem(txt("ui.record.libraryPart"), "part");
    outputTitle_ = new QLineEdit;
    outputTitle_->setObjectName("recOutputTitle");
    outputParts_ = new QComboBox;
    outputParts_->setObjectName("recOutputParts");
    outputGeometry_ = new QPlainTextEdit;
    outputGeometry_->setObjectName("recOutputGeometry");
    outputGeometry_->setMaximumHeight(90);
    outputGeometry_->setPlaceholderText(txt("ui.record.rZOneLinePer"));
    outputTable_ = new QComboBox;
    outputTable_->setObjectName("recOutputTable");
    outputRow_ = new QComboBox;
    outputRow_->setObjectName("recOutputRow");
    outputZ_ = new QLineEdit("0 mm");
    outputZ_->setObjectName("recOutputZ");
    outputDirection_ = new QComboBox;
    outputDirection_->setObjectName("recOutputDirection");
    outputDirection_->addItem(txt("ui.record.intoMaterial"), "in");
    outputDirection_->addItem(txt("ui.record.outOfMaterial"), "out");
    outputForm_->addRow(txt("ui.record.outputType"), outputKind_);
    outputForm_->addRow(txt("ui.record.outputName"), outputTitle_);
    outputForm_->addRow(txt("ui.record.parts"), outputParts_);
    outputForm_->addRow(txt("ui.common.profile"), outputGeometry_);
    outputForm_->addRow(txt("ui.record.partTable"), outputTable_);
    outputForm_->addRow(txt("ui.record.row"), outputRow_);
    outputForm_->addRow(txt("ui.record.axialOffset"), outputZ_);
    outputX_ = new QLineEdit;
    outputX_->setObjectName("recOutputX");
    outputY_ = new QLineEdit;
    outputY_->setObjectName("recOutputY");
    outputForm_->addRow(txt("ui.record.offsetX"), outputX_);
    outputForm_->addRow(txt("ui.record.offsetY"), outputY_);
    outputForm_->addRow(txt("ui.common.direction"), outputDirection_);
    outputAxis_ = new QComboBox;
    outputAxis_->setObjectName("recOutputAxis");
    outputAxis_->addItem(txt("ui.record.alongFrameAxis"), "");
    outputAxis_->addItem("X", "x");
    outputAxis_->addItem("Y", "y");
    outputZRange_ = new QLineEdit;
    outputZRange_->setObjectName("recOutputZRange");
    outputZRange_->setPlaceholderText(txt("ui.record.prismZHint"));
    outputTwist_ = new QLineEdit;
    outputTwist_->setObjectName("recOutputTwist");
    outputPattern_ = new QLineEdit;
    outputPattern_->setObjectName("recOutputPattern");
    outputPattern_->setPlaceholderText(txt("ui.record.patternHint"));
    outputForm_->addRow(txt("ui.record.toolAxis"), outputAxis_);
    outputForm_->addRow(txt("ui.record.prismZ"), outputZRange_);
    outputForm_->addRow(txt("ui.record.twist"), outputTwist_);
    outputForm_->addRow(txt("ui.record.pattern"), outputPattern_);
    outputThread_ = new QLineEdit;
    outputThread_->setObjectName("recOutputThread");
    outputThread_->setPlaceholderText(txt("ui.record.threadHint"));
    outputFit_ = new QLineEdit;
    outputFit_->setObjectName("recOutputFit");
    outputWhen_ = new QLineEdit;
    outputWhen_->setObjectName("recOutputWhen");
    outputWhen_->setPlaceholderText(txt("ui.record.whenHint"));
    outputForm_->addRow(txt("ui.record.thread"), outputThread_);
    outputForm_->addRow(txt("ui.record.fit"), outputFit_);
    outputForm_->addRow(txt("ui.record.when"), outputWhen_);
    cutFields_ = {outputParts_, outputGeometry_, outputThread_, outputFit_, outputPattern_};
    partFields_ = {outputTable_, outputRow_, outputZ_, outputX_, outputY_, outputDirection_};
    v->addLayout(outputForm_);
    auto* oButtons = new QHBoxLayout;
    auto* addOutputB = button(txt("ui.record.addOutput"), "recAddOutput");
    auto* removeOutputB = button(txt("ui.record.removeOutput"), "recRemoveOutput");
    oButtons->addWidget(addOutputB);
    oButtons->addWidget(removeOutputB);
    oButtons->addStretch(1);
    v->addLayout(oButtons);
    result_ = new QLabel;
    result_->setObjectName("recResult");
    result_->setWordWrap(true);
    result_->setTextFormat(Qt::PlainText);
    v->addWidget(result_);
    message_ = app_widgets::createPanelMessage("recMessage");
    v->addWidget(message_->widget());
    v->addStretch(1);
    auto* buttons = new QHBoxLayout;
    save_ = button(txt("ui.record.saveAsSolution"), "recSave");
    setAcceptButton(save_, QString());
    auto* cancel = button(txt("ui.common.cancel"), "recCancel");
    buttons->addWidget(save_);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    outer->addLayout(buttons);

    connect(addInputB, &QPushButton::clicked, this, [this] { addInput(); });
    connect(removeInputB, &QPushButton::clicked, this, [this] {
        const int r = inputsList_->currentRow();
        if (r < 0 || r >= int(inputs_.size())) return setMessage(text("ui.record.needInput"));
        examples_.erase(inputs_[size_t(r)].id);
        inputs_.erase(inputs_.begin() + r);
        rebuild();
    });
    connect(pack_, &QCheckBox::clicked, this, [this] { rebuild(); });
    connect(probe_, &QLineEdit::editingFinished, this, [this] {
        if (pack_->isChecked()) rebuild();
    });
    connect(packEnd_, &QComboBox::activated, this, [this] {
        packEndId_ = packEnd_->currentData().toString().toStdString();
        rebuild();
    });
    connect(addTableB, &QPushButton::clicked, this, [this] { addTable(); });
    connect(removeTableB, &QPushButton::clicked, this, [this] {
        const int r = tablesList_->currentRow();
        if (r < 0 || r >= int(tables_.size())) return;
        tables_.erase(tables_.begin() + r);
        rebuild();
    });
    connect(addChoiceB, &QPushButton::clicked, this, [this] { addChoice(); });
    connect(removeChoiceB, &QPushButton::clicked, this, [this] {
        const int r = choicesList_->currentRow();
        if (r < 0 || r >= int(choices_.size())) return;
        choices_.erase(choices_.begin() + r);
        rebuild();
    });
    connect(openSavedB, &QPushButton::clicked, this, [this] {
        if (saved_->currentIndex() >= 0) emit openSaved(saved_->currentData().toString());
    });
    connect(ruleKind_, &QComboBox::currentIndexChanged, this, [this] { syncFields(); });
    connect(ruleTable_, &QComboBox::currentIndexChanged, this, [this] {
        if (syncing_) return;
        ruleColumn_->clear();
        for (const auto& c : columnsOf(ruleTable_->currentData().toString().toStdString())) ruleColumn_->addItem(q(c), q(c));
    });
    connect(addRuleB, &QPushButton::clicked, this, [this] { addRule(); });
    connect(removeRuleB, &QPushButton::clicked, this, [this] {
        const int r = rulesList_->currentRow();
        if (r < 0 || r >= int(rules_.size())) return;
        rules_.erase(rules_.begin() + r);
        rebuild();
    });
    connect(outputKind_, &QComboBox::currentIndexChanged, this, [this] { syncFields(); });
    connect(addOutputB, &QPushButton::clicked, this, [this] { addOutput(); });
    connect(removeOutputB, &QPushButton::clicked, this, [this] {
        const int r = outputsList_->currentRow();
        if (r < 0 || r >= int(outputs_.size())) return;
        outputs_.erase(outputs_.begin() + r);
        rebuild();
    });
    for (QLineEdit* e : {title_, section_, description_})
        connect(e, &QLineEdit::editingFinished, this, [this] { rebuild(); });
    connect(save_, &QPushButton::clicked, this, [this] {
        if (canSave()) emit accepted();
    });
    connect(cancel, &QPushButton::clicked, this, &SolutionRecorder::cancelled);
}

void SolutionRecorder::reset() {
    inputs_.clear();
    examples_ = Json::object();
    tables_.clear();
    rules_.clear();
    outputs_.clear();
    title_->setText(txt("ui.record.mySolution"));
    section_->setText(txt("ui.record.mySolutions"));
    description_->clear();
    inputTitle_->clear();
    pack_->setChecked(false);
    probe_->setText("1 mm");
    ruleName_->clear();
    ruleExpr_->clear();
    outputTitle_->clear();
    outputGeometry_->clear();
    outputZ_->setText("0 mm");
    choices_.clear();
    csv_.clear();
    editDir_.clear();
    editId_.clear();
    editing_->clear();
    tableCsv_->clear();
    for (QLineEdit* e : {choiceTitle_, choiceOptions_, choiceDefault_, ruleWhere_, ruleWhen_, outputWhen_, outputThread_, outputFit_,
                         choiceQuery_, choiceVariants_, choiceAuto_, outputX_, outputY_, outputZRange_, outputTwist_, outputPattern_})
        e->clear();
    inputOptional_->setChecked(false);
    ruleNearest_->setChecked(false);
    packEndId_.clear();
    message_->clearMessage();
    for (QComboBox* c : {inputKind_, choiceKind_, ruleKind_, ruleOp_, ruleOrder_, outputKind_, outputDirection_, outputAxis_}) c->setCurrentIndex(0);
    for (QComboBox* c : {ruleTable_, ruleColumn_, outputParts_, outputTable_, outputRow_}) c->clear();
    fillTableSources();
    tableSource_->setCurrentIndex(0);
    rebuild();
}

void SolutionRecorder::fillTableSources() {
    const QVariant keep = tableSource_->currentData();
    tableSource_->clear();
    std::vector<std::pair<QString, QString>> items;
    for (const auto& it : api_library::of(s_).libraryCatalog()->items)
        if (it.shadowedBy.empty()) items.emplace_back(q(api_library::of(s_).libraryText(it.package.description.title)), q(it.package.description.id));
    std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [title, id] : items) tableSource_->addItem(title, id);
    tableSource_->addItem(txt("ui.record.holeTableBuiltIn"), HOLES_SOURCE);
    tableSource_->addItem(txt("ui.record.tapDrillsBuiltIn"), DRILLS_SOURCE);
    tableSource_->addItem(txt("ui.record.ownCsvTable"), CSV_SOURCE);
    if (const int i = tableSource_->findData(keep); i >= 0) tableSource_->setCurrentIndex(i);
}

void SolutionRecorder::retranslate() {
    fillTableSources();
    rebuild();
}

void SolutionRecorder::setEditable(std::vector<std::pair<QString, std::string>> items) {
    saved_->clear();
    std::stable_sort(items.begin(), items.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [title, id] : items) saved_->addItem(title, q(id));
}

void SolutionRecorder::load(const solutions::Recording& r, const std::string& dir) {
    const Json examples = examples_;
    reset();
    for (const auto& in : r.inputs)
        if (examples.contains(in.id)) examples_[in.id] = examples[in.id];
    editDir_ = dir;
    editId_ = r.id;
    title_->setText(q(r.title));
    QStringList sec;
    for (const auto& x : r.section) sec << librarySectionText(x);
    section_->setText(sec.join(" / "));
    description_->setText(q(r.description));
    inputs_ = r.inputs;
    packEndId_ = r.packEnd;
    if (r.probe) {
        pack_->setChecked(true);
        probe_->setText(q(*r.probe));
    }
    choices_ = r.choices;
    csv_ = r.csv;
    for (const auto& t : r.tables) {
        Table x;
        x.def = t;
        if (!t.builtin.empty()) {
            x.title = t.builtin == "tapDrills" ? txt("ui.record.tapDrillsBuiltIn") : txt("ui.record.holeTableBuiltIn");
            x.columns = t.builtin == "tapDrills" ? std::vector<std::string>{"d", "P", "drill"} : solutions::holesTable(Json::object()).columns;
        } else if (!t.file.empty()) {
            x.title = t.title.empty() ? txt("ui.record.ownCsvTable") : q(t.title);
            if (auto parsed = solutions::recordedTables(r); parsed && parsed->count(t.id)) x.columns = parsed->at(t.id).columns;
        } else if (const library::CatalogItem* it = api_library::of(s_).libraryCatalog()->find(t.library)) {
            x.title = q(it->package.description.title);
            x.columns = it->package.sizes.columns;
        } else {
            x.title = q(t.library);
        }
        tables_.push_back(std::move(x));
    }
    rules_ = r.rules;
    outputs_ = r.outputs;
    editing_->setText(text("ui.record.editing", {{"dir", q(dir)}}));
    rebuild();
}

std::map<std::string, std::string> SolutionRecorder::files() const {
    std::map<std::string, std::string> out;
    for (const auto& t : tables_)
        if (!t.def.file.empty())
            if (auto it = csv_.find(t.def.id); it != csv_.end()) out[t.def.id + ".csv"] = it->second;
    return out;
}

void SolutionRecorder::addChoice() {
    solutions::ChoiceDef c;
    c.type = choiceKind_->currentData().toString().toStdString();
    c.title = choiceTitle_->text().trimmed().toStdString();
    if (c.title.empty()) return setMessage(text("ui.record.needChoice"));
    c.id = freeId("c", choices_, [](const solutions::ChoiceDef& x) { return x.id; });
    const QString opts = choiceOptions_->text().trimmed();
    if (c.type == "list" || c.type == "table") {
        for (const auto& o : parts(opts, ',')) c.options.push_back(o.toStdString());
        if (c.type == "table") {
            auto query = parseQuery(choiceQuery_->text());
            if (!query) return setMessage(text("ui.record.needCondition"));
            c.query = *query;
        }
        if (c.options.empty() && c.query.empty()) return setMessage(text("ui.record.needChoice"));
    } else if (c.type == "value") {
        const int dot = opts.indexOf('.');
        if (dot <= 0) return setMessage(text("ui.record.needChoice"));
        c.fromTable = opts.left(dot).trimmed().toStdString();
        c.fromColumn = opts.mid(dot + 1).trimmed().toStdString();
    }
    if (c.type == "bool") c.variants = choiceVariants_->text().trimmed().toStdString();
    if (c.type == "value" && !choiceAuto_->text().trimmed().isEmpty()) {
        const auto a = parts(choiceAuto_->text(), ';');
        if (a.size() != 2) return setMessage(text("ui.record.needChoice"));
        c.autoChoice = a[0].toStdString(), c.autoRow = a[1].toStdString();
    }
    const QString def = choiceDefault_->text().trimmed();
    if (!def.isEmpty()) c.defaultValue = c.type == "bool" ? Json(def == "true") : Json(def.toStdString());
    choices_.push_back(c);
    for (QLineEdit* e : {choiceTitle_, choiceOptions_, choiceDefault_, choiceQuery_, choiceVariants_, choiceAuto_}) e->clear();
    rebuild();
}

QString SolutionRecorder::title() const { return title_->text().trimmed(); }

QString SolutionRecorder::folder() const {
    QString f = title();
    for (const QChar c : QString("/\\:*?\"<>|")) f.replace(c, '_');
    return f.isEmpty() ? q(recording().id) : f;
}

const SolutionRecorder::Table* SolutionRecorder::table(const std::string& id) const {
    for (const auto& t : tables_)
        if (t.def.id == id) return &t;
    return nullptr;
}

std::vector<std::string> SolutionRecorder::columnsOf(const std::string& ref) const {
    if (ref.empty() || ref[0] != '$') {
        const Table* t = table(ref);
        return t ? t->columns : std::vector<std::string>{};
    }
    std::vector<std::string> out;
    auto add = [&](const std::string& c) {
        if (std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
    };
    for (const auto& c : choices_) {
        if (c.id != ref.substr(1)) continue;
        for (const auto& o : c.options)
            if (const Table* t = table(o))
                for (const auto& col : t->columns) add(col);
        for (const auto& qd : c.query)
            for (const auto& col : qd.columns) add(col);
    }
    return out;
}

solutions::Recording SolutionRecorder::recording() const {
    solutions::Recording r;
    r.title = title().toStdString();
    r.id = "user-sol-" + QCryptographicHash::hash(title().toUtf8(), QCryptographicHash::Sha1).toHex().left(16).toStdString();
    r.description = description_->text().trimmed().toStdString();
    r.section = librarySectionPath(section_->text(), library::LIB_SECTION_USER_SOLUTIONS);
    if (!editId_.empty()) r.id = editId_;
    r.inputs = inputs_;
    if (std::any_of(inputs_.begin(), inputs_.end(), [&](const auto& in) { return in.id == packEndId_ && in.type == "face"; }))
        r.packEnd = packEndId_;
    if (pack_->isChecked()) r.probe = probe_->text().trimmed().toStdString();
    for (const auto& t : tables_) r.tables.push_back(t.def);
    r.choices = choices_;
    r.csv = csv_;
    r.rules = rules_;
    r.outputs = outputs_;
    return r;
}

void SolutionRecorder::addInput() {
    solutions::InputDef in;
    in.type = inputKind_->currentData().toString().toStdString();
    if (in.type == "point" && std::none_of(inputs_.begin(), inputs_.end(), [](const auto& x) { return x.type == "face"; }))
        return setMessage(text("ui.record.needFace"));
    const std::string prefix = in.type == "face" ? "face" : in.type == "cylinder" ? "cyl" : "point";
    in.id = freeId(prefix, inputs_, [](const solutions::InputDef& x) { return x.id; });
    const QString t = inputTitle_->text().trimmed();
    in.title = !t.isEmpty() ? t.toStdString() : in.type == "face" ? txt("ui.common.face") : in.type == "cylinder" ? txt("ui.record.cylinder") : txt("ui.common.point2");
    in.optional = inputOptional_->isChecked();
    inputs_.push_back(in);
    inputTitle_->clear();
    inputOptional_->setChecked(false);
    rebuild();
    inputsList_->setCurrentRow(int(inputs_.size()) - 1);
}

void SolutionRecorder::addTable() {
    const std::string source = tableSource_->currentData().toString().toStdString();
    if (source.empty()) return;
    Table t;
    if (source == HOLES_SOURCE) {
        if (table("holes")) return;
        t.def.id = "holes";
        t.def.builtin = "holes";
        t.title = tableSource_->currentText();
        t.columns = solutions::holesTable(Json::object()).columns;
    } else if (source == DRILLS_SOURCE) {
        if (table("drills")) return;
        t.def.id = "drills";
        t.def.builtin = "tapDrills";
        t.title = tableSource_->currentText();
        t.columns = {"d", "P", "drill"};
    } else if (source == CSV_SOURCE) {
        t.def.id = freeId("t", tables_, [](const Table& x) { return x.def.id; });
        t.def.file = t.def.id + ".csv";
        solutions::Recording one;
        one.tables = {t.def};
        one.csv[t.def.id] = tableCsv_->toPlainText().toStdString();
        auto parsed = solutions::recordedTables(one);
        if (!parsed) {
            Error e = parsed.error();
            return setMessage(errorText(e.with("dir", title().toStdString())));
        }
        t.title = txt("ui.record.ownCsvTable");
        t.columns = parsed->at(t.def.id).columns;
        csv_[t.def.id] = one.csv[t.def.id];
        tableCsv_->clear();
    } else {
        const library::CatalogItem* it = api_library::of(s_).libraryCatalog()->find(source);
        if (!it) return;
        t.def.id = freeId("t", tables_, [](const Table& x) { return x.def.id; });
        t.def.library = source;
        t.title = q(it->package.description.title);
        t.columns = it->package.sizes.columns;
    }
    tables_.push_back(std::move(t));
    rebuild();
}

void SolutionRecorder::addRule() {
    solutions::RecordedRule r;
    r.kind = ruleKind_->currentData().toString().toStdString();
    r.name = ruleName_->text().trimmed().toStdString();
    r.expr = ruleExpr_->text().trimmed().toStdString();
    if (r.kind == "select") {
        r.table = ruleTable_->currentData().toString().toStdString();
        r.column = ruleColumn_->currentData().toString().toStdString();
        r.op = ruleOp_->currentData().toString().toStdString();
        r.order = ruleOrder_->currentData().toString().toStdString();
        r.nearest = ruleNearest_->isChecked();
    }
    if (r.name.empty() || r.expr.empty() || (r.kind == "select" && (r.table.empty() || r.column.empty())))
        return setMessage(text("ui.record.needRule"));
    auto when = parseWhen(ruleWhen_->text());
    auto where = r.kind == "select" ? parseWhere(ruleWhere_->text()) : std::optional<std::vector<solutions::RecordedWhere>>(std::vector<solutions::RecordedWhere>{});
    if (!when || !where) return setMessage(text("ui.record.needCondition"));
    r.when = *when;
    r.where = *where;
    ruleWhere_->clear();
    ruleWhen_->clear();
    ruleNearest_->setChecked(false);
    rules_.push_back(r);
    ruleName_->clear();
    ruleExpr_->clear();
    rebuild();
}

void SolutionRecorder::addOutput() {
    solutions::RecordedOutput o;
    const std::string kind = outputKind_->currentData().toString().toStdString();
    o.kind = kind == "part" ? "part" : "cut";
    const QString t = outputTitle_->text().trimmed();
    o.title = !t.isEmpty() ? t.toStdString() : o.kind == "part" ? txt("ui.common.part") : txt("ui.common.cut");
    if (o.kind == "cut") {
        o.tool = kind;
        o.parts = outputParts_->currentData().toString().toStdString();
        o.geometry = outputGeometry_->toPlainText().toStdString();
        if (o.parts.empty() || outputGeometry_->toPlainText().trimmed().isEmpty()) return setMessage(text("ui.record.needOutput"));
        if (kind == "disc" || kind == "prism") o.axis = outputAxis_->currentData().toString().toStdString();
        if (kind == "disc" && o.axis.empty()) return setMessage(text("ui.record.needOutput"));
        if (kind == "prism") {
            const auto z = parts(outputZRange_->text(), ';');
            if (z.size() != 2) return setMessage(text("ui.record.needOutput"));
            o.zFrom = z[0].toStdString(), o.zTo = z[1].toStdString();
            o.twist = outputTwist_->text().trimmed().toStdString();
        }
        const auto pattern = parts(outputPattern_->text(), ';');
        if (pattern.size() > 2) return setMessage(text("ui.record.needOutput"));
        if (!pattern.empty()) o.patternCount = pattern[0].toStdString();
        if (pattern.size() == 2) o.patternAngle = pattern[1].toStdString();
    } else {
        o.table = outputTable_->currentData().toString().toStdString();
        o.row = outputRow_->currentData().toString().toStdString();
        o.z = outputZ_->text().trimmed().toStdString();
        o.x = outputX_->text().trimmed().toStdString();
        o.y = outputY_->text().trimmed().toStdString();
        o.direction = outputDirection_->currentData().toString().toStdString();
        if (o.table.empty() || o.row.empty() || o.z.empty()) return setMessage(text("ui.record.needOutput"));
    }
    auto when = parseWhen(outputWhen_->text());
    if (!when) return setMessage(text("ui.record.needCondition"));
    o.when = *when;
    if (o.kind == "cut") {
        const auto th = parts(outputThread_->text(), ';');
        if (!th.empty() && th.size() != 3) return setMessage(text("ui.record.needOutput"));
        if (th.size() == 3) o.threadD = th[0].toStdString(), o.threadPitch = th[1].toStdString(), o.threadLength = th[2].toStdString();
        o.fit = outputFit_->text().trimmed().toStdString();
    }
    outputs_.push_back(o);
    outputTitle_->clear();
    outputGeometry_->clear();
    for (QLineEdit* e : {outputWhen_, outputThread_, outputFit_, outputX_, outputY_, outputZRange_, outputTwist_, outputPattern_}) e->clear();
    rebuild();
}

void SolutionRecorder::syncFields() {
    const bool select = ruleKind_->currentData().toString() == "select";
    for (QWidget* w : selectFields_) ruleForm_->setRowVisible(w, select);
    const QString okind = outputKind_->currentData().toString();
    const bool part = okind == "part";
    for (QWidget* w : cutFields_) outputForm_->setRowVisible(w, !part);
    for (QWidget* w : partFields_) outputForm_->setRowVisible(w, part);
    outputForm_->setRowVisible(outputAxis_, okind == "disc" || okind == "prism");
    outputForm_->setRowVisible(outputZRange_, okind == "prism");
    outputForm_->setRowVisible(outputTwist_, okind == "prism");
    outputGeometry_->setPlaceholderText(okind == "box"     ? txt("ui.record.fromToLinesXY")
                                        : okind == "disc"  ? txt("ui.record.discHint")
                                        : okind == "prism" ? txt("ui.record.prismHint")
                                                           : txt("ui.record.rZOneLinePer"));
    auto refill = [](QComboBox* c, const std::vector<std::pair<QString, QString>>& items) {
        const QString keep = c->currentData().toString();
        c->clear();
        for (const auto& [label, value] : items) c->addItem(label, value);
        const int i = c->findData(keep);
        if (i >= 0) c->setCurrentIndex(i);
    };
    syncing_ = true;
    std::vector<std::pair<QString, QString>> tables, libTables, parts, rows;
    for (const auto& t : tables_) {
        tables.emplace_back(q(t.def.id) + " — " + t.title, q(t.def.id));
        if (!t.def.library.empty()) libTables.emplace_back(q(t.def.id) + " — " + t.title, q(t.def.id));
    }
    for (const auto& c : choices_)
        if (c.type == "table") {
            tables.emplace_back("$" + q(c.id) + " — " + q(c.title), "$" + q(c.id));
            libTables.emplace_back("$" + q(c.id) + " — " + q(c.title), "$" + q(c.id));
        }
    {
        std::string frameFace;
        for (const auto& in : inputs_)
            if (in.type == "face" && !in.optional && frameFace.empty()) frameFace = in.id;
        packEnd_->clear();
        packEnd_->addItem(txt("ui.record.noPackEnd"), "");
        for (const auto& in : inputs_)
            if (in.type == "face" && in.id != frameFace) packEnd_->addItem(q(in.id) + " — " + q(in.title), q(in.id));
        const int i = packEnd_->findData(q(packEndId_));
        packEnd_->setCurrentIndex(i >= 0 ? i : 0);
    }
    for (const auto& in : inputs_)
        if (in.type != "point") parts.emplace_back(txt("ui.record.inputPart") + q(in.id), q(in.id));
    if (pack_->isChecked()) {
        parts.emplace_back(txt("ui.record.allPartsOfTheStack"), "pack");
        parts.emplace_back(txt("ui.record.firstPartOfTheStack"), "packFirst");
        parts.emplace_back(txt("ui.record.lastPartOfTheStack"), "packLast");
        parts.emplace_back(txt("ui.record.allButTheLast"), "packButLast");
    }
    for (const auto& r : rules_)
        if (r.kind == "select" && std::none_of(rows.begin(), rows.end(), [&](const auto& x) { return x.second == q(r.name); }))
            rows.emplace_back(q(r.name), q(r.name));
    const QString keepTable = ruleTable_->currentData().toString();
    refill(ruleTable_, tables);
    refill(outputTable_, libTables);
    refill(outputParts_, parts);
    refill(outputRow_, rows);
    syncing_ = false;
    if (ruleTable_->currentData().toString() != keepTable || ruleColumn_->count() == 0) {
        const QString keepColumn = ruleColumn_->currentData().toString();
        ruleColumn_->clear();
        for (const auto& c : columnsOf(ruleTable_->currentData().toString().toStdString())) ruleColumn_->addItem(q(c), q(c));
        const int i = ruleColumn_->findData(keepColumn);
        if (i >= 0) ruleColumn_->setCurrentIndex(i);
    }
}

void SolutionRecorder::fillLists() {
    const int keepIn = inputsList_->currentRow();
    inputsList_->clear();
    for (const auto& in : inputs_) {
        QString value = text("ui.solution.notSet");
        if (examples_.contains(in.id)) {
            const auto& j = examples_[in.id];
            if (j.is_array() && j.size() == 3)
                value = text("ui.solution.point", {{"x", number(j[0].get<double>())}, {"y", number(j[1].get<double>())}, {"z", number(j[2].get<double>())}});
            else if (j.is_string())
                value = labeler_ ? labeler_(j.get<std::string>()) : q(j.get<std::string>());
        }
        inputsList_->addItem(q(in.id) + " — " + q(in.title) + (in.optional ? txt("ui.record.optionalMark") : QString()) + ": " + value);
    }
    inputsList_->setCurrentRow(keepIn >= 0 && keepIn < inputsList_->count() ? keepIn : inputsList_->count() - 1);
    tablesList_->clear();
    for (const auto& t : tables_) {
        QStringList cols;
        for (const auto& c : t.columns) cols << q(c);
        tablesList_->addItem(q(t.def.id) + " — " + t.title + ": " + cols.join(", "));
    }
    choicesList_->clear();
    for (const auto& c : choices_) {
        QStringList opts;
        for (const auto& o : c.options) opts << q(o);
        if (c.type == "value") opts << q(c.fromTable) + "." + q(c.fromColumn);
        QString line = q(c.id) + " — " + q(c.title) + " (" + q(c.type) + (opts.isEmpty() ? QString() : ": " + opts.join(", ")) + ")";
        if (!c.query.empty()) line += txt("ui.record.queryMark") + queryText(c.query);
        if (!c.variants.empty()) line += " → $" + q(c.variants);
        if (!c.autoChoice.empty()) line += " ⟵ " + q(c.autoChoice) + "; " + q(c.autoRow);
        choicesList_->addItem(line);
    }
    rulesList_->clear();
    for (const auto& r : rules_) {
        const QString when = r.when.empty() ? QString() : txt("ui.record.whenMark") + whenText(r.when);
        if (r.kind == "let") {
            rulesList_->addItem(q(r.name) + " = " + q(r.expr) + when);
            continue;
        }
        QString line = q(r.name) + txt("ui.record.row2") + q(r.table) + txt("ui.record.where") + q(r.column) + " " + q(r.op) + " " + q(r.expr);
        for (const auto& w : r.where) line += "; " + q(w.column) + " " + q(w.op) + " " + q(w.expr);
        if (r.order == "asc") line += txt("ui.record.ascending2");
        if (r.order == "desc") line += txt("ui.record.descending2");
        if (r.nearest) line += txt("ui.record.nearestMark");
        rulesList_->addItem(line + when);
    }
    outputsList_->clear();
    for (const auto& o : outputs_)
        outputsList_->addItem(o.kind == "cut" ? q(o.title) + txt("ui.record.cutIn") + q(o.parts) : q(o.title) + txt("ui.record.part") + q(o.table) + txt("ui.record.row3") + q(o.row));
    QStringList names;
    for (const auto& in : inputs_) {
        if (in.type == "cylinder") names << q(in.id) + ".diameter" << q(in.id) + ".length";
        if (in.type == "face") names << q(in.id) + ".depth";
    }
    if (pack_->isChecked()) names << "pack.thickness" << "pack.count" << "pack.firstThickness" << "pack.lastThickness" << "pack.lastStart";
    for (const auto& c : choices_)
        if (c.type == "value" || c.type == "bool" || c.type == "length") names << q(c.id);
    for (const auto& r : rules_) {
        if (r.kind == "let") names << q(r.name);
        else
            for (const auto& c : columnsOf(r.table)) names << q(r.name) + "." + q(c);
    }
    names.removeDuplicates();
    names_->setText(text("ui.record.names", {{"names", names.join(", ")}}));
}

void SolutionRecorder::rebuild() {
    fillLists();
    syncFields();
    definition_.reset();
    plan_.reset();
    message_->clearMessage();
    QStringList lines;
    auto d = solutions::recordDefinition(recording());
    if (!d) {
        Error e = d.error();
        if (!e.stringParam("dir")) e.with("dir", title().toStdString());
        if (!e.stringParam("file")) e.with("file", std::string(solutions::SOL_DESCRIPTION_FILE));
        message_->setMessage(errorText(e));
    } else {
        definition_ = *d;
        auto tables = solutions::recordedTables(recording());
        auto p = tables ? api_solutions::of(s_).solutionDraftPlan(*d, examples_, Json::object(), *tables) : Result<api::SolutionPlan>(tables.error());
        if (!p) message_->setMessage(errorText(p.error()));
        else {
            plan_ = std::move(*p);
            if (plan_->error) message_->setMessage(errorText(*plan_->error));
            else lines = solutionPlanLines(plan_->report);
        }
    }
    result_->setText(lines.join("\n"));
    refreshAccept();
    emit changed();
}

bool SolutionRecorder::canSave() const { return definition_ && plan_ && !plan_->error; }

bool SolutionRecorder::picked(const std::string& ref, std::optional<kernel::SurfaceInfo::Kind> kind,
                              const std::optional<std::array<double, 3>>& at) {
    const int cur = inputsList_->currentRow();
    needed_.clear();
    if (cur < 0 || cur >= int(inputs_.size())) {
        setMessage(needed_ = text("ui.record.needInput"));
        return false;
    }
    const auto places = app_features::createSlotSet(placeSpecs());
    for (size_t k = 0; k < inputs_.size(); ++k)
        if (examples_.contains(inputs_[k].id) && int(k) != cur) places->setObjects(int(k), {SlotObject{inputs_[k].id, {}, {}}});
    places->setCurrent(cur);
    const int row = places->target(SlotObject{ref, slotObjectTypes(kind), {}});
    if (row < 0) {
        setMessage(needed_ = text(inputs_[size_t(cur)].type == "cylinder" ? "ui.solution.needCylinder" : "ui.solution.needPlane"));
        return false;
    }
    const solutions::InputDef in = inputs_[size_t(row)];
    if (in.type == "cylinder") {
        examples_[in.id] = ref;
    } else {
        std::string faceId = in.id;
        if (in.type == "point") {
            for (int k = row - 1; k >= 0; --k)
                if (inputs_[size_t(k)].type == "face") {
                    faceId = inputs_[size_t(k)].id;
                    break;
                }
        }
        examples_[faceId] = ref;
        for (size_t k = 0; k < inputs_.size(); ++k) {
            const auto& p = inputs_[k];
            if (p.type != "point" || !at || (p.id != in.id && examples_.contains(p.id))) continue;
            std::string pf;
            for (size_t m = k; m-- > 0;)
                if (inputs_[m].type == "face") {
                    pf = inputs_[m].id;
                    break;
                }
            if (pf == faceId) examples_[p.id] = Json::array({(*at)[0], (*at)[1], (*at)[2]});
        }
    }
    int next = row;
    for (int k = 1; k <= int(inputs_.size()); ++k) {
        const int r = (row + k) % int(inputs_.size());
        if (!examples_.contains(inputs_[size_t(r)].id)) {
            next = r;
            break;
        }
    }
    rebuild();
    inputsList_->setCurrentRow(next);
    return true;
}

std::vector<SlotSpec> SolutionRecorder::placeSpecs() const {
    std::vector<SlotSpec> specs;
    for (const auto& in : inputs_) {
        SlotSpec sp;
        sp.id = in.id;
        sp.type = in.type == "cylinder" ? "face.cylinder" : in.type == "point" ? "point" : "face.plane";
        if (in.type == "point") sp.accepts = {"face.plane"};
        sp.min = in.optional ? 0 : 1;
        sp.autoFill = in.type != "point" && !in.optional;
        specs.push_back(std::move(sp));
    }
    return specs;
}

SolutionRecorder::~SolutionRecorder() = default;

QMetaObject::Connection SolutionRecorder::onAccepted(QObject* r, std::function<void()> f) {
    return connect(this, &SolutionRecorder::accepted, r, std::move(f));
}
QMetaObject::Connection SolutionRecorder::onOpenSaved(QObject* r, std::function<void(const QString&)> f) {
    return connect(this, &SolutionRecorder::openSaved, r, std::move(f));
}
QMetaObject::Connection SolutionRecorder::onCancelled(QObject* r, std::function<void()> f) {
    return connect(this, &SolutionRecorder::cancelled, r, std::move(f));
}
QMetaObject::Connection SolutionRecorder::onChanged(QObject* r, std::function<void()> f) {
    return connect(this, &SolutionRecorder::changed, r, std::move(f));
}

void SolutionRecorder::setMessage(const QString& m) {
    message_->setMessage(m);
}

std::vector<std::string> SolutionRecorder::chosenFaces() const {
    std::vector<std::string> out;
    for (const auto& [k, v] : examples_.items())
        if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

QString SolutionRecorder::whyNotAccept() const {
    if (message_ && !message_->widget()->isHidden() && !message_->widget()->text().isEmpty()) return message_->widget()->text();
    return needed();
}

}
