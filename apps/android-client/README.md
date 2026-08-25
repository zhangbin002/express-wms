# Android 客户端

此目录预留给未来 Android 应用。

边界约定：

- 通过 HTTP 调用 `services/ocr`，不集成本地 Paddle C++ SDK。
- 通过 TCP 二进制协议调用 `services/wms`。
- 协议以 `shared/wms_protocol` 和 `docs/wms-tcp-protocol-v1.md` 为标准；Android 侧后续提供 Kotlin 编解码实现。
- 配置字段与 Qt 客户端保持一致：`BACKEND_SERVER_HOST`、`OCR_PORT`、`OCR_API_KEY`、`WMS_PORT`。
- 不依赖 `apps/qt-client/third_party`。
