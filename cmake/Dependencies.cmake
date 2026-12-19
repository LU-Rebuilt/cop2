include(FetchContent)
FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG 9cca280a4d0ccf0c08f47a99aa71d1b0e52f8d03
    SOURCE_SUBDIR cop2_headers_only)
FetchContent_Declare(tomlplusplus
    URL https://codeload.github.com/marzer/tomlplusplus/tar.gz/30172438cee64926dc41fdd9c11fb3ba5b2ba9de
    URL_HASH SHA256=291254ffe7f2433f90deef878d0d9335534a350a958ea23ecf511b7b2277bf7f
    SOURCE_SUBDIR cop2_headers_only)
FetchContent_MakeAvailable(json tomlplusplus)
add_library(cop2_headers INTERFACE)
target_include_directories(cop2_headers SYSTEM INTERFACE
    "${json_SOURCE_DIR}/single_include" "${tomlplusplus_SOURCE_DIR}")
install(FILES "${json_SOURCE_DIR}/LICENSE.MIT" DESTINATION share/cop2/json)
install(FILES "${tomlplusplus_SOURCE_DIR}/LICENSE" DESTINATION share/cop2/tomlplusplus)

option(COP2_TRACING "Enable CPU tracing" ON)
if(COP2_TRACING)
    FetchContent_Declare(meshoptimizer
        URL https://codeload.github.com/zeux/meshoptimizer/tar.gz/6daea4695c48338363b08022d2fb15deaef6ac09
        URL_HASH SHA256=2B82CD0A414CFE239CE59BFD1A5EC5769030AE736BE8098F3A58C2B5BA6644AD)
    FetchContent_MakeAvailable(meshoptimizer)
    set(EMBREE_STATIC_LIB ON CACHE BOOL "")
    set(EMBREE_TASKING_SYSTEM INTERNAL CACHE STRING "")
    set(EMBREE_MAX_ISA SSE2 CACHE STRING "")
    foreach(feature TUTORIALS ISPC_SUPPORT SYCL_SUPPORT GEOMETRY_QUAD GEOMETRY_CURVE
            GEOMETRY_SUBDIVISION GEOMETRY_USER GEOMETRY_INSTANCE_ARRAY GEOMETRY_GRID GEOMETRY_POINT)
        set(EMBREE_${feature} OFF CACHE BOOL "")
    endforeach()
    FetchContent_Declare(embree
        URL https://codeload.github.com/RenderKit/embree/tar.gz/f590db83ef6559387df7f6d8725c34fb7acf851d
        URL_HASH SHA256=7301c78b4fc6d3ea302601057d8dbe5b97ae30fd3fcc2c1be82d05555bf108e6
        SOURCE_SUBDIR cop2_embree)
    FetchContent_MakeAvailable(embree)
    block()
        set(BUILD_TESTING OFF)
        set(EMBREE_TESTING_INTENSITY 0 CACHE STRING "" FORCE)
        add_subdirectory("${embree_SOURCE_DIR}" "${embree_BINARY_DIR}" EXCLUDE_FROM_ALL)
    endblock()
endif()
