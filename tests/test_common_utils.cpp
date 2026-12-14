#include <catch2/catch_test_macros.hpp>

#include "common/c_str_utils.hpp"
#include "common/dom_text.hpp"
#include "common/hex_utils.hpp"
#include "common/json_escape.hpp"
#include "flat_dom.hpp"
#include "interner.hpp"
#include <Document.h>

#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>

TEST_CASE("u64_to_hex formats 64-bit values as 16 lowercase hex digits", "[common][hex]") {
    REQUIRE(eidos::common::u64_to_hex(0ULL) == "0000000000000000");
    REQUIRE(eidos::common::u64_to_hex(1ULL) == "0000000000000001");
    REQUIRE(eidos::common::u64_to_hex(0x0123456789abcdefULL) == "0123456789abcdef");
    REQUIRE(eidos::common::u64_to_hex(std::numeric_limits<uint64_t>::max()) == "ffffffffffffffff");
}

TEST_CASE("append_json_escaped escapes quotes, backslashes, control chars, and preserves UTF-8", "[common][json]") {
    std::string out;
    eidos::common::append_json_escaped(out, "");
    REQUIRE(out == "\"\"");

    out.clear();
    eidos::common::append_json_escaped(out, "a\"b\\c\b\f\n\r\t");
    REQUIRE(out == "\"a\\\"b\\\\c\\b\\f\\n\\r\\t\"");

    out.clear();
    const std::string ctrl("\x01\x1f", 2);
    eidos::common::append_json_escaped(out, ctrl);
    REQUIRE(out == "\"\\u0001\\u001f\"");

    out.clear();
    eidos::common::append_json_escaped(out, "caf\xC3\xA9");
    REQUIRE(out == "\"caf\xC3\xA9\"");
}

TEST_CASE("dup_cstr allocates null-terminated copy for empty and non-empty views", "[common][cstr]") {
    char *empty = eidos::common::dup_cstr("");
    REQUIRE(empty != nullptr);
    REQUIRE(std::strlen(empty) == 0);
    std::free(empty);

    char *hello = eidos::common::dup_cstr("eidos");
    REQUIRE(hello != nullptr);
    REQUIRE(std::strcmp(hello, "eidos") == 0);
    std::free(hello);
}

TEST_CASE("dom_text helpers handle direct text, subtree text, and out-of-bounds nodes", "[common][dom_text]") {
    eidos::StringInterner interner;
    Document doc;
    REQUIRE(doc.parseMemory("<div id='root'>hello <span>nested</span> world</div>"));
    eidos::FlatDom dom;
    REQUIRE(eidos::ingest_document(doc, interner, dom));

    // Find the <div> element node.
    uint32_t div_idx = eidos::EIDOS_NO_NODE;
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == eidos::FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[i].tag_id) == "div") {
            div_idx = i;
            break;
        }
    }
    REQUIRE(div_idx != eidos::EIDOS_NO_NODE);

    std::string direct;
    eidos::common::append_direct_text(dom, div_idx, direct);
    REQUIRE(direct == "hello world");

    std::string subtree;
    eidos::common::append_subtree_text(dom, div_idx, subtree);
    REQUIRE(subtree == "hello nested world");

    // Out-of-bounds index must safely clear output without crashing.
    direct = "stale";
    eidos::common::append_direct_text(dom, static_cast<uint32_t>(dom.nodes.size() + 5), direct);
    REQUIRE(direct.empty());

    subtree = "stale";
    eidos::common::append_subtree_text(dom, static_cast<uint32_t>(dom.nodes.size() + 5), subtree);
    REQUIRE(subtree.empty());
}
