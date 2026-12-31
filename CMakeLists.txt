# Copyright (c) 2026 QuanuX
# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.31)
project(HiveDBParquet VERSION 0.2.0 LANGUAGES C CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
if(MSVC)
    set(CMAKE_CXX_STANDARD 20)
else()
    set(CMAKE_CXX_STANDARD 26)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED YES)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(HiveDBArrow 0.2.0 EXACT CONFIG REQUIRED)

get_target_property(defs HiveDB::hivedb INTERFACE_COMPILE_DEFINITIONS)
set(reader_only OFF)
if("HIVEDB_READER_ONLY=1" IN_LIST defs)
    set(reader_only ON)
endif()
if(DEFINED HIVEDB_READER_ONLY AND ((HIVEDB_READER_ONLY AND NOT reader_only)
                                  OR (reader_only AND NOT HIVEDB_READER_ONLY)))
    message(FATAL_ERROR "Selected HiveDB core mode conflicts with HIVEDB_READER_ONLY")
endif()

# Copyright (c) 2026 QuanuX
# SPDX-License-Identifier: AGPL-3.0-only
find_package(Parquet CONFIG REQUIRED)
if(TARGET Parquet::parquet_shared)
    set(hivedb_parquet_lib Parquet::parquet_shared)
elseif(TARGET Parquet::parquet_static)
    set(hivedb_parquet_lib Parquet::parquet_static)
else()
    message(FATAL_ERROR "Expected an Apache Parquet C++ shared or static target")
endif()

add_library(hivedb_parquet STATIC src/columnar/parquet.cpp)
add_library(HiveDB::parquet ALIAS hivedb_parquet)
set_target_properties(hivedb_parquet PROPERTIES EXPORT_NAME parquet POSITION_INDEPENDENT_CODE ON)
target_link_libraries(hivedb_parquet PUBLIC HiveDB::arrow PRIVATE ${hivedb_parquet_lib})
add_executable(hive-parquet tools/parquet.cpp)
target_link_libraries(hive-parquet PRIVATE HiveDB::parquet)
# Conda and other external prefixes may use @rpath install names on macOS.
# Only the offline converter needs the Arrow and Parquet library directories.
set_target_properties(hive-parquet PROPERTIES INSTALL_RPATH_USE_LINK_PATH TRUE)
if(APPLE)
    set_property(TARGET hive-parquet APPEND PROPERTY INSTALL_RPATH "@loader_path/../${CMAKE_INSTALL_LIBDIR}")
endif()

install(TARGETS hivedb_parquet EXPORT HiveDBParquetTargets ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(TARGETS hive-parquet RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES plugins/include/hivedb/parquet.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/hivedb")
target_include_directories(hivedb_parquet PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/plugins/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")

set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}")
install(EXPORT ${PROJECT_NAME}Targets NAMESPACE HiveDB:: DESTINATION "${package_dir}")
configure_package_config_file(Config.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake" INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake"
    COMPATIBILITY ExactVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}Config.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}ConfigVersion.cmake" DESTINATION "${package_dir}")
install(FILES LICENSE NOTICE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/blake3/LICENSE_A2")
    install(DIRECTORY third_party/blake3 DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}"
        FILES_MATCHING PATTERN "LICENSE*")
endif()
