// Assertions are executable test checks in every build configuration.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "axiom/entity.hpp"

#include <cassert>
#include <filesystem>

int main() {
    using namespace Axiom::Std;

    const auto text = String::paste(String("forty"), String("-two"));
    assert(text.value() == "forty-two");
    assert(String::int_str(42).value() == "42");
    assert(String("Axiom 42").upper().value() == "AXIOM 42");
    assert(String("Axiom 42").lower().value() == "axiom 42");
    const auto lines = String("first\nsecond\n").cut(String("\n"));
    assert(lines.size() == 3);
    assert(lines[0].value() == "first");
    assert(lines[1].value() == "second");
    assert(lines[2].value().empty());
    const auto unicode_parts = String("甲分乙分").cut(String("分"));
    assert(unicode_parts.size() == 3);
    assert(unicode_parts[0].value() == "甲");
    assert(unicode_parts[1].value() == "乙");
    assert(unicode_parts[2].value().empty());
    for (const auto *separator : {"", "--"}) {
        try {
            (void)String("a-b").cut(String(separator));
            assert(false);
        } catch (const Error &error) {
            assert(std::string(error.what()).find("exactly one character") != std::string::npos);
        }
    }

    List<Int> values;
    assert(values.append(40) == 1);
    assert(values.append(2) == 2);
    assert(values.erase(0) == 1);
    assert(values[0] == 2);
    List<Bool> flags;
    assert(flags.append(true) == 1);
    assert(flags[0]);

    const auto path = std::filesystem::temp_directory_path() / "axiom_entity_stdlib_test.bin";
    File file(path);
    assert(file.overwrite(String("abc")) == 3);
    assert(file.write(String("def")) == 3);
    assert(file.read().value() == "abcdef");
    assert(file.boverwrite({0, 1, 2}) == 3);
    assert(file.binary());
    const auto bytes = file.bread();
    assert(bytes.size() == 3);
    assert(bytes[0] == 0 && bytes[1] == 1 && bytes[2] == 2);
    std::filesystem::remove(path);

    assert(Cpp::max(40, 2) == 40);
    assert(Cpp::stoi(String("42")) == 42);
    assert(Object::to_bool(String("true")));
}
