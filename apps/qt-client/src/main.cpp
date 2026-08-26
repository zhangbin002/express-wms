#include "MainWindow.h"
#include "OcrEngine.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QTextStream>

namespace {
QString findEnvironmentFile()
{
    const QString configuredPath = qEnvironmentVariable("OCR_ENV_FILE");
    if (!configuredPath.isEmpty()) {
        return configuredPath;
    }

    const QString bundledPath =
        QDir(QCoreApplication::applicationDirPath())
            .absoluteFilePath(QStringLiteral("../Resources/.env"));
    return QFileInfo(bundledPath).isFile() ? bundledPath : QString();
}

void loadEnvironmentFile(
    OcrConfiguration &ocrConfiguration,
    WmsConfiguration &wmsConfiguration)
{
    const QString path = findEnvironmentFile();
    if (path.isEmpty()) {
        return;
    }

    QSettings settings(path, QSettings::IniFormat);
    const QString backendHost =
        settings.value(
            QStringLiteral("BACKEND_SERVER_HOST"), QStringLiteral("127.0.0.1"))
            .toString();
#if defined(OCR_BACKEND_REMOTE)
    const QString servicePort = qEnvironmentVariableIsSet("OCR_PORT")
        ? qEnvironmentVariable("OCR_PORT")
        : settings.value(QStringLiteral("OCR_PORT"), QStringLiteral("8080")).toString();
    QString serviceUrl =
        settings.value(QStringLiteral("OCR_SERVICE_URL")).toString();
    if (serviceUrl.isEmpty()) {
        serviceUrl =
            QStringLiteral("http://%1:%2").arg(backendHost, servicePort);
    } else {
        serviceUrl.replace(QStringLiteral("${OCR_PORT}"), servicePort);
        serviceUrl.replace(QStringLiteral("${BACKEND_SERVER_HOST}"), backendHost);
    }
    ocrConfiguration.serviceUrl = QUrl(serviceUrl);
    ocrConfiguration.apiKey =
        settings.value(QStringLiteral("OCR_API_KEY")).toString().toUtf8();
#else
    Q_UNUSED(ocrConfiguration);
#endif
    wmsConfiguration.host =
        settings.value(QStringLiteral("WMS_SERVER_HOST"), backendHost)
            .toString();
    wmsConfiguration.port = static_cast<quint16>(
        settings.value(QStringLiteral("WMS_PORT"), 9090).toUInt());
    wmsConfiguration.connectTimeoutMs =
        settings.value(QStringLiteral("WMS_CONNECT_TIMEOUT_MS"), 5000).toInt();
    wmsConfiguration.requestTimeoutMs =
        settings.value(QStringLiteral("WMS_REQUEST_TIMEOUT_MS"), 10000).toInt();
    wmsConfiguration.loginUsername =
        settings.value(QStringLiteral("WMS_LOGIN_USERNAME"), QStringLiteral("admin"))
            .toString();
    wmsConfiguration.loginPassword =
        settings.value(
            QStringLiteral("WMS_LOGIN_PASSWORD"), QStringLiteral("wms123456"))
            .toString();
    wmsConfiguration.orderNoRegex =
        settings.value(
            QStringLiteral("ORDER_NO_REGEX"),
            QStringLiteral("([A-Z0-9][A-Z0-9_-]{5,63})"))
            .toString();
    wmsConfiguration.scanIntervalMs =
        settings.value(QStringLiteral("OCR_SCAN_INTERVAL_MS"), 1000).toInt();
    wmsConfiguration.autoOperationCooldownMs =
        settings.value(QStringLiteral("AUTO_WMS_COOLDOWN_MS"), 5000).toInt();
    wmsConfiguration.defaultScanMode =
        settings.value(
            QStringLiteral("WMS_DEFAULT_SCAN_MODE"), QStringLiteral("inbound"))
            .toString()
            .toLower();
}
}

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    application.setApplicationName("Camera Demo");
    application.setOrganizationName("Smart Warehouse");

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("摄像头 OCR 客户端"));
    parser.addHelpOption();
    const QCommandLineOption imageOption(
        QStringLiteral("ocr-image"),
        QStringLiteral("直接识别指定图片后退出。"),
        QStringLiteral("path"));
    const QCommandLineOption wmsHostOption(
        QStringLiteral("wms-host"),
        QStringLiteral("WMS TCP 服务主机。"),
        QStringLiteral("host"));
    const QCommandLineOption wmsPortOption(
        QStringLiteral("wms-port"),
        QStringLiteral("WMS TCP 服务端口。"),
        QStringLiteral("port"));
#if defined(OCR_BACKEND_REMOTE)
    const QCommandLineOption urlOption(
        QStringLiteral("ocr-url"),
        QStringLiteral("局域网 OCR 服务地址。"),
        QStringLiteral("url"));
    parser.addOptions({imageOption, urlOption, wmsHostOption, wmsPortOption});
#else
    parser.addOptions({imageOption, wmsHostOption, wmsPortOption});
#endif
    parser.process(application);

    OcrConfiguration configuration;
    WmsConfiguration wmsConfiguration;
    loadEnvironmentFile(configuration, wmsConfiguration);

    const QString backendHost = qEnvironmentVariable("BACKEND_SERVER_HOST");
    if (!backendHost.isEmpty()) {
        wmsConfiguration.host = backendHost;
#if defined(OCR_BACKEND_REMOTE)
        configuration.serviceUrl = QUrl(
            QStringLiteral("http://%1:%2")
                .arg(backendHost)
                .arg(configuration.serviceUrl.port(8080)));
#endif
    }

#if defined(OCR_BACKEND_REMOTE)
    const QString environmentUrl = qEnvironmentVariable("OCR_SERVICE_URL");
    if (!environmentUrl.isEmpty()) {
        configuration.serviceUrl = QUrl(environmentUrl);
    }
    if (qEnvironmentVariableIsSet("OCR_API_KEY")) {
        configuration.apiKey = qgetenv("OCR_API_KEY");
    }

    if (parser.isSet(urlOption)) {
        configuration.serviceUrl = QUrl(parser.value(urlOption));
    }
#endif
    const QString wmsHost = qEnvironmentVariable("WMS_SERVER_HOST");
    if (!wmsHost.isEmpty()) {
        wmsConfiguration.host = wmsHost;
    }
    if (qEnvironmentVariableIsSet("WMS_PORT")) {
        wmsConfiguration.port =
            static_cast<quint16>(qEnvironmentVariableIntValue("WMS_PORT"));
    }
    if (parser.isSet(wmsHostOption)) {
        wmsConfiguration.host = parser.value(wmsHostOption);
    }
    if (parser.isSet(wmsPortOption)) {
        wmsConfiguration.port =
            static_cast<quint16>(parser.value(wmsPortOption).toUInt());
    }

    if (parser.isSet(imageOption)) {
        const QString imagePath = parser.value(imageOption);
        const QImage image(imagePath);
        QTextStream output(stdout);
        if (image.isNull()) {
            output << "无法读取图片：" << QFileInfo(imagePath).absoluteFilePath() << '\n';
            return 2;
        }

        OcrEngine engine(configuration);
        const OcrResponse response = engine.recognize(image);
        if (!response.isSuccessful()) {
            output << response.error << '\n';
            return 1;
        }
        output << response.text << '\n';
        output << "Provider：" << response.provider << '\n';
        output << "耗时：" << response.elapsedMs << " ms\n";
        return 0;
    }

    MainWindow window(configuration, wmsConfiguration);
    window.show();

    return application.exec();
}
