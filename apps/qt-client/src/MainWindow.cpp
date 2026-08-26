#include "MainWindow.h"
#include "OrderNoExtractor.h"
#include "OrderTableModel.h"
#include "wms/protocol.hpp"

#include <QApplication>
#include <QCamera>
#include <QCameraDevice>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QGridLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QImageCapture>
#include <QLabel>
#include <QLineEdit>
#include <QMediaDevices>
#include <QMessageBox>
#include <QItemSelectionModel>
#include <QPermissions>
#include <QPixmap>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableView>
#include <QTabWidget>
#include <QTextEdit>
#include <QTimer>
#include <QtConcurrent>
#include <QVBoxLayout>
#include <QVideoWidget>
#include <QWidget>

#include <utility>

MainWindow::MainWindow(
    OcrConfiguration ocrConfiguration,
    WmsConfiguration wmsConfiguration,
    QWidget *parent)
    : QMainWindow(parent),
      ocrEngine_(std::make_unique<OcrEngine>(std::move(ocrConfiguration))),
      wmsConfiguration_(std::move(wmsConfiguration)),
      wmsClient_(std::make_unique<WmsClient>(wmsConfiguration_)),
      orderNoExtractor_(
          std::make_unique<OrderNoExtractor>(wmsConfiguration_.orderNoRegex)),
      scanMode_(
          wmsConfiguration_.defaultScanMode == QStringLiteral("outbound")
              ? ScanMode::Outbound
              : ScanMode::Inbound)
{
    buildUi();
    scanTimer_ = new QTimer(this);
    scanTimer_->setInterval(qMax(250, wmsConfiguration_.scanIntervalMs));
    connect(
        scanTimer_, &QTimer::timeout,
        this, &MainWindow::captureAutomaticFrame);
    connect(&ocrWatcher_, &QFutureWatcher<OcrResponse>::finished,
            this, &MainWindow::handleOcrFinished);
#if defined(OCR_BACKEND_REMOTE)
    connect(&remoteReadyWatcher_, &QFutureWatcher<QString>::finished,
            this, &MainWindow::handleRemoteReadyChecked);
#endif
    connect(
        wmsClient_.get(), &WmsClient::connectionStateChanged,
        this, &MainWindow::handleWmsStateChanged);
    connect(
        wmsClient_.get(), &WmsClient::orderReceived,
        this, &MainWindow::handleWmsOrder);
    connect(
        wmsClient_.get(), &WmsClient::ordersReceived,
        this, &MainWindow::handleWmsOrders);
    connect(
        wmsClient_.get(), &WmsClient::operationFailed,
        this, &MainWindow::handleWmsFailure);
    requestCameraPermission();
    if (!orderNoExtractor_->isValid()) {
        setStatus(
            tr("订单号正则无效，自动入出库已禁用：%1")
                .arg(orderNoExtractor_->errorString()),
            true);
    }
#if defined(OCR_BACKEND_REMOTE)
    checkRemoteReady();
#endif
    wmsClient_->connectToServer();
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

    mainTabs_ = new QTabWidget(this);
    auto *centralWidget = new QWidget(mainTabs_);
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
            ? tr("未在 .env 中配置 BACKEND_SERVER_HOST / OCR_PORT")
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
    openWarehouseButton_ = new QPushButton(tr("进入仓储管理"), centralWidget);
    scanModeCombo_ = new QComboBox(centralWidget);
    scanModeCombo_->addItem(tr("入库模式"), QStringLiteral("inbound"));
    scanModeCombo_->addItem(tr("出库模式"), QStringLiteral("outbound"));
    scanModeCombo_->setCurrentIndex(
        scanMode_ == ScanMode::Inbound ? 0 : 1);
    scanModeStatusLabel_ = new QLabel(centralWidget);
    updateScanModeUi();
    captureButton_->setEnabled(false);
    statusLabel_ = new QLabel(tr("正在检查摄像头权限…"), centralWidget);

    controlsLayout->addWidget(cameraButton_);
    controlsLayout->addWidget(captureButton_);
    controlsLayout->addWidget(new QLabel(tr("当前模式："), centralWidget));
    controlsLayout->addWidget(scanModeCombo_);
    controlsLayout->addWidget(scanModeStatusLabel_);
    controlsLayout->addWidget(statusLabel_, 1);
    controlsLayout->addWidget(openWarehouseButton_);

    rootLayout->addLayout(previewLayout, 1);
#if defined(OCR_BACKEND_REMOTE)
    rootLayout->addLayout(ocrConfigLayout);
#endif
    rootLayout->addLayout(controlsLayout);
    mainTabs_->addTab(centralWidget, tr("摄像头 / OCR"));
    warehouseTabIndex_ =
        mainTabs_->addTab(buildWarehouseUi(mainTabs_), tr("仓储管理"));
    mainTabs_->setTabVisible(warehouseTabIndex_, false);
    setCentralWidget(mainTabs_);

    connect(cameraButton_, &QPushButton::clicked, this, &MainWindow::toggleCamera);
    connect(captureButton_, &QPushButton::clicked, this, &MainWindow::captureFrame);
    connect(
        openWarehouseButton_, &QPushButton::clicked,
        this, &MainWindow::showWarehouseLogin);
    connect(
        scanModeCombo_,
        &QComboBox::currentIndexChanged,
        this,
        &MainWindow::requestScanModeChange);
#if defined(OCR_BACKEND_REMOTE)
    connect(
        checkOcrServiceButton_,
        &QPushButton::clicked,
        this,
        &MainWindow::checkRemoteReady);
#endif
}

