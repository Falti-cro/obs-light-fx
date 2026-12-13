cmake_minimum_required(VERSION 3.20)
project(obs-light-fx LANGUAGES CXX)
set(PLUGIN_BUILD_VERSION "0.3.1" CACHE STRING "Unique plugin build version")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT DEFINED OBS_SDK_ROOT OR NOT DEFINED ONNXRUNTIME_ROOT OR NOT DEFINED MIDAS_MODEL_PATH)
  message(FATAL_ERROR "OBS_SDK_ROOT, ONNXRUNTIME_ROOT and MIDAS_MODEL_PATH are required.")
endif()
if(NOT EXISTS "${OBS_SDK_ROOT}/libobs/obs-module.h")
  message(FATAL_ERROR "OBS headers not found at ${OBS_SDK_ROOT}/libobs")
endif()
if(NOT EXISTS "${OBS_SDK_ROOT}/build64/config/obsconfig.h")
  message(FATAL_ERROR "Generated OBS headers not found.")
endif()
if(NOT EXISTS "${ONNXRUNTIME_ROOT}/include/onnxruntime_cxx_api.h")
  message(FATAL_ERROR "ONNX Runtime headers not found.")
endif()
if(NOT EXISTS "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
  message(FATAL_ERROR "ONNX Runtime import library not found.")
endif()
if(NOT EXISTS "${MIDAS_MODEL_PATH}")
  message(FATAL_ERROR "MiDaS Small ONNX model not found.")
endif()

find_library(OBS_LIBOBS_LIBRARY NAMES obs libobs
  HINTS "${OBS_SDK_ROOT}/build64/install/bin/64bit"
        "${OBS_SDK_ROOT}/build64/libobs/Release")
if(NOT OBS_LIBOBS_LIBRARY)
  message(FATAL_ERROR "Could not locate OBS 28 libobs.")
endif()

add_library(obs-light-fx MODULE src/plugin-main.cpp src/light-fx-filter.cpp)
target_include_directories(obs-light-fx PRIVATE
  "${OBS_SDK_ROOT}/libobs" "${OBS_SDK_ROOT}/build64/config"
  "${CMAKE_CURRENT_SOURCE_DIR}/src" "${ONNXRUNTIME_ROOT}/include")
target_link_libraries(obs-light-fx PRIVATE
  "${OBS_LIBOBS_LIBRARY}" "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
target_compile_definitions(obs-light-fx PRIVATE
  WIN32_LEAN_AND_MEAN NOMINMAX PLUGIN_BUILD_VERSION="${PLUGIN_BUILD_VERSION}")
set_target_properties(obs-light-fx PROPERTIES PREFIX "" OUTPUT_NAME "obs-light-fx" SUFFIX ".dll")

install(TARGETS obs-light-fx RUNTIME DESTINATION "obs-plugins/64bit" LIBRARY DESTINATION "obs-plugins/64bit")
install(DIRECTORY data/ DESTINATION "data/obs-plugins/obs-light-fx")
install(FILES "${MIDAS_MODEL_PATH}" DESTINATION "data/obs-plugins/obs-light-fx/models" RENAME "model-small.onnx")
install(DIRECTORY "${ONNXRUNTIME_ROOT}/bin/" DESTINATION "obs-plugins/64bit" FILES_MATCHING PATTERN "*.dll")
