#include <oscc/frontend/preprocessor.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace fs = std::filesystem;

static bool write_file(const fs::path& path, const std::string& contents) {
    std::ofstream out(path, std::ios::binary);
    out << contents;
    return out.good();
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        return 1;
    }

    const fs::path input = fs::path(argv[1]) / "preprocessor_contract_fixture.cp";
    const fs::path header = fs::path(argv[1]) / "preprocessor_contract_fixture.hp";
    struct Cleanup {
        fs::path input;
        fs::path header;
        ~Cleanup() {
            std::error_code ignored;
            fs::remove(input, ignored);
            fs::remove(header, ignored);
        }
    } cleanup{ input, header };

    if (!write_file(input, "int main() { return @1; }\n")) {
        return 1;
    }
    oscc::frontend::Preprocessor preprocessor("");
    if (preprocessor.process(input.string()) || !preprocessor.has_errors()) {
        std::cerr << "invalid token must fail process()\n";
        return 1;
    }

    if (!write_file(input, "int main() { return 0; }\n")) {
        return 1;
    }
    if (!preprocessor.process(input.string()) || preprocessor.has_errors()) {
        std::cerr << "valid input must succeed after a failed run\n";
        return 1;
    }

    if (!write_file(header, "#unknown x\n") ||
        !write_file(input, "#include \"preprocessor_contract_fixture.hp\"\n")) {
        return 1;
    }
    if (preprocessor.process(input.string()) || !preprocessor.has_errors()) {
        std::cerr << "error in an include must fail process()\n";
        return 1;
    }

    if (!write_file(header, "#define VALUE 1\n") || !write_file(
                                                        input,
                                                        "#include \"preprocessor_contract_fixture.hp\"\n"
                                                        "int main() { return VALUE; }\n"
                                                    )) {
        return 1;
    }
    if (!preprocessor.process(input.string()) || preprocessor.has_errors()) {
        std::cerr << "valid include must succeed after an include error\n";
        return 1;
    }

    return 0;
}
