#include "eidos.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct ModelDeleter {
    void operator()(eidos_model_t *m) const noexcept { eidos_free_model(m); }
};
struct StringDeleter {
    void operator()(char *s) const noexcept { eidos_free_string(s); }
};
using UniqueModel = std::unique_ptr<eidos_model_t, ModelDeleter>;
using UniqueCString = std::unique_ptr<char, StringDeleter>;

bool read_file_bytes(const std::string &path, std::string &out) {
    if (path == "-") {
        std::ostringstream ss;
        ss << std::cin.rdbuf();
        out = ss.str();
        return true;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        return false;
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    out = ss.str();
    return true;
}

bool write_file_bytes(const std::string &path, std::string_view content) {
    std::ofstream ofs(path, std::ios::binary);
    if (!ofs.is_open()) {
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    return ofs.good();
}

void print_usage() {
    std::cout
        << "Usage:\n"
        << "  eidos fit <html1> [html2 ...] [-o <rules.json>] [--seed <str> ...]\n"
        << "            [--similarity <f>] [--simhash-hamming <n>] [--min-entropy <f>] [--keep-hashed-classes]\n"
        << "  eidos extract --model <rules.json> <html_file|->\n"
        << "  eidos template --model <rules.json> [--dialect jinja2|mustache]\n"
        << "  eidos export-xsel2 --model <rules.json>\n";
}

UniqueModel load_model_from_file(const std::string &model_path) {
    std::string rules;
    if (!read_file_bytes(model_path, rules)) {
        std::cerr << "Error: cannot read model file '" << model_path << "'\n";
        return nullptr;
    }
    UniqueModel model(eidos_load_rules_json(rules.data(), rules.size()));
    if (!model) {
        std::cerr << "Error: invalid rules JSON in '" << model_path << "'\n";
        return nullptr;
    }
    return model;
}

int cmd_fit(int argc, char **argv) {
    eidos_config_t cfg = eidos_default_config();
    std::string out_path;
    std::vector<std::string> html_files;
    std::vector<std::string> seed_storage;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "-o" || arg == "--output") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            out_path = argv[++i];
        } else if (arg == "--seed") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --seed\n";
                return 1;
            }
            seed_storage.emplace_back(argv[++i]);
        } else if (arg == "--similarity") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --similarity\n";
                return 1;
            }
            cfg.similarity_threshold = std::strtof(argv[++i], nullptr);
        } else if (arg == "--simhash-hamming") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --simhash-hamming\n";
                return 1;
            }
            cfg.simhash_max_hamming = static_cast<uint8_t>(std::strtoul(argv[++i], nullptr, 10));
        } else if (arg == "--min-entropy") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --min-entropy\n";
                return 1;
            }
            cfg.min_slot_entropy = std::strtof(argv[++i], nullptr);
        } else if (arg == "--keep-hashed-classes") {
            cfg.ignore_hashed_classes = false;
        } else if (arg == "-h" || arg == "--help") {
            print_usage();
            return 0;
        } else if (arg.starts_with("-")) {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        } else {
            html_files.emplace_back(arg);
        }
    }

    if (html_files.empty()) {
        std::cerr << "Error: at least one HTML input file is required for 'fit'\n";
        return 1;
    }

    std::vector<std::string> contents;
    contents.reserve(html_files.size());
    for (const auto &path : html_files) {
        std::string buf;
        if (!read_file_bytes(path, buf)) {
            std::cerr << "Error: cannot read HTML file '" << path << "'\n";
            return 1;
        }
        contents.push_back(std::move(buf));
    }

    std::vector<const char *> ptrs;
    std::vector<size_t> lens;
    ptrs.reserve(contents.size());
    lens.reserve(contents.size());
    for (const auto &s : contents) {
        ptrs.push_back(s.data());
        lens.push_back(s.size());
    }

    std::vector<const char *> seed_ptrs;
    seed_ptrs.reserve(seed_storage.size());
    for (const auto &s : seed_storage) {
        seed_ptrs.push_back(s.c_str());
    }
    cfg.wanted_seeds = seed_ptrs.empty() ? nullptr : seed_ptrs.data();
    cfg.wanted_seeds_count = seed_ptrs.size();

    UniqueModel model(eidos_fit_html(ptrs.data(), lens.data(), ptrs.size(), &cfg));
    if (!model) {
        std::cerr << "Error: failed to induce schema from provided HTML document(s)\n";
        return 1;
    }

    UniqueCString rules(eidos_save_rules_json(model.get()));
    if (!rules) {
        std::cerr << "Error: failed to serialize induced model\n";
        return 1;
    }

    if (out_path.empty()) {
        std::cout << rules.get() << "\n";
    } else if (!write_file_bytes(out_path, rules.get())) {
        std::cerr << "Error: failed to write rules to '" << out_path << "'\n";
        return 1;
    }
    return 0;
}

