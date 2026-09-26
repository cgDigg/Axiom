#include "runtime.h"
#include "object.hpp"
#include <stdint.h>
#include <stdio.h>
#include <new>       // for new[]/delete[]
#include <vector>    // 推荐使用 vector 替代裸 new[]

AXIOM_C_EXPORT Axiom::Int _FCompilestringstringi(
    Axiom::String input, Axiom::String output) 
{
    char error[1024];  // ✅ 修正数组声明
    if (axiom_core_compile(input, output, error, sizeof(error))) {
        fprintf(stderr, "Error: %s\n", error);
        return 1;
    }
    return 0;
}

AXIOM_C_EXPORT Axiom::Int _FRunstringi(
    Axiom::String input, Axiom::Int argc, 
    Axiom::String* argv,   // ⚠️ 请确认实际类型是否为指针/数组
    Axiom::Int* exit_value) // ⚠️ 请确认是否为输出参数
{
    char error[1024];  // ✅ 修正数组声明

    // ✅ 使用 vector 避免手动内存管理 & 防止泄漏
    std::vector<const char*> c_argv(argc);
    for (Axiom::Int i = 0; i < argc; ++i) {
        c_argv[i] = argv[i].value().c_str();
    }

    if (axiom_core_run(input, argc, c_argv.data(), exit_value, error, sizeof(error))) {
        fprintf(stderr, "Error: %s\n", error);
        return 1;  // ✅ vector 自动释放，无泄漏
    }
    return 0;
}