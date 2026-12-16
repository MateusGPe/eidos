---
title: Toolkit & Language Packs
description: Architecture and step-by-step manual for authoring, registering, and testing new CSS ToolkitPack and LanguagePack modules.
---

Eidos isolates framework-specific CSS heuristics (`ToolkitPack`) and natural-language / locale cues (`LanguagePack`) into self-contained, zero-copy `constexpr` header packs under `src/packs/`.

- **Built-in toolkits**: `css_frameworks` (Tailwind, Bootstrap, MUI/Joy UI, Ant Design, Bulma, E-Commerce CMS, Atomic CSS), `css_in_js`, `core_web`
- **Built-in languages (default active)**: `en`, `pt`, `currency_global`
- **Built-in languages (opt-in)**: `es`, `fr`, `de`, `ja`, `zh`, `ar` (compiled in and discoverable via `eidos_pack_language_id()` / `eidos.available_languages()`)

Users can select active packs at runtime via `RuntimeContext` (`toolkits` / `languages`) without losing their own custom additions or overrides, or disable individual packs at compile time via CMake (`EIDOS_ENABLE_PACK_*`).

---

## Architecture Overview

1. **Descriptors (`src/packs/pack_types.hpp`)**:
   - `ToolkitPack`: `id`, `uint32_t bit`, and `std::span<const std::string_view>` slices for `generic_classes`, `utility_class_prefixes`, `non_semantic_class_prefixes`, `non_semantic_exact_classes`, `transient_state_classes`, `transient_state_class_prefixes`, `transient_state_class_substrings`, `css_short_semantic_tokens`, `css_semantic_prefixes`, `css_hash_prefixes`, `analytics_attr_prefixes`, and `plumbing_exact_attrs`.
   - `LanguagePack`: `id`, `uint32_t bit`, and `std::span` slices for `currency_prefixes`, `purchase_cues`, `non_price_number_exclusions`, `tag_slot_names`, `type_slot_names`, `default_slot_name`, and `css_semantic_bigrams`.
2. **Compile-Time Bitmask Dispatch (`src/packs/pack_dispatch.hpp`)**:
   - `ToolkitDispatcher<Packs...>` uses C++20 fold expressions gated by `uint32_t toolkit_mask` (`(mask & Packs::bit) != 0`) so hot-path helpers (`strip_variants`, `is_utility_class`, `is_known_hash`) inline with zero virtual calls or heap allocations.
3. **Zero-Copy Context Compilation (`src/context/runtime_context.cpp`)**:
   - `CompiledContext::compile()` references static `.rodata` `std::string_view`s directly from selected packs, merges user `ListLayer` / `MapLayer` customizations deterministically, and builds `SortedExactSet` / `BucketedPrefixSet` lookup structures.

---

## Step-by-Step: Adding a New CSS Toolkit Pack

The example below walks through adding a hypothetical `bootstrap` toolkit pack.

### Step 1: Create `src/packs/toolkits/<name>.hpp`

Create `src/packs/toolkits/bootstrap.hpp` with:
- A unique `id` (`constexpr std::string_view`)
- A unique power-of-two `bit` (`1u << N`, not colliding with existing packs: `css_frameworks = 1u << 0`, `css_in_js = 1u << 1`, `core_web = 1u << 2`)
- Static `constexpr std::array<std::string_view, ...>` tables in `.rodata`
- `strip_variants`, `is_utility_class`, and `is_known_hash` static inline methods
- `static constexpr ToolkitPack descriptor() noexcept`

```cpp
#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct BootstrapPack {
    static constexpr std::string_view id = "bootstrap";
    static constexpr uint32_t bit = 1u << 3;

    static constexpr std::array<std::string_view, 4> kGenericClasses = {
        "container", "row", "col", "card"
    };

    static constexpr std::array<std::string_view, 4> kUtilityClassPrefixes = {
        "d-", "mt-", "mb-", "px-"
    };

    static constexpr std::array<std::string_view, 3> kCssSemanticPrefixes = {
        "btn", "nav", "col-"
    };

    static constexpr ToolkitPack descriptor() noexcept {
        return ToolkitPack{
            .id = id,
            .bit = bit,
            .generic_classes = kGenericClasses,
            .utility_class_prefixes = kUtilityClassPrefixes,
            .css_semantic_prefixes = kCssSemanticPrefixes,
        };
    }

    static inline std::string_view strip_variants(std::string_view cls) noexcept {
        return cls;
    }

    static inline bool is_utility_class(std::string_view lower_cls) noexcept {
        for (std::string_view p : kUtilityClassPrefixes) {
            if (lower_cls.starts_with(p)) return true;
        }
        return false;
    }

    static inline bool is_known_hash(std::string_view) noexcept {
        return false;
    }
};

} // namespace eidos::packs
```

> [!IMPORTANT]
> `is_utility_class(std::string_view lower_cls)` receives an already ASCII-lowercased token on the hot path—keep all prefix comparisons lowercase and avoid heap allocations or locale-dependent `std::tolower`.

