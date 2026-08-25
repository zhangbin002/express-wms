#include "MainWindow.h"
#include "OcrEngine.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QTextStream>

#if defined(OCR_BACKEND_REMOTE)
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

void loadEnvironmentFile(OcrConfiguration &configuration)
{
    const QString path = findEnvironmentFile();
    if (path.isEmpty()) {
        return;
    }

    QSettings settings(path, QSettings::IniFormat);
    QString serviceUrl =
        settings.value(QStringLiteral("OCR_SERVICE_URL")).toString();
    const QString servicePort = qEnvironmentVariableIsSet("OCR_PORT")
        ? qEnvironmentVariable("OCR_PORT")
        : settings.value(QStringLiteral("OCR_PORT"), QStringLiteral("8080")).toString();
    serviceUrl.replace(QStringLiteral("${OCR_PORT}"), servicePort);
    configuration.serviceUrl = QUrl(serviceUrl);
    configuration.apiKey =
        settings.value(QStringLiteral("OCR_API_KEY")).toString().toUtf8();
}
}
#endif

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
#if defined(OCR_BACKEND_REMOTE)
    const QCommandLineOption urlOption(
        QStringLiteral("ocr-url"),
        QStringLiteral("局域网 OCR 服务地址。"),
        QStringLiteral("url"));
    parser.addOptions({imageOption, urlOption});
#else
    parser.addOption(imageOption);
#endif
    parser.process(application);

    OcrConfiguration configuration;
#if defined(OCR_BACKEND_REMOTE)
    loadEnvironmentFile(configuration);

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

    MainWindow window(configuration);
    window.show();

    return application.exec();
}