QWidget *MainWindow::buildWarehouseUi(QWidget *parent)
{
    auto *panel = new QWidget(parent);
    auto *layout = new QVBoxLayout(panel);

    auto *connectionLayout = new QHBoxLayout;
    connectionLayout->addWidget(new QLabel(tr("WMS 服务："), panel));
    auto *addressLabel = new QLabel(
        QStringLiteral("%1:%2")
            .arg(wmsConfiguration_.host)
            .arg(wmsConfiguration_.port),
        panel);
    addressLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connectionLayout->addWidget(addressLabel);
    wmsConnectionLabel_ = new QLabel(tr("未连接"), panel);
    connectionLayout->addWidget(wmsConnectionLabel_, 1);
    reconnectWmsButton_ = new QPushButton(tr("重新连接"), panel);
    connectionLayout->addWidget(reconnectWmsButton_);
    auto *logoutButton = new QPushButton(tr("退出登录"), panel);
    connectionLayout->addWidget(logoutButton);

    auto *queryLayout = new QHBoxLayout;
    queryOrderNoEdit_ = new QLineEdit(panel);
    queryOrderNoEdit_->setPlaceholderText(tr("订单号；留空查询列表"));
    statusFilterCombo_ = new QComboBox(panel);
    statusFilterCombo_->addItem(tr("全部（不含已删除）"), 0);
    statusFilterCombo_->addItem(tr("未出库"), 0x01);
    statusFilterCombo_->addItem(tr("已出库"), 0x02);
    statusFilterCombo_->addItem(tr("已删除"), 0x04);
    auto *queryButton = new QPushButton(tr("查询"), panel);
    auto *refreshButton = new QPushButton(tr("刷新"), panel);
    queryLayout->addWidget(new QLabel(tr("查询："), panel));
    queryLayout->addWidget(queryOrderNoEdit_, 1);
    queryLayout->addWidget(statusFilterCombo_);
    queryLayout->addWidget(queryButton);
    queryLayout->addWidget(refreshButton);

    orderModel_ = new OrderTableModel(panel);
    orderTableView_ = new QTableView(panel);
    orderTableView_->setModel(orderModel_);
    orderTableView_->setSelectionBehavior(QAbstractItemView::SelectRows);
    orderTableView_->setSelectionMode(QAbstractItemView::SingleSelection);
    orderTableView_->setAlternatingRowColors(true);
    orderTableView_->horizontalHeader()->setStretchLastSection(false);
    orderTableView_->horizontalHeader()->setSectionResizeMode(
        OrderTableModel::AddressColumn, QHeaderView::Stretch);
    orderTableView_->setColumnWidth(OrderTableModel::OrderNoColumn, 150);
    orderTableView_->setColumnWidth(OrderTableModel::RecipientNameColumn, 100);
    orderTableView_->setColumnWidth(OrderTableModel::PhoneColumn, 130);

    auto *formLayout = new QGridLayout;
    orderNoEdit_ = new QLineEdit(panel);
    recipientNameEdit_ = new QLineEdit(panel);
    phoneEdit_ = new QLineEdit(panel);
    addressEdit_ = new QLineEdit(panel);
    shelfPrimaryEdit_ = new QLineEdit(panel);
    shelfSecondaryEdit_ = new QLineEdit(panel);
    formLayout->addWidget(new QLabel(tr("订单号"), panel), 0, 0);
    formLayout->addWidget(orderNoEdit_, 0, 1);
    formLayout->addWidget(new QLabel(tr("姓名"), panel), 0, 2);
    formLayout->addWidget(recipientNameEdit_, 0, 3);
    formLayout->addWidget(new QLabel(tr("手机号"), panel), 1, 0);
    formLayout->addWidget(phoneEdit_, 1, 1);
    formLayout->addWidget(new QLabel(tr("收货地址"), panel), 1, 2);
    formLayout->addWidget(addressEdit_, 1, 3);
    formLayout->addWidget(new QLabel(tr("一级货架"), panel), 2, 0);
    formLayout->addWidget(shelfPrimaryEdit_, 2, 1);
    formLayout->addWidget(new QLabel(tr("二级货架"), panel), 2, 2);
    formLayout->addWidget(shelfSecondaryEdit_, 2, 3);

    auto *actionLayout = new QHBoxLayout;
    auto *inboundButton = new QPushButton(tr("手动入库"), panel);
    auto *updateButton = new QPushButton(tr("保存修改"), panel);
    auto *outboundButton = new QPushButton(tr("手动出库"), panel);
    auto *deleteButton = new QPushButton(tr("删除"), panel);
    wmsTotalLabel_ = new QLabel(tr("共 0 条"), panel);
    wmsStatusLabel_ = new QLabel(tr("等待连接 WMS 服务"), panel);
    actionLayout->addWidget(inboundButton);
    actionLayout->addWidget(updateButton);
    actionLayout->addWidget(outboundButton);
    actionLayout->addWidget(deleteButton);
    actionLayout->addWidget(wmsTotalLabel_);
    actionLayout->addWidget(wmsStatusLabel_, 1);

    layout->addLayout(connectionLayout);
    layout->addLayout(queryLayout);
    layout->addWidget(orderTableView_, 1);
    layout->addLayout(formLayout);
    layout->addLayout(actionLayout);

    connect(
        reconnectWmsButton_, &QPushButton::clicked,
        wmsClient_.get(), &WmsClient::connectToServer);
    connect(logoutButton, &QPushButton::clicked, this, &MainWindow::logoutWarehouse);
    connect(queryButton, &QPushButton::clicked, this, &MainWindow::queryOrders);
    connect(refreshButton, &QPushButton::clicked, this, [this]() {
        queryOrderNoEdit_->clear();
        queryOrders();
    });
    connect(inboundButton, &QPushButton::clicked, this, &MainWindow::createInboundOrder);
    connect(updateButton, &QPushButton::clicked, this, &MainWindow::updateSelectedOrder);
    connect(outboundButton, &QPushButton::clicked, this, &MainWindow::outboundSelectedOrder);
    connect(deleteButton, &QPushButton::clicked, this, &MainWindow::deleteSelectedOrder);
    connect(
        orderTableView_->selectionModel(),
        &QItemSelectionModel::currentRowChanged,
        this,
        [this](const QModelIndex &current) { selectWmsOrder(current); });
    return panel;
}

