#include <io.h>
#include <fcntl.h>

#include <iostream>

#include "lsp_server.h"

int main() {
    std::ios_base::sync_with_stdio(false);
    std::cin.tie(nullptr);

    (void)_setmode(_fileno(stdin), _O_BINARY);
    (void)_setmode(_fileno(stdout), _O_BINARY);

    oslsp::LspServer server(std::cin, std::cout);
    return server.run();
}