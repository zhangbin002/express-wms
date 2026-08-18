#pragma once

#include <QImage>
#include <QString>

#include <memory>

struct OcrResponse
{
    QString text;
    QString error;
    qint64 elapsedMs = 0;

    bool isSuccessful() const { return error.isEmpty(); }
};

class OcrEngine
{
public:
    OcrEngine();
    ~OcrEngine();

    OcrEngine(const OcrEngine &) = delete;
    OcrEngine &operator=(const OcrEngine &) = delete;

    OcrResponse recognize(const QImage &image);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
