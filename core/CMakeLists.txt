cmake_minimum_required(VERSION 3.22)
project(ps4ts LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB PKG_SRC CONFIGURE_DEPENDS pkg_engine/*.cpp)
add_library(ps4ts STATIC
  ${PKG_SRC}
  at9/at9_encoder.cpp at9/at9_snd0.cpp at9/at9_tables.cpp
  kvag/kvag_decoder.cpp
  import/pkg_import.cpp
  vag/kvag_encoder.cpp vag/vagp_encoder.cpp
  capi/ps4ts_pkg_capi.cpp capi/ps4ts_at9_capi.cpp capi/ps4ts_vag_capi.cpp capi/ps4ts_import_capi.cpp)
target_include_directories(ps4ts PUBLIC capi PRIVATE pkg_engine at9 kvag vag import)
target_compile_options(ps4ts PRIVATE -O2 -fexceptions -frtti)