void MainWindow::handleWmsStateChanged(
    WmsConnectionState state,
    const QString &message)
{
    wmsConnectionState_ = state;
    const bool connected = state == WmsConnectionState::Connected;
    wmsConnectionLabel_->setText(message);
    wmsConnectionLabel_->setStyleSheet(
        connected ? QStringLiteral("color: #2e7d32;")
                  : QStringLiteral("color: #c62828;"));
    if (connected) {
        wmsClient_->listOrders();
    }
}

void MainWindow::handleWmsOrder(
    const WmsOrder &order,
    const QString &operation)
{
    if (autoWmsState_ == AutoWmsState::OutboundQueryPending
        && operation == QStringLiteral("query")
        && order.orderNo == automaticOrderNo_) {
        if (order.status == static_cast<quint8>(wms::OrderStatus::Inbound)) {
            autoWmsState_ = AutoWmsState::OutboundMarkPending;
            setStatus(tr("自动出库：正在提交订单 %1…").arg(order.orderNo));
            wmsClient_->markOutbound(order.orderNo, order.rowVersion);
        } else if (order.status == static_cast<quint8>(wms::OrderStatus::Outbound)) {
            finishAutomaticOperation(
                tr("订单 %1 已经出库").arg(order.orderNo), true);
        } else {
            finishAutomaticOperation(
                tr("订单 %1 已删除，不能出库").arg(order.orderNo), false);
        }
        return;
    }
    if (autoWmsState_ == AutoWmsState::InboundPending
        && operation == QStringLiteral("inbound")
        && order.orderNo == automaticOrderNo_) {
        finishAutomaticOperation(
            tr("订单 %1 自动入库成功").arg(order.orderNo), true);
    } else if (autoWmsState_ == AutoWmsState::OutboundMarkPending
               && operation == QStringLiteral("outbound")
               && order.orderNo == automaticOrderNo_) {
        finishAutomaticOperation(
            tr("订单 %1 自动出库成功").arg(order.orderNo), true);
    }
    selectedOrder_ = order;
    populateOrderForm(order);
    setWarehouseStatus(tr("操作成功：%1").arg(operation));
    wmsClient_->listOrders(
        static_cast<quint8>(statusFilterCombo_->currentData().toUInt()));
}

