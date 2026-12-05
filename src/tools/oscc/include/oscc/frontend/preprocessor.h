#pragma once

#include <oscc/frontend/token.h>
#include <oscc/frontend/error.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace oscc::frontend {

    // Expands source files into a flat token stream
    class Preprocessor {
    public:
        // Initializes preprocessor state with a system include root
        explicit Preprocessor(std::string sysroot);

        // Processes the given source file and returns a flat token stream
        bool process(const std::string& input_path);

        // Returns the resulting token stream
        const std::vector<Token>& get_tokens() const;

        // Returns whether any preprocessing errors were recorded
        bool has_errors() const;

        // Returns all collected preprocessing errors
        const std::vector<CompileError>& get_errors() const;

    private:
        struct Macro {
            bool function_like = false;
            bool variadic = false;
            std::vector<std::string> parameters;
            std::vector<Token> replacement;
        };

        struct ExpansionToken {
            Token token;
            std::unordered_set<std::string> hidden;
            bool paste_operator = false;
        };

        struct Conditional {
            bool parent_active;
            bool active;
            bool taken;
            bool seen_else;
            uint32_t line;
            std::string file;
        };

        struct SourceMap {
            std::string physical_file;
            std::string presumed_file;
            uint32_t physical_base = 1;
            uint32_t presumed_base = 1;
        };

        bool active() const;
        bool tokenize(
            std::string_view text,
            const std::string& file,
            uint32_t line,
            std::vector<Token>& result,
            bool logical_lines = false
        );
        bool evaluate_condition(std::string_view text, const std::string& file, uint32_t line, bool& result);
        bool expand_sequence(std::vector<ExpansionToken>& tokens, unsigned depth);
        bool expand_macros(std::vector<Token>& tokens);
        bool is_defined(const std::string& name) const;
        uint32_t physical_line(uint32_t logical, uint32_t column = 1) const;
        uint32_t physical_column(uint32_t logical, uint32_t column) const;
        void presumed_location(std::string& file, uint32_t& line) const;
        void add_source_error(const std::string& message, const std::string& file, uint32_t line, uint32_t column);

        // Resets internal state before a new run
        void reset();

        // Processes a single source file
        bool process_file(const std::string& path, bool is_system_include);

        // Processes file contents line by line
        bool process_source(const std::string& source, const std::string& file_path);

        // Processes a preprocessor directive line
        bool process_directive(
            std::string_view line_text, const std::string& file_path, uint32_t line_number,
            uint32_t directive_end_line
        );

        // Applies a #line directive to subsequent source lines.
        bool process_line(std::string_view argument, const std::string& file_path,
                          uint32_t line_number, uint32_t directive_end_line);

        // Processes an #include directive
        bool process_include(std::string_view argument, const std::string& file_path, uint32_t line_number);

        // Processes a #pragma once directive
        bool process_pragma(std::string_view argument, const std::string& file_path, uint32_t line_number,
                            const Token* invocation = nullptr);

        // Parses an object-like or function-like #define directive
        bool process_define(std::string_view argument, const std::string& file_path, uint32_t line_number);

        // Tokenizes regular source text and appends expanded tokens
        bool append_tokens_from_text(
            std::string_view text, const std::string& file_path, uint32_t line_number
        );

        // Resolves an include path
        bool resolve_include_path(
            std::string_view include_text,
            const std::string& including_file,
            bool system_only,
            std::string& out_path
        ) const;

        // Returns a normalized absolute path
        std::string normalize_path(const std::string& path) const;

        // Returns the directory of a file path
        std::string get_directory(const std::string& path) const;

        // Reads an entire file into memory
        bool read_file(const std::string& path, std::string& out_source) const;

        // Records a preprocessing error
        void add_error(const std::string& message, const std::string& file, uint32_t line, uint32_t column);

    private:
        std::string _sysroot;

        std::vector<Token> _tokens;
        std::vector<CompileError> _errors;

        std::unordered_map<std::string, Macro> _macros;
        std::unordered_set<std::string> _once_files;
        std::vector<std::pair<std::string, uint64_t>> _active_versions;
        uint64_t _macro_revision = 0;
        std::vector<Conditional> _conditionals;
        std::vector<size_t> _conditional_bases;
        struct LineSegment {
            uint32_t logical_column;
            uint32_t physical_line;
            uint32_t physical_column;
        };
        using LineSegments = std::vector<std::vector<LineSegment>>;
        std::vector<LineSegments> _line_maps;
        std::vector<SourceMap> _source_maps;
        unsigned _include_depth = 0;
        bool _conditional_expansion = false;
        uint8_t _packing = 8;
        std::vector<std::pair<std::string, uint8_t>> _packing_stack;
    };

} // namespace oscc::frontend