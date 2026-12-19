string(RANDOM LENGTH 12 suffix)
set(root "${CMAKE_CURRENT_BINARY_DIR}/parity-${suffix}")
execute_process(COMMAND "${API}" "${root}" COMMAND_ERROR_IS_FATAL ANY)
file(WRITE "${root}/settings.toml" "threads=1\nground=\"auto\"\n")
execute_process(COMMAND "${CLI}" build fixture.lxf --client . --config settings.toml
    --optimize --icon cli.png --output cli.nif WORKING_DIRECTORY "${root}"
    OUTPUT_VARIABLE report COMMAND_ERROR_IS_FATAL ANY)
foreach(ext nif png)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files api.${ext} cli.${ext}
        WORKING_DIRECTORY "${root}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()
string(JSON ground GET "${report}" groundHeight)
if(NOT ground EQUAL -4)
    message(FATAL_ERROR "Incorrect ground")
endif()
file(REMOVE_RECURSE "${root}")