void MainWindow::handleWmsOrders(
    const QVector<WmsOrder> &orders,
    quint32 total)
{
    orderModel_->setOrders(orders);
    wmsTotalLabel_->setText(tr("共 %1 条").arg(total));
    setWarehouseStatus(tr("订单列表已更新"));
}

void MainWindow::handleWmsFailure(
    const QString &operation,
    const QString &message)
{
    const bool automaticFailure =
        (autoWmsState_ == AutoWmsState::InboundPending
         && operation == QStringLiteral("inbound"))
        || (autoWmsState_ == AutoWmsState::OutboundQueryPending
            && operation == QStringLiteral("query"))
        || (autoWmsState_ == AutoWmsState::OutboundMarkPending
            && operation == QStringLiteral("outbound"));
    if (automaticFailure) {
        finishAutomaticOperation(
            tr("订单 %1 自动操作失败：%2").arg(automaticOrderNo_, message),
            false);
    }
    setWarehouseStatus(tr("%1 失败：%2").arg(operation, message), true);
}

void MainWindow::selectWmsOrder(const QModelIndex &current)
{
    if (!current.isValid()) {
        return;
    }
    selectedOrder_ = orderModel_->orderAt(current.row());
    populateOrderForm(selectedOrder_);
}

WmsOrder MainWindow::orderFromForm() const
{
    WmsOrder order = selectedOrder_;
    order.orderNo = orderNoEdit_->text().trimmed();
    order.recipientName = recipientNameEdit_->text().trimmed();
    order.phone = phoneEdit_->text().trimmed();
    order.address = addressEdit_->text().trimmed();
    order.shelfPrimary = shelfPrimaryEdit_->text().trimmed();
    order.shelfSecondary = shelfSecondaryEdit_->text().trimmed();
    return order;
}

void MainWindow::populateOrderForm(const WmsOrder &order)
{
    orderNoEdit_->setText(order.orderNo);
    recipientNameEdit_->setText(order.recipientName);
    phoneEdit_->setText(order.phone);
    addressEdit_->setText(order.address);
    shelfPrimaryEdit_->setText(order.shelfPrimary);
    shelfSecondaryEdit_->setText(order.shelfSecondary);
}

void MainWindow::createInboundOrder()
{
    const WmsOrder order = orderFromForm();
    if (order.orderNo.isEmpty() || order.recipientName.isEmpty()) {
        setWarehouseStatus(tr("订单号和姓名不能为空"), true);
        return;
    }
    wmsClient_->createInbound(order);
}

void MainWindow::queryOrders()
{
    const QString orderNo = queryOrderNoEdit_->text().trimmed();
    if (!orderNo.isEmpty()) {
        wmsClient_->getOrder(orderNo);
        return;
    }
    wmsClient_->listOrders(
        static_cast<quint8>(statusFilterCombo_->currentData().toUInt()));
}

void MainWindow::updateSelectedOrder()
{
    if (selectedOrder_.orderNo.isEmpty()) {
        setWarehouseStatus(tr("请先选择订单"), true);
        return;
    }
    WmsOrder order = orderFromForm();
    order.orderNo = selectedOrder_.orderNo;
    order.rowVersion = selectedOrder_.rowVersion;
    wmsClient_->updateOrder(
        order,
        wms::UpdateRecipientName | wms::UpdatePhone | wms::UpdateAddress
            | wms::UpdateShelfPrimary | wms::UpdateShelfSecondary);
}

