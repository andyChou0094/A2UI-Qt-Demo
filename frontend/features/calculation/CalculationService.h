#ifndef A2UI_CALCULATION_SERVICE_H
#define A2UI_CALCULATION_SERVICE_H

#include "CalculationRecord.h"

#include <QByteArray>
#include <QJsonDocument>
#include <QObject>
#include <QMap>
#include <QSet>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace a2ui {

class CalculationServiceConfig
{
public:
    CalculationServiceConfig();
    CalculationServiceConfig(const QUrl &baseUrl, int timeoutMilliseconds);

    static CalculationServiceConfig fromApplication();
    bool validate(QString *errorMessage = 0) const;

    QUrl baseUrl;
    int timeoutMilliseconds;
};

class CalculationService : public QObject
{
    Q_OBJECT
public:
    enum Operation {
        CreateRecord,
        FetchRecords,
        UpdateNote,
        DeleteRecord,
        FetchSummary
    };
    Q_ENUM(Operation)

    explicit CalculationService(const CalculationServiceConfig &config,
                                QObject *parent = 0);

    bool isConfigured() const;
    QString configurationError() const;

    bool createRecord(const QString &expression, double result, quint64 *requestId = nullptr);
    bool fetchRecords(int limit = 50);
    bool updateNote(const QString &id, const QString &note, quint64 *requestId = nullptr);
    bool deleteRecord(const QString &id, quint64 *requestId = nullptr);
    bool fetchSummary();

signals:
    void creationFinished(quint64 requestId, bool success);
    void mutationFinished(quint64 requestId, Operation operation, const QString &resourceId, bool success);
    void recordCreated(const a2ui::CalculationRecord &record);
    void recordsFetched(const QList<a2ui::CalculationRecord> &records);
    void recordUpdated(const a2ui::CalculationRecord &record);
    void recordDeleted(const QString &id);
    void summaryFetched(const a2ui::CalculationSummary &summary);
    void requestFailed(a2ui::CalculationService::Operation operation,
                       const QString &message);

private:
    QUrl endpoint(const QString &path) const;
    bool send(Operation operation,
              const QByteArray &method,
              const QUrl &url,
              const QJsonDocument &payload = QJsonDocument(), quint64 *requestId = nullptr);
    void handleFinished(Operation operation,
                        const QString &resourceId,
                        QNetworkReply *reply);
    void fail(Operation operation, const QString &message);

    CalculationServiceConfig config_;
    QNetworkAccessManager *network_;
    QString configurationError_;
    quint64 sequence_ = 0;
    quint64 writeFence_ = 0;
    QMap<Operation, quint64> acceptedReads_;
    QSet<QString> pendingMutations_;
    QSet<QUrl> pendingReads_;
};

} // namespace a2ui

Q_DECLARE_METATYPE(a2ui::CalculationService::Operation)

#endif
