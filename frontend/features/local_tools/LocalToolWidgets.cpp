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
    layout->addWidget(timeLabel_);
    connect(timer_, &QTimer::timeout, this, &Clock::updateTime);
    timer_->start(1000);
    updateTime();
}

bool Clock::isRunning() const { return timer_->isActive(); }
QSize Clock::minimumSizeHint() const { return QWidget::minimumSizeHint().expandedTo(QSize(180, 100)); }

void Clock::updateTime()
{
    timeLabel_->setText(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")));
}

NotePad::NotePad(QWidget *parent)
    : QWidget(parent), editor_(new QTextEdit(this))
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    initializeCard(this, layout, QStringLiteral("NotePad"), QStringLiteral("本地笔记"));
    editor_->setPlaceholderText(QStringLiteral("输入未提交的本地笔记…"));
    layout->addWidget(editor_);
}

QString NotePad::text() const { return editor_->toPlainText(); }
void NotePad::setText(const QString &text) { editor_->setPlainText(text); }
QSize NotePad::minimumSizeHint() const { return QWidget::minimumSizeHint().expandedTo(QSize(200, 180)); }

} // namespace a2ui
