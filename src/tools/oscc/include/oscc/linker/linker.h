#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace oscc::linker {

    // Links multiple .cpo object files into a single .app executable.
    //
    // Reads object files, resolves symbol references between modules,
    // verifies that all imports are satisfied and that 'main' is defined,
    // then assembles the final runtime image and wraps it in .app format.
    class Linker {
    public:
        // Links the given object files into a single application.
        // Returns the .app binary, or empty vector on failure.
        std::vector<uint8_t> link(const std::vector<std::string>& object_paths);

        // Returns whether any link errors were recorded.
        bool has_errors() const;

        // Returns all collected link errors.
        const std::vector<std::string>& get_errors() const;

    private:
        std::vector<std::string> _errors;

        // Records a link error.
        void add_error(const std::string& message);
    };

} // namespace oscc::linker