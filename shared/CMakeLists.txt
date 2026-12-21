cmake_minimum_required(VERSION 3.25)
project(lu_brick LANGUAGES C CXX)
include(CTest)
include(FetchContent)

if(NOT TARGET ZLIB::ZLIB)
    find_package(ZLIB QUIET)
endif()
if(NOT TARGET ZLIB::ZLIB)
    set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "")
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
    FetchContent_Declare(zlib
        GIT_REPOSITORY https://github.com/madler/zlib.git
        GIT_TAG 51b7f2abdade71cd9bb0e7a373ef2610ec6f9daf)
    FetchContent_MakeAvailable(zlib)
    add_library(ZLIB::ZLIB ALIAS zlibstatic)
endif()

# When built inside lu-assets, use the existing target. Standalone builds
# need only its format readers and writer, without the database or USD stack.
if(NOT TARGET lu_assets)
    FetchContent_Declare(lu_assets
        GIT_REPOSITORY https://github.com/LU-Rebuilt/lu-assets.git
        GIT_TAG c293ef99b7ce9a40f586c893c09419a8eaa2430b
        GIT_SUBMODULES ""
        SOURCE_SUBDIR src/cop2_unused)
    FetchContent_MakeAvailable(lu_assets)
    set(formats "${lu_assets_SOURCE_DIR}/src")
    add_library(lu_assets STATIC
        ${formats}/common/xml/xml_doc.cpp
        ${formats}/lego/lxfml/lxfml_reader.cpp
        ${formats}/lego/brick_geometry/brick_geometry_reader.cpp
        ${formats}/gamebryo/nif/nif_object.cpp
        ${formats}/gamebryo/nif/nif_reader.cpp
        ${formats}/gamebryo/nif/nif_writer.cpp)
    target_include_directories(lu_assets PUBLIC "${formats}")
    target_compile_features(lu_assets PUBLIC cxx_std_20)

    target_sources(lu_assets PRIVATE
        ${formats}/lego/brick_assembly/brick_definition.cpp
        ${formats}/lego/brick_assembly/connectivity.cpp
        ${formats}/lego/lxfml/lxf_archive.cpp
        ${formats}/lego/ldraw/ldraw.cpp
        ${formats}/netdevil/modular/modular.cpp)
    target_link_libraries(lu_assets PUBLIC ZLIB::ZLIB)
endif()

add_library(lu_brick STATIC src/model.cpp src/source.cpp src/source_archive.cpp src/nif.cpp)
add_library(lu::brick ALIAS lu_brick)
target_compile_features(lu_brick PUBLIC cxx_std_20)
target_include_directories(lu_brick PUBLIC include)
target_link_libraries(lu_brick PUBLIC lu_assets ZLIB::ZLIB)
if(BUILD_TESTING)
    if(DEFINED lu_assets_SOURCE_DIR)
        add_executable(ldraw_test "${lu_assets_SOURCE_DIR}/tests/lego/test_ldraw.cpp")
        target_link_libraries(ldraw_test PRIVATE lu_assets)
        add_test(NAME ldraw COMMAND ldraw_test)
        add_executable(modular_test "${lu_assets_SOURCE_DIR}/tests/netdevil/test_modular.cpp")
        target_link_libraries(modular_test PRIVATE lu_assets)
        add_test(NAME modular COMMAND modular_test)
    endif()
    foreach(test IN ITEMS source_test nif_test cache_test)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${test}.cpp")
            add_executable(${test} tests/${test}.cpp)
            target_link_libraries(${test} PRIVATE lu::brick)
            add_test(NAME ${test} COMMAND ${test})
        endif()
    endforeach()
endif()
