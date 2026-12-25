#include "LocalToolWidgets.h"
#include "DemoCard.h"
#include <QDateTime>
#include <QTextEdit>
#include <QTimer>

namespace a2ui {
Clock::Clock(QWidget *parent)
    : QWidget(parent), timeLabel_(new QLabel(this)), timer_(new QTimer(this))
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    initializeCard(this, layout, QStringLiteral("Clock"), QStringLiteral("当前时间"));
    timeLabel_->setObjectName(QStringLiteral("clockTime"));
    timeLabel_->setAlignment(Qt::AlignCenter);
    dateLabel_ = new QLabel(this);
    dateLabel_->setObjectName(QStringLiteral("caption"));
    dateLabel_->setAlignment(Qt::AlignCenter);
    layout->addStretch();
    layout->addWidget(timeLabel_);
    layout->addWidget(dateLabel_);
    layout->addStretch();
    connect(timer_, &QTimer::timeout, this, &Clock::updateTime);
    timer_->start(1000);
    updateTime();
}

bool Clock::isRunning() const { return timer_->isActive(); }
QSize Clock::minimumSizeHint() const { return QWidget::minimumSizeHint().expandedTo(QSize(180, 100)); }

void Clock::updateTime()
{
    const auto now = QDateTime::currentDateTime();
    timeLabel_->setText(now.toString(QStringLiteral("HH:mm:ss")));
    dateLabel_->setText(now.toString(QStringLiteral("yyyy 年 M 月 d 日")));
}

NotePad::NotePad(QWidget *parent)
    : QWidget(parent), editor_(new QTextEdit(this))
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    initializeCard(this, layout, QStringLiteral("NotePad"), QStringLiteral("本地笔记"));
    editor_->setObjectName(QStringLiteral("noteEditor"));
    editor_->setAccessibleName(QStringLiteral("本地笔记"));
    editor_->setPlaceholderText(QStringLiteral("记下想法…"));
    auto *hint = new QLabel(QStringLiteral("临时草稿，不随布局保存"), this);
    hint->setObjectName(QStringLiteral("cardStatus"));
    layout->addWidget(editor_);
    layout->addWidget(hint);
}

QString NotePad::text() const { return editor_->toPlainText(); }
void NotePad::setText(const QString &text) { editor_->setPlainText(text); }
QSize NotePad::minimumSizeHint() const { return QWidget::minimumSizeHint().expandedTo(QSize(200, 180)); }

} // namespace a2ui
