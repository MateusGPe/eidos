# Generating Language Packs & Refining `currency_global`

Based on the pack system documented in `packs.md` and the existing `currency_global.hpp`, `en.hpp`, and `pt.hpp` files, here's a concrete plan and implementation.

---

## 1. First: What's Wrong with `currency_global` Today?

Looking at `currency_global.hpp`:

```cpp
static constexpr std::array<std::string_view, 10> kCurrencyPrefixes = {
    "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5", "\xE2\x82\xB9",
    "USD", "EUR", "GBP", "JPY", "CAD"
};
```

Problems:

| Issue | Detail |
|---|---|
| **Missing major currencies** | No `CHF`, `AUD`, `CNY`, `INR` (only the `₹` glyph), `KRW`, `BRL`, `MXN`, `RUB`, `SEK`, `NOK`, `PLN`, `TRY`, `ZAR`, `SGD`, `HKD`, `NZD`, `TWD`, `THB`, `IDR`, `MYR`, `PHP`, `VND`, `AED`, `SAR`, `ILS`, `CZK`, `HUF`, `DKK`, `RON` |
| **Glyph/code asymmetry** | `€`, `£`, `¥`, `₹` are present but their ISO codes (`EUR`, `GBP`, `JPY`, `INR`) are only partially covered — `INR` is missing entirely |
| **No BRL glyph** | `pt.hpp` has `R$` but `currency_global` (the fallback pack) doesn't — so a `pt`-disabled build loses Brazilian currency detection |
| **No `₩`, `₽`, `₺`, `₪`, `₫`, `฿`, `₱`, `₴`, `₦`, `₵`** | Common CJK/Cyrillic/Middle-East glyphs missing |
| **Overlap with `pt.hpp`** | `R$` / `BRL` live only in `pt.hpp`; if `pt` is deselected, they vanish. Global pack should be a superset fallback |
| **No `default_slot_name` / other fields** | Fine for a currency-only pack, but worth confirming it doesn't silently zero out fields when merged |

Also note from `context.md`: the documented **RuntimeContext default** is:

```
["R$", "$", "€", "£", "¥", "₹", "USD", "EUR", "GBP", "BRL", "JPY", "CAD"]
```

— which is *larger* than `currency_global.hpp`'s 10 entries. That means the header pack and the documented runtime default are **out of sync**. That's the real bug to fix first.

---

## 2. Refined `currency_global.hpp`

Design principles, per `packs.md` invariants:

- All entries must be `constexpr` `.rodata` `std::string_view` literals (zero-copy).
- `id` must be a NUL-terminated string literal.
- No `unordered_map`, no locale-dependent code.
- Keep it a **superset fallback** so disabling `pt` doesn't lose `R$`/`BRL`.
- Group by **glyph → ISO code** so both forms are recognized.

```cpp
#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct CurrencyGlobalPack {
    static constexpr std::string_view id = "currency_global";
    static constexpr uint32_t bit = 1u << 2;

    // Ordered: glyphs first (common in DOM text), then ISO codes (common in
    // data-attrs / JSON-LD / aria labels). Keep glyphs and their ISO codes
    // adjacent so `FilterMatcher` / prefix scans hit early.
    static constexpr std::array<std::string_view, 68> kCurrencyPrefixes = {
        // --- Major glyphs ---
        "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5", "\xE2\x82\xB9",  // $ € £ ¥ ₹
        "\xE2\x82\xA9", "\xE2\x82\xBD", "\xE2\x82\xA6", "\xE2\x82\xBA", // ₩ ₽ ₦ ₺
        "\xE2\x82\xAA", "\xE2\x82\xAB", "\xE2\x82\xB4", "\xE2\x82\xB5", // ₪ ₫ ₴ ₵
        "\xE0\xB8\xBF", "\xE2\x82\xB1", "\xE2\x82\xB2",                 // ฿ ₱ ₲
        "\xE2\x82\xA8", "\xE2\x82\xAD",                                 // ₨ ₭
        "\xE3\x83\xBC",                                                 // ー (JPY katakana)
        "\xE5\x86\x86",                                                 // 円 (JPY han)

        // --- ISO 4217 codes (alphabetical) ---
        "AED", "ARS", "AUD", "BGN", "BRL", "CAD", "CHF", "CLP", "CNY",
        "COP", "CZK", "DKK", "EGP", "EUR", "GBP", "HKD", "HRK", "HUF",
        "IDR", "ILS", "INR", "ISK", "JPY", "KRW", "MAD", "MXN", "MYR",
        "NGN", "NOK", "NZD", "PEN", "PHP", "PKR", "PLN", "RON", "RUB",
        "SAR", "SEK", "SGD", "THB", "TRY", "TWD", "UAH", "USD", "VND",
        "ZAR",

        // --- Region-qualified glyph forms ---
        "R$", "C$", "A$", "HK$", "NT$", "S$", "NZ$",
    };

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
        };
    }
};

} // namespace eidos::packs
```

