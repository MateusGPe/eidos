#include "cli_cmd_css.hpp"
#include "cli_cmd_extract.hpp"
#include "cli_cmd_fit.hpp"
#include "cli_cmd_presets.hpp"
#include "cli_cmd_tools.hpp"
#include "cli_completions.hpp"
#include "cli_help.hpp"
#include "cli_options.hpp"

#include <array>
#include <iostream>
#include <string_view>

int main(int argc, char **argv) {
    using namespace eidos_cli;
    if (argc < 2) {
        print_usage();
        return 1;
    }
    const std::string_view subcmd = argv[1];
    if (subcmd == "-h" || subcmd == "--help") { print_usage(); return 0; }
    if (subcmd == "-V" || subcmd == "--version") { print_version(); return 0; }
    if (subcmd == "help") return cmd_help(argc, argv);
    if (subcmd == "run") return cmd_run(argc, argv);
    if (subcmd == "fit") return cmd_fit(argc, argv);
    if (subcmd == "extract") return cmd_extract(argc, argv);
    if (subcmd == "bind") return cmd_bind(argc, argv);
    if (subcmd == "distill") return cmd_distill(argc, argv);
    if (subcmd == "template") return cmd_template(argc, argv);
    if (subcmd == "export-xsel2") return cmd_export_xsel2(argc, argv);
    if (subcmd == "export-schema") return cmd_export_schema(argc, argv);
    if (subcmd == "export-selectors") return cmd_export_selectors(argc, argv);
    if (subcmd == "inspect") return cmd_inspect(argc, argv);
    if (subcmd == "context") return cmd_context(argc, argv);
    if (subcmd == "presets") return cmd_presets(argc, argv);
    if (subcmd == "completions") return cmd_completions(argc, argv);
#ifdef EIDOS_HAS_CSS_SIGNATURES
    if (subcmd == "css") return cmd_css(argc, argv);
#endif

    std::cerr << "Error: unknown subcommand '" << subcmd << "'\n";
    static constexpr std::array<std::string_view, 15> kSubcommands = {
        "run", "fit", "extract", "bind", "distill", "template",
        "export-xsel2", "export-schema", "export-selectors", "inspect", "context", "presets", "css", "completions", "help"
    };
    const std::string_view hint = suggest_closest(subcmd, kSubcommands, 3);
    if (!hint.empty()) {
        std::cerr << "Did you mean '" << hint << "'?\n";
    }
    std::cerr << "Run 'eidos --help' to see available commands.\n";
    return 1;
}
