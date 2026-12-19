# The upstream monolithic lu_assets target already includes Havok and its
# XML dependency. Only the standalone subset needs these extra sources.
if(DEFINED formats)
    if(NOT TARGET pugixml::pugixml)
        FetchContent_Declare(pugixml
            GIT_REPOSITORY https://github.com/zeux/pugixml.git
            GIT_TAG db78afc2b7d8f043b4bc6b185635d949ea2ed2a8)
        FetchContent_MakeAvailable(pugixml)
    endif()
    target_link_libraries(lu_assets PRIVATE pugixml::pugixml ZLIB::ZLIB)
    foreach(component IN ITEMS classes reader writer)
        add_subdirectory("${formats}/havok/${component}" "havok/${component}")
    endforeach()
endif()
target_sources(lu_brick PRIVATE src/collision.cpp)
if(BUILD_TESTING)
    add_executable(collision_test tests/collision_test.cpp)
    target_link_libraries(collision_test PRIVATE lu::brick)
    add_test(NAME collision_test COMMAND collision_test)
endif()
