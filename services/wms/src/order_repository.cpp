#include "wms_server/order_repository.hpp"

#include <sqlite3.h>

#include <chrono>
#include <sstream>

namespace wms_server {
namespace {

class Connection
{
public:
    explicit Connection(const std::string &path) : db_(0)
    {
        if (sqlite3_open_v2(
                path.c_str(),
                &db_,
                SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
                0)
            != SQLITE_OK) {
            close();
            return;
        }
        sqlite3_busy_timeout(db_, 5000);
    }

    ~Connection() { close(); }
    sqlite3 *get() const { return db_; }

private:
    void close()
    {
        if (db_) {
            sqlite3_close(db_);
            db_ = 0;
        }
    }

    sqlite3 *db_;
};

class Statement
{
public:
    Statement(sqlite3 *db, const std::string &sql) : statement_(0)
    {
        sqlite3_prepare_v2(db, sql.c_str(), -1, &statement_, 0);
    }
    ~Statement()
    {
        if (statement_) {
            sqlite3_finalize(statement_);
        }
    }
    sqlite3_stmt *get() const { return statement_; }

private:
    sqlite3_stmt *statement_;
};

std::uint64_t nowMs()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

void bindText(sqlite3_stmt *statement, int index, const std::string &value)
{
    sqlite3_bind_text(
        statement,
        index,
        value.c_str(),
        static_cast<int>(value.size()),
        SQLITE_TRANSIENT);
}

std::string columnText(sqlite3_stmt *statement, int column)
{
    const unsigned char *text = sqlite3_column_text(statement, column);
    return text ? reinterpret_cast<const char *>(text) : std::string();
}

wms::Order readOrder(sqlite3_stmt *statement)
{
    wms::Order order;
    order.id = static_cast<std::uint64_t>(sqlite3_column_int64(statement, 0));
    order.orderNo = columnText(statement, 1);
    order.recipientName = columnText(statement, 2);
    order.phone = columnText(statement, 3);
    order.address = columnText(statement, 4);
    order.shelfPrimary = columnText(statement, 5);
    order.shelfSecondary = columnText(statement, 6);
    order.status = static_cast<wms::OrderStatus>(sqlite3_column_int(statement, 7));
    order.inboundAtMs =
        static_cast<std::uint64_t>(sqlite3_column_int64(statement, 8));
    order.outboundAtMs =
        static_cast<std::uint64_t>(sqlite3_column_int64(statement, 9));
    order.deletedAtMs =
        static_cast<std::uint64_t>(sqlite3_column_int64(statement, 10));
    order.createdAtMs =
        static_cast<std::uint64_t>(sqlite3_column_int64(statement, 11));
    order.updatedAtMs =
        static_cast<std::uint64_t>(sqlite3_column_int64(statement, 12));
    order.rowVersion = static_cast<std::uint32_t>(sqlite3_column_int(statement, 13));
    return order;
}

const char *kOrderColumns =
    "id,order_no,recipient_name,phone,address,shelf_primary,shelf_secondary,"
    "status,inbound_at_ms,outbound_at_ms,deleted_at_ms,created_at_ms,"
    "updated_at_ms,row_version";

RepositoryResult failure(wms::ErrorCode code, const std::string &message)
{
    RepositoryResult result;
    result.code = code;
    result.message = message;
    return result;
}

bool validOrder(const wms::Order &order)
{
    return !order.orderNo.empty() && order.orderNo.size() <= 64
        && !order.recipientName.empty() && order.recipientName.size() <= 255
        && order.phone.size() <= 32 && order.address.size() <= 4096
        && order.shelfPrimary.size() <= 64 && order.shelfSecondary.size() <= 64;
}

} // namespace

OrderRepository::OrderRepository(const std::string &databasePath)
    : databasePath_(databasePath)
{
}

bool OrderRepository::initialize(std::string &error)
{
    Connection connection(databasePath_);
    if (!connection.get()) {
        error = "cannot open SQLite database";
        return false;
    }
    const char *schema =
        "PRAGMA journal_mode=WAL;"
        "PRAGMA foreign_keys=ON;"
        "CREATE TABLE IF NOT EXISTS orders("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "order_no TEXT NOT NULL UNIQUE,"
        "recipient_name TEXT NOT NULL,"
        "phone TEXT NOT NULL,"
        "address TEXT NOT NULL,"
        "shelf_primary TEXT NOT NULL,"
        "shelf_secondary TEXT NOT NULL,"
        "status INTEGER NOT NULL CHECK(status IN(1,2,3)),"
        "inbound_at_ms INTEGER NOT NULL,"
        "outbound_at_ms INTEGER NOT NULL DEFAULT 0,"
        "deleted_at_ms INTEGER NOT NULL DEFAULT 0,"
        "created_at_ms INTEGER NOT NULL,"
        "updated_at_ms INTEGER NOT NULL,"
        "row_version INTEGER NOT NULL DEFAULT 1"
        ");"
        "CREATE INDEX IF NOT EXISTS idx_orders_status ON orders(status);"
        "CREATE INDEX IF NOT EXISTS idx_orders_updated ON orders(updated_at_ms DESC);";
    char *message = 0;
    const int status = sqlite3_exec(connection.get(), schema, 0, 0, &message);
    if (status != SQLITE_OK) {
        error = message ? message : "schema initialization failed";
        sqlite3_free(message);
        return false;
    }
    return true;
}

RepositoryResult OrderRepository::createInbound(const wms::Order &order)
{
    if (!validOrder(order)) {
        return failure(wms::ErrorCode::InvalidArgument, "invalid order fields");
    }
    std::lock_guard<std::mutex> lock(writeMutex_);
    Connection connection(databasePath_);
    if (!connection.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot open database");
    }

    const std::uint64_t timestamp = nowMs();
    Statement statement(
        connection.get(),
        "INSERT INTO orders(order_no,recipient_name,phone,address,shelf_primary,"
        "shelf_secondary,status,inbound_at_ms,created_at_ms,updated_at_ms)"
        " VALUES(?,?,?,?,?,?,1,?,?,?)");
    if (!statement.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot prepare insert");
    }
    bindText(statement.get(), 1, order.orderNo);
    bindText(statement.get(), 2, order.recipientName);
    bindText(statement.get(), 3, order.phone);
    bindText(statement.get(), 4, order.address);
    bindText(statement.get(), 5, order.shelfPrimary);
    bindText(statement.get(), 6, order.shelfSecondary);
    sqlite3_bind_int64(statement.get(), 7, static_cast<sqlite3_int64>(timestamp));
    sqlite3_bind_int64(statement.get(), 8, static_cast<sqlite3_int64>(timestamp));
    sqlite3_bind_int64(statement.get(), 9, static_cast<sqlite3_int64>(timestamp));
    const int status = sqlite3_step(statement.get());
    if (status == SQLITE_CONSTRAINT) {
        return failure(wms::ErrorCode::DuplicateOrder, "order number already exists");
    }
    if (status == SQLITE_BUSY || status == SQLITE_LOCKED) {
        return failure(wms::ErrorCode::DatabaseBusy, "database is busy");
    }
    if (status != SQLITE_DONE) {
        return failure(wms::ErrorCode::InternalError, sqlite3_errmsg(connection.get()));
    }
    return getOrder(order.orderNo, true);
}

RepositoryResult OrderRepository::getOrder(
    const std::string &orderNo,
    bool includeDeleted)
{
    Connection connection(databasePath_);
    if (!connection.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot open database");
    }
    std::string sql = std::string("SELECT ") + kOrderColumns
        + " FROM orders WHERE order_no=?";
    if (!includeDeleted) {
        sql += " AND status<>3";
    }
    Statement statement(connection.get(), sql);
    if (!statement.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot prepare query");
    }
    bindText(statement.get(), 1, orderNo);
    if (sqlite3_step(statement.get()) != SQLITE_ROW) {
        return failure(wms::ErrorCode::NotFound, "order not found");
    }
    RepositoryResult result;
    result.order = readOrder(statement.get());
    return result;
}

RepositoryResult OrderRepository::listOrders(
    std::uint8_t statusMask,
    std::uint16_t limit,
    std::uint32_t offset)
{
    if (limit == 0 || limit > 200) {
        return failure(wms::ErrorCode::InvalidArgument, "limit must be 1..200");
    }
    std::string condition;
    if (statusMask == 0) {
        condition = "status<>3";
    } else {
        std::ostringstream values;
        bool first = true;
        for (int status = 1; status <= 3; ++status) {
            if (statusMask & (1U << (status - 1))) {
                values << (first ? "" : ",") << status;
                first = false;
            }
        }
        condition = first ? "0" : "status IN(" + values.str() + ")";
    }

    Connection connection(databasePath_);
    if (!connection.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot open database");
    }
    Statement countStatement(
        connection.get(), "SELECT COUNT(*) FROM orders WHERE " + condition);
    RepositoryResult result;
    if (!countStatement.get() || sqlite3_step(countStatement.get()) != SQLITE_ROW) {
        return failure(wms::ErrorCode::InternalError, "cannot count orders");
    }
    result.total =
        static_cast<std::uint32_t>(sqlite3_column_int64(countStatement.get(), 0));

    Statement statement(
        connection.get(),
        std::string("SELECT ") + kOrderColumns + " FROM orders WHERE " + condition
            + " ORDER BY updated_at_ms DESC LIMIT ? OFFSET ?");
    if (!statement.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot prepare list query");
    }
    sqlite3_bind_int(statement.get(), 1, limit);
    sqlite3_bind_int64(statement.get(), 2, offset);
    int stepStatus = SQLITE_OK;
    while ((stepStatus = sqlite3_step(statement.get())) == SQLITE_ROW) {
        result.orders.push_back(readOrder(statement.get()));
    }
    if (stepStatus != SQLITE_DONE) {
        return failure(
            stepStatus == SQLITE_BUSY || stepStatus == SQLITE_LOCKED
                ? wms::ErrorCode::DatabaseBusy
                : wms::ErrorCode::InternalError,
            sqlite3_errmsg(connection.get()));
    }
    return result;
}

RepositoryResult OrderRepository::updateOrder(
    const std::string &orderNo,
    std::uint32_t expectedVersion,
    std::uint8_t fieldMask,
    const wms::Order &values)
{
    if (fieldMask == 0 || (fieldMask & 0xE0) != 0) {
        return failure(wms::ErrorCode::InvalidArgument, "invalid update field mask");
    }
    if (((fieldMask & wms::UpdateRecipientName)
         && (values.recipientName.empty() || values.recipientName.size() > 255))
        || ((fieldMask & wms::UpdatePhone) && values.phone.size() > 32)
        || ((fieldMask & wms::UpdateAddress) && values.address.size() > 4096)
        || ((fieldMask & wms::UpdateShelfPrimary)
            && values.shelfPrimary.size() > 64)
        || ((fieldMask & wms::UpdateShelfSecondary)
            && values.shelfSecondary.size() > 64)) {
        return failure(wms::ErrorCode::InvalidArgument, "invalid update fields");
    }
    std::lock_guard<std::mutex> lock(writeMutex_);
    Connection connection(databasePath_);
    if (!connection.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot open database");
    }

    std::string sql = "UPDATE orders SET ";
    std::vector<std::string> textValues;
    if (fieldMask & wms::UpdateRecipientName) {
        sql += "recipient_name=?,";
        textValues.push_back(values.recipientName);
    }
    if (fieldMask & wms::UpdatePhone) {
        sql += "phone=?,";
        textValues.push_back(values.phone);
    }
    if (fieldMask & wms::UpdateAddress) {
        sql += "address=?,";
        textValues.push_back(values.address);
    }
    if (fieldMask & wms::UpdateShelfPrimary) {
        sql += "shelf_primary=?,";
        textValues.push_back(values.shelfPrimary);
    }
    if (fieldMask & wms::UpdateShelfSecondary) {
        sql += "shelf_secondary=?,";
        textValues.push_back(values.shelfSecondary);
    }
    sql += "updated_at_ms=?,row_version=row_version+1"
           " WHERE order_no=? AND row_version=? AND status<>3";

    Statement statement(connection.get(), sql);
    if (!statement.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot prepare update");
    }
    int index = 1;
    for (std::size_t i = 0; i < textValues.size(); ++i) {
        bindText(statement.get(), index++, textValues[i]);
    }
    sqlite3_bind_int64(statement.get(), index++, static_cast<sqlite3_int64>(nowMs()));
    bindText(statement.get(), index++, orderNo);
    sqlite3_bind_int(statement.get(), index, expectedVersion);
    if (sqlite3_step(statement.get()) != SQLITE_DONE) {
        return failure(wms::ErrorCode::InternalError, sqlite3_errmsg(connection.get()));
    }
    if (sqlite3_changes(connection.get()) == 0) {
        RepositoryResult existing = getOrder(orderNo, false);
        return existing.ok()
            ? failure(wms::ErrorCode::VersionConflict, "order version changed")
            : existing;
    }
    return getOrder(orderNo, false);
}

RepositoryResult OrderRepository::markOutbound(
    const std::string &orderNo,
    std::uint32_t expectedVersion)
{
    return changeStatus(
        orderNo, expectedVersion, wms::OrderStatus::Outbound);
}

RepositoryResult OrderRepository::deleteOrder(
    const std::string &orderNo,
    std::uint32_t expectedVersion)
{
    return changeStatus(
        orderNo, expectedVersion, wms::OrderStatus::Deleted);
}

RepositoryResult OrderRepository::changeStatus(
    const std::string &orderNo,
    std::uint32_t expectedVersion,
    wms::OrderStatus targetStatus)
{
    std::lock_guard<std::mutex> lock(writeMutex_);
    RepositoryResult existing = getOrder(orderNo, true);
    if (!existing.ok()) {
        return existing;
    }
    if (existing.order.status == targetStatus) {
        return existing;
    }
    if (targetStatus == wms::OrderStatus::Outbound
        && existing.order.status != wms::OrderStatus::Inbound) {
        return failure(wms::ErrorCode::StateConflict, "invalid order state transition");
    }
    if (existing.order.status == wms::OrderStatus::Deleted) {
        return failure(wms::ErrorCode::StateConflict, "order is deleted");
    }
    if (existing.order.rowVersion != expectedVersion) {
        return failure(wms::ErrorCode::VersionConflict, "order version changed");
    }

    Connection connection(databasePath_);
    if (!connection.get()) {
        return failure(wms::ErrorCode::InternalError, "cannot open database");
    }
    const std::uint64_t timestamp = nowMs();
    const char *timeColumn =
        targetStatus == wms::OrderStatus::Outbound
        ? "outbound_at_ms"
        : "deleted_at_ms";
    const std::string sql = std::string("UPDATE orders SET status=?,")
        + timeColumn
        + "=?,updated_at_ms=?,row_version=row_version+1"
          " WHERE order_no=? AND row_version=?";
    Statement statement(connection.get(), sql);
    sqlite3_bind_int(statement.get(), 1, static_cast<int>(targetStatus));
    sqlite3_bind_int64(statement.get(), 2, static_cast<sqlite3_int64>(timestamp));
    sqlite3_bind_int64(statement.get(), 3, static_cast<sqlite3_int64>(timestamp));
    bindText(statement.get(), 4, orderNo);
    sqlite3_bind_int(statement.get(), 5, expectedVersion);
    if (sqlite3_step(statement.get()) != SQLITE_DONE) {
        return failure(wms::ErrorCode::InternalError, sqlite3_errmsg(connection.get()));
    }
    if (sqlite3_changes(connection.get()) == 0) {
        return failure(wms::ErrorCode::VersionConflict, "order version changed");
    }
    return getOrder(orderNo, true);
}

} // namespace wms_server
