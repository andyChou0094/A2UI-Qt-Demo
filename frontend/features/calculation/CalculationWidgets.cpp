#include "CalculationWidgets.h"
#include "DemoCard.h"
#include "PlaceholderList.h"

#include "CalculationService.h"

#include <QDateTime>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QSizePolicy>
#include <QStringList>
#include <QTextEdit>
#include <QTimer>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QVBoxLayout>

namespace a2ui {

Calculator::Calculator(QWidget *parent)
    : Calculator(static_cast<CalculationService *>(0), parent)
{
}

Calculator::Calculator(CalculationService *service, QWidget *parent)
    : QWidget(parent), service_(service), pendingRequest_(0),
      input_(new QLineEdit(this)), status_(new QLabel(this))
{
    QVBoxLayout *outer = new QVBoxLayout(this);
    initializeCard(this, outer, QStringLiteral("Calculator"), QStringLiteral("计算器"));
    input_->setObjectName(QStringLiteral("calculatorInput"));
    input_->setReadOnly(true);
    input_->setAccessibleName(QStringLiteral("算式与结果"));
    input_->setAlignment(Qt::AlignRight);
    input_->setPlaceholderText(QStringLiteral("0"));
    status_->setObjectName(QStringLiteral("cardStatus"));
    status_->setText(QStringLiteral("就绪"));
    outer->addWidget(input_);

    QGridLayout *buttons = new QGridLayout;
    const QStringList labels = QStringList()
        << QStringLiteral("7") << QStringLiteral("8") << QStringLiteral("9") << QStringLiteral("÷")
        << QStringLiteral("4") << QStringLiteral("5") << QStringLiteral("6") << QStringLiteral("×")
        << QStringLiteral("1") << QStringLiteral("2") << QStringLiteral("3") << QStringLiteral("-")
        << QStringLiteral("C") << QStringLiteral("0") << QStringLiteral("=") << QStringLiteral("+");
    buttons->setSpacing(6);
    for (int column = 0; column < 4; ++column) buttons->setColumnStretch(column, 1);
    for (int index = 0; index < labels.size(); ++index) {
        const QString label = labels.at(index);
        QPushButton *button = new QPushButton(label, this);
        button->setObjectName(QStringLiteral("key"));
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        if (index % 4 == 3) button->setProperty("operatorKey", true);
        if (label == QStringLiteral("C")) button->setProperty("danger", true);
        if (label == QStringLiteral("=")) button->setProperty("primary", true);
        buttons->addWidget(button, index / 4, index % 4);
        connect(button, &QPushButton::clicked, this, [this, label]() {
            pressButton(label);
        });
    }
    outer->addLayout(buttons, 1);
    outer->addWidget(status_);

    if (service_) {
        connect(this, &Calculator::calculationSucceeded, this,
                [this](const QString &expression, double result) {
            status_->setText(QStringLiteral("正在保存"));
            if (!service_->createRecord(expression, result, &pendingRequest_)) {
                pendingRequest_ = 0;
                status_->setText(QStringLiteral("保存失败"));
            }
        });
        connect(service_, &CalculationService::creationFinished, this,
                [this](quint64 request, bool success) {
            if (pendingRequest_ == request) {
                pendingRequest_ = 0;
                status_->setText(success ? QStringLiteral("已持久化") : QStringLiteral("保存失败"));
            }
        });
    }
}

QString Calculator::inputText() const { return input_->text(); }
QString Calculator::statusText() const { return status_->text(); }
void Calculator::setInputText(const QString &text) { pendingRequest_ = 0; input_->setText(text); }

void Calculator::pressButton(const QString &label)
{
    pendingRequest_ = 0;
    const QStringList digits = QStringList()
        << QStringLiteral("0") << QStringLiteral("1") << QStringLiteral("2")
        << QStringLiteral("3") << QStringLiteral("4") << QStringLiteral("5")
        << QStringLiteral("6") << QStringLiteral("7") << QStringLiteral("8")
        << QStringLiteral("9");
    const QStringList operators = QStringList()
        << QStringLiteral("+") << QStringLiteral("-")
        << QStringLiteral("×") << QStringLiteral("÷");

    if (label == QStringLiteral("C")) {
        input_->clear();
        status_->setText(QStringLiteral("就绪"));
        return;
    }

    if (digits.contains(label)) {
        input_->setText(input_->text() + label);
        status_->setText(QStringLiteral("就绪"));
        return;
    }

    if (operators.contains(label)) {
        const QRegularExpression numberPattern(QStringLiteral("^-?[0-9]+(?:\\.[0-9]+)?$"));
        if (!numberPattern.match(input_->text()).hasMatch()) {
            status_->setText(QStringLiteral("非法输入"));
            return;
        }
        input_->setText(input_->text() + label);
        status_->setText(QStringLiteral("就绪"));
        return;
    }

    if (label != QStringLiteral("=")) {
        status_->setText(QStringLiteral("不支持的按钮"));
        return;
    }

    const QString expression = input_->text();
    const QRegularExpression expressionPattern(
        QStringLiteral("^(-?[0-9]+(?:\\.[0-9]+)?)([+\\-×÷])(-?[0-9]+(?:\\.[0-9]+)?)$"));
    const QRegularExpressionMatch match = expressionPattern.match(expression);
    if (!match.hasMatch()) {
        status_->setText(QStringLiteral("非法输入"));
        return;
    }

    bool leftOk = false;
    bool rightOk = false;
    const double left = match.captured(1).toDouble(&leftOk);
    const QString operation = match.captured(2);
    const double right = match.captured(3).toDouble(&rightOk);
    if (!leftOk || !rightOk) {
        status_->setText(QStringLiteral("非法输入"));
        return;
    }
    if (operation == QStringLiteral("÷") && right == 0.0) {
        status_->setText(QStringLiteral("除数不能为零"));
        return;
    }

    double result = 0.0;
    if (operation == QStringLiteral("+")) {
        result = left + right;
    } else if (operation == QStringLiteral("-")) {
        result = left - right;
    } else if (operation == QStringLiteral("×")) {
        result = left * right;
    } else {
        result = left / right;
    }

    input_->setText(QString::number(result, 'g', 15));
    status_->setText(QStringLiteral("计算成功"));
    emit calculationSucceeded(expression, result);
}

QSize Calculator::minimumSizeHint() const { return QWidget::minimumSizeHint().expandedTo(QSize(190, 260)); }

CalculationHistory::CalculationHistory(QWidget *parent)
    : CalculationHistory(static_cast<CalculationService *>(0), parent)
{
}

CalculationHistory::CalculationHistory(CalculationService *service, QWidget *parent)
    : QWidget(parent), service_(service), records_(new PlaceholderList(QStringLiteral("暂无计算记录"), this)),
      note_(new QLineEdit(this)), status_(new QLabel(this)),
      saveNote_(new QPushButton(QStringLiteral("保存备注"), this)),
      deleteRecord_(new QPushButton(QStringLiteral("删除"), this)), pollTimer_(new QTimer(this))
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    initializeCard(this, layout, QStringLiteral("CalculationHistory"), QStringLiteral("计算历史"));
    QPushButton *refreshButton = new QPushButton(QStringLiteral("刷新"), this);
    saveNote_->setProperty("primary", true);
    saveNote_->setEnabled(false);
    deleteRecord_->setEnabled(false);
    note_->setEnabled(false);
    records_->setAccessibleName(QStringLiteral("计算记录"));
    records_->setMinimumHeight(88);
    note_->setAccessibleName(QStringLiteral("记录备注"));
    deleteRecord_->setProperty("danger", true);
    status_->setObjectName(QStringLiteral("cardStatus"));
    status_->setWordWrap(true);
    auto *actions = new QHBoxLayout;
    actions->setSpacing(6);
    actions->addWidget(refreshButton);
    actions->addWidget(deleteRecord_);
    actions->addStretch();
    actions->addWidget(saveNote_);
    layout->addWidget(records_);
    layout->addWidget(note_);
    layout->addLayout(actions);
    layout->addWidget(status_);
    note_->setPlaceholderText(QStringLiteral("选中记录后编辑备注"));
    status_->setText(QStringLiteral("未连接业务服务"));
    connect(refreshButton, &QPushButton::clicked, this, &CalculationHistory::refresh);
    connect(refreshButton, &QPushButton::clicked, this, &CalculationHistory::refreshRequested);
    connect(saveNote_, &QPushButton::clicked, this, &CalculationHistory::saveSelectedNote);
    connect(deleteRecord_, &QPushButton::clicked, this, &CalculationHistory::deleteSelectedRecord);
    connect(records_, &QListWidget::currentRowChanged, this, [this](int row) {
        const QSignalBlocker blocker(note_);
        const bool valid = row >= 0 && row < recordData_.size();
        note_->setEnabled(valid);
        saveNote_->setEnabled(valid && !pendingMutation_);
        deleteRecord_->setEnabled(valid && !pendingMutation_);
        note_->setText(valid
            ? drafts_.value(recordData_.at(row).id, recordData_.at(row).note) : QString());
    });

