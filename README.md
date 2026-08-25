# Smart Warehouse C++ Demos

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
bash scripts/setup_paddle_sdk.sh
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
cmake -S . -B build-local \
  -UOpenCV_DIR \
  -DOCR_BACKEND=local \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build-local
```

`opencv@4` 是 keg-only 公式。项目会自动探测 `/opt/homebrew/opt/opencv@4` 和 `/usr/local/opt/opencv@4`；`-UOpenCV_DIR` 用于清除构建目录中可能残留的错误路径。这里使用固定的 Apple Silicon Homebrew 路径，避免 `brew --prefix` 因 Homebrew API 网络错误返回空值。

Docker 服务版本：

```sh
cmake -S . -B build-remote \
  -DOCR_BACKEND=remote \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build-remote
```

`remote` 构建不会查找、链接或打包 Paddle 动态库与本地模型，只编译 HTTP Provider。需要切换后端时必须重新配置并构建，建议始终使用独立的 `build-local` 和 `build-remote` 目录。

### 运行

```sh
open build-local/camera_demo.app
```

首次运行时请选择“允许”访问摄像头。如果之前拒绝过权限，请到：

`系统设置 > 隐私与安全性 > 相机`

为 Camera Demo 开启权限。启动摄像头后点击“拍照”，右侧将显示图片和 OCR 结果。

也可以直接识别一张图片并在终端输出结果：

```sh
build-local/camera_demo.app/Contents/MacOS/camera_demo --ocr-image image.png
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
OCR_PORT=8080
OCR_SERVICE_URL=http://192.168.1.50:${OCR_PORT}
OCR_API_KEY=替换为长随机密钥
```

执行 `build-remote` 时，CMake 会把工程 `.env` 复制到：

```text
camera_demo.app/Contents/Resources/.env
```

Qt 前端启动后自动读取包内配置，并将 `OCR_SERVICE_URL` 中的 `${OCR_PORT}` 替换为同一文件中的端口值。命令行参数和系统环境变量仍可临时覆盖包内值：

```sh
build-remote/camera_demo.app/Contents/MacOS/camera_demo \
  --ocr-image image.png \
  --ocr-url http://192.168.1.50:8080
```

## 在另一台 Mac 部署 Docker OCR 服务

目标拓扑：

```text
macOS Qt 客户端 ── 局域网 HTTP ──> macOS Docker Desktop 服务端:8080
```

服务端需要安装 Docker Desktop。将工程根目录中构建前端时使用的同一份 `.env` 和 `compose.yaml` 复制到服务端同一目录，然后启动：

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

在开发机导出完整离线镜像：

```sh
docker compose build ocr
docker save -o express-wms-ocr.tar express-wms-ocr:latest
```

构建镜像不需要 `.env`。只有启动服务时才必须提供非空的 `OCR_API_KEY`；缺少密钥时容器会拒绝启动。

将 `express-wms-ocr.tar` 复制到离线服务端后：

```sh
docker load -i express-wms-ocr.tar
# 手动复制工程中的 compose.yaml 和同一份 .env 到当前目录
docker compose up -d --no-build ocr
```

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

## 测试

C++ 远程 Provider 测试：

```sh
cmake -S . -B build-remote \
  -DOCR_BACKEND=remote \
  -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
cmake --build build-remote
ctest --test-dir build-remote --output-on-failure
```

OCR 服务 API 测试：

```sh
python3 -m venv .venv
source .venv/bin/activate
python -m pip install -r ocr-service/requirements-dev.txt
python -m pytest ocr-service/tests
```
