cmake_minimum_required(VERSION 3.16)
project(qnp_pack LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(NAMES time case lines json base64 escape regex stats todo table mdpreview math)
foreach(n ${NAMES})
  add_library(qnp_${n} SHARED qnp_${n}.cpp)
  set_target_properties(qnp_${n} PROPERTIES OUTPUT_NAME "qnp_${n}" PREFIX "" SUFFIX ".dll"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/out")
  target_compile_options(qnp_${n} PRIVATE /W4 /WX /utf-8 /permissive-)
  target_compile_definitions(qnp_${n} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN)
endforeach()