    connect(note_, &QLineEdit::textChanged, this, [this](const QString &text) {
        const int row = selectedRow();
        if (row >= 0 && row < recordData_.size()) {
            const auto &record = recordData_.at(row);
            if (text == record.note) drafts_.remove(record.id);
            else drafts_[record.id] = text;
        }
    });
    if (service_) {
        connect(service_, &CalculationService::recordsFetched,
                this, &CalculationHistory::applyRecords);
        connect(service_, &CalculationService::recordUpdated,
                this, [this](const CalculationRecord &record) {
                    if (drafts_.value(record.id) == record.note) drafts_.remove(record.id);
                    refresh();
                });
        connect(service_, &CalculationService::recordDeleted,
                this, [this](const QString &) { refresh(); });
        connect(service_, &CalculationService::requestFailed, this,
                [this](CalculationService::Operation operation, const QString &) {
            if (operation == CalculationService::FetchRecords) {
                status_->setText(QStringLiteral("查询失败，保留最后有效记录"));
            }
        });
        connect(service_, &CalculationService::mutationFinished, this,
                [this](quint64 request, CalculationService::Operation operation, const QString &id, bool success) {
            if (request != pendingMutation_) return;
            pendingMutation_ = 0;
            if (success && operation == CalculationService::DeleteRecord) drafts_.remove(id);
            const bool selected = selectedRow() >= 0 && selectedRow() < recordData_.size();
            saveNote_->setEnabled(selected);
            deleteRecord_->setEnabled(selected);
            mutationFeedback_ = success ? QStringLiteral("操作已完成") : QStringLiteral("写入失败，备注草稿已保留");
            status_->setText(mutationFeedback_);
            refresh();
        });
        connect(pollTimer_, &QTimer::timeout, this, &CalculationHistory::refresh);
        pollTimer_->start(2000);
        refresh();
    }
}

