option(COP2_GPU "Compile the optional headless Vulkan ray-query backend" OFF)
if(NOT COP2_GPU)
    return()
endif()

find_package(Vulkan 1.2 REQUIRED COMPONENTS glslangValidator)
set(gpu_dir "${CMAKE_CURRENT_LIST_DIR}/../src/gpu")
foreach(pass IN ITEMS hsr lighting)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/gpu/${pass}.inc")
    add_custom_command(OUTPUT "${out}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/gpu"
        COMMAND Vulkan::glslangValidator --target-env vulkan1.2 --vn "${pass}_code"
            "${gpu_dir}/${pass}.comp" -o "${out}"
        DEPENDS "${gpu_dir}/${pass}.comp" "${gpu_dir}/common.glsl"
        VERBATIM)
    target_sources(cop2_core PRIVATE "${out}")
endforeach()
target_sources(cop2_core PRIVATE "${gpu_dir}/backend.cpp" "${gpu_dir}/device.cpp")
target_include_directories(cop2_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gpu")
target_link_libraries(cop2_core PRIVATE Vulkan::Headers ${CMAKE_DL_LIBS})
target_compile_definitions(cop2_core PUBLIC COP2_GPU)

if(BUILD_TESTING)
    add_executable(gpu_test "${gpu_dir}/test.cpp")
    target_link_libraries(gpu_test PRIVATE cop2_core Vulkan::Headers)
    add_test(NAME gpu COMMAND gpu_test)
    set_tests_properties(gpu PROPERTIES SKIP_RETURN_CODE 77)
endif()
