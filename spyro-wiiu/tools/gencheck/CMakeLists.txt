# Link check: compiles everything cafe-recomp generated and links it against
# placeholder runtime hooks. Proves the output builds; it does not run the game.
cmake_minimum_required(VERSION 3.25)
project(gencheck LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(GEN_DIR "" CACHE PATH "cafe-recomp output directory")
include(${GEN_DIR}/sources.cmake)

add_executable(gencheck stubs.cpp ${CAFE_GENERATED_SOURCES})
target_include_directories(gencheck PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../recomp/include)