void CalculationHistory::setRecords(const QStringList &records)
{
    recordData_.clear();
    const int previousRow = records_->currentRow();
    records_->clear();
    records_->addItems(records);
    if (previousRow >= 0 && previousRow < records_->count()) {
        records_->setCurrentRow(previousRow);
    }
}

int CalculationHistory::recordCount() const { return records_->count(); }
int CalculationHistory::selectedRow() const { return records_->currentRow(); }
void CalculationHistory::selectRow(int row) { records_->setCurrentRow(row); }
void CalculationHistory::setNoteText(const QString &note) { note_->setText(note); }
QString CalculationHistory::noteText() const { return note_->text(); }
QString CalculationHistory::statusText() const { return status_->text(); }

void CalculationHistory::refresh()
{
    if (service_) {
        service_->fetchRecords(50);
    }
}

void CalculationHistory::saveSelectedNote()
{
    const int row = selectedRow();
    if (service_ && !pendingMutation_ && row >= 0 && row < recordData_.size()) {
        mutationFeedback_.clear();
        if (service_->updateNote(recordData_.at(row).id, note_->text(), &pendingMutation_)) {
            saveNote_->setEnabled(false);
            deleteRecord_->setEnabled(false);
            status_->setText(QStringLiteral("正在保存备注"));
        } else {
            mutationFeedback_ = QStringLiteral("无法保存备注，草稿已保留");
            status_->setText(mutationFeedback_);
        }
    }
}

void CalculationHistory::deleteSelectedRecord()
{
    const int row = selectedRow();
    if (service_ && !pendingMutation_ && row >= 0 && row < recordData_.size()) {
        mutationFeedback_.clear();
        if (service_->deleteRecord(recordData_.at(row).id, &pendingMutation_)) {
            saveNote_->setEnabled(false);
            deleteRecord_->setEnabled(false);
            status_->setText(QStringLiteral("正在删除"));
        } else {
            mutationFeedback_ = QStringLiteral("无法删除记录");
            status_->setText(mutationFeedback_);
        }
    }
}

