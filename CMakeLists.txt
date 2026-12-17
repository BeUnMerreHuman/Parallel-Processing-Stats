cmake_minimum_required(VERSION 3.16)
project(ParallelStatisticsLab LANGUAGES C CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(MPI REQUIRED COMPONENTS C)
find_package(Threads REQUIRED)

add_executable(mpi_stats src/mpi_stats.cpp)
target_compile_definitions(mpi_stats PRIVATE OMPI_SKIP_MPICXX)
target_link_libraries(mpi_stats PRIVATE MPI::MPI_C)
target_compile_options(mpi_stats PRIVATE -Wall -Wextra)

add_executable(dashboard_server src/server.cpp)
target_include_directories(dashboard_server SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
target_link_libraries(dashboard_server PRIVATE Threads::Threads)
target_compile_options(dashboard_server PRIVATE -Wall -Wextra)