### Step 2: Add the CMake Compile-Time Toggle

1. In `cmake/Options.cmake`, add the option:
   ```cmake
   option(EIDOS_ENABLE_PACK_BOOTSTRAP "Enable built-in Bootstrap CSS toolkit pack" ON)
   ```
2. In `CMakeLists.txt`, forward the compile definition alongside the other `EIDOS_PACK_*` definitions:
   ```cmake
   target_compile_definitions(eidos PRIVATE
     ...
     EIDOS_PACK_BOOTSTRAP=$<BOOL:${EIDOS_ENABLE_PACK_BOOTSTRAP}>
   )
   ```

### Step 3: Wire Dispatch & Registry

1. **`src/packs/pack_dispatch.hpp`**:
   - Default-define `#ifndef EIDOS_PACK_BOOTSTRAP` to `1` and conditionally `#include "packs/toolkits/bootstrap.hpp"`.
   - Append `BootstrapPack` to `ActivePackList` using `PackList::append<BootstrapPack>` and update `ActiveToolkitDispatcher` to use the final `ActivePackList<N>`.
2. **`src/packs/pack_registry.cpp`**:
   - Conditionally `#include "packs/toolkits/bootstrap.hpp"`.
   - Add `BootstrapPack::descriptor()` to `kToolkits` and `BootstrapPack::id` to `kDefaultToolkitIds` (guarded by `#if EIDOS_PACK_BOOTSTRAP`).
   - Because `eidos_pack_toolkit_count()` and `eidos_pack_toolkit_id()` read directly from `kDefaultToolkitIds`, C ABI, Python (`eidos.available_toolkits()`), and WASM (`availableToolkits()`) automatically discover the new pack.

> [!NOTE]
> If the new pack should be opt-in rather than enabled by default, keep it in `kToolkits` (for `find_toolkit_pack` / `compute_toolkit_mask`) and `eidos_pack_toolkit_*` discovery as needed, while omitting it from `default_toolkit_ids()` if you don't want it active in the default `RuntimeContext`.

### Step 4: Add Tests & Verify Benchmarks

1. **Catch2 (`tests/test_packs.cpp`)**:
   - Verify `find_toolkit_pack("bootstrap")` and `compute_toolkit_mask({"bootstrap"})`.
   - Verify `RuntimeContext` loads `"toolkits": ["bootstrap"]`, populates expected `CompiledContext` sets, and preserves user `add_list_item` / `set_map_entry` customizations when switching toolkits.
2. **C ABI (`tests/test_c_abi.c`)**:
   - Verify `eidos_pack_toolkit_count()` / `eidos_pack_toolkit_id()` include `"bootstrap"` when enabled.
3. **Verification Gates**:
   ```bash
   cmake --build build --parallel && ctest --test-dir build --output-on-failure
   cmake --build build-asan --parallel && ctest --test-dir build-asan --output-on-failure
   ./build-release/eidos_bench
   ```

---

## Adding a New Language Pack (`LanguagePack`)

Language packs follow the same pattern under `src/packs/lang/<iso>.hpp`:

1. Define a struct (e.g. `LangEsPack` with `id = "es"`, `bit = 1u << 3`) providing `constexpr` arrays for `currency_prefixes`, `purchase_cues`, `non_price_number_exclusions`, `tag_slot_names`, `type_slot_names`, `default_slot_name`, and `css_semantic_bigrams`, plus `static constexpr LanguagePack descriptor() noexcept`.
2. Add `EIDOS_ENABLE_PACK_LANG_ES` in `cmake/Options.cmake` and `EIDOS_PACK_LANG_ES` in `CMakeLists.txt`.
3. Register `<Pack>::descriptor()` in `kLanguages` (and `<Pack>::id` in `kDefaultLanguageIds` if it should be active by default) inside `src/packs/pack_registry.cpp`. Because `eidos_pack_language_count()` and `eidos_pack_language_id()` read from `kLanguages`, opt-in packs are still discoverable at runtime.
4. Add unit tests in `tests/test_packs.cpp` and verify `eidos.available_languages()` / C ABI discovery.

---

## Authoring Checklist & Invariants

- **Strict Determinism**: Never use `std::unordered_map` or `std::unordered_set`; store fixed `uint32_t` bitmasks and sorted/constexpr arrays.
- **Zero-Copy Lifetimes**: All `std::string_view` entries in `ToolkitPack` and `LanguagePack` must point to static `constexpr` `.rodata` literals.
- **NUL-Terminated IDs**: `id` must be a string literal (NUL-terminated) because `eidos_pack_toolkit_id()` / `eidos_pack_language_id()` return `id.data()` as `const char *`.
- **Zero Compiler Warnings**: All headers must compile cleanly with `-Wall -Wextra -Wpedantic` across C++20, Python nanobind, and Emscripten WASM targets.
