#include <cstdlib>
#include <filesystem>
#include <fstream>

int main() {
    if (const auto *marker = std::getenv("AXIOM_PROCESS_TEST_MARKER")) {
        std::ofstream output{std::filesystem::path(marker)};
        output << "started";
        if (!output) {
            return 24;
        }
    }
    return 23;
}
