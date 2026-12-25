#ifndef A2UI_LOCAL_TOOL_WIDGETS_H
#define A2UI_LOCAL_TOOL_WIDGETS_H

#include <QString>
#include <QStringList>
#include <QWidget>


class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSize;
class QTextEdit;
class QTimer;

namespace a2ui {


class Clock : public QWidget
{
    Q_OBJECT
public:
    explicit Clock(QWidget *parent = 0);
    bool isRunning() const;
    QSize minimumSizeHint() const override;

private slots:
    void updateTime();

private:
    QLabel *timeLabel_;
    QLabel *dateLabel_;
    QTimer *timer_;
};

class NotePad : public QWidget
{
    Q_OBJECT
public:
    explicit NotePad(QWidget *parent = 0);
    QString text() const;
    void setText(const QString &text);
    QSize minimumSizeHint() const override;

private:
    QTextEdit *editor_;
};

} // namespace a2ui

#endif
