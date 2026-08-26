if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.21)
    project(smart_warehouse_camera_demo VERSION 0.2.0 LANGUAGES CXX)
    include(CTest)
endif()

get_filename_component(
    MONOREPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(OCR_BACKEND "local" CACHE STRING "OCR backend compiled into the application")
set_property(CACHE OCR_BACKEND PROPERTY STRINGS local remote)
string(TOLOWER "${OCR_BACKEND}" OCR_BACKEND)
if(NOT OCR_BACKEND STREQUAL "local" AND NOT OCR_BACKEND STREQUAL "remote")
    message(FATAL_ERROR "OCR_BACKEND must be local or remote")
endif()

set(QT_COMPONENTS
    Concurrent
    Core
    Gui
    Network
    Widgets
    Multimedia
    MultimediaWidgets
)
set(APP_ENV_FILE
    "${MONOREPO_ROOT}/.env"
    CACHE FILEPATH "Environment file embedded into the Qt application"
)
if(NOT EXISTS "${APP_ENV_FILE}")
    message(FATAL_ERROR
        "Qt client build requires ${APP_ENV_FILE}. Copy .env.example to .env first."
    )
endif()
find_package(Qt6 6.5 REQUIRED COMPONENTS ${QT_COMPONENTS})

if(NOT TARGET wms_protocol)
    add_subdirectory(
        "${MONOREPO_ROOT}/shared/wms_protocol"
        "${CMAKE_CURRENT_BINARY_DIR}/wms_protocol"
    )
endif()

if(OCR_BACKEND STREQUAL "local")
include(FetchContent)
# Homebrew opencv@4 is keg-only and installs OpenCVConfig.cmake under
# lib/cmake/opencv4. find_package(OpenCV) does not match that path via
# CMAKE_PREFIX_PATH, so it picks the default opencv formula (currently 5.x).
if(NOT OpenCV_DIR)
    foreach(_opencv4_prefix
        "$ENV{HOMEBREW_PREFIX}"
        /opt/homebrew
        /usr/local
    )
        set(_opencv4_dir "${_opencv4_prefix}/opt/opencv@4/lib/cmake/opencv4")
        if(EXISTS "${_opencv4_dir}/OpenCVConfig.cmake")
            set(OpenCV_DIR "${_opencv4_dir}")
            break()
        endif()
        unset(_opencv4_dir)
    endforeach()
    unset(_opencv4_prefix)
endif()
find_package(OpenCV 4 REQUIRED COMPONENTS core imgcodecs imgproc)

set(PADDLE_INFERENCE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/paddle_inference_install_dir"
    CACHE PATH "Path to the official Paddle Inference SDK"
)
set(PADDLE_INCLUDE_DIR "${PADDLE_INFERENCE_DIR}/paddle/include")
set(PADDLE_LIBRARY_DIR "${PADDLE_INFERENCE_DIR}/paddle/lib")
set(PADDLE_INFERENCE_LIBRARY "${PADDLE_LIBRARY_DIR}/libpaddle_inference.dylib")
if(NOT EXISTS "${PADDLE_INFERENCE_LIBRARY}")
    message(FATAL_ERROR
        "Paddle Inference SDK was not found. Run apps/qt-client/scripts/setup_paddle_sdk.sh first."
    )
endif()

FetchContent_Declare(paddleocr
    URL https://codeload.github.com/PaddlePaddle/PaddleOCR/tar.gz/8cce9b6fd7ccb50226d0c38f94054d81c29b8184
    URL_HASH SHA256=87fd3bfe8e67b362904286de3c8f1269e6dc815c8c549588dd250a55593d2aa9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR cmake/unused
)
FetchContent_MakeAvailable(paddleocr)

add_library(paddleocr_ops STATIC
    "${paddleocr_SOURCE_DIR}/deploy/cpp_infer/src/clipper.cpp"
    "${paddleocr_SOURCE_DIR}/deploy/cpp_infer/src/postprocess_op.cpp"
    "${paddleocr_SOURCE_DIR}/deploy/cpp_infer/src/preprocess_op.cpp"
    "${paddleocr_SOURCE_DIR}/deploy/cpp_infer/src/utility.cpp"
)
set_target_properties(paddleocr_ops PROPERTIES AUTOMOC OFF)
target_include_directories(paddleocr_ops PUBLIC
    "${paddleocr_SOURCE_DIR}/deploy/cpp_infer"
    "${OpenCV_INCLUDE_DIRS}"
)
target_link_libraries(paddleocr_ops PUBLIC
    ${OpenCV_LIBS}
)
target_compile_options(paddleocr_ops PRIVATE
    $<$<COMPILE_LANG_AND_ID:CXX,AppleClang>:-Wno-deprecated-declarations>
)
endif()

qt_add_executable(camera_demo
    MANUAL_FINALIZATION
    MACOSX_BUNDLE
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
    src/OcrEngine.cpp
    src/OcrEngine.h
    src/OcrProvider.h
    src/OrderNoExtractor.cpp
    src/OrderNoExtractor.h
    src/OrderTableModel.cpp
    src/OrderTableModel.h
    src/WmsClient.cpp
    src/WmsClient.h
)
if(OCR_BACKEND STREQUAL "remote")
    target_sources(camera_demo PRIVATE
        src/RemoteOcrProvider.cpp
        src/RemoteOcrProvider.h
    )
endif()

target_link_libraries(camera_demo PRIVATE
    Qt6::Core
    Qt6::Concurrent
    Qt6::Gui
    Qt6::Network
    Qt6::Widgets
    Qt6::Multimedia
    Qt6::MultimediaWidgets
    wms_protocol
)
if(OCR_BACKEND STREQUAL "local")
    target_compile_definitions(camera_demo PRIVATE OCR_BACKEND_LOCAL)
    target_link_libraries(camera_demo PRIVATE
        paddleocr_ops
        "${PADDLE_INFERENCE_LIBRARY}"
    )
    target_include_directories(camera_demo SYSTEM PRIVATE "${PADDLE_INCLUDE_DIR}")
else()
    target_compile_definitions(camera_demo PRIVATE OCR_BACKEND_REMOTE)
endif()
target_compile_options(camera_demo PRIVATE
    $<$<COMPILE_LANG_AND_ID:CXX,AppleClang>:-Wall;-Wextra;-Wpedantic>
)

set_target_properties(camera_demo PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Camera Demo"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.smartwarehouse.camera-demo"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
)

if(OCR_BACKEND STREQUAL "local")
set_target_properties(camera_demo PROPERTIES
    BUILD_RPATH "@executable_path/../Frameworks"
)
add_custom_command(TARGET camera_demo POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "$<TARGET_BUNDLE_CONTENT_DIR:camera_demo>/Resources/models"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${MONOREPO_ROOT}/models"
        "$<TARGET_BUNDLE_CONTENT_DIR:camera_demo>/Resources/models"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "$<TARGET_BUNDLE_CONTENT_DIR:camera_demo>/Frameworks"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${PADDLE_LIBRARY_DIR}/libpaddle_inference.dylib"
        "${PADDLE_LIBRARY_DIR}/libphi.dylib"
        "${PADDLE_LIBRARY_DIR}/libphi_core.dylib"
        "${PADDLE_LIBRARY_DIR}/libcommon.dylib"
        "$<TARGET_BUNDLE_CONTENT_DIR:camera_demo>/Frameworks"
    COMMENT "Copying Paddle models and runtime into the application bundle"
)
endif()

add_custom_target(embed_app_env ALL
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "$<TARGET_BUNDLE_CONTENT_DIR:camera_demo>/Resources"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${APP_ENV_FILE}"
        "$<TARGET_BUNDLE_CONTENT_DIR:camera_demo>/Resources/.env"
    DEPENDS camera_demo "${APP_ENV_FILE}"
    COMMENT "Embedding application service configuration into the bundle"
)

qt_finalize_executable(camera_demo)

if(BUILD_TESTING AND OCR_BACKEND STREQUAL "remote")
    add_executable(remote_ocr_provider_test
        tests/RemoteOcrProviderTest.cpp
        src/RemoteOcrProvider.cpp
    )
    target_include_directories(remote_ocr_provider_test PRIVATE src)
    target_link_libraries(remote_ocr_provider_test PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Network
    )
    add_test(NAME remote_ocr_provider_test COMMAND remote_ocr_provider_test)
endif()

if(BUILD_TESTING)
    add_executable(order_no_extractor_test
        tests/OrderNoExtractorTest.cpp
        src/OrderNoExtractor.cpp
        src/OrderNoExtractor.h
    )
    target_include_directories(order_no_extractor_test PRIVATE src)
    target_link_libraries(order_no_extractor_test PRIVATE Qt6::Core)
    add_test(NAME order_no_extractor_test COMMAND order_no_extractor_test)

    add_executable(wms_client_test
        tests/WmsClientTest.cpp
        src/WmsClient.cpp
        src/WmsClient.h
    )
    target_include_directories(wms_client_test PRIVATE src)
    target_link_libraries(wms_client_test PRIVATE
        Qt6::Core
        Qt6::Network
        wms_protocol
    )
    add_test(NAME wms_client_test COMMAND wms_client_test)
endif()