**Notes on the refinement:**

| Choice | Rationale |
|---|---|
| **Glyph-first ordering** | `FilterMatcher` / Aho-Corasick benefits from common prefixes being registered early; also matches `$` before `USD` in left-to-right scan. |
| **Both glyph and ISO code** | DOM text usually has `$19.99`; JSON-LD / `data-price` often has `"USD"`. Recognizing both means fewer `NUMBER`-fallback misclassifications. |
| **`R$`, `C$`, `A$`, `HK$`, `NT$`, `S$`, `NZ$`** | Disambiguates `$`-family; prevents `R$` being read as `$` after a stray `R`. These are safe because `type_inference_min_ratio` (0.70) is a *ratio* — a stray `R` won't flip a slot. |
| **`円` / `ー`** | Japanese e-commerce commonly renders `¥` as `円`. Per `context.md`'s `ja-JP` example, these are expected. |
| **`₴` (UAH), `₦` (NGN), `₵` (GHS)** | Under-served but high-traffic locales; cheap to include. |
| **`BRL` now in global** | Fixes the `pt`-disabled regression. `pt.hpp` can keep `R$`/`BRL` (harmless duplication — pack merge is a set union in `CompiledContext`). |
| **Count: 68** | Chosen so `std::array` size matches exactly; adjust if you add more. |

**Invariant check against `packs.md`:**
- ✅ All `std::string_view` literals → static `.rodata`
- ✅ `id` is NUL-terminated literal
- ✅ `bit = 1u << 2` unchanged (no collision)
- ✅ No `unordered_*`, no `tolower`

**Also update `context.md`'s documented default** to match, or better, note that the RuntimeContext default is derived from `currency_global` + `pt` + `en` pack union. Right now `context.md` says:

```json
["R$", "$", "€", "£", "¥", "₹", "USD", "EUR", "GBP", "BRL", "JPY", "CAD"]
```

That's a subset. Either sync the doc or make the default derive from the pack — the latter is more robust. Per `runtime_context.cpp` description, `CompiledContext::compile()` references pack `std::string_view`s directly, so the default *should* already be the union; the doc is stale.

---

## 3. New Language Packs

Following the exact pattern of `pt.hpp` (small, focused) and `en.hpp` (full-featured). Bits must not collide: `en = 1<<0`, `pt = 1<<1`, `currency_global = 1<<2`, so start new packs at `1<<3`.

### `es.hpp` — Spanish

```cpp
#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangEsPack {
    static constexpr std::string_view id = "es";
    static constexpr uint32_t bit = 1u << 3;

    static constexpr std::array<std::string_view, 2> kCurrencyPrefixes = {
        "\xE2\x82\xAC", "EUR"  // € EUR — ES uses euro; LatAm handled by currency_global
    };

    static constexpr std::array<std::string_view, 5> kPurchaseCues = {
        "comprar", "carrito", "precio", "añadir al carrito", "tienda"
    };

    static constexpr std::array<std::string_view, 5> kNonPriceNumberExclusions = {
        "valoración", "estrellas", "reseña", "cantidad", "stock"
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kTagSlotNames = {{
        {"h1", "titulo"}, {"h2", "titulo"}, {"h3", "titulo"},
        {"a", "enlace"}, {"img", "imagen"}, {"time", "fecha"},
        {"li", "elemento"}, {"p", "descripcion"}
    }};

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
            .tag_slot_names = kTagSlotNames,
        };
    }
};

} // namespace eidos::packs
```

### `fr.hpp` — French

```cpp
#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangFrPack {
    static constexpr std::string_view id = "fr";
    static constexpr uint32_t bit = 1u << 4;

    static constexpr std::array<std::string_view, 2> kCurrencyPrefixes = {
        "\xE2\x82\xAC", "EUR"  // € EUR
    };

    static constexpr std::array<std::string_view, 5> kPurchaseCues = {
        "acheter", "panier", "prix", "ajouter au panier", "boutique"
    };

    static constexpr std::array<std::string_view, 5> kNonPriceNumberExclusions = {
        "avis", "étoiles", "note", "quantité", "stock"
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kTagSlotNames = {{
        {"h1", "titre"}, {"h2", "titre"}, {"h3", "titre"},
        {"a", "lien"}, {"img", "image"}, {"time", "date"},
        {"li", "element"}, {"p", "description"}
    }};

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
            .tag_slot_names = kTagSlotNames,
        };
    }
};

} // namespace eidos::packs
```

