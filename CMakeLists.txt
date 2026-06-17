cmake_minimum_required(VERSION 3.10)
project(LimbusDataMigrator)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(nana)

add_executable(LimbusWorker moveworker.cpp)
target_link_libraries(LimbusWorker PRIVATE Shell32 Shlwapi)

if(MINGW)
    set_target_properties(LimbusWorker PROPERTIES LINK_FLAGS "-municode")
endif()

add_executable(LimbusTool main.cpp app.rc)

target_link_libraries(LimbusTool PRIVATE nana shlwapi)

if(WIN32)
    set_target_properties(LimbusTool PROPERTIES WIN32_EXECUTABLE TRUE)
    if(MINGW)
        set_target_properties(LimbusTool PROPERTIES LINK_FLAGS "-mwindows")
        target_compile_options(LimbusTool PRIVATE -Os)
        target_link_options(LimbusTool PRIVATE -Wl,-s)
    endif()
endif()