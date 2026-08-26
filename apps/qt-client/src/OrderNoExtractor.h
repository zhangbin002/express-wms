#pragma once

#include <QRegularExpression>
#include <QString>

class OrderNoExtractor
{
public:
    explicit OrderNoExtractor(QString pattern);

    bool isValid() const;
    QString errorString() const;
    QString extract(const QString &ocrText) const;

private:
    QRegularExpression expression_;
};
