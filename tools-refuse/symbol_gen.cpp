#include <algorithm>
#include <cctype>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::string trim(std::string value) {
    const auto not_space = [](unsigned char ch) {
        return !std::isspace(ch);
    };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
    return value;
}

bool identifier(std::string_view value) {
    if (value.empty())
        return false;
    const auto first = static_cast<unsigned char>(value.front());
    if (!(std::isalpha(first) || value.front() == '_'))
        return false;
    return std::all_of(value.begin() + 1, value.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '_';
    });
}

std::string type_code(std::string type) {
    type = trim(std::move(type));
    if (type.rfind("const ", 0) == 0)
        type = trim(type.substr(6));

    bool array = false;
    const auto bracket = type.find('[');
    if (bracket != std::string::npos) {
        if (type.back() != ']' || type.find('[', bracket + 1) != std::string::npos)
            throw std::runtime_error("invalid array type: " + type);
        const auto length = type.substr(bracket + 1, type.size() - bracket - 2);
        if (!length.empty() && !std::all_of(length.begin(), length.end(), [](unsigned char ch) {
                return std::isdigit(ch);
            }))
            throw std::runtime_error("invalid array length: " + length);
        type = trim(type.substr(0, bracket));
        array = true;
    }

    std::string code;
    if (type == "int")
        code = "i";
    else if (type == "float")
        code = "f";
    else if (type == "str")
        code = "s";
    else if (type == "bool")
        code = "b";
    else if (type == "byte")
        code = "y";
    else if (type == "void")
        code = "v";
    else if (identifier(type))
        code = type;
    else
        throw std::runtime_error("invalid type: " + type);
    return code + (array ? "a" : "");
}

std::string parameter_type(std::string parameter) {
    parameter = trim(std::move(parameter));
    if (parameter.empty())
        throw std::runtime_error("empty parameter");

    const auto colon = parameter.find(':');
    if (colon != std::string::npos) {
        const auto name = trim(parameter.substr(0, colon));
        if (!identifier(name))
            throw std::runtime_error("invalid parameter name: " + name);
        return trim(parameter.substr(colon + 1));
    }

    const auto space = parameter.find_last_of(" \t");
    if (space != std::string::npos) {
        const auto name = trim(parameter.substr(space + 1));
        if (!identifier(name))
            throw std::runtime_error("invalid parameter name: " + name);
        return trim(parameter.substr(0, space));
    }
    return parameter;
}

std::vector<std::string> split_parameters(const std::string &list) {
    std::vector<std::string> result;
    if (trim(list).empty())
        return result;
    std::size_t begin = 0;
    while (begin <= list.size()) {
        const auto comma = list.find(',', begin);
        result.push_back(parameter_type(list.substr(begin, comma - begin)));
        if (comma == std::string::npos)
            break;
        begin = comma + 1;
    }
    return result;
}

std::string make_symbol(const std::string &name, const std::string &parameters,
                        const std::string &result_type) {
    if (!identifier(name))
        throw std::runtime_error("invalid function name: " + name);
    std::string symbol = "_F" + name;
    for (const auto &type : split_parameters(parameters)) {
        if (trim(type) == "void")
            throw std::runtime_error("parameter cannot have void type");
        symbol += type_code(type);
    }
    symbol += type_code(result_type);
    return symbol;
}

void usage(const char *program) {
    std::cerr << "Usage: " << program << " <function> <parameter-list> <return-type>\n"
              << "Example: " << program << " convert \"a:int, text:str\" int\n"
              << "Run without arguments for interactive input.\n";
}

} // namespace

int main(int argc, char *argv[]) {
    try {
        std::string name;
        std::string parameters;
        std::string result;

        if (argc == 1) {
            std::cout << "Function name: ";
            std::getline(std::cin, name);
            std::cout << "Parameters (for example a:int, text:str): ";
            std::getline(std::cin, parameters);
            std::cout << "Return type: ";
            std::getline(std::cin, result);
        } else if (argc == 4) {
            name = argv[1];
            parameters = argv[2];
            result = argv[3];
        } else {
            usage(argv[0]);
            return 2;
        }

        std::cout << make_symbol(trim(name), parameters, trim(result)) << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
