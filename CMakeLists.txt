cmake_minimum_required(VERSION 3.20)
project(osfs_compiler LANGUAGES CXX)

# Portable reference interpreter for the current bytecode, used for migration
# tests only. The Windows production solution retains the MASM backend.
file(GLOB_RECURSE OSCC_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/tools/oscc/src/*.cpp")
add_executable(oscc ${OSCC_SOURCES})
target_compile_features(oscc PRIVATE cxx_std_20)
# MSVC defaults to a 1 MiB stack, which is too small for nested declarators
# and initializer/expression analysis in unoptimized builds.
if(MSVC)
    target_link_options(oscc PRIVATE /STACK:8388608)
endif()
add_library(runtime_reference STATIC src/runtime/src/vm.cpp src/runtime/src/execute_reference.cpp src/runtime/src/vm64_api.cpp src/runtime/src/vm64_masm_api.cpp)
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    enable_language(ASM_MASM)
    target_sources(runtime_reference PRIVATE src/runtime/src/vm64_masm.asm)
    target_compile_definitions(runtime_reference PRIVATE OSFS_VM64_MASM)
endif()
target_compile_features(runtime_reference PRIVATE cxx_std_20)
target_compile_definitions(runtime_reference PUBLIC RUNTIME_STATIC)
target_include_directories(runtime_reference PUBLIC src/runtime/include src/shared/include)
target_link_libraries(oscc PRIVATE runtime_reference)
target_include_directories(oscc PRIVATE
    src/tools/oscc/include
    src/runtime/include
    src/shared/include)

# Experimental target VM; no production compiler or full MASM integration yet.
add_library(runtime64_reference STATIC src/runtime/src/vm64.cpp src/runtime/src/vm64_image.cpp)
target_compile_features(runtime64_reference PRIVATE cxx_std_20)
target_include_directories(runtime64_reference PUBLIC src/runtime/include)
target_link_libraries(runtime_reference PUBLIC runtime64_reference)
target_sources(oscc PRIVATE experiments/vm64/lower.cpp experiments/llp64/aggregate_resolver.cpp)
target_include_directories(oscc PRIVATE experiments/vm64 experiments/llp64)
target_link_libraries(oscc PRIVATE runtime64_reference)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME compiler_frontend_regressions
        COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/compiler_frontend.py"
            "$<TARGET_FILE:oscc>"
            "${CMAKE_CURRENT_SOURCE_DIR}/src/sysroot")
    set_tests_properties(compiler_frontend_regressions PROPERTIES TIMEOUT 30)
    add_test(NAME vm64_cli_regressions
        COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/vm64_cli.py"
            "$<TARGET_FILE:oscc>")
    set_tests_properties(vm64_cli_regressions PROPERTIES TIMEOUT 60)
    add_test(NAME compiler_vm_suite COMMAND oscc --test --no-bench)
    set_tests_properties(compiler_vm_suite PROPERTIES TIMEOUT 120
        ENVIRONMENT "OSCC_TEST_SYSROOT=${CMAKE_CURRENT_SOURCE_DIR}/src/sysroot")
    add_test(NAME harness_fixture_contract
        COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/harness_contract.py"
            "$<TARGET_FILE:oscc>")
    set_tests_properties(harness_fixture_contract PROPERTIES TIMEOUT 120)

    add_executable(target_64_tests tests/target_64.cpp)
    target_compile_features(target_64_tests PRIVATE cxx_std_20)
    target_include_directories(target_64_tests PRIVATE src/tools/oscc/include src/runtime/include)
    add_test(NAME target_64_foundation COMMAND target_64_tests)
    set_tests_properties(target_64_foundation PROPERTIES TIMEOUT 10)

    add_executable(vm64_tests tests/vm64.cpp)
    target_compile_features(vm64_tests PRIVATE cxx_std_20)
    target_link_libraries(vm64_tests PRIVATE runtime64_reference)
    add_test(NAME vm64_core COMMAND vm64_tests)
    set_tests_properties(vm64_core PROPERTIES TIMEOUT 30)

    add_executable(vm64_image_tests tests/vm64_image.cpp)
    target_compile_features(vm64_image_tests PRIVATE cxx_std_20)
    target_link_libraries(vm64_image_tests PRIVATE runtime64_reference)
    add_test(NAME vm64_test_image COMMAND vm64_image_tests)
    set_tests_properties(vm64_test_image PROPERTIES TIMEOUT 30)

    # Restricted compiler-to-VM64 experiment; also exposed by an opt-in CLI.
    file(GLOB OSCC_SEMANTIC_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/tools/oscc/src/semantic/*.cpp")
    add_executable(vm64_compiler_tests
        tests/vm64_compiler.cpp
        experiments/vm64/lower.cpp
        experiments/llp64/aggregate_resolver.cpp
        src/tools/oscc/src/frontend/lexer.cpp
        src/tools/oscc/src/frontend/preprocessor.cpp
        src/tools/oscc/src/frontend/parser.cpp
        src/tools/oscc/src/frontend/parser_declaration.cpp
        src/tools/oscc/src/frontend/parser_expression.cpp
        src/tools/oscc/src/frontend/parser_statement.cpp
        src/tools/oscc/src/codegen/bytecode_generator.cpp
        src/tools/oscc/src/codegen/codegen_expressions.cpp
        src/tools/oscc/src/codegen/codegen_helpers.cpp
        src/tools/oscc/src/codegen/codegen_statements.cpp
        src/tools/oscc/src/codegen/codegen_symbols.cpp
        src/tools/oscc/src/codegen/writers/image_writer.cpp
        src/tools/oscc/src/vm/bytecode_module.cpp
        src/tools/oscc/src/vm/instruction.cpp
        ${OSCC_SEMANTIC_SOURCES})
    target_compile_features(vm64_compiler_tests PRIVATE cxx_std_20)
    if(MSVC)
        target_link_options(vm64_compiler_tests PRIVATE /STACK:8388608)
    endif()
    target_include_directories(vm64_compiler_tests PRIVATE experiments/vm64 experiments/llp64 src/tools/oscc/include)
    target_link_libraries(vm64_compiler_tests PRIVATE runtime64_reference runtime_reference)
    add_test(NAME vm64_compiler_subset COMMAND vm64_compiler_tests)
    set_tests_properties(vm64_compiler_subset PROPERTIES TIMEOUT 30)

    add_executable(reference_vm_tests tests/reference_vm.cpp)
    target_compile_features(reference_vm_tests PRIVATE cxx_std_20)
    target_link_libraries(reference_vm_tests PRIVATE runtime_reference)
    add_test(NAME reference_vm COMMAND reference_vm_tests)
    set_tests_properties(reference_vm PROPERTIES TIMEOUT 10)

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
