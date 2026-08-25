#pragma once

#include <QByteArray>
#include <QImage>
#include <QUrl>
#include <QString>

struct OcrConfiguration
{
    QUrl serviceUrl;
    QByteArray apiKey;
    int timeoutMs = 15000;
};

struct OcrResponse
{
    QString text;
    QString error;
    qint64 elapsedMs = 0;
    QString provider;

    bool isSuccessful() const { return error.isEmpty(); }
};

class IOcrProvider
{
public:
    virtual ~IOcrProvider() = default;

    virtual OcrResponse recognize(const QImage &image) = 0;
    virtual QString name() const = 0;
};
