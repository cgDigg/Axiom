#include <cstdlib>
#include <string>

int main(int argc, char **argv) {
    if (argc != 5)
        return 20;
    const std::string name = argv[0];
    const bool zenity = name.ends_with("zenity");
    if (zenity) {
        if (std::string(argv[3]) != "--title=Axiom ; $()" ||
            std::string(argv[4]) != "--text=literal ' \" text")
            return 21;
    } else {
        if (std::string(argv[1]) != "--title" || std::string(argv[2]) != "Axiom ; $()" ||
            std::string(argv[4]) != "literal ' \" text")
            return 22;
    }
    const char *status = std::getenv("AXIOM_DIALOG_TEST_EXIT");
    return status ? std::atoi(status) : 0;
}
