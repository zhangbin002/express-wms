if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.16)
    project(wms_server_project LANGUAGES CXX)
    include(CTest)
    add_subdirectory(
        "${CMAKE_CURRENT_SOURCE_DIR}/../../shared/wms_protocol"
        "${CMAKE_CURRENT_BINARY_DIR}/wms_protocol"
    )
endif()

option(WMS_COPY_ENV "Copy .env next to the native wms_server executable" ON)
if(WMS_COPY_ENV AND NOT DEFINED APP_ENV_FILE)
    set(APP_ENV_FILE
        "${CMAKE_CURRENT_SOURCE_DIR}/../../.env"
        CACHE FILEPATH "Environment file copied next to wms_server"
    )
endif()
if(WMS_COPY_ENV AND NOT EXISTS "${APP_ENV_FILE}")
    message(FATAL_ERROR
        "WMS server build requires ${APP_ENV_FILE}. Copy .env.example to .env first."
    )
endif()

find_package(SQLite3 REQUIRED)
find_package(Threads REQUIRED)
if(TARGET SQLite3::SQLite3)
    set(WMS_SQLITE_TARGET SQLite3::SQLite3)
elseif(TARGET SQLite::SQLite3)
    set(WMS_SQLITE_TARGET SQLite::SQLite3)
else()
    set(WMS_SQLITE_TARGET "${SQLite3_LIBRARIES}")
endif()

add_library(wms_server_core STATIC
    src/order_repository.cpp
    src/server.cpp
)
target_include_directories(wms_server_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(wms_server_core PUBLIC
    wms_protocol
    ${WMS_SQLITE_TARGET}
    Threads::Threads
)
if(NOT TARGET SQLite3::SQLite3 AND NOT TARGET SQLite::SQLite3)
    target_include_directories(wms_server_core PUBLIC "${SQLite3_INCLUDE_DIRS}")
endif()
set_target_properties(wms_server_core PROPERTIES
    AUTOMOC OFF
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)

add_executable(wms_server src/main.cpp)
target_link_libraries(wms_server PRIVATE wms_server_core)
set_target_properties(wms_server PROPERTIES
    AUTOMOC OFF
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)
if(WMS_COPY_ENV)
    add_custom_target(embed_wms_server_env ALL
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${APP_ENV_FILE}"
            "$<TARGET_FILE_DIR:wms_server>/.env"
        DEPENDS wms_server "${APP_ENV_FILE}"
        COMMENT "Copying WMS configuration next to the server executable"
    )
endif()

if(BUILD_TESTING)
    add_executable(wms_protocol_test tests/WmsProtocolTest.cpp)
    set_target_properties(wms_protocol_test PROPERTIES AUTOMOC OFF)
    target_link_libraries(wms_protocol_test PRIVATE wms_protocol)
    add_test(NAME wms_protocol_test COMMAND wms_protocol_test)

    add_executable(wms_repository_test tests/WmsRepositoryTest.cpp)
    set_target_properties(wms_repository_test PROPERTIES AUTOMOC OFF)
    target_link_libraries(wms_repository_test PRIVATE wms_server_core)
    add_test(NAME wms_repository_test COMMAND wms_repository_test)

    add_executable(wms_server_integration_test tests/WmsServerIntegrationTest.cpp)
    set_target_properties(wms_server_integration_test PROPERTIES AUTOMOC OFF)
    target_link_libraries(wms_server_integration_test PRIVATE wms_server_core)
    add_test(NAME wms_server_integration_test COMMAND wms_server_integration_test)
endif()
