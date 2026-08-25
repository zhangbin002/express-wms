#pragma once

#include "OcrEngine.h"
#include "WmsClient.h"

#include <QFutureWatcher>
#include <QImage>
#include <QMainWindow>
#include <QMediaCaptureSession>

#include <memory>

class QCamera;
class QCloseEvent;
class QImageCapture;
class QLabel;
class QLineEdit;
class QModelIndex;
class QPushButton;
class QComboBox;
class QTableView;
class QTabWidget;
class QTextEdit;
class QVideoWidget;
class QWidget;
class OrderTableModel;

class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(
        OcrConfiguration ocrConfiguration = {},
        WmsConfiguration wmsConfiguration = {},
        QWidget *parent = nullptr);
    ~MainWindow() override;

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void toggleCamera();
    void captureFrame();
    void handleCapturedImage(int requestId, const QImage &image);
    void handleOcrFinished();
#if defined(OCR_BACKEND_REMOTE)
    void handleRemoteReadyChecked();
#endif
    void handleCameraError();
    void updateCameraState(bool active);
    void handleWmsStateChanged(WmsConnectionState state, const QString &message);
    void handleWmsOrder(const WmsOrder &order, const QString &operation);
    void handleWmsOrders(const QVector<WmsOrder> &orders, quint32 total);
    void handleWmsFailure(const QString &operation, const QString &message);
    void selectWmsOrder(const QModelIndex &current);
    void createInboundOrder();
    void queryOrders();
    void updateSelectedOrder();
    void outboundSelectedOrder();
    void deleteSelectedOrder();
    void showWarehouseLogin();
    void logoutWarehouse();

private:
    void buildUi();
    QWidget *buildWarehouseUi(QWidget *parent);
    void requestCameraPermission();
    void initializeCamera();
    void startOcr(const QImage &image);
#if defined(OCR_BACKEND_REMOTE)
    void checkRemoteReady();
#endif
    void setStatus(const QString &message, bool isError = false);
    WmsOrder orderFromForm() const;
    void populateOrderForm(const WmsOrder &order);
    void setWarehouseStatus(const QString &message, bool isError = false);

    QVideoWidget *videoWidget_ = nullptr;
    QLabel *capturedImageLabel_ = nullptr;
    QTextEdit *ocrResultEdit_ = nullptr;
    QLabel *statusLabel_ = nullptr;
    QPushButton *cameraButton_ = nullptr;
    QPushButton *captureButton_ = nullptr;
    QPushButton *openWarehouseButton_ = nullptr;
#if defined(OCR_BACKEND_REMOTE)
    QLabel *ocrServiceLabel_ = nullptr;
    QPushButton *checkOcrServiceButton_ = nullptr;
#endif

    QMediaCaptureSession captureSession_;
    QCamera *camera_ = nullptr;
    QImageCapture *imageCapture_ = nullptr;
    QImage lastCapturedImage_;
    std::unique_ptr<OcrEngine> ocrEngine_;
    QFutureWatcher<OcrResponse> ocrWatcher_;
#if defined(OCR_BACKEND_REMOTE)
    QFutureWatcher<QString> remoteReadyWatcher_;
#endif

    WmsConfiguration wmsConfiguration_;
    std::unique_ptr<WmsClient> wmsClient_;
    QTabWidget *mainTabs_ = nullptr;
    int warehouseTabIndex_ = -1;
    OrderTableModel *orderModel_ = nullptr;
    QTableView *orderTableView_ = nullptr;
    QLabel *wmsConnectionLabel_ = nullptr;
    QLabel *wmsStatusLabel_ = nullptr;
    QLabel *wmsTotalLabel_ = nullptr;
    QLineEdit *queryOrderNoEdit_ = nullptr;
    QLineEdit *orderNoEdit_ = nullptr;
    QLineEdit *recipientNameEdit_ = nullptr;
    QLineEdit *phoneEdit_ = nullptr;
    QLineEdit *addressEdit_ = nullptr;
    QLineEdit *shelfPrimaryEdit_ = nullptr;
    QLineEdit *shelfSecondaryEdit_ = nullptr;
    QComboBox *statusFilterCombo_ = nullptr;
    QPushButton *reconnectWmsButton_ = nullptr;
    WmsOrder selectedOrder_;
};
