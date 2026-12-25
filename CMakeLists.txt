cmake_minimum_required(VERSION 3.16)
project(allocators C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_C_FLAGS_RELEASE "-O2")

add_library(alloc STATIC src/pow2.c src/buddy.c src/util.c)
target_compile_options(alloc PUBLIC -Wall -Wextra)

add_executable(demo src/demo.c)
add_executable(bench src/bench.c)
# имя цели test в CMake занято, поэтому run_test
add_executable(run_test src/test.c)
foreach(name demo bench run_test)
    target_link_libraries(${name} PRIVATE alloc)
endforeach()

enable_testing()
add_test(NAME correctness COMMAND run_test)
