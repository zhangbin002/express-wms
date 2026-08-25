cmake_minimum_required(VERSION 3.21)

project(express_wms VERSION 0.2.0 LANGUAGES CXX)

include(CTest)

option(BUILD_QT_CLIENT "Build the Qt desktop client" ON)
option(BUILD_WMS_SERVER "Build the WMS TCP/SQLite service" OFF)

add_subdirectory(shared/wms_protocol)

if(BUILD_WMS_SERVER)
    add_subdirectory(services/wms)
endif()

if(BUILD_QT_CLIENT)
    add_subdirectory(apps/qt-client)
endif()
