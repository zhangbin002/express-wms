# Smart Warehouse C++ Demos

## Monorepo 目录

```text
apps/qt-client/       Qt 桌面客户端及其 Paddle C++ third_party
apps/android-client/  未来 Android 客户端
services/ocr/         Python/FastAPI OCR 服务
services/wms/         C++11 TCP/SQLite WMS 服务
shared/wms_protocol/  Qt 与 WMS 共用的二进制协议
models/               Qt local OCR 与 Docker OCR 共用模型
```

## 推荐使用流程

日常开发、前端发布和后端发布是三套不同流程，不需要每次执行所有构建命令。

### 发布 Qt 前端

准备配置和模型：

```sh
cp .env.example .env
bash scripts/download_models.sh
```

在 `.env` 中设置实际服务端 IP、OCR API Key 和 WMS 端口，然后构建远程 OCR 版 Qt 客户端：

```sh
cmake -S apps/qt-client -B build/qt-remote \
  -DOCR_BACKEND=remote \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build/qt-remote
ctest --test-dir build/qt-remote --output-on-failure
```

前端产物：

```text
build/qt-remote/camera_demo.app
```

### 发布全部后端

不需要提前执行 `build/all`，也不需要手动执行 `docker compose build`。打包脚本会测试 WMS，并自动构建 OCR、WMS 两个 Docker 镜像：

```sh
./scripts/package_backend.sh 1.0.0
```

后端离线部署包：

```text
dist/express-wms-backend-1.0.0.tar.gz
```

复制到后端电脑后：

```sh
tar -xzf express-wms-backend-1.0.0.tar.gz
cd express-wms-backend-1.0.0
./start.sh
```

### `build/all` 的用途

`build/all` 只用于开发阶段一次性验证 Qt 客户端、原生 WMS 服务端、共享协议和全部 C++ 测试：

```sh
cmake -S . -B build/all \
  -DBUILD_QT_CLIENT=ON \
  -DBUILD_WMS_SERVER=ON \
  -DOCR_BACKEND=remote \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build/all
ctest --test-dir build/all --output-on-failure
```

它不会生成 Docker 镜像，也不是发布前端或打包后端的必要步骤。

## 摄像头拍照与 OCR Demo

这是一个基于 Qt6、PaddleOCR、Paddle Inference 和 OpenCV 的 C++17 macOS 应用，支持：

- 请求 macOS 摄像头权限
- 启动和停止摄像头数据流
- 实时预览
- 获取一帧图片并在界面中显示
- 将图片保存到 `~/Pictures/CameraDemo/`
- 拍照后自动执行 PP-OCRv4 中英文检测和识别
- 编译时可选择本地 Paddle 动态库或局域网 Docker OCR
- 在右侧显示识别文字和置信度
- 在后台线程执行 OCR，摄像头预览不会被阻塞

### 依赖

- CMake 3.21+
- Qt 6.5+，包含 Widgets、Multimedia 和 MultimediaWidgets；远程构建还需要 Network
- 本地构建：Paddle Inference 3.0.0 M1 C++ SDK 和 OpenCV 4.x
- 远程构建：无需本机安装 Paddle Inference、模型或 OpenCV
- 支持 C++17 的编译器

使用 Homebrew 安装依赖：

```sh
brew install qt opencv@4
```

### Paddle Inference SDK 官方参考

