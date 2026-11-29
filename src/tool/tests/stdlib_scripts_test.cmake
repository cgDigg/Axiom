cmake_minimum_required(VERSION 3.22.1)
set(work "${BUILD_DIR}/stdlib-script-test")
set(output "${work}/output with spaces")
set(engine "${ROOT}/tools/compile-stdlib.cmake")
execute_process(COMMAND "${CMAKE_COMMAND}" "-DCOMPILER=${COMPILER}"
    "-DSOURCE_DIRECTORY=${ROOT}/src/std" "-DLIBRARY_DIRECTORY=${LIBRARY_DIRECTORY}"
    "-DOUTPUT_DIRECTORY=${output}" -P "${engine}" RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Standalone compilation failed")
endif()
foreach(module pathlib text numbers encoding hash)
    foreach(suffix axbin symbol)
        if(NOT EXISTS "${output}/${module}.${suffix}")
            message(FATAL_ERROR "Missing ${module}.${suffix}")
        endif()
    endforeach()
endforeach()
file(SHA256 "${output}/pathlib.axbin" original)
foreach(manifest "pathlib\npathlib" "../pathlib" "missing_module" "# empty")
    file(WRITE "${work}/invalid.txt" "${manifest}\n")
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DCOMPILER=${COMPILER}"
        "-DSOURCE_DIRECTORY=${ROOT}/src/std" "-DLIBRARY_DIRECTORY=${LIBRARY_DIRECTORY}"
        "-DOUTPUT_DIRECTORY=${output}" "-DMANIFEST=${work}/invalid.txt"
        -P "${engine}" RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    if(result STREQUAL "0")
        message(FATAL_ERROR "Invalid manifest accepted")
    endif()
endforeach()
file(MAKE_DIRECTORY "${work}/broken")
file(WRITE "${work}/broken/pathlib.ax" "export; invalid source;")
file(WRITE "${work}/invalid.txt" "pathlib\n")
execute_process(COMMAND "${CMAKE_COMMAND}" "-DCOMPILER=${COMPILER}"
    "-DSOURCE_DIRECTORY=${work}/broken" "-DLIBRARY_DIRECTORY=${LIBRARY_DIRECTORY}"
    "-DOUTPUT_DIRECTORY=${output}" "-DMANIFEST=${work}/invalid.txt"
    -P "${engine}" RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
file(SHA256 "${output}/pathlib.axbin" preserved)
if(result STREQUAL "0" OR NOT original STREQUAL preserved)
    message(FATAL_ERROR "Failed compilation changed published libraries")
endif()
find_program(PWSH pwsh)
if(PWSH)
    execute_process(COMMAND "${PWSH}" -NoProfile -File "${ROOT}/tools/compile-stdlib.ps1"
        -Compiler "${COMPILER}" -LibraryDirectory "${LIBRARY_DIRECTORY}"
        -OutputDirectory "${output}" RESULT_VARIABLE result)
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "PowerShell wrapper failed")
    endif()
endif()
if(UNIX)
    execute_process(COMMAND bash "${ROOT}/tools/compile-stdlib.sh"
        --compiler "${COMPILER}" --library-directory "${LIBRARY_DIRECTORY}"
        --output "${output}" RESULT_VARIABLE result)
    if(NOT result STREQUAL "0")
        message(FATAL_ERROR "Bash wrapper failed")
    endif()
endif()
file(REAL_PATH "${work}" resolved_work)
cmake_path(IS_PREFIX BUILD_DIR "${resolved_work}" NORMALIZE within_build)
if(NOT within_build)
    message(FATAL_ERROR "Unsafe test cleanup path")
endif()
file(REMOVE_RECURSE "${resolved_work}")
