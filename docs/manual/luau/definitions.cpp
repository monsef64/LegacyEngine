#include <Luau/BuiltinDefinitions.h>
#include <Luau/ConfigResolver.h>
#include <Luau/Error.h>
#include <Luau/FileResolver.h>
#include <Luau/Frontend.h>
#include <Luau/TypeArena.h>
#include <fstream>
#include <iostream>
#include <sstream>
struct Files : Luau::FileResolver {
    std::string source;
    std::optional<Luau::SourceCode> readSource(const Luau::ModuleName&) override {
        return Luau::SourceCode{source, Luau::SourceCode::Module};
    }
};
int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "Usage: definitions <engine.d.luau> [script.luau]\n";
        return 2;
    }
    std::ifstream file(argv[1]);
    std::stringstream buffer;
    buffer << file.rdbuf();
    Files files;
    Luau::NullConfigResolver config;
    Luau::Frontend frontend(Luau::SolverMode::New, &files, &config);
    Luau::registerBuiltinGlobals(frontend, frontend.globals);
    Luau::unfreeze(frontend.globals.globalTypes);
    auto result = frontend.loadDefinitionFile(
        frontend.globals, frontend.globals.globalScope, buffer.str(), "LegacyEngine", true);
    for (auto& e : result.parseResult.errors) {
        std::cerr << e.getLocation().begin.line + 1 << ": " << e.what() << "\n";
    }
    if (result.module) {
        for (auto& e : result.module->errors) {
            std::cerr << e.location.begin.line + 1 << ": " << Luau::toString(e) << "\n";
        }
    }
    std::cout << "Definition load success: " << result.success << "\n";
    if (result.success && argc > 2) {
        std::ifstream script(argv[2]);
        std::stringstream src;
        src << script.rdbuf();
        files.source = src.str();
        Luau::freeze(frontend.globals.globalTypes);
        auto checked = frontend.check("manual");
        for (auto& e : checked.errors) {
            std::cerr << e.location.begin.line + 1 << ": " << Luau::toString(e) << "\n";
        }
        std::cout << "Script diagnostics: " << checked.errors.size() << "\n";
        return checked.errors.empty() ? 0 : 2;
    }
    return result.success ? 0 : 1;
}
