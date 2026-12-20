# Requires the SDK's standard-library packaging target to have completed.
cmake_minimum_required(VERSION 3.22)
foreach(parameter COMPILER RUNTIME STD_DIR SOURCE SOURCE_STD WORK)
    if(NOT DEFINED ${parameter})
        message(FATAL_ERROR "Missing ${parameter}")
    endif()
endforeach()
file(MAKE_DIRECTORY "${WORK}/std")
file(GLOB sources "${SOURCE_STD}/*.ax")
file(COPY ${sources} DESTINATION "${WORK}/std")
file(GLOB artifacts "${STD_DIR}/*.axbin" "${STD_DIR}/*.symbol")
file(COPY ${artifacts} DESTINATION "${WORK}/std")
if(DEFINED AOT)
    # Refresh the runtime in this isolated test directory before linking.
    # A previous AOT test may have deployed an older ABI beside native.asm.
    get_filename_component(sdk_bin "${RUNTIME}" DIRECTORY)
    if(WIN32)
        file(COPY "${sdk_bin}/AxiomStd.dll" "${sdk_bin}/AxiomStd.lib" DESTINATION "${WORK}")
    elseif(APPLE)
        file(COPY "${sdk_bin}/libAxiomStd.dylib" DESTINATION "${WORK}")
    else()
        file(COPY "${sdk_bin}/libAxiomStd.so" DESTINATION "${WORK}")
    endif()
    execute_process(COMMAND "${COMPILER}" "${SOURCE}" -I "${WORK}/std"
                    --source-first --lto -o "${WORK}/native.axbin"
                    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Native standard library compilation failed: ${out}\n${err}")
    endif()
    execute_process(COMMAND "${AOT}" "${WORK}/native.axbin" --system-tools
                    --assembler "${ASSEMBLER}" --linker "${LINKER}" -o "${WORK}/native.exe"
                    WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE status
                    OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Native standard library AOT failed: ${out}\n${err}")
    endif()
    if(WIN32)
        get_filename_component(bin "${RUNTIME}" DIRECTORY)
        set(ENV{PATH} "${bin};$ENV{PATH}")
    endif()
    execute_process(COMMAND "${WORK}/native.exe" WORKING_DIRECTORY "${WORK}"
                    RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT status EQUAL 42)
        message(FATAL_ERROR "Native standard library execution returned ${status}: ${out}\n${err}")
    endif()
    return()
endif()
foreach(mode source-first symbol-first)
    execute_process(
        COMMAND "${COMPILER}" "${SOURCE}" "-I" "${WORK}/std" "--${mode}" "-o"
                "${WORK}/${mode}.axbin"
        RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${mode} compiler failed (${status}):\n${out}\n${err}")
    endif()
    foreach(runtime_mode --vm --silent)
        execute_process(
            COMMAND "${RUNTIME}" "${runtime_mode}" "${WORK}/${mode}.axbin" "${WORK}"
            WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE status
            OUTPUT_VARIABLE out ERROR_VARIABLE err)
        if(NOT status EQUAL 42)
            message(FATAL_ERROR "${mode} ${runtime_mode} failed (${status}):\n${out}\n${err}")
        endif()
    endforeach()
endforeach()
