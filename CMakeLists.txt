cmake_minimum_required(VERSION 3.21)

# Must precede project(): a standalone build links the same static runtime as the x64-windows-static triplet.
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "")
endif ()

project(protospid VERSION 0.1.0 LANGUAGES CXX)

file(GLOB_RECURSE PROTOSPID_SOURCES CONFIGURE_DEPENDS
	${CMAKE_CURRENT_SOURCE_DIR}/include/*.h
	${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/src/*.h
)

add_library(protospid STATIC ${PROTOSPID_SOURCES})
add_library(protospid::protospid ALIAS protospid)

target_include_directories(protospid PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_features(protospid PUBLIC cxx_std_23)
target_link_libraries(protospid PRIVATE shell32 ole32 uuid)
target_precompile_headers(protospid PRIVATE src/protospid/pch.h)

if (MSVC)
	target_compile_options(protospid PRIVATE /EHsc /utf-8 /permissive- /Zc:preprocessor)
endif ()

# Adds the library's tests to a host's test executable, which has to link protospid::protospid and skse-testing.
function(protospid_add_tests target)
	file(GLOB tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tests/*.cpp")
	target_sources(${target} PRIVATE ${tests})
	target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/tests")
endfunction()

# ---- Standalone tests ----

if (PROJECT_IS_TOP_LEVEL)
	option(PROTOSPID_BUILD_TESTS "Build the tests." ON)

	if (PROTOSPID_BUILD_TESTS)
		enable_testing()

		if (NOT TARGET testing::core)
			include(FetchContent)
			FetchContent_Declare(skse-testing
				GIT_REPOSITORY https://github.com/adya/skse-testing.git
				GIT_TAG main
			)
			FetchContent_MakeAvailable(skse-testing)
		endif ()

		testing_add_headless(protospid_tests DIR tests)
		target_link_libraries(protospid_tests PRIVATE protospid::protospid)
		target_precompile_headers(protospid_tests PRIVATE src/protospid/pch.h)

		if (MSVC)
			target_compile_options(protospid_tests PRIVATE /EHsc /utf-8 /permissive- /Zc:preprocessor)
		endif ()
	endif ()
endif ()