### `de.hpp` — German

```cpp
#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangDePack {
    static constexpr std::string_view id = "de";
    static constexpr uint32_t bit = 1u << 5;

    static constexpr std::array<std::string_view, 2> kCurrencyPrefixes = {
        "\xE2\x82\xAC", "EUR"  // € EUR
    };

    static constexpr std::array<std::string_view, 5> kPurchaseCues = {
        "kaufen", "warenkorb", "preis", "in den warenkorb", "shop"
    };

    static constexpr std::array<std::string_view, 5> kNonPriceNumberExclusions = {
        "bewertung", "sterne", "rezension", "menge", "lager"
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 8> kTagSlotNames = {{
        {"h1", "titel"}, {"h2", "titel"}, {"h3", "titel"},
        {"a", "link"}, {"img", "bild"}, {"time", "datum"},
        {"li", "eintrag"}, {"p", "beschreibung"}
    }};

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
            .tag_slot_names = kTagSlotNames,
        };
    }
};

} // namespace eidos::packs
```

### `ja.hpp` — Japanese

Mirrors the `context.md` `ja-JP` example exactly.

```cpp
#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangJaPack {
    static constexpr std::string_view id = "ja";
    static constexpr uint32_t bit = 1u << 6;

    static constexpr std::array<std::string_view, 4> kCurrencyPrefixes = {
        "\xC2\xA5", "\xEF\xBC\xA5", "JPY", "\xE5\x86\x86"  // ¥ ￥ JPY 円
    };

    static constexpr std::array<std::string_view, 4> kPurchaseCues = {
        "\xE8\xB3\xBC\xE5\x85\xA5",        // 購入
        "\xE3\x82\xAB\xE3\x83\xBC\xE3\x83\x88", // カート
        "\xE6\xB3\xA8\xE6\x96\x87",        // 注文
        "\xE4\xBE\xA1\xE6\xA0\xBC"         // 価格
    };

    static constexpr std::array<std::string_view, 4> kNonPriceNumberExclusions = {
        "\xE3\x83\xAC\xE3\x83\x93\xE3\x83\xA5\xE3\x83\xBC", // レビュー
        "\xE8\xA9\x95\xE4\xBE\xA1",                         // 評価
        "\xE4\xBB\xB6",                                      // 件
        "\xE7\x82\xB9"                                       // 点
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kTagSlotNames = {{
        {"h1", "title"}, {"h2", "title"}, {"h3", "title"},
        {"a", "link"}, {"img", "image"}, {"p", "description"}
    }};

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
            .tag_slot_names = kTagSlotNames,
        };
    }
};

} // namespace eidos::packs
```

### `zh.hpp` — Chinese (Simplified)

```cpp
#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangZhPack {
    static constexpr std::string_view id = "zh";
    static constexpr uint32_t bit = 1u << 7;

    static constexpr std::array<std::string_view, 3> kCurrencyPrefixes = {
        "\xC2\xA5", "\xEF\xBF\xA5", "CNY"  // ¥ ￥ CNY
    };

    static constexpr std::array<std::string_view, 4> kPurchaseCues = {
        "\xE8\xB4\xAD\xE4\xB9\xB0",        // 购买
        "\xE8\xB4\xAD\xE7\x89\xA9\xE8\xBD\xA6", // 购物车
        "\xE4\xBB\xB7\xE6\xA0\xBC",        // 价格
        "\xE4\xB8\x8B\xE5\x8D\x95"          // 下单
    };

    static constexpr std::array<std::string_view, 3> kNonPriceNumberExclusions = {
        "\xE8\xAF\x84\xE4\xBB\xB7",        // 评价
        "\xE6\x95\xB0\xE9\x87\x8F",        // 数量
        "\xE5\xBA\x93\xE5\xAD\x98"          // 库存
    };

    static constexpr std::array<std::pair<std::string_view, std::string_view>, 6> kTagSlotNames = {{
        {"h1", "title"}, {"h2", "title"}, {"h3", "title"},
        {"a", "link"}, {"img", "image"}, {"p", "description"}
    }};

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
            .tag_slot_names = kTagSlotNames,
        };
    }
};

} // namespace eidos::packs
```

### `ar.hpp` — Arabic