- [C++ API 安装总览](https://www.paddlepaddle.org.cn/inference/v3.0/guides/install/cpp_install.html)
- [Linux C++ 推理库下载](https://www.paddlepaddle.org.cn/inference/v3.0/guides/install/download_lib.html#linux)
- [Windows C++ 推理库下载](https://www.paddlepaddle.org.cn/inference/v3.0/guides/install/download_lib.html#windows)
- [macOS C++ 推理库下载](https://www.paddlepaddle.org.cn/inference/v3.0/guides/install/download_lib.html#mac)
- [macOS M1/ARM64 Paddle Inference 3.0.0 SDK 直链](https://paddle-inference-lib.bj.bcebos.com/3.0.0/cxx_c/MacOS/m1_clang_noavx_accelerate_blas/paddle_inference.tgz)
- [Paddle Inference 源码编译说明](https://www.paddlepaddle.org.cn/inference/v3.0/guides/install/compile/compile_basic.html)

下载 SDK 时需要根据操作系统、CPU 架构以及 CUDA、cuDNN、TensorRT 版本选择对应的预编译包，不能跨平台混用。

### 准备官方 SDK 和模型

SDK 和模型文件不提交到代码仓库。本地动态库版本需要 SDK 和模型：

```sh
bash apps/qt-client/scripts/setup_paddle_sdk.sh
bash scripts/download_models.sh
```

构建离线 Docker OCR 镜像只需要准备模型：

```sh
bash scripts/download_models.sh
```

脚本执行以下工作：

1. 下载并校验 Paddle Inference 3.0.0 M1 官方 C++ SDK
2. 下载并校验 PP-OCRv4 mobile 官方 Paddle 检测和识别模型
3. 从固定版本的 PaddleOCR 官方 GitHub 源码下载中文字典
4. 构建时将 Paddle 动态库和原始模型打包进 macOS 应用

程序直接加载 `inference.json` 和 `inference.pdiparams`，不经过 ONNX 转换。运行时只使用检测和识别两个模型，不使用方向分类模型。

### 构建

后端在 CMake 配置阶段通过 `OCR_BACKEND` 固定，生成的应用只包含所选实现，运行时不能切换。

本地动态库版本：

```sh
cmake -S apps/qt-client -B build/qt-local \
  -UOpenCV_DIR \
  -DOCR_BACKEND=local \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build/qt-local
```

`opencv@4` 是 keg-only 公式。项目会自动探测 `/opt/homebrew/opt/opencv@4` 和 `/usr/local/opt/opencv@4`；`-UOpenCV_DIR` 用于清除构建目录中可能残留的错误路径。这里使用固定的 Apple Silicon Homebrew 路径，避免 `brew --prefix` 因 Homebrew API 网络错误返回空值。

Docker 服务版本：

```sh
cmake -S apps/qt-client -B build/qt-remote \
  -DOCR_BACKEND=remote \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build/qt-remote
```

`remote` 构建不会查找、链接或打包 Paddle 动态库与本地模型，只编译 HTTP Provider。需要切换后端时必须重新配置并构建，建议始终使用独立的 `build/qt-local` 和 `build/qt-remote` 目录。

### 运行

```sh
open build/qt-local/camera_demo.app
```

首次运行时请选择“允许”访问摄像头。如果之前拒绝过权限，请到：

`系统设置 > 隐私与安全性 > 相机`

为 Camera Demo 开启权限。启动摄像头后点击“拍照”，右侧将显示图片和 OCR 结果。

也可以直接识别一张图片并在终端输出结果：

```sh
build/qt-local/camera_demo.app/Contents/MacOS/camera_demo --ocr-image image.png
```

## OCR 双模式

工程保留 `local` 和 `remote` 两套源码，但每个应用包只有一个后端：

- `-DOCR_BACKEND=local`：只包含本地 Paddle 动态库 Provider。
- `-DOCR_BACKEND=remote`：只包含 Docker HTTP Provider。

远程版本不需要在 GUI 中手动填写服务地址。构建前先在工程根目录准备 `.env`：

```sh
cp .env.example .env
```

设置服务端固定局域网地址和共享 API Key：

```dotenv
BACKEND_SERVER_HOST=192.168.1.50
OCR_PORT=8080
OCR_API_KEY=替换为长随机密钥
```

执行 Qt 构建时，CMake 会把工程 `.env` 复制到：

```text
camera_demo.app/Contents/Resources/.env
```

Qt 前端启动后自动读取包内配置，并组合出 `http://BACKEND_SERVER_HOST:OCR_PORT`。命令行参数和旧的 `OCR_SERVICE_URL` 系统环境变量仍可临时覆盖：

```sh
build/qt-remote/camera_demo.app/Contents/MacOS/camera_demo \
  --ocr-image image.png \
  --ocr-url http://192.168.1.50:8080
```

## 开发时单独运行 Docker OCR 服务

目标拓扑：

```text
macOS Qt 客户端 ── 局域网 HTTP ──> macOS Docker Desktop 服务端:8080
```

本地联调单个 OCR 服务时：

```sh
docker compose up -d --build
docker compose ps
```

OCR 镜像基于 `ubuntu:22.04` 构建。容器内部监听 `0.0.0.0:8080`，Compose 默认把端口发布到服务端所有局域网接口。Compose 不强制指定 CPU 架构，会使用 Docker 中与宿主机架构匹配的 Ubuntu 基础镜像。

查询服务端 Wi-Fi 地址：

```sh
ipconfig getifaddr en0
```

从客户端验证服务端是否就绪：

```sh
curl -H 'X-API-Key: 与服务端一致的密钥' \
  http://192.168.1.50:8080/readyz
```

Docker 构建会把工程 `models/` 中的 PP-OCRv4 mobile 检测、识别模型及字典复制到镜像 `/models`，服务显式使用这些本地路径并关闭模型源联网检查。镜像启动和 OCR 推理不需要访问互联网。

正式发布不要单独导出 OCR 镜像，统一使用前文的 `scripts/package_backend.sh` 打包 OCR 和 WMS 两个后端服务。

部署注意事项：

1. 在路由器中为服务端设置 DHCP 地址保留，确保局域网 IP 不变化。
2. macOS 防火墙需允许 Docker Desktop 接收入站连接。
3. 仅允许可信局域网或客户端固定 IP 访问 8080，不要在路由器上配置公网端口转发。
4. 服务端强制使用 `X-API-Key`。如果局域网不可信或图片敏感，应在服务前增加 HTTPS 反向代理，因为普通 HTTP 会明文传输图片和密钥。

服务接口：

- `GET /healthz`：进程存活检查。
- `GET /readyz`：模型就绪检查，需要 API key。
- `POST /v1/ocr`：`multipart/form-data`，图片字段名为 `image`，需要 API key。

默认限制为单张 10 MB、4000 万像素。OCR 推理并发数为 1：多个客户端可以同时发送请求，但服务端会排队并逐个完成推理。图片大小和像素限制可通过 `.env` 调整。

## WMS TCP + SQLite 服务

WMS 服务端代码位于 `services/wms/`，与 `apps/qt-client/` 和 `services/ocr/` 完全分离。服务端使用 C++11、macOS/Linux POSIX socket、SQLite3 WAL；每个 TCP 客户端连接由一个独立 `std::thread` 处理。

客户端和服务端共享 `shared/wms_protocol/` 中的紧凑二进制协议实现。完整字节级规格见：

```text
docs/wms-tcp-protocol-v1.md
```

### WMS 配置

同一份工程 `.env` 会在构建 Qt 应用时嵌入 App，同时可由 WMS 服务端读取：

```dotenv
BACKEND_SERVER_HOST=192.168.1.50
WMS_PORT=9090
WMS_DB_PATH=data/wms.db
WMS_MAX_CONNECTIONS=128
WMS_IDLE_TIMEOUT_SEC=300
WMS_CONNECT_TIMEOUT_MS=5000
WMS_REQUEST_TIMEOUT_MS=10000
WMS_LOGIN_USERNAME=admin
WMS_LOGIN_PASSWORD=wms123456
ORDER_NO_REGEX=(ORDER-[A-Z0-9_-]{3,58})
OCR_SCAN_INTERVAL_MS=1000
AUTO_WMS_COOLDOWN_MS=5000
WMS_DEFAULT_SCAN_MODE=inbound
```

OCR 和 WMS 部署在同一台电脑，因此共用 `BACKEND_SERVER_HOST`。服务端始终监听 `0.0.0.0:WMS_PORT`，客户端使用 `BACKEND_SERVER_HOST:WMS_PORT` 连接。

### 独立构建服务端

macOS 使用系统 SQLite3；Linux/Ubuntu 需要：

```sh
sudo apt install build-essential cmake libsqlite3-dev
```

构建并测试：

```sh
cmake -S services/wms -B build/services/wms
cmake --build build/services/wms
ctest --test-dir build/services/wms --output-on-failure
```

启动：

```sh
./build/services/wms/wms_server
```

构建时工程 `.env` 会自动复制到 `wms_server` 可执行文件同目录，服务启动时固定从该位置读取，不依赖当前工作目录。如需临时使用另一份配置，仍可通过 `--env /path/to/.env` 覆盖。首次启动自动创建 `WMS_DB_PATH` 指定的 SQLite 数据库和订单表。服务关闭可使用 `Ctrl+C`。

### Qt 仓储管理

现有 `camera_demo` 新增“仓储管理”Tab，支持：

- 点击“进入仓储管理”后使用固定账号密码登录，登录框默认填充正确值
- 退出登录后重新隐藏仓储管理页面
- 显示 TCP 连接、异常断开和指数退避重连状态
- 手动重连
- 手动入库
- 按订单号查询及按状态刷新列表
- 修改姓名、手机号、地址和两级货架位置
- 手动出库
- 软删除订单
- 使用 `row_version` 检测多客户端并发修改冲突

WMS 客户端在独立 `QThread` 中维护 `QTcpSocket` 长连接，界面线程不会执行阻塞网络操作。

摄像头启动后按照 `OCR_SCAN_INTERVAL_MS` 自动抽取一帧进行 OCR。同一时刻只运行一个 OCR 和一个自动仓储操作；自动帧不会保存到图片目录。识别文本必须匹配 `ORDER_NO_REGEX` 才会触发操作：

- 入库模式：仅使用订单号创建记录，其他字段可以稍后在仓储管理中补充
- 出库模式：先查询订单状态与 `row_version`，再提交出库
- 同一订单在 `AUTO_WMS_COOLDOWN_MS` 内不会重复提交
- 入库/出库模式切换需要验证 `WMS_LOGIN_USERNAME` 和 `WMS_LOGIN_PASSWORD`

数据库字段包括订单号、姓名、手机号、收货地址、一级货架、二级货架、库存状态、入库/出库时间和并发版本号。订单号由 SQLite UNIQUE 约束保证唯一。

## 后端离线打包与迁移

后端部署包同时包含 OCR 和 WMS 两个 Docker 镜像。打包前需准备真实 `.env`、PaddleOCR 模型，并确保 Docker 正常运行。

一键编译、测试并打包：

```sh
bash scripts/package_backend.sh
```

也可以指定版本和输出目录：

```sh
bash scripts/package_backend.sh 1.0.0 /path/to/output
```

脚本会：

1. 构建并测试 C++11 WMS 服务端
2. 构建包含离线模型的 OCR 镜像
3. 构建包含 SQLite3 运行库的 WMS 镜像
4. 导出两个镜像到一个 `backend-images.tar`
5. 打包 Compose、`.env`、启停脚本、SHA256 和平台清单
6. 生成 `dist/express-wms-backend-版本.tar.gz`

复制到另一台相同 CPU 架构的电脑后：

```sh
tar -xzf express-wms-backend-版本.tar.gz
cd express-wms-backend-版本
./start.sh
```

目标电脑只需要 Docker 和 Docker Compose，不需要源码、编译器、Python、Paddle或 SQLite 开发包，运行期间不需要互联网。

## 测试

C++ 远程 Provider 测试：

```sh
cmake -S apps/qt-client -B build/qt-remote \
  -DOCR_BACKEND=remote \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build/qt-remote
ctest --test-dir build/qt-remote --output-on-failure
```

该测试集同时覆盖协议编解码、SQLite Repository、16 客户端并发 TCP 服务和 Qt 长连接客户端。

OCR 服务 API 测试：

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r services/ocr/requirements-dev.txt
python -m pytest services/ocr/tests
```
