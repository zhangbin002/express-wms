cmake_minimum_required(VERSION 3.21)

project(smart_warehouse_camera_demo VERSION 0.1.0 LANGUAGES CXX)

include(FetchContent)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Concurrent
    Core
    Gui
    Widgets
    Multimedia
    MultimediaWidgets
)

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
        "Paddle Inference SDK was not found. Run scripts/setup_paddle_sdk.sh first."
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

qt_add_executable(camera_demo
    MANUAL_FINALIZATION
    MACOSX_BUNDLE
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
    src/OcrEngine.cpp
    src/OcrEngine.h
)

target_link_libraries(camera_demo PRIVATE
    Qt6::Core
    Qt6::Concurrent
    Qt6::Gui
    Qt6::Widgets
    Qt6::Multimedia
    Qt6::MultimediaWidgets
    paddleocr_ops
    "${PADDLE_INFERENCE_LIBRARY}"
)
target_include_directories(camera_demo SYSTEM PRIVATE "${PADDLE_INCLUDE_DIR}")
target_compile_options(camera_demo PRIVATE
    $<$<COMPILE_LANG_AND_ID:CXX,AppleClang>:-Wall;-Wextra;-Wpedantic>
)

set_target_properties(camera_demo PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "Camera Demo"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.smartwarehouse.camera-demo"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
    BUILD_RPATH "@executable_path/../Frameworks"
)

add_custom_command(TARGET camera_demo POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory
        "$<TARGET_BUNDLE_CONTENT_DIR:camera_demo>/Resources/models"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/models"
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

qt_finalize_executable(camera_demo)