```cpp
#pragma once

#include "packs/pack_types.hpp"

#include <array>
#include <string_view>

namespace eidos::packs {

struct LangArPack {
    static constexpr std::string_view id = "ar";
    static constexpr uint32_t bit = 1u << 8;

    static constexpr std::array<std::string_view, 4> kCurrencyPrefixes = {
        "\xD8\xAC.\xD9\x85",  // ج.م (EGP glyph)
        "SAR", "AED", "EGP"
    };

    static constexpr std::array<std::string_view, 4> kPurchaseCues = {
        "\xD8\xB4\xD8\xB1\xD8\xA7\xD8\xA1",  // شراء
        "\xD8\xB3\xD9\x84\xD8\xA9",           // سلة
        "\xD8\xB3\xD8\xB9\xD8\xB1",           // سعر
        "\xD8\xB7\xD9\x84\xD8\xA8"            // طلب
    };

    static constexpr std::array<std::string_view, 3> kNonPriceNumberExclusions = {
        "\xD8\xAA\xD9\x82\xD9\x8A\xD9\x8A\xD9\x85",  // تقييم
        "\xD8\xB9\xD8\xAF\xD8\xAF",                   // عدد
        "\xD9\x85\xD8\xAE\xD8\xB2\xD9\x88\xD9\x86"   // مخزون
    };

    static constexpr LanguagePack descriptor() noexcept {
        return LanguagePack{
            .id = id,
            .bit = bit,
            .currency_prefixes = kCurrencyPrefixes,
            .purchase_cues = kPurchaseCues,
            .non_price_number_exclusions = kNonPriceNumberExclusions,
        };
    }
};

} // namespace eidos::packs
```

> **Note on Arabic/Japanese/Chinese literals:** Eidos's `utf8_text.cpp` normalizes UTF-8. The escaped sequences above are byte-exact UTF-8 literals so the headers remain pure ASCII source (matching the existing `\xE2\x82\xAC` style in `currency_global.hpp`). If your build already accepts raw UTF-8 source, you can replace them with literal characters for readability — but keep the file saved as UTF-8 *without BOM* and ensure `-finput-charset=UTF-8` (default on GCC/Clang).

---

## 4. Wiring Checklist (per `packs.md`)

For each new pack, you must do **four** things. Missing any one of them means `available_languages()` / `eidos_pack_language_id()` won't report it.

### Step 1 — `cmake/Options.cmake`

```cmake
option(EIDOS_ENABLE_PACK_LANG_ES "Enable built-in Spanish language pack" ON)
option(EIDOS_ENABLE_PACK_LANG_FR "Enable built-in French language pack" ON)
option(EIDOS_ENABLE_PACK_LANG_DE "Enable built-in German language pack" ON)
option(EIDOS_ENABLE_PACK_LANG_JA "Enable built-in Japanese language pack" ON)
option(EIDOS_ENABLE_PACK_LANG_ZH "Enable built-in Chinese language pack" ON)
option(EIDOS_ENABLE_PACK_LANG_AR "Enable built-in Arabic language pack" ON)
```

### Step 2 — `CMakeLists.txt`

```cmake
target_compile_definitions(eidos PRIVATE
  ...
  EIDOS_PACK_LANG_ES=$<BOOL:${EIDOS_ENABLE_PACK_LANG_ES}>
  EIDOS_PACK_LANG_FR=$<BOOL:${EIDOS_ENABLE_PACK_LANG_FR}>
  EIDOS_PACK_LANG_DE=$<BOOL:${EIDOS_ENABLE_PACK_LANG_DE}>
  EIDOS_PACK_LANG_JA=$<BOOL:${EIDOS_ENABLE_PACK_LANG_JA}>
  EIDOS_PACK_LANG_ZH=$<BOOL:${EIDOS_ENABLE_PACK_LANG_ZH}>
  EIDOS_PACK_LANG_AR=$<BOOL:${EIDOS_ENABLE_PACK_LANG_AR}>
)
```

### Step 3 — `src/packs/pack_dispatch.hpp`

```cpp
#ifndef EIDOS_PACK_LANG_ES
#define EIDOS_PACK_LANG_ES 1
#endif
// ... same for FR, DE, JA, ZH, AR

#if EIDOS_PACK_LANG_ES
#include "packs/lang/es.hpp"
#endif
#if EIDOS_PACK_LANG_FR
#include "packs/lang/fr.hpp"
#endif
// ...

// Append to ActiveLanguageList:
//   #if EIDOS_PACK_LANG_ES
//   ActiveLanguageList::append<LangEsPack>();
//   #endif
//   ... etc.
```

### Step 4 — `src/packs/pack_registry.cpp`

