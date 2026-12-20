cmake_minimum_required(VERSION 3.15)
project(netick_example C)

set(netick_DIR "${CMAKE_CURRENT_LIST_DIR}/../../cmake")
find_package(netick CONFIG REQUIRED)

add_executable(netick_example basic_loopback.c)
target_link_libraries(netick_example PRIVATE netick::core)
if(WIN32)
    add_custom_command(TARGET netick_example POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${netick_LIBRARY}" "$<TARGET_FILE_DIR:netick_example>")
endif()
