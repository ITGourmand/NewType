cmake_minimum_required(VERSION 3.30)
project(newtype LANGUAGES CXX)

if("cxx_std_26" IN_LIST CMAKE_CXX_COMPILE_FEATURES)
    set(CMAKE_CXX_STANDARD 26)
else()
    set(CMAKE_CXX_STANDARD 23)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

find_package(Python 3.10 REQUIRED COMPONENTS Interpreter Development.Module ${SKBUILD_SABI_COMPONENT})
find_package(nanobind CONFIG REQUIRED)

# nanobind calls fprintf(stderr) without <cstdio>; Python.h omits it under the stable ABI, libc++ from C++23 on.
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    add_compile_options(/FIcstdio)
else()
    add_compile_options("SHELL:-include cstdio")
endif()

set(PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
file(GLOB_RECURSE LIBRARY_SOURCES CONFIGURE_DEPENDS "${PROJECT_ROOT}/include/NewType/*.cpp")
file(STRINGS "${PROJECT_ROOT}/VERSION" PROJECT_VERSION_TEXT LIMIT_COUNT 1)

nanobind_add_module(_newtype NB_STATIC STABLE_ABI FREE_THREADED Bindings.cpp ${LIBRARY_SOURCES})
target_include_directories(_newtype PRIVATE "${PROJECT_ROOT}/include")
target_compile_definitions(_newtype PRIVATE PROJECT_VERSION="${PROJECT_VERSION_TEXT}")

# clang-cl leaves the divisions of 128-bit integers and the question of the instructions of the processor to the library
# of Clang, which the linker of Visual Studio does not look for.
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang" AND CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    get_filename_component(CLANG_FOLDER "${CMAKE_CXX_COMPILER}" DIRECTORY)
    file(GLOB CLANG_BUILTINS "${CLANG_FOLDER}/../lib/clang/*/lib/windows/clang_rt.builtins-x86_64.lib")
    target_link_libraries(_newtype PRIVATE ${CLANG_BUILTINS})
endif()

if(WIN32)
    set(DEPENDENCY_SYSTEM windows)
elseif(APPLE)
    set(DEPENDENCY_SYSTEM macos)
else()
    set(DEPENDENCY_SYSTEM linux)
endif()
# An allocator that replaces malloc belongs to the programs, not to a module loaded by the interpreter.
set(PYTHON_EXCLUDED_DEPENDENCIES JEMALLOC MIMALLOC)
file(GLOB DEPENDENCY_ROOTS LIST_DIRECTORIES true "${PROJECT_ROOT}/include/*/${DEPENDENCY_SYSTEM}")
foreach(DEPENDENCY_ROOT IN LISTS DEPENDENCY_ROOTS)
    get_filename_component(DEPENDENCY_FOLDER "${DEPENDENCY_ROOT}" DIRECTORY)
    get_filename_component(DEPENDENCY_NAME "${DEPENDENCY_FOLDER}" NAME)
    if(DEPENDENCY_NAME IN_LIST PYTHON_EXCLUDED_DEPENDENCIES)
        continue()
    endif()
    if(IS_DIRECTORY "${DEPENDENCY_ROOT}/include")
        target_include_directories(_newtype SYSTEM PRIVATE "${DEPENDENCY_ROOT}/include")
    endif()
    file(GLOB DEPENDENCY_LIBRARIES "${DEPENDENCY_ROOT}/lib/*.a" "${DEPENDENCY_ROOT}/lib/*.lib")
    target_link_libraries(_newtype PRIVATE ${DEPENDENCY_LIBRARIES})
endforeach()

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND NOT APPLE)
    include(CheckLinkerFlag)
    check_linker_flag(CXX "-static-libstdc++" CAN_LINK_LIBSTDCXX_STATICALLY)
    if(CAN_LINK_LIBSTDCXX_STATICALLY)
        target_link_options(_newtype PRIVATE -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL)
    endif()
endif()

install(TARGETS _newtype LIBRARY DESTINATION newtype)
install(DIRECTORY newtype/ DESTINATION newtype PATTERN "__pycache__" EXCLUDE)
nanobind_add_stub(_newtype_stub INSTALL_TIME MODULE newtype._newtype OUTPUT newtype/_newtype.pyi
    PYTHON_PATH "." MARKER_FILE newtype/py.typed)
