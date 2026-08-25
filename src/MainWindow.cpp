#include "MainWindow.h"

#include <QApplication>
#include <QCamera>
#include <QCameraDevice>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QHBoxLayout>
#include <QImageCapture>
#include <QLabel>
#include <QMediaDevices>
#include <QPermissions>
#include <QPixmap>
#include <QPushButton>
#include <QStandardPaths>
#include <QTextEdit>
#include <QtConcurrent>
#include <QVBoxLayout>
#include <QVideoWidget>
#include <QWidget>

#include <utility>

MainWindow::MainWindow(OcrConfiguration configuration, QWidget *parent)
    : QMainWindow(parent),
      ocrEngine_(std::make_unique<OcrEngine>(std::move(configuration)))
{
    buildUi();
    connect(&ocrWatcher_, &QFutureWatcher<OcrResponse>::finished,
            this, &MainWindow::handleOcrFinished);
#if defined(OCR_BACKEND_REMOTE)
    connect(&remoteReadyWatcher_, &QFutureWatcher<QString>::finished,
            this, &MainWindow::handleRemoteReadyChecked);
#endif
    requestCameraPermission();
#if defined(OCR_BACKEND_REMOTE)
    checkRemoteReady();
#endif
}

MainWindow::~MainWindow()
{
    ocrWatcher_.waitForFinished();
#if defined(OCR_BACKEND_REMOTE)
    remoteReadyWatcher_.waitForFinished();
#endif
}

void MainWindow::buildUi()
{
#if defined(OCR_BACKEND_REMOTE)
    setWindowTitle(tr("摄像头拍照与 PaddleOCR Demo（Docker 服务版）"));
#else
    setWindowTitle(tr("摄像头拍照与 PaddleOCR Demo（本地动态库版）"));
#endif
    resize(1250, 720);

    auto *centralWidget = new QWidget(this);
    auto *rootLayout = new QVBoxLayout(centralWidget);
    auto *previewLayout = new QHBoxLayout;

    videoWidget_ = new QVideoWidget(centralWidget);
    videoWidget_->setMinimumSize(640, 480);
    videoWidget_->setStyleSheet("background: #111;");

    auto *resultPanel = new QWidget(centralWidget);
    auto *resultLayout = new QVBoxLayout(resultPanel);
    resultLayout->setContentsMargins(0, 0, 0, 0);

    capturedImageLabel_ = new QLabel(tr("拍摄的单帧图片将显示在这里"), resultPanel);
    capturedImageLabel_->setAlignment(Qt::AlignCenter);
    capturedImageLabel_->setMinimumSize(400, 280);
    capturedImageLabel_->setStyleSheet(
        "QLabel { background: #252525; color: #bdbdbd; border: 1px solid #555; }");

    ocrResultEdit_ = new QTextEdit(resultPanel);
    ocrResultEdit_->setReadOnly(true);
    ocrResultEdit_->setPlaceholderText(tr("拍照后，OCR 识别结果将显示在这里"));
    ocrResultEdit_->setMinimumHeight(220);
    ocrResultEdit_->setStyleSheet("QTextEdit { font-size: 15px; }");

    resultLayout->addWidget(capturedImageLabel_, 3);
    resultLayout->addWidget(ocrResultEdit_, 2);

    previewLayout->addWidget(videoWidget_, 2);
    previewLayout->addWidget(resultPanel, 1);

#if defined(OCR_BACKEND_REMOTE)
    auto *ocrConfigLayout = new QHBoxLayout;
    checkOcrServiceButton_ = new QPushButton(tr("测试 OCR 服务"), centralWidget);

    const OcrConfiguration ocrConfiguration = ocrEngine_->configuration();
    ocrServiceLabel_ = new QLabel(
        ocrConfiguration.serviceUrl.isEmpty()
            ? tr("未在 .env 中配置 OCR_SERVICE_URL")
            : ocrConfiguration.serviceUrl.toString(),
        centralWidget);
    ocrServiceLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);

    ocrConfigLayout->addWidget(new QLabel(tr("OCR 后端：Docker 服务"), centralWidget));
    ocrConfigLayout->addWidget(new QLabel(tr("服务地址："), centralWidget));
    ocrConfigLayout->addWidget(ocrServiceLabel_, 1);
    ocrConfigLayout->addWidget(checkOcrServiceButton_);
