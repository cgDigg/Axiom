#include "axiom/language.hpp"
#include "axiom/aot.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {
void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

axiom::Value run(const std::string &source) {
    const auto program = axiom::compile_source(source);
    return axiom::VirtualMachine(axiom::bytecode::decode(axiom::bytecode::encode(program)))
        .call("main");
}

void integer_result(const std::string &source, std::int64_t expected) {
    require(std::get<std::int64_t>(run(source)) == expected, "incorrect update result");
}

void reject(const std::string &source, const std::string &diagnostic) {
    try {
        (void)axiom::compile_source(source);
    } catch (const axiom::SourceError &error) {
        require(error.message().find(diagnostic) != std::string::npos, error.message());
        return;
    }
    throw std::runtime_error("expected diagnostic: " + diagnostic);
}

const char *scalar_source = R"(
func floor:int(int number, int divisor) {
    number //= divisor;
    return number;
}
func updates:int(int number) {
    number += 2;
    number *= 3;
    number -= 1;
    number //= 2;
    number++;
    --number;
    return number;
}
func main:int() {
    value number:int = 5;
    value old:int = number++;
    value current:int = ++number;
    value old_minus:int = number--;
    value current_minus:int = --number;
    return old * 1000 + current * 100 + old_minus * 10 + current_minus + updates(5);
})";

void test_scalars() {
    require(std::get<std::string>(run("func main:str() { return \"++\" + \"--\"; }")) == "++--",
            "update spelling inside strings must stay literal");
    integer_result(scalar_source, 5785);
    auto program = axiom::compile_source(scalar_source);
    axiom::VirtualMachine vm(program);
    for (const auto &pair : {std::pair{7, 2}, std::pair{-7, 2}, std::pair{7, -2}, std::pair{-7, -2},
                             std::pair{-8, 2}}) {
        const auto expected =
            pair.first == -8 ? -4 : ((pair.first < 0) != (pair.second < 0) ? -4 : 3);
        require(std::get<std::int64_t>(vm.call(
                    "floor", {std::int64_t{pair.first}, std::int64_t{pair.second}})) == expected,
                "floor division sign handling failed");
    }
    const auto assembly = axiom::generate_aot(program).assembly;
    require(assembly.find("idiv r10") != std::string::npos, "floor division must use native idiv");
    require(assembly.find("axiom_aot_execute") == std::string::npos,
            "update operators cannot use VM AOT");
    require(std::get<double>(run(R"(
func main:float() {
    value number:float = 5.;
    number /= 2;
    number++;
    --number;
    return number;
})")) == 2.5,
            "float updates failed");
    require(std::get<std::string>(run(R"(
func main:str() {
    value text:str = "a";
    text += "b";
    return text;
})")) == "ab",
            "str concatenation update failed");
    integer_result(R"(
func bump:auto(auto number) {
    number++;
    number += number;
    return number;
}
func main:int() {
    value floating:float = bump(1.);
    if floating == 4.; {
        return bump(1);
    }
    return 0;
})",
                   4);
}

void test_lvalues() {
    integer_result(R"(
func main:int() {
    value values:int[3] = {10, 20, 30};
    value index:int = 0;
    values[index++] += 2;
    value old:int = values[index++]++;
    ++values[index];
    return values[0] + values[1] + values[2] + index + old;
})",
                   86);
    integer_result(R"(
import cpp;
func main:int() {
    value values:List<int>;
    values.new(10);
    values[0] *= 4;
    values[0]++;
    return ++values[0];
})",
                   42);
    integer_result(R"(
class Counter {
    value number:public int = 1;
    func init:public void() {
        return;
    }
}
func choose:Counter(Counter counter, handle<int> count) {
    (*count)++;
    return counter;
}
func main:int() {
    value counter:Counter = Counter();
    value count:handle<int> = handle<int>(0);
    count.agree(choose);
    choose(counter, count).number += 5;
    return counter.number * 10 + *count;
})",
                   61);
    integer_result(R"(
class Counter {
    value number:static int = 3;
}
func main:int() {
    Counter::number += 4;
    Counter::number++;
    return Counter::number;
})",
                   8);
    integer_result(R"(
class Box {
    value number:public int;
    func init:public void(int number) {
        self.number = number;
        return;
    }
    func +:operator Box(self, int amount) {
        return Box(self.number + amount);
    }
}
func main:int() {
    value box:Box = Box(40);
    box += 2;
    return box.number;
})",
                   42);
    integer_result(R"(
func main:int() {
    value number:int = 1;
    value before:int = number++ + ++number;
    if false and (++number == 4); {
        return 0;
    }
    return before * 10 + number;
})",
                   43);
}

void test_failures() {
    reject("func main:int() { value v:const int = 1; v++; return v; }", "cannot assign const");
    reject("value v:const int = 1; func main:int() { v += 1; return v; }", "global const");
    reject("func main:int() { value v:int; v++; return v; }", "uninitialized variable");
    reject("func main:int() { value v:int = 1; v /= 2; return v; }",
           "result must match target type");
    reject("func main:float() { value v:float = 1.; v //= 2; return v; }",
           "floor division requires int");
    reject("func main:int() { 1++; return 0; }", "assignable target");
    reject("func main:bool() { value v:bool = true; v++; return v; }", "requires int or float");
    reject("func main:int() { value v:const int[1] = {1}; v[0]++; return 0; }", "const array");
    reject("func main:int() { value v:int[1]; v[0]++; return 0; }", "uninitialized array");
    reject(
        "func main:str() { try { throw Error(\"x\"); } catch(Error) { Error.message += \"y\"; return Error.message; } return \"\"; }",
        "read-only");
    reject(R"(
class Secret {
    value number:private int = 1;
    func init:public void() {
        return;
    }
}
func main:int() {
    value secret:Secret = Secret();
    secret.number++;
    return 0;
})",
           "private member");
    integer_result(R"(
func main:int() {
    value number:int = 7;
    try {
        number //= 0;
    } catch(Error) {
        if Error.message == "division by zero"; {
            return number;
        }
    }
    return 0;
})",
                   7);
    integer_result(R"(
func main:int() {
    value number:int = 4294967296;
    try {
        number++;
    } catch(Error) {
        if Error.message == "int value out of range"; {
            return 1;
        }
    }
    return 0;
})",
                   1);
    integer_result(R"(
func main:int() {
    value number:int = 3;
    // regular comments still work
    number //= 2; // trailing comments still work
    return number;
})",
                   1);
}
} // namespace

int main() {
    try {
        test_scalars();
        test_lvalues();
        test_failures();
        std::cout << "update operator tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
