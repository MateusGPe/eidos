#pragma once

#include "cli_help.hpp"
#include "cli_io.hpp"
#include "cli_options.hpp"
#include "cli_presets.hpp"

#include <iostream>
#include <string>
#include <string_view>

namespace eidos_cli {

inline void print_preset_list() {
    std::cout << "Built-in presets (pass via --preset <name>):\n\n";
    for (const auto &p : all_presets()) {
        std::cout << "  " << p.name;
        const size_t pad = (p.name.size() < 12) ? (12 - p.name.size()) : 1;
        std::cout << std::string(pad, ' ') << p.description << "\n";
        std::cout << "              commands: " << p.summary_commands << "\n";
    }
    std::cout << "\nInspect details with: eidos presets show <name> [--format json]\n";
}

inline void print_preset_flags_section(std::string_view label, const std::vector<std::string> &flags) {
    std::cout << "  " << label << ": ";
    if (flags.empty()) {
        std::cout << "(defaults)\n";
        return;
    }
    for (size_t i = 0; i < flags.size(); ++i) {
        if (i > 0) std::cout << " ";
        std::cout << flags[i];
    }
    std::cout << "\n";
}

inline int cmd_presets(int argc, char **argv) {
    if (argc < 3) {
        print_preset_list();
        return 0;
    }
    const std::string_view action = argv[2];
    if (action == "-h" || action == "--help") {
        print_help_presets();
        return 0;
    }
    if (action == "list") {
        print_preset_list();
        return 0;
    }
    if (action != "show") {
        std::cerr << "Error: unknown 'eidos presets' action '" << action
                  << "' (expected 'list' or 'show')\n";
        return 1;
    }

    std::string preset_name;
    std::string format = "text";
    for (int i = 3; i < argc; ++i) {
        const ParsedFlag pf = split_flag_eq(argv[i]);
        const std::string_view arg = pf.name;
        if (arg == "-h" || arg == "--help") {
            print_help_presets();
            return 0;
        } else if (arg == "--format") {
            std::string_view val;
            if (!take_flag_value(i, argc, argv, pf, val)) return 1;
            if (val != "text" && val != "json") {
                std::cerr << "Error: unknown format '" << val
                          << "' (expected text or json)\n";
                return 1;
            }
            format = std::string(val);
        } else if (arg.starts_with("-")) {
            print_unknown_option_error(argv[i], {}, "presets");
            return 1;
        } else if (preset_name.empty()) {
            preset_name = std::string(argv[i]);
        } else {
            std::cerr << "Error: unexpected positional argument '" << argv[i] << "'\n";
            return 1;
        }
    }

    if (preset_name.empty()) {
        std::cerr << "Error: 'eidos presets show' requires a preset name\n";
        std::cerr << "Run 'eidos presets' to list available built-in presets.\n";
        return 1;
    }
    const PresetSpec *p = find_preset(preset_name);
    if (!p) {
        print_unknown_preset_error(preset_name);
        return 1;
    }

    if (format == "json") {
        std::cout << pretty_print_json(format_preset_json(*p)) << "\n";
        return 0;
    }

    std::cout << "Preset: " << p->name << "\n";
    std::cout << "Description: " << p->description << "\n";
    std::cout << "Commands: " << p->summary_commands << "\n";
    std::cout << "\nEquivalent flags:\n";
    print_preset_flags_section("fit/run", preset_fit_flags(*p));
    print_preset_flags_section("extract", preset_extract_flags(*p));
    print_preset_flags_section("distill", preset_distill_flags(*p));
    if (p->css_canonicalize) {
        std::cout << "  inspect: --css-canonicalize\n";
    } else {
        std::cout << "  inspect: (defaults)\n";
    }
    return 0;
}

} // namespace eidos_cli