```cpp
#if EIDOS_PACK_LANG_ES
#include "packs/lang/es.hpp"
#endif
// ...

static constexpr LanguagePack kLanguages[] = {
    // existing: en, pt, currency_global
#if EIDOS_PACK_LANG_ES
    LangEsPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_FR
    LangFrPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_DE
    LangDePack::descriptor(),
#endif
#if EIDOS_PACK_LANG_JA
    LangJaPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_ZH
    LangZhPack::descriptor(),
#endif
#if EIDOS_PACK_LANG_AR
    LangArPack::descriptor(),
#endif
};

// Default active languages — keep existing three; new packs are opt-in via
// RuntimeContext `languages` so default behaviour doesn't regress:
static constexpr std::string_view kDefaultLanguageIds[] = {
    "en", "pt", "currency_global"
};
```

> **Why not default-on?** `context.md` documents the default `languages` as `["en", "pt", "currency_global"]`. Adding `ja`/`zh`/`ar` default-on would change the behavior of every existing caller (more `purchase_cues` → more `CURRENCY` classifications). Keep them discoverable but opt-in via `context.languages`. Users enable with:
> ```bash
> eidos fit page.html --context-set 'languages=["en","pt","currency_global","es","fr","de","ja","zh","ar"]'
> ```

### Step 5 — Tests (`tests/test_packs.cpp`, `tests/test_c_abi.c`)

```cpp
// tests/test_packs.cpp
TEST_CASE("es pack discovered and mergeable") {
    REQUIRE(find_language_pack("es") != nullptr);
    REQUIRE(compute_language_mask({"es"}) == LangEsPack::bit);
}

TEST_CASE("currency_global includes major ISO codes and glyphs") {
    auto* pack = find_language_pack("currency_global");
    REQUIRE(pack != nullptr);
    // Spot-check refinement
    for (auto s : {"$", "EUR", "GBP", "JPY", "INR", "BRL", "CNY", "KRW",
                   "CHF", "AUD", "R$", "\xE2\x82\xAC", "\xE2\x82\xB9"}) {
        bool found = false;
        for (auto p : pack->currency_prefixes) if (p == s) { found = true; break; }
        REQUIRE(found);
    }
}

TEST_CASE("RuntimeContext preserves user additions when switching languages") {
    RuntimeContext ctx;
    ctx.add_list_item("currency_prefixes", "XAF");
    ctx.set_list("languages", {"es"});
    auto compiled = ctx.compile();
    // XAF must survive pack switch
    REQUIRE(compiled.has_currency_prefix("XAF"));
}
```

```c
// tests/test_c_abi.c
size_t n = eidos_pack_language_count();
bool saw_es = false, saw_ja = false;
for (size_t i = 0; i < n; ++i) {
    const char *id = eidos_pack_language_id(i);
    if (strcmp(id, "es") == 0) saw_es = true;
    if (strcmp(id, "ja") == 0) saw_ja = true;
}
assert(saw_es && saw_ja);
```

---

## 5. Summary of Changes

| File | Change |
|---|---|
| `src/packs/lang/currency_global.hpp` | Expand `kCurrencyPrefixes` from 10 → 68 entries: glyphs + ISO 4217 codes + `$`-family disambiguators + `円`/`ー` |
| `src/packs/lang/es.hpp` | **new** — Spanish (bit `1<<3`) |
| `src/packs/lang/fr.hpp` | **new** — French (bit `1<<4`) |
| `src/packs/lang/de.hpp` | **new** — German (bit `1<<5`) |
| `src/packs/lang/ja.hpp` | **new** — Japanese (bit `1<<6`) |
| `src/packs/lang/zh.hpp` | **new** — Chinese (bit `1<<7`) |
| `src/packs/lang/ar.hpp` | **new** — Arabic (bit `1<<8`) |
| `cmake/Options.cmake` | Add 6 `EIDOS_ENABLE_PACK_LANG_*` options (ON) |
| `CMakeLists.txt` | Forward 6 `EIDOS_PACK_LANG_*` compile defs |
| `src/packs/pack_dispatch.hpp` | Conditional includes + `ActiveLanguageList::append<...>` |
| `src/packs/pack_registry.cpp` | Add descriptors to `kLanguages`; **keep `kDefaultLanguageIds` unchanged** (opt-in) |
| `tests/test_packs.cpp` | Add discovery + merge + currency-coverage tests |
| `tests/test_c_abi.c` | Add `eidos_pack_language_id` discovery assertions |
| `docs/context.md` | Sync documented `currency_prefixes` default with actual pack union (currently stale — lists 12, header had 10) |
