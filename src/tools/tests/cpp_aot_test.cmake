cmake_minimum_required(VERSION 3.22.1)
set(work "${BUILD_DIR}/cpp-aot-test")
file(MAKE_DIRECTORY "${work}")
file(WRITE "${work}/app.ax" "import os; func main:int(){value a:int=42; asm{push a; constant 7; SLCL a; pop a;} a++; os::sleep(0); return a-1;}")
execute_process(COMMAND "${COMPILER}" "${work}/app.ax" -o "${work}/app.axbin" RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Fixture compile failed")
endif()
execute_process(COMMAND "${AOT}" "${work}/app.axbin" --cpp-allow -O
    -o "${work}/app.cpp" RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "C++ AOT generation failed")
endif()
file(READ "${work}/app.cpp" generated)
string(FIND "${generated}" "asm(R" assembly_position)
string(FIND "${generated}" "try {" try_position)
if(NOT generated MATCHES "axiom_cpp_bridge_axiom_native_builtin_66" OR
   assembly_position EQUAL -1 OR try_position EQUAL -1 OR generated MATCHES "VirtualMachine")
    message(FATAL_ERROR "Missing C++ bridge, inline assembly or exception entry")
endif()
foreach(option --asm --object)
    execute_process(COMMAND "${AOT}" "${work}/app.axbin" --cpp-allow "${option}"
        RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
    if(result STREQUAL "0")
        message(FATAL_ERROR "Conflicting output stages accepted")
    endif()
endforeach()
execute_process(COMMAND "${AOT}" "${work}/app.axbin" --cpp-allow -o "${work}/app.axbin"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_QUIET)
if(result STREQUAL "0")
    message(FATAL_ERROR "Input overwrite accepted")
endif()
set(source "app.cpp")
set(bundle_source "bundle.cpp")
set(languages CXX)
if(WIN32 AND MSVC_BUILD)
    list(APPEND source "app.asm")
    list(APPEND bundle_source "bundle.asm")
    list(APPEND languages ASM_MASM)
    file(READ "${work}/app.asm" assembly)
    if(assembly MATCHES "jo axiom_native_trap")
        message(FATAL_ERROR "-O kept conservative overflow checks")
    endif()
endif()
file(TO_CMAKE_PATH "${NATIVE_LIBRARY}" native_library)
file(WRITE "${work}/bundle.ax" "export; func answer:int(){return 42;}")
execute_process(COMMAND "${COMPILER}" "${work}/bundle.ax" --library
    -o "${work}/bundle.axbin" RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Library fixture compilation failed")
endif()
execute_process(COMMAND "${AOT}" "${work}/bundle.axbin" --cpp-allow --library
    -o "${work}/bundle.cpp" RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "C++ library generation failed")
endif()
file(WRITE "${work}/probe.cpp" [=[
#include <cstdint>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
int main(int argc, char** argv) {
    if(argc != 2) return 2;
#ifdef _WIN32
    auto library = LoadLibraryA(argv[1]);
    auto symbol = library ? GetProcAddress(library, "axiom_export_0") : nullptr;
#else
    auto library = dlopen(argv[1], RTLD_NOW);
    auto symbol = library ? dlsym(library, "axiom_export_0") : nullptr;
#endif
    if(!symbol) return 3;
    std::int64_t (*answer)();
    static_assert(sizeof(answer) == sizeof(symbol));
    std::memcpy(&answer, &symbol, sizeof(answer));
    return answer() == 42 ? 0 : 4;
}
]=])
file(WRITE "${work}/CMakeLists.txt" "cmake_minimum_required(VERSION 3.22.1)\nproject(cpp_aot_check LANGUAGES ${languages})\nadd_executable(app ${source})\nset_target_properties(app PROPERTIES RUNTIME_OUTPUT_DIRECTORY \"${work}/bin\" RUNTIME_OUTPUT_DIRECTORY_RELEASE \"${work}/bin\")\ntarget_link_libraries(app PRIVATE \"${native_library}\")\nif(MSVC)\ntarget_compile_options(app PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/WX>)\nelse()\ntarget_compile_options(app PRIVATE -Wall -Wextra -Werror)\nendif()\n")
# Lists must be space-separated in generated CMake source.
file(READ "${work}/CMakeLists.txt" project_text)
string(APPEND project_text "\nadd_library(bundle SHARED ${bundle_source})\nset_target_properties(bundle PROPERTIES PREFIX \"\" RUNTIME_OUTPUT_DIRECTORY \"${work}/bin\" RUNTIME_OUTPUT_DIRECTORY_RELEASE \"${work}/bin\" LIBRARY_OUTPUT_DIRECTORY \"${work}/bin\")\nadd_executable(probe probe.cpp)\nset_target_properties(probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY \"${work}/bin\" RUNTIME_OUTPUT_DIRECTORY_RELEASE \"${work}/bin\")\ntarget_link_libraries(probe PRIVATE \${CMAKE_DL_LIBS})\n")
string(REPLACE ";" " " project_text "${project_text}")
file(WRITE "${work}/CMakeLists.txt" "${project_text}")
execute_process(COMMAND "${CMAKE_COMMAND}" -S "${work}" -B "${work}/build" -G "${GENERATOR}"
    "-DCMAKE_CXX_COMPILER=${CXX}" -DCMAKE_BUILD_TYPE=Release RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Generated C++ project configure failed")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" --build "${work}/build" --config Release RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Generated C++ build failed")
endif()
if(WIN32)
    file(COPY "${NATIVE_RUNTIME}" DESTINATION "${work}/bin")
    set(suffix .exe)
else()
    set(suffix "")
endif()
execute_process(COMMAND "${work}/bin/app${suffix}" RESULT_VARIABLE result)
if(NOT result STREQUAL "42")
    message(FATAL_ERROR "Generated C++ returned ${result}, expected 42")
endif()
if(WIN32)
    set(library_suffix .dll)
elseif(APPLE)
    set(library_suffix .dylib)
else()
    set(library_suffix .so)
endif()
execute_process(COMMAND "${work}/bin/probe${suffix}" "${work}/bin/bundle${library_suffix}"
    RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Generated C++ library export execution failed: ${result}")
endif()
file(REAL_PATH "${work}" resolved)
cmake_path(IS_PREFIX BUILD_DIR "${resolved}" NORMALIZE safe_cleanup)
if(NOT safe_cleanup)
    message(FATAL_ERROR "Unsafe test cleanup directory")
endif()
file(REMOVE_RECURSE "${resolved}")
