#pragma once

#include "cli_help.hpp"

#include <iostream>
#include <string_view>

namespace eidos_cli {

inline int cmd_completions(int argc, char **argv) {
    if (argc < 3) {
        std::cerr << "Error: 'completions' requires a shell name: bash, zsh, or fish\n";
        std::cerr << "Try 'eidos completions --help' for more information.\n";
        return 1;
    }
    const std::string_view shell = argv[2];
    if (shell == "-h" || shell == "--help") {
        print_help_completions();
        return 0;
    }
    if (shell == "bash") {
        std::cout << R"BASH(# eidos bash completion
_eidos_completions() {
    local cur prev words cword
    cur="${COMP_WORDS[COMP_CWORD]}"
    prev="${COMP_WORDS[COMP_CWORD-1]}"
    local cmds="run fit extract bind distill template export-xsel2 export-schema export-selectors inspect context presets css completions help"

    if [[ ${COMP_CWORD} -eq 1 ]]; then
        COMPREPLY=( $(compgen -W "${cmds} -h --help -V --version" -- "${cur}") )
        return 0
    fi

    local subcmd="${COMP_WORDS[1]}"
    case "${subcmd}" in
        fit)
            COMPREPLY=( $(compgen -W "-o --output --preset --seed --labeled-seed --similarity --simhash-hamming --min-entropy --keep-hashed-classes --mode --top-k --all-regions --iterative-full-page --keep-all-attrs --pretty --compact -q --quiet -v --verbose --context --context-replace --context-set --context-add --css-canonicalize --css --css-store --css-base-dir --css-resolve-links --help --help-all" -- "${cur}") )
            ;;
        run)
            COMPREPLY=( $(compgen -W "--on --preset --save-model --save-selectors --xpath -o --output --format --pretty --compact --normalize --base-url --seed --labeled-seed --mode --top-k --all-regions --iterative-full-page -q --quiet -v --verbose --help --help-all" -- "${cur}") )
            ;;
        extract)
            COMPREPLY=( $(compgen -W "-m --model -o --output --preset --format --pretty --compact --normalize --base-url --diagnostics --strict --min-fill-rate --min-type-conformance --max-simhash-hamming --min-records --max-cardinality-drop -q --quiet -v --verbose --css-canonicalize --css --css-store --help" -- "${cur}") )
            ;;
        bind)
            COMPREPLY=( $(compgen -W "-m --model --map -o --output --pretty --compact --help" -- "${cur}") )
            ;;
        distill)
            COMPREPLY=( $(compgen -W "-o --output --preset --format --top-k --max-instances --max-text --max-bytes --keep-hashed-classes --context --context-set --css-canonicalize --css --help" -- "${cur}") )
            ;;
        template)
            COMPREPLY=( $(compgen -W "-m --model --dialect -o --output --help" -- "${cur}") )
            ;;
        export-xsel2)
            COMPREPLY=( $(compgen -W "-m --model -o --output --help" -- "${cur}") )
            ;;
        export-schema)
            COMPREPLY=( $(compgen -W "-m --model --format -o --output --help" -- "${cur}") )
            ;;
        export-selectors)
            COMPREPLY=( $(compgen -W "-m --model --preset --format --xpath --pretty --compact -o --output --help" -- "${cur}") )
            ;;
        inspect)
            COMPREPLY=( $(compgen -W "-m --model -o --output --preset --css-canonicalize --css --css-store --help" -- "${cur}") )
            ;;
        presets)
            if [[ ${COMP_CWORD} -eq 2 ]]; then
                COMPREPLY=( $(compgen -W "list show" -- "${cur}") )
            elif [[ "${COMP_WORDS[2]}" == "show" && ${COMP_CWORD} -eq 3 ]]; then
                COMPREPLY=( $(compgen -W "default catalog article full-page resilient strict minimal research --format" -- "${cur}") )
            else
                COMPREPLY=( $(compgen -W "--format --help" -- "${cur}") )
            fi
            ;;
        context)
            if [[ ${COMP_CWORD} -eq 2 ]]; then
                COMPREPLY=( $(compgen -W "defaults merge" -- "${cur}") )
            else
                COMPREPLY=( $(compgen -W "--context --context-replace --context-set --context-add -o --output --pretty --compact --help" -- "${cur}") )
            fi
            ;;
        css)
            if [[ ${COMP_CWORD} -eq 2 ]]; then
                COMPREPLY=( $(compgen -W "analyze match" -- "${cur}") )
            else
                COMPREPLY=( $(compgen -W "--css --base-dir --resolve-links --import --signatures --export -o --min-jaccard --max-hamming --no-inline --no-minified --format --help" -- "${cur}") )
            fi
            ;;
        completions)
            COMPREPLY=( $(compgen -W "bash zsh fish" -- "${cur}") )
            ;;
        help)
            COMPREPLY=( $(compgen -W "${cmds}" -- "${cur}") )
            ;;
    esac
}
complete -o default -F _eidos_completions eidos
)BASH";
        return 0;
    }
    if (shell == "zsh") {
        std::cout << R"ZSH(#compdef eidos

_eidos() {
    local -a commands
    commands=(
        'run:One-shot induce and extract from HTML'
        'fit:Induce a reusable extraction schema (rules.json)'
        'extract:Extract structured records using a model'
        'bind:Rename slots and set required flags'
        'distill:Emit a token-minimized HTML or JSON digest'
        'template:Emit a Jinja2 or Mustache HTML template'
        'export-xsel2:Export a runnable xsel2 DSL pipeline'
        'export-schema:Compile schema to JSON Schema, Pydantic, or TypeScript'
        'export-selectors:Export stable CSS classes and recommended selectors'
        'inspect:Render a visual HTML debug overlay'
        'context:Inspect or merge RuntimeContext JSON'
        'presets:List and inspect built-in option presets'
        'css:Analyze CSS property signatures'
        'completions:Generate shell tab-completion scripts'
        'help:Show help for a command'
    )

    if (( CURRENT == 2 )); then
        _describe 'command' commands
        return
    fi

    case "$words[2]" in
        completions)
            _values 'shell' bash zsh fish
            ;;
        context)
            _values 'action' defaults merge
            ;;
        presets)
            _values 'action' list show
            ;;
        css)
            _values 'action' analyze match
            ;;
        *)
            _files
            ;;
    esac
}

