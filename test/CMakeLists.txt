cmake_minimum_required(VERSION 3.17)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

set(GTest_DIR "/usr/lib/x86_64-linux-gnu/cmake/GTest")

enable_testing()
find_package(GTest REQUIRED)
include_directories(${GTEST_INCLUDE_DIR})

find_package(Trantor REQUIRED PATHS ${THIRD_PARTY_PATH}/drogon/lib/cmake/)
find_package(Drogon REQUIRED PATHS ${THIRD_PARTY_PATH}/drogon/lib/cmake/)
find_package(yutovo-logger REQUIRED PATHS ${INSTALL_PATH}/lib/cmake/)

add_executable(${PROJECT_NAME}_tests
	main.cpp
    mock.cpp
    auth_test.cpp
    session_test.cpp
    service_test.cpp
    utils_test.cpp
    ssr_test.cpp
    logger_test.cpp
    $<TARGET_OBJECTS:${PROJECT_NAME}_lib>
)

target_link_libraries(${PROJECT_NAME}_tests PUBLIC
	stdc++
    stdc++fs
    pthread
    crypto
    ssl
	gtest
	gtest_main
	gmock
	gmock_main
	m
	dl
    yutovo-logger
    Drogon::Drogon
    X11
    jpeg
    curl
    boost_iostreams
)

if (CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
	add_compile_options(-Og -g -fsanitize=undefined -fsanitize=address -fno-omit-frame-pointer)
    add_definitions(-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE)
    add_definitions(-D_LIBCPP_ENABLE_ASSERTIONS)
	target_link_options(${PROJECT_NAME} PRIVATE -fsanitize=undefined -fsanitize=address)
endif()

target_include_directories(${PROJECT_NAME}_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../src
    ${INSTALL_PATH}/include
    ${THIRD_PARTY_PATH}
    ${THIRD_PARTY_PATH}/drogon/include
    ${THIRD_PARTY_PATH}/jwt-cpp/lib/include/
    /usr/include/jsoncpp
)

install(
    TARGETS ${PROJECT_NAME}_tests
    EXPORT ${PROJECT_NAME}
    DESTINATION ${INSTALL_PATH}/bin
    COMPONENT ${PROJECT_NAME}
)

add_custom_command(TARGET ${PROJECT_NAME}_tests PRE_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/../config.json ${CMAKE_CURRENT_BINARY_DIR}/../
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/../config.json ${CMAKE_CURRENT_BINARY_DIR}/../test/
)

add_definitions(-DDB_HOST="127.0.0.1")
add_definitions(-DDB_PORT=5432)
add_definitions(-DDB_TIMEOUT=10.0)
