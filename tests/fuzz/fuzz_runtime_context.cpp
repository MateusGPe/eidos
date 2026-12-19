#include "context/runtime_context.hpp"
#include "eidos.h"
#include "fuzz_common.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

constexpr size_t kHeaderBytes = 2u;
constexpr size_t kMaxParts = 2u; // [json]\0[value_or_item]

constexpr std::array<std::string_view, 18> kContextJsonTokens = {
    R"({"toolkits":["tailwind","bootstrap"]})",
    R"({"languages":["en","pt","es","fr","de","ja","zh","ar"]})",
    R"({"currency_prefixes":["$","R$","€","£","¥"]})",
    R"({"purchase_cues":["buy","add to cart","comprar"]})",
    R"({"purchase_cue_regexes":["^buy\\b"]})",
    R"({"non_price_number_exclusions":["reviews","ratings"]})",
    R"({"generic_classes":["container","wrapper","row","col"]})",
    R"({"utility_class_prefixes":["bg-","text-","p-","m-"]})",
    R"({"non_semantic_class_regexes":["^css-[a-z0-9]+$"]})",
    R"({"tag_slot_names":{"h1":"title","h2":"subtitle","a":"link"}})",
    R"({"type_slot_names":{"price":"amount","url":"href"}})",
    R"({"type_pattern_regexes":{"sku":["^SKU-[0-9]+$"]}})",
    R"({"locale":"pt-BR","decimal_separator":",","thousands_separator":"."})",
    R"({"default_phone_country":"BR","default_slot_name":"field"})",
    R"({"type_inference_min_ratio":0.6,"css_obfuscation_threshold":0.5})",
    R"({"css_min_hash_length":6,"css_max_utility_length":12})",
    R"({"hashed_class_regexes":["^sc-[a-zA-Z0-9]+"]})",
    R"({"transient_state_classes":["active","selected","open"]})",
};

constexpr std::array<std::string_view, 8> kListOrMapKeys = {
    "currency_prefixes",
    "purchase_cues",
    "generic_classes",
    "utility_class_prefixes",
    "non_semantic_exact_classes",
    "transient_state_classes",
    "tag_slot_names",
    "unknown_key",
};

constexpr std::array<std::string_view, 8> kFloatKeys = {
    "type_inference_min_ratio",
    "css_obfuscation_threshold",
    "unknown_float",
    "min_slot_entropy",
    "similarity_threshold",
    "type_inference_min_ratio",
    "css_obfuscation_threshold",
    "",
};

constexpr std::array<std::string_view, 6> kUintKeys = {
    "css_min_hash_length",
    "css_max_utility_length",
    "unknown_uint",
    "css_min_hash_length",
    "css_max_utility_length",
    "",
};

constexpr std::array<std::string_view, 8> kValTokens = {
    "$",
    "R$",
    "div",
    "title",
    "[a-z]+",
    "invalid(",
    "2147483647",
    "",
};

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (data == nullptr || size <= kHeaderBytes || size > eidos::fuzz::kMaxFuzzInputSize) {
        return 0;
    }

    const uint8_t flags = data[0];
    const uint8_t key_sel = data[1];
    std::string_view cursor(reinterpret_cast<const char *>(data + kHeaderBytes), size - kHeaderBytes);
    const std::string_view json_in = eidos::fuzz::consume_delimited(cursor, '\0');
    const std::string_view val_in = cursor;

    const bool merge = (flags & 0x01u) != 0u;
    eidos::RuntimeContext ctx1;
    eidos::RuntimeContext ctx2;

    const bool ok1 = ctx1.load_json(json_in, merge);
    const bool ok2 = ctx2.load_json(json_in, merge);
    if (ok1 != ok2) {
        eidos::fuzz::assert_same_cstr(ok1 ? "true" : "false", ok2 ? "true" : "false", "ctx_load_json_ok");
    }

    const std::string s1 = ctx1.save_json();
    const std::string s2 = ctx2.save_json();
    eidos::fuzz::assert_same_string(s1, s2, "ctx_save_json_determinism");

    // Roundtrip valid saved JSON through the C ABI context as well.
    eidos_context_t *c_ctx = eidos_context_create();
    if (c_ctx != nullptr) {
        (void)eidos_context_load_json(c_ctx, s1.data(), s1.size(), merge);

        const std::string val_str(val_in.substr(0, std::min<size_t>(val_in.size(), 64u)));
        const char *list_key = kListOrMapKeys[key_sel % kListOrMapKeys.size()].data();
        const char *float_key = kFloatKeys[key_sel % kFloatKeys.size()].data();
        const char *uint_key = kUintKeys[key_sel % kUintKeys.size()].data();

        if ((flags & 0x02u) != 0u) {
            (void)eidos_context_add_list_item(c_ctx, list_key, val_str.c_str());
        }
        if ((flags & 0x04u) != 0u) {
            const char *arr[2] = {val_str.c_str(), "item"};
            (void)eidos_context_set_list(c_ctx, list_key, arr, 2);
        }
        if ((flags & 0x08u) != 0u) {
            (void)eidos_context_set_map_entry(c_ctx, "tag_slot_names", "div", val_str.c_str());
        }
        if ((flags & 0x10u) != 0u) {
            (void)eidos_context_set_float(c_ctx, float_key, eidos::fuzz::pick_boundary_float(key_sel, 0.55f));
        }
        if ((flags & 0x20u) != 0u) {
            (void)eidos_context_set_uint(c_ctx, uint_key, eidos::fuzz::pick_boundary_u32(key_sel, 6u));
        }
        char *cs = eidos_context_save_json(c_ctx);
        eidos_free_string(cs);
        if ((flags & 0x40u) != 0u) {
            eidos_context_reset(c_ctx);
        }
        eidos_context_free(c_ctx);
    }

    return 0;
}

#if defined(EIDOS_FUZZ_LIBFUZZER)
extern "C" size_t LLVMFuzzerCustomMutator(
    uint8_t *data,
    size_t size,
    size_t max_size,
    unsigned int seed) {
    return eidos::fuzz::custom_mutate_delimited(
        data, size, max_size, seed,
        kHeaderBytes, '\0', kMaxParts,
        kContextJsonTokens, kValTokens);
}

extern "C" size_t LLVMFuzzerCustomCrossOver(
    const uint8_t *data1,
    size_t size1,
    const uint8_t *data2,
    size_t size2,
    uint8_t *out,
    size_t max_out_size,
    unsigned int seed) {
    return eidos::fuzz::custom_crossover_delimited(
        data1, size1, data2, size2, out, max_out_size, seed,
        kHeaderBytes, '\0', kMaxParts);
}
#endif
