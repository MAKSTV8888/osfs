#pragma once

#include <oscc/frontend/ast.h>

#include <ostream>

namespace oscc::frontend {

    // Prints the abstract syntax tree in a readable text form
    class AstPrinter {
    public:
        // Prints the whole program tree
        void print_program(const Program& program, std::ostream& stream);

    private:
        // Prints a function node
        void print_function(const Function& function, std::ostream& stream, uint32_t indent);

        // Prints a statement node
        void print_statement(const Statement& statement, std::ostream& stream, uint32_t indent);

        // Prints an expression node
        void print_expression(const Expression& expression, std::ostream& stream, uint32_t indent);

        // Prints a type name
        void print_type(const Type& type, std::ostream& stream);

        // Writes indentation spaces
        void write_indent(std::ostream& stream, uint32_t indent);
    };

} // namespace oscc::frontend