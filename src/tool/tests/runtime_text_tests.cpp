#include "axiom/runtime_primitives.hpp"
#include "axiom/language.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

void check_find(const std::string &text, const std::string &pattern, std::size_t start) {
    const auto expected = text.find(pattern, start);
    const auto actual = axiom::detail::runtime_find_character(text, pattern, start);
    require(actual.position == expected, "Axiom character search disagrees with C++");
    require(actual.next == (expected == std::string::npos ? expected : expected + pattern.size()),
            "Axiom split advance disagrees with C++");
}

void check_compare(const std::string &a, const std::string &b) {
    const auto expected = a.compare(b);
    const auto actual = axiom::detail::runtime_compare_text(a, b);
    require(actual == (expected == 0  ? 0
                       : expected < 0 ? -1
                                      : 1),
            "Axiom byte ordering disagrees with C++");
}

axiom::Value vm_string(const std::string &text) {
    auto value = std::make_shared<axiom::ObjectValue>();
    value->type_name = "string";
    value->native_state = text;
    return value;
}
} // namespace

int main() {
    try {
        for (unsigned a = 0; a < 256; ++a)
            for (unsigned b = 0; b < 256; ++b)
                check_compare(std::string(1, static_cast<char>(a)),
                              std::string(1, static_cast<char>(b)));
        for (unsigned byte = 0; byte < 256; ++byte)
            for (std::size_t width = 1; width <= 4; ++width)
                for (std::size_t offset = 0; offset < 12; ++offset) {
                    std::string pattern;
                    for (std::size_t index = 0; index < width; ++index)
                        pattern.push_back(static_cast<char>((byte + index * 37) & 255));
                    std::string text(20, static_cast<char>((byte + 1) & 255));
                    text.replace(offset, width, pattern);
                    for (auto start : {std::size_t{0}, offset, offset + 1, text.size(),
                                       text.size() + 1, std::numeric_limits<std::size_t>::max()})
                        check_find(text, pattern, start);
                }
        for (auto length : {0u, 1u, 3u, 4u, 5u, 7u, 8u, 9u, 512u, 513u, 65540u}) {
            std::string text(length, 'x');
            if (length)
                text.back() = '\0';
            check_compare(text, text);
            check_compare(text, text + '\0');
            check_compare(text + 'x', text);
            check_find(text, std::string(1, '\0'), 0);
            check_find(text, "missing-long-pattern", 0);
            check_find(text, "", text.size());
            check_find(text, "", text.size() + 1);
        }
        for (const auto &text :
             {std::string("ababababa"), std::string("aaaaaaa"), std::string("\0\0\0\0\0", 5)})
            for (const auto &pattern :
                 {std::string("aba"), std::string("aa"), std::string("\0\0", 2)})
                for (std::size_t start = 0; start <= text.size(); ++start)
                    check_find(text, pattern, start);

        auto program = axiom::compile_source(R"(
import std;
func split:List<string>(input:string, separator:string){return input.cut(separator);}
func equal:bool(a:string,b:string){return a==b;}
func unequal:bool(a:string,b:string){return a!=b;}
func order:int(a:str,b:str){if a<b;{return -1;}if a>b;{return 1;}return 0;}
func relations:int(a:str,b:str){
    value eq:bool=a==b; value ne:bool=a!=b;
    value lt:bool=a<b; value le:bool=a<=b;
    value gt:bool=a>b; value ge:bool=a>=b;
    value result:int=0;
    if eq;{result+=1;} if ne;{result+=2;}
    if lt;{result+=4;} if le;{result+=8;}
    if gt;{result+=16;} if ge;{result+=32;}
    return result;
}
func main:int(){return 0;}
)");
        axiom::VirtualMachine vm(program);
        const std::vector<std::string> separators{",",        "\n",           std::string(1, '\0'),
                                                  "\xc3\xa9", "\xe4\xb8\xad", "\xf0\x9f\x99\x82"};
        for (const auto &separator : separators)
            for (std::size_t padding = 0; padding < 9; ++padding) {
                const auto prefix = std::string(padding, 'x');
                for (const auto &input :
                     {std::string{}, prefix, separator + prefix + separator,
                      prefix + separator + separator + "tail",
                      std::string("\xff\0", 2) + separator + std::string("\xc0\x80", 2)}) {
                    const auto result = std::get<std::shared_ptr<axiom::ArrayValue>>(
                        vm.call("split", {vm_string(input), vm_string(separator)}));
                    std::vector<std::string> expected;
                    std::size_t begin{};
                    for (;;) {
                        const auto end = input.find(separator, begin);
                        expected.push_back(
                            input.substr(begin, end == std::string::npos ? end : end - begin));
                        if (end == std::string::npos)
                            break;
                        begin = end + separator.size();
                    }
                    require(result->elements.size() == expected.size(),
                            "VM split lost empty pieces");
                    for (std::size_t index = 0; index < expected.size(); ++index)
                        require(
                            std::get<std::shared_ptr<axiom::ObjectValue>>(result->elements[index])
                                    ->native_state == expected[index],
                            "VM split content or Unicode separator changed");
                    require(std::get<bool>(vm.call("equal", {vm_string(input), vm_string(input)})),
                            "VM string equality failed");
                    require(std::get<bool>(
                                vm.call("unequal", {vm_string(input), vm_string(input + 'z')})),
                            "VM string inequality failed");
                }
            }
        for (const auto &invalid : {std::string{}, std::string("ab"), std::string("\x80", 1),
                                    std::string("\xc0\xaf", 2), std::string("\xed\xa0\x80", 3)}) {
            bool rejected{};
            try {
                (void)vm.call("split", {vm_string("text"), vm_string(invalid)});
            } catch (const axiom::SourceError &error) {
                rejected = error.message().find("exactly one character") != std::string::npos;
            }
            require(rejected, "VM separator validation changed");
        }
        for (const auto &a :
             {std::string{}, std::string("abc"), std::string("abc\0x", 5), std::string("\xff", 1)})
            for (const auto &b : {std::string{}, std::string("abcd"), std::string("abc\0y", 5),
                                  std::string("\x80", 1)}) {
                const auto expected = a.compare(b);
                require(std::get<std::int64_t>(vm.call("order", {a, b})) == (expected == 0  ? 0
                                                                             : expected < 0 ? -1
                                                                                            : 1),
                        "VM str ordering changed");
                const auto mask = (expected == 0 ? 1 : 2) + (expected < 0 ? 4 : 0) +
                                  (expected <= 0 ? 8 : 0) + (expected > 0 ? 16 : 0) +
                                  (expected >= 0 ? 32 : 0);
                require(std::get<std::int64_t>(vm.call("relations", {a, b})) == mask,
                        "VM str stack/local comparisons changed");
            }
        std::cout << "Text backend=" << (axiom::detail::runtime_uses_axiom() ? "Axiom AOT" : "C++")
                  << '\n';
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
