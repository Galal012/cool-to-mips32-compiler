#include "codegen.hpp"
#include "driver.hpp"
#include "semantic.hpp"
#include <iostream>
#include <string>

int main(int argc, char* argv[]) {
    bool dump_ast = false;
    std::string input_path;

    if (argc == 2) {
        input_path = argv[1];
    } else if (argc == 3 && std::string(argv[1]) == "--dump-ast") {
        dump_ast = true;
        input_path = argv[2];
    } else {
        std::cerr << "Usage: " << argv[0] << " [--dump-ast] <input_file.cl>\n";
        return 1;
    }

    Driver drv;
    try {
        drv.open_file(input_path);
        int status = drv.parse_next();
        drv.close_file();

        if (status != 0 || drv.has_error || !drv.root) {
            return 1;
        }

        SemanticAnalyzer sema(drv.filename);
        if (!sema.analyze(*drv.root)) {
            return 1;
        }

        if (dump_ast) {
            drv.root->dump(std::cout);
            return 0;
        }

        CodeGenerator codegen(*drv.root, sema.symtab());
        codegen.generate(std::cout);
    } catch (const std::exception& e) {
        drv.close_file();
        std::cerr << "Error: " << e.what() << '\n';
        return 1;
    }

    return 0;
}