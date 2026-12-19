cmake_minimum_required(VERSION 3.25)
project(cop2 VERSION 0.1.0 LANGUAGES CXX)
include(CTest)
include(FetchContent)

# Use only the upstream, dependency-free XML readers until the shared converter is available.
# FETCHCONTENT_SOURCE_DIR_LU_ASSETS selects a pre-provisioned source tree for offline builds.
FetchContent_Declare(lu_assets
    GIT_REPOSITORY https://github.com/LU-Rebuilt/lu-assets.git
    GIT_TAG d679049653cf2acceb232dc822f63aaf36fbbbb2
    GIT_SUBMODULES ""
    SOURCE_SUBDIR src/cop2_unused)
FetchContent_MakeAvailable(lu_assets)
add_library(cop2_reader STATIC
    "${lu_assets_SOURCE_DIR}/src/common/xml/xml_doc.cpp"
    "${lu_assets_SOURCE_DIR}/src/lego/lxfml/lxfml_reader.cpp")
target_include_directories(cop2_reader PUBLIC "${lu_assets_SOURCE_DIR}/src")
target_compile_features(cop2_reader PUBLIC cxx_std_20)
add_library(cop2_core STATIC src/inspect.cpp)
target_link_libraries(cop2_core PRIVATE cop2_reader)
target_include_directories(cop2_core PUBLIC include)
target_compile_features(cop2_core PUBLIC cxx_std_20)
add_executable(cop2 src/main.cpp)
target_link_libraries(cop2 PRIVATE cop2_core)
set_target_properties(cop2 cop2_reader cop2_core PROPERTIES CXX_EXTENSIONS OFF)
install(TARGETS cop2 RUNTIME DESTINATION bin)
install(FILES LICENSE DESTINATION share/cop2)
if(BUILD_TESTING)
    add_test(NAME inspect COMMAND cop2 inspect "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/paired.lxfml")
    set_tests_properties(inspect PROPERTIES PASS_REGULAR_EXPRESSION
        "versionMajor.:5,.bricks.:1,.parts.:2,.designs.:2,.multiBoneParts.:0,.decoratedParts.:1,.unmodeled.:0")
    foreach(case IN ITEMS empty malformed)
        add_test(NAME ${case} COMMAND cop2 inspect "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/${case}.lxfml")
        set_tests_properties(${case} PROPERTIES WILL_FAIL TRUE)
    endforeach()
    add_test(NAME missing COMMAND cop2 inspect "${CMAKE_CURRENT_BINARY_DIR}/missing.lxfml")
    set_tests_properties(missing PROPERTIES WILL_FAIL TRUE)
endif()
