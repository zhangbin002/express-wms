#pragma once

#include "OcrProvider.h"

class RemoteOcrProvider final : public IOcrProvider
{
public:
    explicit RemoteOcrProvider(OcrConfiguration configuration);

    OcrResponse recognize(const QImage &image) override;
    QString name() const override;
    QString checkReady();

private:
    QUrl endpoint(const QString &path) const;
    QString validateConfiguration() const;

    OcrConfiguration configuration_;
};
