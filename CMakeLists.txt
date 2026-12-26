cmake_minimum_required(VERSION 3.16)
project(ZLib CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ZLIB REQUIRED)
find_package(LibArchive REQUIRED)

add_executable(zlib-archiver
    main.cpp
    archive_manager.cpp
)

target_include_directories(zlib-archiver PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zlib-archiver PRIVATE ZLIB::ZLIB LibArchive::LibArchive)

if(MSVC)
    target_compile_options(zlib-archiver PRIVATE /utf-8)
endif()