void MainWindow::outboundSelectedOrder()
{
    if (selectedOrder_.orderNo.isEmpty()) {
        setWarehouseStatus(tr("请先选择订单"), true);
        return;
    }
    if (QMessageBox::question(this, tr("确认出库"), tr("确认将订单 %1 出库？")
            .arg(selectedOrder_.orderNo)) != QMessageBox::Yes) {
        return;
    }
    wmsClient_->markOutbound(selectedOrder_.orderNo, selectedOrder_.rowVersion);
}

void MainWindow::deleteSelectedOrder()
{
    if (selectedOrder_.orderNo.isEmpty()) {
        setWarehouseStatus(tr("请先选择订单"), true);
        return;
    }
    if (QMessageBox::warning(this, tr("确认删除"), tr("确认删除订单 %1？")
            .arg(selectedOrder_.orderNo), QMessageBox::Yes | QMessageBox::No)
        != QMessageBox::Yes) {
        return;
    }
    wmsClient_->deleteOrder(selectedOrder_.orderNo, selectedOrder_.rowVersion);
}

void MainWindow::setWarehouseStatus(const QString &message, bool isError)
{
    wmsStatusLabel_->setText(message);
    wmsStatusLabel_->setStyleSheet(
        isError ? QStringLiteral("color: #c62828;") : QString());
}

bool MainWindow::promptWarehouseCredentials(const QString &title)
{
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    auto *layout = new QFormLayout(&dialog);
    auto *usernameEdit = new QLineEdit(wmsConfiguration_.loginUsername, &dialog);
    auto *passwordEdit = new QLineEdit(wmsConfiguration_.loginPassword, &dialog);
    passwordEdit->setEchoMode(QLineEdit::Password);
    layout->addRow(tr("用户名"), usernameEdit);
    layout->addRow(tr("密码"), passwordEdit);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel,
        &dialog);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    if (usernameEdit->text() != wmsConfiguration_.loginUsername
        || passwordEdit->text() != wmsConfiguration_.loginPassword) {
        QMessageBox::warning(this, tr("登录失败"), tr("用户名或密码错误。"));
        return false;
    }
    return true;
}

void MainWindow::showWarehouseLogin()
{
    if (!promptWarehouseCredentials(tr("仓储管理登录"))) {
        return;
    }
    mainTabs_->setTabVisible(warehouseTabIndex_, true);
    mainTabs_->setCurrentIndex(warehouseTabIndex_);
}

void MainWindow::logoutWarehouse()
{
    mainTabs_->setCurrentIndex(0);
    mainTabs_->setTabVisible(warehouseTabIndex_, false);
}

void MainWindow::requestScanModeChange(int index)
{
    if (updatingScanModeUi_) {
        return;
    }
    const ScanMode requested = index == 1 ? ScanMode::Outbound : ScanMode::Inbound;
    if (requested == scanMode_) {
        return;
    }
    if (ocrWatcher_.isRunning() || autoWmsState_ != AutoWmsState::Idle) {
        QMessageBox::information(
            this, tr("暂时不能切换"), tr("请等待当前 OCR 或仓储操作完成。"));
        updateScanModeUi();
        return;
    }
    if (!promptWarehouseCredentials(tr("切换入出库模式"))) {
        updateScanModeUi();
        return;
    }
    scanMode_ = requested;
    updateScanModeUi();
    setStatus(
        scanMode_ == ScanMode::Inbound
            ? tr("已切换到入库模式")
            : tr("已切换到出库模式"));
}

void MainWindow::updateScanModeUi()
{
    if (!scanModeCombo_ || !scanModeStatusLabel_) {
        return;
    }
    updatingScanModeUi_ = true;
    scanModeCombo_->setCurrentIndex(scanMode_ == ScanMode::Inbound ? 0 : 1);
    scanModeStatusLabel_->setText(
        scanMode_ == ScanMode::Inbound ? tr("入库") : tr("出库"));
    scanModeStatusLabel_->setStyleSheet(
        scanMode_ == ScanMode::Inbound
            ? QStringLiteral("color: #2e7d32; font-weight: 600;")
            : QStringLiteral("color: #ef6c00; font-weight: 600;"));
    updatingScanModeUi_ = false;
}