compdef _eidos eidos
)ZSH";
        return 0;
    }
    if (shell == "fish") {
        std::cout << R"FISH(# eidos fish completion
set -l eidos_cmds run fit extract bind distill template export-xsel2 export-schema export-selectors inspect context presets css completions help
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "run" -d "One-shot induce + extract"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "fit" -d "Induce extraction schema"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "extract" -d "Extract structured records"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "bind" -d "Rename and bind model slots"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "distill" -d "Emit structural digest"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "template" -d "Emit Jinja2/Mustache template"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "export-xsel2" -d "Export xsel2 DSL pipeline"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "export-schema" -d "Export JSON Schema/Pydantic/TS"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "export-selectors" -d "Export classes & selectors"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "inspect" -d "Render visual debug overlay"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "context" -d "Inspect or merge RuntimeContext"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "presets" -d "List or inspect built-in presets"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "css" -d "Analyze CSS signatures"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "completions" -d "Generate shell completions"
complete -c eidos -f -n "not __fish_seen_subcommand_from $eidos_cmds" -a "help" -d "Show help"
complete -c eidos -f -n "__fish_seen_subcommand_from completions" -a "bash zsh fish"
complete -c eidos -f -n "__fish_seen_subcommand_from context" -a "defaults merge"
complete -c eidos -f -n "__fish_seen_subcommand_from css" -a "analyze match"
)FISH";
        return 0;
    }
    std::cerr << "Error: unknown shell '" << shell << "' (expected bash, zsh, or fish)\n";
    return 1;
}

} // namespace eidos_cli
