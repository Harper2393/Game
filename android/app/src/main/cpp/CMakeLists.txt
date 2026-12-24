cmake_minimum_required(VERSION 3.22.1)
project(MakoRealmAndroid LANGUAGES CXX)

# Locate vendored SDL2 if placed in third_party/SDL2 (see README.md)
set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../..")
if(EXISTS "${REPO_ROOT}/third_party/SDL2/CMakeLists.txt")
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    add_subdirectory("${REPO_ROOT}/third_party/SDL2" "${CMAKE_BINARY_DIR}/SDL2")
endif()

# Include the shared C++17 Mako Realm engine core
add_subdirectory("${REPO_ROOT}" "${CMAKE_BINARY_DIR}/makorealm_engine")
