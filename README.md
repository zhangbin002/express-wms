# Smart Warehouse C++ Demos

## 摄像头拍照与 OCR Demo

这是一个基于 Qt6、PaddleOCR、Paddle Inference 和 OpenCV 的 C++17 macOS 应用，支持：

- 请求 macOS 摄像头权限
- 启动和停止摄像头数据流
- 实时预览
- 获取一帧图片并在界面中显示
- 将图片保存到 `~/Pictures/CameraDemo/`
- 拍照后自动执行 PP-OCRv4 中英文检测和识别
- 在右侧显示识别文字和置信度
- 在后台线程执行 OCR，摄像头预览不会被阻塞

### 依赖

- CMake 3.21+
- Qt 6.5+，包含 Widgets、Multimedia 和 MultimediaWidgets
- Paddle Inference 3.0.0 M1 C++ SDK
- OpenCV 4.x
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

SDK 和模型文件不提交到代码仓库，首次构建前执行：

```sh
bash scripts/setup_paddle_sdk.sh
bash scripts/download_models.sh
```

脚本执行以下工作：

1. 下载并校验 Paddle Inference 3.0.0 M1 官方 C++ SDK
2. 下载并校验 PP-OCRv4 mobile 官方 Paddle 检测和识别模型
3. 从固定版本的 PaddleOCR 官方 GitHub 源码下载中文字典
4. 构建时将 Paddle 动态库和原始模型打包进 macOS 应用

程序直接加载 `inference.json` 和 `inference.pdiparams`，不经过 ONNX 转换。运行时只使用检测和识别两个模型，不使用方向分类模型。

### 构建

```sh
cmake -S . -B build \
  -DCMAKE_PREFIX_PATH="$(brew --prefix qt)" \
  -DOpenCV_DIR="$(brew --prefix opencv@4)/lib/cmake/opencv4"
cmake --build build
```

`opencv@4` 是 keg-only 公式，CMake 配置文件在 `lib/cmake/opencv4`，不能只靠 `CMAKE_PREFIX_PATH` 找到。如果本机还装了默认的 `opencv`（目前是 5.x），不指定 `OpenCV_DIR` 时会误用 5.x 并报版本不兼容。CMakeLists 在 macOS 上也会自动探测 Homebrew 的 `opencv@4`。

### 运行

```sh
open build/camera_demo.app
```

首次运行时请选择“允许”访问摄像头。如果之前拒绝过权限，请到：

`系统设置 > 隐私与安全性 > 相机`

为 Camera Demo 开启权限。启动摄像头后点击“拍照”，右侧将显示图片和 OCR 结果。

也可以直接识别一张图片并在终端输出结果：

```sh
build/camera_demo.app/Contents/MacOS/camera_demo --ocr-image image.png
```