void CalculationHistory::applyRecords(const QList<CalculationRecord> &records)
{
    const int previousRow = selectedRow();
    const QString selectedId = previousRow >= 0 && previousRow < recordData_.size()
        ? recordData_.at(previousRow).id : QString();
    const QSignalBlocker listBlocker(records_);
    const QSignalBlocker noteBlocker(note_);
    recordData_ = records;
    records_->clear();
    int restored = -1;
    for (int index = 0; index < records.size(); ++index) {
        const CalculationRecord &record = records.at(index);
        if (record.id == selectedId) restored = index;
        records_->addItem(QStringLiteral("%1 = %2%3")
            .arg(record.expression)
            .arg(record.result)
            .arg(record.note.isEmpty() ? QString() : QStringLiteral(" — %1").arg(record.note)));
    }
    records_->setCurrentRow(restored);
    note_->setEnabled(restored >= 0);
    saveNote_->setEnabled(restored >= 0 && !pendingMutation_);
    deleteRecord_->setEnabled(restored >= 0 && !pendingMutation_);
    if (restored >= 0) {
        const CalculationRecord &record = records.at(restored);
        note_->setText(drafts_.value(record.id, record.note));
    } else if (!selectedId.isEmpty() && drafts_.contains(selectedId)) {
        note_->setText(drafts_.value(selectedId));
    } else if (!selectedId.isEmpty()) {
        note_->clear();
    }
    if (!selectedId.isEmpty() && restored < 0) {
        status_->setText(QStringLiteral("所选记录已不可用，未提交备注已保留"));
    } else if (!mutationFeedback_.isEmpty()) {
        status_->setText(mutationFeedback_);
    } else if (!pendingMutation_) {
        status_->setText(records.isEmpty() ? QStringLiteral("暂无计算记录") : QStringLiteral("已同步"));
    }

}

QSize CalculationHistory::minimumSizeHint() const { return QWidget::minimumSizeHint().expandedTo(QSize(220, 240)); }

CalculationStats::CalculationStats(QWidget *parent)
    : CalculationStats(static_cast<CalculationService *>(0), parent)
{
}

CalculationStats::CalculationStats(CalculationService *service, QWidget *parent)
    : QWidget(parent), service_(service), countValue_(0), countLabel_(new QLabel(this)),
      latestLabel_(new QLabel(this)), statusLabel_(new QLabel(this)), pollTimer_(new QTimer(this))
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    initializeCard(this, layout, QStringLiteral("CalculationStats"), QStringLiteral("计算摘要"));
    auto *count = new QHBoxLayout;
    countLabel_->setObjectName(QStringLiteral("recordCount"));
    count->addWidget(countLabel_);
    auto *unit = new QLabel(QStringLiteral("条计算记录"), this);
    unit->setObjectName(QStringLiteral("caption"));
    count->addWidget(unit, 1);
    layout->addLayout(count);
    auto *caption = new QLabel(QStringLiteral("最近一次计算"), this);
    caption->setObjectName(QStringLiteral("caption"));
    layout->addWidget(caption);
    latestLabel_->setObjectName(QStringLiteral("latestCalculation"));
    latestLabel_->setWordWrap(true);
    latestLabel_->setTextFormat(Qt::PlainText);
    layout->addWidget(latestLabel_);
    layout->addStretch(1);
    statusLabel_->setObjectName(QStringLiteral("cardStatus"));
    layout->addWidget(statusLabel_);
    setSummary(0, QString());
    statusLabel_->setText(service_ ? QStringLiteral("等待同步") : QStringLiteral("未连接业务服务"));
    if (service_) {
        connect(service_, &CalculationService::summaryFetched, this,
                [this](const CalculationSummary &summary) {
            const QString latest = summary.hasLatest
                ? QStringLiteral("%1 = %2").arg(summary.latest.expression).arg(summary.latest.result)
                : QString();
            setSummary(summary.count, latest);
            statusLabel_->setText(QStringLiteral("已同步"));
        });
        connect(service_, &CalculationService::requestFailed, this,
                [this](CalculationService::Operation operation, const QString &) {
            if (operation == CalculationService::FetchSummary) {
                statusLabel_->setText(QStringLiteral("摘要已过期"));
            }
        });
        connect(pollTimer_, &QTimer::timeout, this, &CalculationStats::refresh);
        pollTimer_->start(2000);
        refresh();
    }
}

void CalculationStats::setSummary(int count, const QString &latest)
{
    countValue_ = count;
    latestValue_ = latest;
    countLabel_->setText(QString::number(count));
    latestLabel_->setText(latest.isEmpty() ? QStringLiteral("暂无记录") : latest);
}

int CalculationStats::count() const { return countValue_; }
QString CalculationStats::latest() const { return latestValue_; }
QString CalculationStats::statusText() const { return statusLabel_->text(); }

void CalculationStats::refresh()
{
    if (service_) {
        service_->fetchSummary();
    }
}

QSize CalculationStats::minimumSizeHint() const { return QWidget::minimumSizeHint().expandedTo(QSize(180, 140)); }

} // namespace a2ui