void MainWindow::processAutomaticOcr(const QString &ocrText)
{
    if (autoWmsState_ != AutoWmsState::Idle) {
        return;
    }
    const QString orderNo = orderNoExtractor_->extract(ocrText);
    if (orderNo.isEmpty()) {
        setStatus(tr("自动扫描：未匹配到有效订单号。"));
        return;
    }
    if (wmsConnectionState_ != WmsConnectionState::Connected) {
        setStatus(tr("识别到订单 %1，但 WMS 服务未连接。").arg(orderNo), true);
        return;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 lastProcessed = automaticOrderCooldowns_.value(orderNo, 0);
    if (lastProcessed > 0
        && now - lastProcessed < wmsConfiguration_.autoOperationCooldownMs) {
        setStatus(tr("自动扫描：订单 %1 处于冷却期。").arg(orderNo));
        return;
    }
    automaticOrderCooldowns_.insert(orderNo, now);
    for (QHash<QString, qint64>::iterator it = automaticOrderCooldowns_.begin();
         it != automaticOrderCooldowns_.end();) {
        if (now - it.value() > wmsConfiguration_.autoOperationCooldownMs * 10LL) {
            it = automaticOrderCooldowns_.erase(it);
        } else {
            ++it;
        }
    }

    automaticOrderNo_ = orderNo;
    if (scanMode_ == ScanMode::Inbound) {
        autoWmsState_ = AutoWmsState::InboundPending;
        WmsOrder order;
        order.orderNo = orderNo;
        setStatus(tr("识别到订单 %1，正在自动入库…").arg(orderNo));
        wmsClient_->createInbound(order);
    } else {
        autoWmsState_ = AutoWmsState::OutboundQueryPending;
        setStatus(tr("识别到订单 %1，正在查询出库状态…").arg(orderNo));
        wmsClient_->getOrder(orderNo);
    }
}

void MainWindow::finishAutomaticOperation(
    const QString &message,
    bool success)
{
    autoWmsState_ = AutoWmsState::Idle;
    automaticOrderNo_.clear();
    setStatus(message, !success);
    setWarehouseStatus(message, !success);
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
    pendingCaptureReason_ = CaptureReason::Manual;
    imageCapture_->capture();
    setStatus(tr("正在获取单帧图片…"));
}

void MainWindow::captureAutomaticFrame()
{
    if (!camera_ || !camera_->isActive() || !imageCapture_
        || !imageCapture_->isReadyForCapture() || ocrWatcher_.isRunning()
        || autoWmsState_ != AutoWmsState::Idle
        || !orderNoExtractor_->isValid()) {
        return;
    }
    pendingCaptureReason_ = CaptureReason::Automatic;
    imageCapture_->capture();
}

void MainWindow::handleCapturedImage(int requestId, const QImage &image)
{
    Q_UNUSED(requestId);
    const CaptureReason captureReason = pendingCaptureReason_;
    pendingCaptureReason_ = CaptureReason::None;

    lastCapturedImage_ = image;
    capturedImageLabel_->setPixmap(
        QPixmap::fromImage(lastCapturedImage_).scaled(
            capturedImageLabel_->size(),
            Qt::KeepAspectRatio,
            Qt::SmoothTransformation));

    if (captureReason == CaptureReason::Manual) {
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
    } else {
        setStatus(tr("自动扫描：正在进行 OCR 识别…"));
    }

    lastOcrWasAutomatic_ = captureReason == CaptureReason::Automatic;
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
    const bool automaticScan = lastOcrWasAutomatic_;
    lastOcrWasAutomatic_ = false;
    if (response.isSuccessful()) {
        ocrResultEdit_->setPlainText(response.text);
        const QString provider = response.provider == QStringLiteral("remote")
            ? tr("Docker 服务")
            : tr("本地动态库");
        setStatus(
            tr("OCR 识别完成（%1），耗时 %2 ms。")
                .arg(provider)
                .arg(response.elapsedMs));
        if (automaticScan) {
            processAutomaticOcr(response.text);
        }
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
    if (active) {
        scanTimer_->start();
        setStatus(
            tr("摄像头已启动，每 %1 ms 自动扫描一帧。")
                .arg(scanTimer_->interval()));
    } else {
        scanTimer_->stop();
        setStatus(tr("摄像头已停止。"));
    }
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
    if (scanTimer_) {
        scanTimer_->stop();
    }
    if (wmsClient_) {
        wmsClient_->disconnectFromServer();
    }
    QMainWindow::closeEvent(event);
}
