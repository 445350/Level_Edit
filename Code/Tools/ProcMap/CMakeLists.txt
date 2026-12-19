cmake_minimum_required(VERSION 3.24)
project(ProcMapTestClient LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
	add_compile_options(/W4 /WX /permissive-)
endif()

add_library(procmap STATIC ProcMap.cpp ProcMap.h)
target_include_directories(procmap PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(procmap_test_client ProcMapClient.cpp)
target_link_libraries(procmap_test_client PRIVATE procmap)

include(CTest)
if(BUILD_TESTING)
	add_executable(procmap_layout_test "${CMAKE_CURRENT_SOURCE_DIR}/../../../tests/procmap_layout_test.cpp")
	target_link_libraries(procmap_layout_test PRIVATE procmap)
	add_test(NAME procmap_layout COMMAND procmap_layout_test
		"${CMAKE_CURRENT_SOURCE_DIR}/../../../tests/fixtures/procmap/modules-v1.ini")
endif()
