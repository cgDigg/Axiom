#include "axiom/bytecode.hpp"
#include "axiom/language.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace {
void require(bool condition, const std::string &message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

struct TemporaryDirectory {
    std::filesystem::path path;

    TemporaryDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("axiom_symbol_metadata_" + std::to_string(stamp));
        require(std::filesystem::create_directory(path),
                "cannot create isolated symbol test directory");
    }

    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

void write_text(const std::filesystem::path &path, std::string_view text) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    require(static_cast<bool>(output), "cannot create test file: " + path.string());
    output << text;
    require(static_cast<bool>(output), "cannot write test file: " + path.string());
}

const std::string library_source = R"(
export
import std;

value constant:const int = 0;
value text:const str = "中文字符串";

func identity:public int(int input) {
    return input;
}

enum Mark {
    Wrong = 1,
    Right = 42
}

public class Box {
    friend function ::inspect;
    friend class ::Reader;
    friend method ::Reader::only;

    value number:private int;

    func init:public void(int input) {
        self.number = input;
        return;
    }

    func get:public int() {
        return self.number;
    }

    func hidden:private int() {
        return self.number;
    }

    func offset:static int() {
        return 3;
    }

    func +:operator int(self, int other) {
        return self.number + other;
    }
}

public class Tools {
    func answer:public int() {
        return 7;
    }
}

public class Base {
    value inherited:override int = 0;

    func init:public void() {
        return;
    }

    func read:override int() {
        return self.inherited;
    }
}

public class Child {
    extends Base;

    func init:public void(int input) {
        self.inherited = input;
        return;
    }
}

namespace std {
    public class Group {
        value key:private List<string>;
        value value:private List<string>;

        func init:public void(List<string> keys, List<string> values) {
            self.key = keys;
            self.value = values;
            return;
        }

        func getkey:public List<string>() {
            return self.key;
        }

        func getvalue:public List<string>() {
            return self.value;
        }

        func find:public string(string input) {
            return input;
        }
    }
}
)";

const std::string application_source = R"(
import fixture;
import std;

func inspect:int(Box input) {
    return input.hidden();
}

func main:int() {
    value box:Box = Box(10);
    value child:Child = Child(6);
    value keys:List<string> = List<string>();
    value values:List<string> = List<string>();
    keys.new("answer"S);
    values.new("value"S);
    value group:std::Group = std::Group(keys, values);
    value found:string = group.find("four"S);
    value returned_keys:List<string> = group.getkey();
    value returned_values:List<string> = group.getvalue();
    value mark:Mark = Mark::Right;
    switch(mark) {
        case Mark::Right {
            return inspect(box) + box.get() + Box::offset() + Tools::answer()
                + child.read() + returned_keys.size() + returned_values.size()
                + found.size() + identity(constant);
        }
        case default {
            return -1;
        }
    }
    return -2;
}
)";

void expect_record(const std::string &symbols, const std::string &record) {
    require(symbols.find(record + '\n') != std::string::npos, "missing symbol record: " + record);
}

