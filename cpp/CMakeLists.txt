cmake_minimum_required(VERSION 3.24)
project(mclang_native VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Python3 3.13 REQUIRED COMPONENTS Interpreter Development)

execute_process(
    COMMAND "${Python3_EXECUTABLE}" -m cython --version
    RESULT_VARIABLE CYTHON_RESULT
    OUTPUT_QUIET
    ERROR_QUIET
)
if(NOT CYTHON_RESULT EQUAL 0)
    message(FATAL_ERROR "Cython is required. Install it with: py -m pip install cython")
endif()

set(SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../src")
set(GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(NATIVE_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/bin")
get_filename_component(PYTHON_HOME "${Python3_EXECUTABLE}" DIRECTORY)
set(PYTHON_RUNTIME_DLL "${PYTHON_HOME}/python${Python3_VERSION_MAJOR}${Python3_VERSION_MINOR}.dll")
if(WIN32 AND NOT EXISTS "${PYTHON_RUNTIME_DLL}")
    message(FATAL_ERROR "Python runtime DLL was not found: ${PYTHON_RUNTIME_DLL}")
endif()
file(MAKE_DIRECTORY "${GENERATED_DIR}")

foreach(CONFIG DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${CONFIG} "${NATIVE_OUTPUT_DIR}")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${CONFIG} "${NATIVE_OUTPUT_DIR}")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${CONFIG} "${CMAKE_CURRENT_BINARY_DIR}/lib")
endforeach()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${NATIVE_OUTPUT_DIR}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${NATIVE_OUTPUT_DIR}")

function(cython_source OUTPUT_NAME PYTHON_SOURCE EMBED)
    set(OUTPUT_FILE "${GENERATED_DIR}/${OUTPUT_NAME}.cpp")
    set(CYTHON_ARGS --cplus -3)
    if(EMBED)
        list(APPEND CYTHON_ARGS --embed)
    endif()
    add_custom_command(
        OUTPUT "${OUTPUT_FILE}"
        COMMAND "${Python3_EXECUTABLE}" -m cython ${CYTHON_ARGS}
                -o "${OUTPUT_FILE}" "${PYTHON_SOURCE}"
        DEPENDS "${PYTHON_SOURCE}"
        COMMENT "Cython C++: ${PYTHON_SOURCE}"
        VERBATIM
    )
    set(${OUTPUT_NAME}_SOURCE "${OUTPUT_FILE}" PARENT_SCOPE)
endfunction()

cython_source(lang_module "${SRC_DIR}/lang.py" FALSE)
cython_source(compiler_module "${SRC_DIR}/compiler.py" FALSE)
cython_source(langcl_entry "${SRC_DIR}/compiler.py" TRUE)
cython_source(lang_entry "${SRC_DIR}/runner.py" TRUE)
cython_source(langc_entry "${SRC_DIR}/mclang.py" TRUE)

function(configure_python_module TARGET_NAME OUTPUT_NAME SOURCE_FILE)
    add_library(${TARGET_NAME} MODULE "${SOURCE_FILE}")
    target_link_libraries(${TARGET_NAME} PRIVATE Python3::Python)
    set_target_properties(${TARGET_NAME} PROPERTIES
        PREFIX ""
        OUTPUT_NAME "${OUTPUT_NAME}"
        SUFFIX ".pyd"
    )
endfunction()

configure_python_module(lang_native lang "${lang_module_SOURCE}")
configure_python_module(compiler_native compiler "${compiler_module_SOURCE}")

function(configure_native_executable TARGET_NAME OUTPUT_NAME SOURCE_FILE)
    add_executable(${TARGET_NAME} "${SOURCE_FILE}")
    target_link_libraries(${TARGET_NAME} PRIVATE Python3::Python)
    set_target_properties(${TARGET_NAME} PROPERTIES OUTPUT_NAME "${OUTPUT_NAME}")
    add_dependencies(${TARGET_NAME} lang_native)
endfunction()

configure_native_executable(langcl_native langcl "${langcl_entry_SOURCE}")
configure_native_executable(lang_native_runner lang "${lang_entry_SOURCE}")
configure_native_executable(langc_native langc "${langc_entry_SOURCE}")
add_dependencies(langc_native compiler_native)

add_custom_target(copy_runtime_files ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/../exe/cpplang/header.zip"
            "${NATIVE_OUTPUT_DIR}/header.zip"
    DEPENDS langcl_native lang_native_runner langc_native
    COMMENT "Copying native runtime files"
)
if(WIN32)
    add_custom_command(TARGET copy_runtime_files POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "${PYTHON_RUNTIME_DLL}" "${NATIVE_OUTPUT_DIR}"
        COMMENT "Copying Python runtime DLL"
    )
endif()

install(TARGETS langcl_native lang_native_runner langc_native lang_native compiler_native
        RUNTIME DESTINATION . LIBRARY DESTINATION .)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../exe/cpplang/header.zip" DESTINATION .)
