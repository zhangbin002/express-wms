#pragma once

#include "OcrProvider.h"

#include <memory>

class OcrEngine
{
public:
    explicit OcrEngine(OcrConfiguration configuration = {});
    ~OcrEngine();

    OcrEngine(const OcrEngine &) = delete;
    OcrEngine &operator=(const OcrEngine &) = delete;

    OcrResponse recognize(const QImage &image);
    void setConfiguration(const OcrConfiguration &configuration);
    OcrConfiguration configuration() const;
    QString checkRemoteReady();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