#endif

    auto *controlsLayout = new QHBoxLayout;
    cameraButton_ = new QPushButton(tr("启动摄像头"), centralWidget);
    captureButton_ = new QPushButton(tr("拍照"), centralWidget);
    captureButton_->setEnabled(false);
    statusLabel_ = new QLabel(tr("正在检查摄像头权限…"), centralWidget);

    controlsLayout->addWidget(cameraButton_);
    controlsLayout->addWidget(captureButton_);
    controlsLayout->addWidget(statusLabel_, 1);

    rootLayout->addLayout(previewLayout, 1);
#if defined(OCR_BACKEND_REMOTE)
    rootLayout->addLayout(ocrConfigLayout);
#endif
    rootLayout->addLayout(controlsLayout);
    setCentralWidget(centralWidget);

    connect(cameraButton_, &QPushButton::clicked, this, &MainWindow::toggleCamera);
    connect(captureButton_, &QPushButton::clicked, this, &MainWindow::captureFrame);
#if defined(OCR_BACKEND_REMOTE)
    connect(
        checkOcrServiceButton_,
        &QPushButton::clicked,
        this,
        &MainWindow::checkRemoteReady);
#endif
}

#if defined(OCR_BACKEND_REMOTE)
void MainWindow::checkRemoteReady()
{
    if (remoteReadyWatcher_.isRunning()) {
        return;
    }

    checkOcrServiceButton_->setEnabled(false);
    setStatus(tr("正在检查局域网 OCR 服务…"));
    remoteReadyWatcher_.setFuture(QtConcurrent::run([this]() {
        return ocrEngine_->checkRemoteReady();
    }));
}

void MainWindow::handleRemoteReadyChecked()
{
    checkOcrServiceButton_->setEnabled(!ocrWatcher_.isRunning());
    const QString error = remoteReadyWatcher_.result();
    if (error.isEmpty()) {
        setStatus(tr("局域网 OCR 服务已就绪。"));
    } else {
        setStatus(error, true);
    }
}
#endif

void MainWindow::requestCameraPermission()
{
    QCameraPermission permission;
    switch (qApp->checkPermission(permission)) {
    case Qt::PermissionStatus::Granted:
        initializeCamera();
        break;
    case Qt::PermissionStatus::Denied:
        cameraButton_->setEnabled(false);
        setStatus(tr("摄像头权限被拒绝，请在“系统设置 > 隐私与安全性 > 相机”中开启权限。"), true);
        break;
    case Qt::PermissionStatus::Undetermined:
        qApp->requestPermission(
            permission,
            this,
            [this](const QPermission &result) {
                if (result.status() == Qt::PermissionStatus::Granted) {
                    initializeCamera();
                } else {
                    cameraButton_->setEnabled(false);
                    setStatus(tr("未获得摄像头权限。"), true);
                }
            });
        break;
    }
}

void MainWindow::initializeCamera()
{
    const QCameraDevice cameraDevice = QMediaDevices::defaultVideoInput();
    if (cameraDevice.isNull()) {
        cameraButton_->setEnabled(false);
        setStatus(tr("没有检测到可用摄像头。"), true);
        return;
    }

    camera_ = new QCamera(cameraDevice, this);
    imageCapture_ = new QImageCapture(this);
    captureSession_.setCamera(camera_);
    captureSession_.setVideoOutput(videoWidget_);
    captureSession_.setImageCapture(imageCapture_);

    connect(camera_, &QCamera::activeChanged, this, &MainWindow::updateCameraState);
    connect(camera_, &QCamera::errorOccurred, this, &MainWindow::handleCameraError);
    connect(imageCapture_, &QImageCapture::imageCaptured,
            this, &MainWindow::handleCapturedImage);
    connect(imageCapture_, &QImageCapture::readyForCaptureChanged,
            this, [this](bool ready) {
                captureButton_->setEnabled(
                    ready && camera_ && camera_->isActive() && !ocrWatcher_.isRunning());
            });

    cameraButton_->setEnabled(true);
    setStatus(tr("摄像头已就绪，点击“启动摄像头”。"));
}

