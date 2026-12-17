cmake_minimum_required(VERSION 3.16)
project(binary2text VERSION 1.0.0 LANGUAGES CXX)

add_executable(binary2text src/main.cpp)
target_compile_features(binary2text PRIVATE cxx_std_17)
target_compile_options(binary2text PRIVATE
    -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wformat=2
)

include(GNUInstallDirs)
install(TARGETS binary2text RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

include(CTest)
if(BUILD_TESTING)
    add_test(
        NAME binary2text_cli
        COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.sh"
                "$<TARGET_FILE:binary2text>"
    )
endif()
