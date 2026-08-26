#include "OrderNoExtractor.h"

#include <utility>

OrderNoExtractor::OrderNoExtractor(QString pattern)
    : expression_(std::move(pattern))
{
}

bool OrderNoExtractor::isValid() const
{
    return expression_.isValid();
}

QString OrderNoExtractor::errorString() const
{
    return expression_.errorString();
}

QString OrderNoExtractor::extract(const QString &ocrText) const
{
    if (!expression_.isValid()) {
        return {};
    }
    QRegularExpressionMatchIterator matches = expression_.globalMatch(ocrText);
    QString longest;
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        QString candidate =
            match.lastCapturedIndex() >= 1 && !match.captured(1).isEmpty()
            ? match.captured(1)
            : match.captured(0);
        candidate = candidate.trimmed();
        if (candidate.size() > longest.size()) {
            longest = candidate;
        }
    }
    return longest.left(64);
}
