# Express WMS 后端离线部署包

本目录包含两个已构建的 Docker 镜像：

- `express-wms-ocr`：FastAPI + PaddleOCR 离线模型服务
- `express-wms-wms`：C++11 TCP + SQLite3 仓储服务

目标电脑要求：

- 与 manifest 中镜像架构一致
- 已安装 Docker 和 Docker Compose v2
- 无需互联网连接

启动：

```sh
./start.sh
```

查看状态和日志：

```sh
./status.sh
```

停止：

```sh
./stop.sh
```

配置文件为同目录 `.env`。端口默认：

- OCR：8080
- WMS TCP：9090

SQLite 数据保存在 Docker volume `wms-data` 中，执行普通 `down` 不会删除。只有显式执行 `docker compose down -v` 才会删除数据库。

如需修改服务端 IP、端口或 API Key，请先编辑 `.env`，再运行 `./start.sh`。Qt 客户端构建时嵌入的 `.env` 必须与服务端保持一致。
