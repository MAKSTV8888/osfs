cmake_minimum_required(VERSION 3.20)
project(osfs_compiler LANGUAGES CXX)

# This target builds the compiler without a VM. The production Visual Studio
# solution and its MASM runtime are unchanged; VM tests need a reference backend.
file(GLOB_RECURSE OSCC_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/tools/oscc/src/*.cpp")
list(FILTER OSCC_SOURCES EXCLUDE REGEX "/tests/")
add_executable(oscc ${OSCC_SOURCES})
target_compile_features(oscc PRIVATE cxx_std_20)
target_compile_definitions(oscc PRIVATE OSCC_NO_VM_TESTS)
target_include_directories(oscc PRIVATE
    src/tools/oscc/include
    src/runtime/include
    src/shared/include)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME compiler_frontend_regressions
        COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/compiler_frontend.py"
            "$<TARGET_FILE:oscc>"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/sysroot")
    set_tests_properties(compiler_frontend_regressions PROPERTIES TIMEOUT 30)

    add_executable(preprocessor_contract_tests
        tests/preprocessor_contract.cpp
        src/tools/oscc/src/frontend/lexer.cpp
        src/tools/oscc/src/frontend/preprocessor.cpp)
    target_compile_features(preprocessor_contract_tests PRIVATE cxx_std_20)
    target_include_directories(preprocessor_contract_tests PRIVATE src/tools/oscc/include)
    add_test(NAME preprocessor_contract
        COMMAND preprocessor_contract_tests "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(preprocessor_contract PROPERTIES TIMEOUT 10)
endif()
