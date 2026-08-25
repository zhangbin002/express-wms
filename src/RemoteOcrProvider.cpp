#include "RemoteOcrProvider.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHttpMultiPart>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <utility>

namespace {
constexpr qsizetype maximumUploadBytes = 10 * 1024 * 1024;

QString responseMessage(const QByteArray &body, const QString &fallback)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return fallback;
    }

    const QJsonObject object = document.object();
    const QString message = object.value(QStringLiteral("message")).toString();
    return message.isEmpty() ? fallback : message;
}

void applyHeaders(QNetworkRequest &request, const OcrConfiguration &configuration)
{
    request.setRawHeader("Accept", "application/json");
    if (!configuration.apiKey.isEmpty()) {
        request.setRawHeader("X-API-Key", configuration.apiKey);
    }
}
}

RemoteOcrProvider::RemoteOcrProvider(OcrConfiguration configuration)
    : configuration_(std::move(configuration))
{
}

QString RemoteOcrProvider::name() const
{
    return QStringLiteral("remote");
}

QString RemoteOcrProvider::validateConfiguration() const
{
    if (!configuration_.serviceUrl.isValid()
        || configuration_.serviceUrl.host().isEmpty()
        || (configuration_.serviceUrl.scheme() != QStringLiteral("http")
            && configuration_.serviceUrl.scheme() != QStringLiteral("https"))) {
        return QStringLiteral("OCR 服务地址无效，请填写 http://服务端局域网IP:端口。");
    }
    if (configuration_.timeoutMs <= 0) {
        return QStringLiteral("OCR 服务超时时间必须大于 0。");
    }
    return {};
}

QUrl RemoteOcrProvider::endpoint(const QString &path) const
{
    QUrl url = configuration_.serviceUrl;
    QString basePath = url.path();
    while (basePath.endsWith(QLatin1Char('/'))) {
        basePath.chop(1);
    }
    url.setPath(basePath + path);
    return url;
}

OcrResponse RemoteOcrProvider::recognize(const QImage &image)
{
    QElapsedTimer elapsed;
    elapsed.start();

    OcrResponse response;
    response.provider = name();
    const QString configurationError = validateConfiguration();
    if (!configurationError.isEmpty()) {
        response.error = configurationError;
        response.elapsedMs = elapsed.elapsed();
        return response;
    }

    QByteArray imageBytes;
    QBuffer imageBuffer(&imageBytes);
    if (!imageBuffer.open(QIODevice::WriteOnly) || !image.save(&imageBuffer, "JPG", 90)) {
        response.error = QStringLiteral("无法编码待识别图片。");
        response.elapsedMs = elapsed.elapsed();
        return response;
    }
    if (imageBytes.size() > maximumUploadBytes) {
        response.error = QStringLiteral("待识别图片超过 10 MB 限制。");
        response.elapsedMs = elapsed.elapsed();
        return response;
    }

    QNetworkAccessManager manager;
    QNetworkRequest request(endpoint(QStringLiteral("/v1/ocr")));
    applyHeaders(request, configuration_);

    auto *multipart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart imagePart;
    imagePart.setHeader(
        QNetworkRequest::ContentDispositionHeader,
        QStringLiteral("form-data; name=\"image\"; filename=\"capture.jpg\""));
    imagePart.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("image/jpeg"));
    imagePart.setBody(imageBytes);
    multipart->append(imagePart);

    QNetworkReply *reply = manager.post(request, multipart);
    multipart->setParent(reply);

    bool timedOut = false;
    QTimer timer;
    timer.setSingleShot(true);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, reply, [&]() {
        timedOut = true;
        reply->abort();
    });
    timer.start(configuration_.timeoutMs);
    loop.exec();
    timer.stop();

    const int status =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    const QByteArray body = reply->readAll();
    reply->deleteLater();

    if (timedOut) {
        response.error =
            QStringLiteral("OCR 服务请求超时（%1 ms）。").arg(configuration_.timeoutMs);
    } else if (networkError != QNetworkReply::NoError && status == 0) {
        response.error =
            QStringLiteral("无法连接 OCR 服务：%1").arg(networkErrorText);
    } else if (status >= 400) {
        response.error = responseMessage(
            body,
            QStringLiteral("OCR 服务返回 HTTP %1。").arg(status));
    } else {
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(body, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            response.error = QStringLiteral("OCR 服务返回了无效 JSON。");
        } else {
            const QJsonObject object = document.object();
            response.text = object.value(QStringLiteral("text")).toString();
            if (response.text.isEmpty()) {
                response.text = QStringLiteral("未识别到文字");
            }
        }
    }

    response.elapsedMs = elapsed.elapsed();
    return response;
}

QString RemoteOcrProvider::checkReady()
{
    const QString configurationError = validateConfiguration();
    if (!configurationError.isEmpty()) {
        return configurationError;
    }

    QNetworkAccessManager manager;
    QNetworkRequest request(endpoint(QStringLiteral("/readyz")));
    applyHeaders(request, configuration_);
    QNetworkReply *reply = manager.get(request);

    bool timedOut = false;
    QTimer timer;
    timer.setSingleShot(true);
    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, reply, [&]() {
        timedOut = true;
        reply->abort();
    });
    timer.start(configuration_.timeoutMs);
    loop.exec();
    timer.stop();

    const int status =
        reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString networkErrorText = reply->errorString();
    const QByteArray body = reply->readAll();
    reply->deleteLater();

    if (timedOut) {
        return QStringLiteral("连接 OCR 服务超时。");
    }
    if (status == 0) {
        return QStringLiteral("无法连接 OCR 服务：%1").arg(networkErrorText);
    }
    if (status != 200) {
        return responseMessage(
            body,
            QStringLiteral("OCR 服务尚未就绪（HTTP %1）。").arg(status));
    }
    return {};
}
