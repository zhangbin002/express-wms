#pragma once

#include "OcrEngine.h"

#include <QFutureWatcher>
#include <QImage>
#include <QMainWindow>
#include <QMediaCaptureSession>

#include <memory>

class QCamera;
class QCloseEvent;
class QImageCapture;
class QLabel;
class QPushButton;
class QTextEdit;
class QVideoWidget;

class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void toggleCamera();
    void captureFrame();
    void handleCapturedImage(int requestId, const QImage &image);
    void handleOcrFinished();
    void handleCameraError();
    void updateCameraState(bool active);

private:
    void buildUi();
    void requestCameraPermission();
    void initializeCamera();
    void startOcr(const QImage &image);
    void setStatus(const QString &message, bool isError = false);

    QVideoWidget *videoWidget_ = nullptr;
    QLabel *capturedImageLabel_ = nullptr;
    QTextEdit *ocrResultEdit_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QPushButton *cameraButton_ = nullptr;
    QPushButton *captureButton_ = nullptr;

    QMediaCaptureSession captureSession_;
    QCamera *camera_ = nullptr;
    QImageCapture *imageCapture_ = nullptr;
    QImage lastCapturedImage_;
    std::unique_ptr<OcrEngine> ocrEngine_;
    QFutureWatcher<OcrResponse> ocrWatcher_;
};