int cmd_extract(int argc, char **argv) {
    std::string model_path;
    std::string html_path;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--model" || arg == "-m") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            model_path = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            print_usage();
            return 0;
        } else if (arg.starts_with("-") && arg != "-") {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        } else {
            html_path = std::string(arg);
        }
    }

    if (model_path.empty() || html_path.empty()) {
        std::cerr << "Error: 'extract' requires --model <rules.json> and <html_file|->\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) {
        return 1;
    }

    std::string html;
    if (!read_file_bytes(html_path, html)) {
        std::cerr << "Error: cannot read HTML file '" << html_path << "'\n";
        return 1;
    }

    UniqueCString json_out(eidos_extract_html_json(model.get(), html.data(), html.size()));
    if (!json_out) {
        std::cerr << "Error: extraction failed\n";
        return 1;
    }
    std::cout << json_out.get() << "\n";
    return 0;
}

int cmd_template(int argc, char **argv) {
    std::string model_path;
    eidos_template_dialect_t dialect = EIDOS_TEMPLATE_JINJA2;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--model" || arg == "-m") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            model_path = argv[++i];
        } else if (arg == "--dialect") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for --dialect\n";
                return 1;
            }
            const std::string_view d = argv[++i];
            if (d == "jinja2") {
                dialect = EIDOS_TEMPLATE_JINJA2;
            } else if (d == "mustache") {
                dialect = EIDOS_TEMPLATE_MUSTACHE;
            } else {
                std::cerr << "Error: unknown dialect '" << d << "' (expected jinja2 or mustache)\n";
                return 1;
            }
        } else if (arg == "-h" || arg == "--help") {
            print_usage();
            return 0;
        } else {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'template' requires --model <rules.json>\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) {
        return 1;
    }

    UniqueCString tmpl(eidos_emit_template(model.get(), dialect));
    if (!tmpl) {
        std::cerr << "Error: failed to emit template\n";
        return 1;
    }
    std::cout << tmpl.get();
    return 0;
}

int cmd_export_xsel2(int argc, char **argv) {
    std::string model_path;

    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--model" || arg == "-m") {
            if (i + 1 >= argc) {
                std::cerr << "Error: missing argument for " << arg << "\n";
                return 1;
            }
            model_path = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            print_usage();
            return 0;
        } else {
            std::cerr << "Error: unknown option '" << arg << "'\n";
            return 1;
        }
    }

    if (model_path.empty()) {
        std::cerr << "Error: 'export-xsel2' requires --model <rules.json>\n";
        return 1;
    }

    UniqueModel model = load_model_from_file(model_path);
    if (!model) {
        return 1;
    }

    UniqueCString dsl(eidos_export_xsel2_spec(model.get()));
    if (!dsl) {
        std::cerr << "Error: failed to export xsel2 spec\n";
        return 1;
    }
    std::cout << dsl.get();
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        print_usage();
        return 1;
    }
    const std::string_view subcmd = argv[1];
    if (subcmd == "-h" || subcmd == "--help") {
        print_usage();
        return 0;
    }
    if (subcmd == "fit") {
        return cmd_fit(argc, argv);
    }
    if (subcmd == "extract") {
        return cmd_extract(argc, argv);
    }
    if (subcmd == "template") {
        return cmd_template(argc, argv);
    }
    if (subcmd == "export-xsel2") {
        return cmd_export_xsel2(argc, argv);
    }
    std::cerr << "Error: unknown subcommand '" << subcmd << "'\n";
    print_usage();
    return 1;
}