void test_exported_tags(const std::string &symbols) {
    require(std::all_of(symbols.begin(), symbols.end(),
                        [](unsigned char value) {
                            return value < 128;
                        }),
            "symbol output must contain only ASCII, including encoded string constants");

    const std::set<std::string> allowed{"function",
                                        "global",
                                        "class",
                                        "enum",
                                        "member",
                                        "override_member",
                                        "method",
                                        "static_method",
                                        "private_method",
                                        "private_static_method",
                                        "override_method",
                                        "free_operator",
                                        "operator_left",
                                        "operator_right",
                                        "private_operator_left",
                                        "private_operator_right",
                                        "friend_function",
                                        "friend_class",
                                        "friend_method"};
    std::istringstream lines(symbols);
    std::string line;
    while (std::getline(lines, line)) {
        require(std::count(line.begin(), line.end(), '|') == 4,
                "symbol records must retain five fields");
        const auto begin = line.find('|') + 1;
        const auto end = line.find('|', begin);
        require(allowed.contains(line.substr(begin, end - begin)),
                "unexpected symbol kind: " + line);
    }

    expect_record(symbols, "nsp_std_Group|class|_Cnsp_std_Group|nsp_std_Group|");
    expect_record(symbols,
                  "nsp_std_Group.key|member|_Cnsp_std_Group_____Vkey|List<string>|private,0");
    expect_record(symbols,
                  "nsp_std_Group.value|member|_Cnsp_std_Group_____Vvalue|List<string>|private,0");
    expect_record(
        symbols,
        "nsp_std_Group.init|method|_Cnsp_std_Group_____Finitstringlstringlv|void|List<string>,List<string>");
    expect_record(symbols,
                  "nsp_std_Group.getkey|method|_Cnsp_std_Group_____Fgetkeystringl|List<string>|");
    expect_record(
        symbols,
        "nsp_std_Group.getvalue|method|_Cnsp_std_Group_____Fgetvaluestringl|List<string>|");
    expect_record(symbols,
                  "nsp_std_Group.find|method|_Cnsp_std_Group_____Ffindstringstring|string|string");
    expect_record(symbols, "Box::offset|static_method|_CBox_____Foffseti|int|");
    expect_record(symbols, "Tools::answer|static_method|_NI_CTools_____Fansweri|int|");
    expect_record(symbols, "Mark|enum|_CMark|Mark|");
    expect_record(symbols, "Mark.Right|member|_CMark_____VRight|Mark|static,1,42");
    expect_record(symbols, "Base.inherited|override_member|_CBase_____Vinherited|int|override,0");
    expect_record(symbols, "Base.read|override_method|_CBase_____Freadi|int|");
    expect_record(symbols, "Child|class|_CChild|Child|Base");
    expect_record(symbols, "Box.hidden|private_method|_CBox_____Fhiddeni|int|");
    expect_record(symbols, "Box|friend_function||void|inspect");
    expect_record(symbols, "Box|friend_class||void|Reader");
    expect_record(symbols, "Box|friend_method||void|Reader::only");
    require(symbols.find("|operator_left|") != std::string::npos,
            "operator tags must be preserved");
    require(symbols.find("text|global|_Gtext|str|,s:") != std::string::npos,
            "string constants must remain hex encoded");
}

std::string legacy_symbols(std::string symbols) {
    for (const auto &item : {std::pair<std::string_view, std::string_view>{"class", "空间"},
                             {"enum", "枚举"},
                             {"member", "成员"},
                             {"method", "方法"},
                             {"static_method", "静态方法"},
                             {"function", "函数"}}) {
        const auto from = '|' + std::string(item.first) + '|';
        const auto to = '|' + std::string(item.second) + '|';
        auto position = symbols.find(from);
        require(position != std::string::npos,
                "legacy fixture did not exercise " + std::string(item.first));
        while (position != std::string::npos) {
            symbols.replace(position, from.size(), to);
            position = symbols.find(from, position + to.size());
        }
    }
    return symbols;
}

void test_import(const std::filesystem::path &directory, const std::string &symbols) {
    write_text(directory / "fixture.symbol", symbols);
    auto program = axiom::compile_file(directory / "application.ax");
    require(program.dependencies == std::vector<std::string>{"fixture.axbin"},
            "binary library dependency was lost");
    auto decoded = axiom::bytecode::decode(axiom::bytecode::encode(program));
    auto result = axiom::VirtualMachine(std::move(decoded), directory).call("main");
    require(std::get<std::int64_t>(result) == 42,
            "symbol import changed class, enum, friend or static method semantics");
}
} // namespace

int main() {
    try {
        TemporaryDirectory directory;
        const auto source = directory.path / "fixture.ax";
        write_text(source, library_source);
        auto artifacts = axiom::compile_library_file(source);
        test_exported_tags(artifacts.symbols);
        axiom::bytecode::write_file(artifacts.program, directory.path / "fixture.axbin");
        require(std::filesystem::remove(source),
                "binary import test must not retain library source");
        write_text(directory.path / "application.ax", application_source);
        test_import(directory.path, artifacts.symbols);
        test_import(directory.path, legacy_symbols(artifacts.symbols));
        std::cout << "English symbol metadata and legacy import tests passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
