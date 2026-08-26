# WMS TCP 二进制协议接口规格书 v1

## 1. 范围

本协议用于 Qt 仓储客户端与 C++11 WMS 服务端之间的局域网 TCP 通信。协议采用请求/响应模型，支持长连接、心跳、订单入库、查询、列表、修改、出库和软删除。v1 不提供认证、加密或公网传输能力。

所有整数使用网络字节序（大端），字符串使用 UTF-8。接收端必须处理 TCP 半包和粘包，不得假定一次 `recv` 对应一帧。

## 2. 帧格式

每帧由 12 字节固定头、payload 和 4 字节 CRC32 组成。

```text
Offset  Bytes  Type    Field
0       2      u16     magic = 0x574D
2       1      bits    version_flags
3       1      u8      opcode
4       4      u32     request_id
8       4      u32     payload_length
12      N      bytes   payload
12+N    4      u32     CRC32(header + payload)
```

`version_flags`：

```text
bit7..4 protocol version，v1 = 0001
bit3    reserved，必须为 0
bit2    more，分页/分片后续帧
bit1    error response
bit0    response
```

最大 payload 为 1 MiB。CRC 使用 IEEE 802.3 多项式 `0xEDB88320`，初值和终值异或均为 `0xFFFFFFFF`。

请求和响应使用相同 `opcode` 与 `request_id`。客户端的在途 `request_id` 不得重复。服务端响应必须置 `response` bit；失败时同时置 `error` bit。

request ID 为 1 的空 PING 请求完整十六进制帧：

```text
57 4D 10 01 00 00 00 01 00 00 00 00 23 5F 9D 1F
```

## 3. 基本编码

- `string8`：`u8 byte_length + UTF-8 bytes`，用于订单号、姓名、手机号和货架位置。
- `string16`：`u16 byte_length + UTF-8 bytes`，用于地址和错误信息。
- 时间：`u64` Unix epoch milliseconds；`0` 表示未发生。
- 状态：`u8`，`1=Inbound`、`2=Outbound`、`3=Deleted`。

订单完整记录：

```text
u64 id
string8 order_no
string8 recipient_name
string8 phone
string16 address
string8 shelf_primary
string8 shelf_secondary
u8 status
u64 inbound_at_ms
u64 outbound_at_ms
u64 deleted_at_ms
u64 created_at_ms
u64 updated_at_ms
u32 row_version
```

字段限制：订单号 64 字节、姓名 255 字节、手机号 32 字节、地址 4096 字节、每级货架位置 64 字节。

## 4. OpCode

### `0x01 PING`

请求 payload 为空，响应 payload 为空。客户端每 10 秒发送一次。

### `0x10 CREATE_INBOUND`

请求：

```text
string8 order_no
string8 recipient_name
string8 phone
string16 address
string8 shelf_primary
string8 shelf_secondary
```

成功响应为完整订单。创建状态固定为 Inbound，订单号全库唯一且为唯一必填字段；姓名、手机号、地址和两级货架可编码为空字符串，便于摄像头仅识别订单号时自动入库。

### `0x11 GET_ORDER`

请求为 `string8 order_no`，成功响应为完整订单。

### `0x12 LIST_ORDERS`

请求：

```text
u8 status_mask    bit0=Inbound, bit1=Outbound, bit2=Deleted；0=全部非删除
u16 limit         1..200
u32 offset
```

响应：

```text
u32 total
u16 count
Order[count]
```

### `0x13 UPDATE_ORDER`

请求：

```text
string8 order_no
u32 expected_row_version
u8 field_mask
selected fields in bit order
```

`field_mask`：bit0 姓名、bit1 手机号、bit2 地址、bit3 一级货架、bit4 二级货架。成功响应为更新后的完整订单。

### `0x14 MARK_OUTBOUND`

请求为 `string8 order_no + u32 expected_row_version`。仅 Inbound 可转为 Outbound；已经 Outbound 时幂等返回当前记录。

### `0x15 DELETE_ORDER`

请求为 `string8 order_no + u32 expected_row_version`。删除为软删除，成功响应为 Deleted 完整记录。

## 5. 错误响应

错误 payload：

```text
u16 error_code
string16 message
```

错误码：

```text
0 success
1 invalid argument
2 order not found
3 duplicate order number
4 state conflict
5 row version conflict
6 database busy
7 protocol error
8 internal error
```

## 6. 连接与恢复

- 默认端口 `9090`，服务端默认监听 `0.0.0.0`。
- 客户端连接失败或异常断开后按 1、2、4、8、16、30 秒退避重连。
- 非幂等写请求断线后不得自动重放，由用户刷新后重试。
- CRC、magic、版本或 payload 长度非法时，服务端记录协议错误并关闭连接。
- 空闲超时默认 300 秒；正常心跳可保持连接。

## 7. 兼容性

新增 OpCode 可在 v1 内扩展。修改现有字段编码、字节序或帧头必须提升高 4 bit 协议版本。接收端遇到未知 OpCode 应返回 `protocol error`，不得猜测 payload。