void MainWindow::toggleCamera()
{
    if (!camera_) {
        return;
    }

    if (camera_->isActive()) {
        camera_->stop();
    } else {
        camera_->start();
    }
}

void MainWindow::captureFrame()
{
    if (!imageCapture_ || !imageCapture_->isReadyForCapture()) {
        setStatus(tr("摄像头尚未准备好拍照。"), true);
        return;
    }

    captureButton_->setEnabled(false);
    imageCapture_->capture();
    setStatus(tr("正在获取单帧图片…"));
}

void MainWindow::handleCapturedImage(int requestId, const QImage &image)
{
    Q_UNUSED(requestId);

    lastCapturedImage_ = image;
    capturedImageLabel_->setPixmap(
        QPixmap::fromImage(lastCapturedImage_).scaled(
            capturedImageLabel_->size(),
            Qt::KeepAspectRatio,
            Qt::SmoothTransformation));

    const QString picturesPath =
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString outputDirectory = QDir(picturesPath).filePath("CameraDemo");
    if (!QDir().mkpath(outputDirectory)) {
        setStatus(tr("已获取图片，但无法创建保存目录：%1").arg(outputDirectory), true);
    } else {
        const QString fileName = QString("frame_%1.jpg").arg(
            QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss_zzz"));
        const QString filePath = QDir(outputDirectory).filePath(fileName);
        if (lastCapturedImage_.save(filePath, "JPG", 95)) {
            setStatus(tr("图片已保存，正在进行 OCR 识别…"));
        } else {
            setStatus(tr("图片保存失败，但将继续进行 OCR 识别。"), true);
        }
    }

    startOcr(lastCapturedImage_);
}

void MainWindow::startOcr(const QImage &image)
{
    if (ocrWatcher_.isRunning()) {
        setStatus(tr("OCR 正在处理中，请稍候。"), true);
        return;
    }

    captureButton_->setEnabled(false);
#if defined(OCR_BACKEND_REMOTE)
    checkOcrServiceButton_->setEnabled(false);
#endif
    ocrResultEdit_->setPlainText(tr("正在识别…"));
    const QImage imageCopy = image.copy();
    ocrWatcher_.setFuture(QtConcurrent::run([this, imageCopy]() {
        return ocrEngine_->recognize(imageCopy);
    }));
}

void MainWindow::handleOcrFinished()
{
    const OcrResponse response = ocrWatcher_.result();
    if (response.isSuccessful()) {
        ocrResultEdit_->setPlainText(response.text);
        const QString provider = response.provider == QStringLiteral("remote")
            ? tr("Docker 服务")
            : tr("本地动态库");
        setStatus(
            tr("OCR 识别完成（%1），耗时 %2 ms。")
                .arg(provider)
                .arg(response.elapsedMs));
    } else {
        ocrResultEdit_->setPlainText(response.error);
        setStatus(response.error, true);
    }

    captureButton_->setEnabled(
        camera_ && camera_->isActive() && imageCapture_ && imageCapture_->isReadyForCapture());
#if defined(OCR_BACKEND_REMOTE)
    checkOcrServiceButton_->setEnabled(!remoteReadyWatcher_.isRunning());
#endif
}

void MainWindow::handleCameraError()
{
    if (!camera_) {
        return;
    }

    setStatus(tr("摄像头错误：%1").arg(camera_->errorString()), true);
}

void MainWindow::updateCameraState(bool active)
{
    cameraButton_->setText(active ? tr("停止摄像头") : tr("启动摄像头"));
    captureButton_->setEnabled(active && imageCapture_ && imageCapture_->isReadyForCapture());
    setStatus(active ? tr("正在显示摄像头数据流。") : tr("摄像头已停止。"));
}

void MainWindow::setStatus(const QString &message, bool isError)
{
    statusLabel_->setText(message);
    statusLabel_->setStyleSheet(isError ? "color: #c62828;" : QString());
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (camera_) {
        camera_->stop();
    }
    QMainWindow::closeEvent(event);
}
