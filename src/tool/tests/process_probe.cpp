#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>

int main() {
#ifdef _MSC_VER
    char *environment_value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&environment_value, &length, "AXIOM_PROCESS_TEST_MARKER") != 0) {
        return 25;
    }
    const std::unique_ptr<char, decltype(&std::free)> owned(environment_value, &std::free);
    const auto *marker = owned.get();
#else
    const auto *marker = std::getenv("AXIOM_PROCESS_TEST_MARKER");
#endif
    if (marker) {
        std::ofstream output{std::filesystem::path(marker)};
        output << "started";
        if (!output) {
            return 24;
        }
    }
    return 23;
}
