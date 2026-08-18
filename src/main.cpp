#include "MainWindow.h"
#include "OcrEngine.h"

#include <QApplication>
#include <QFileInfo>
#include <QTextStream>

int main(int argc, char *argv[])
{
    QApplication application(argc, argv);
    application.setApplicationName("Camera Demo");
    application.setOrganizationName("Smart Warehouse");

    const QStringList arguments = application.arguments();
    if (arguments.size() == 3 && arguments[1] == QStringLiteral("--ocr-image")) {
        const QImage image(arguments[2]);
        QTextStream output(stdout);
        if (image.isNull()) {
            output << "无法读取图片：" << QFileInfo(arguments[2]).absoluteFilePath() << '\n';
            return 2;
        }

        OcrEngine engine;
        const OcrResponse response = engine.recognize(image);
        if (!response.isSuccessful()) {
            output << response.error << '\n';
            return 1;
        }
        output << response.text << '\n';
        output << "耗时：" << response.elapsedMs << " ms\n";
        return 0;
    }

    MainWindow window;
    window.show();

    return application.exec();
}
