add_library(wms_protocol STATIC
    src/codec.cpp
)
target_include_directories(wms_protocol PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_compile_features(wms_protocol PUBLIC cxx_std_11)
set_target_properties(wms_protocol PROPERTIES
    AUTOMOC OFF
    CXX_STANDARD 11
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)
