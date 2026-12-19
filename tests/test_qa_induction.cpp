#include <Document.h>
#include <catch2/catch_test_macros.hpp>

#include "aligner_stm.hpp"
#include "classifier.hpp"
#include "flat_dom.hpp"
#include "induction/disjunctive_aligner.hpp"
#include "induction/hungarian_matcher.hpp"
#include "interner.hpp"
#include "mdr_cluster.hpp"

#include <string>
#include <vector>

using namespace eidos;

namespace {

FlatDom parse_dom(const std::string &html, StringInterner &interner) {
    Document doc;
    REQUIRE(doc.parseMemory(html));
    FlatDom dom;
    REQUIRE(ingest_document(doc, interner, dom));
    return dom;
}

} // namespace

TEST_CASE("QA slot_type_inference: all slot_type_name cases",
          "[qa][induction][slot_type]") {
    CHECK(slot_type_name(SlotType::TEXT) == "TEXT");
    CHECK(slot_type_name(SlotType::NUMBER) == "NUMBER");
    CHECK(slot_type_name(SlotType::CURRENCY) == "CURRENCY");
    CHECK(slot_type_name(SlotType::URL) == "URL");
    CHECK(slot_type_name(SlotType::ISO_DATE) == "ISO_DATE");
    CHECK(slot_type_name(SlotType::CLASS_LIST) == "CLASS_LIST");
    CHECK(slot_type_name(SlotType::PHONE) == "PHONE");
    CHECK(slot_type_name(SlotType::EMAIL) == "EMAIL");
    CHECK(slot_type_name(SlotType::QUANTITY) == "QUANTITY");
    CHECK(slot_type_name(SlotType::DURATION) == "DURATION");
    CHECK(slot_type_name(SlotType::BOOLEAN) == "BOOLEAN");
    CHECK(slot_type_name(SlotType::PERCENTAGE) == "PERCENTAGE");
    CHECK(slot_type_name(SlotType::IP_ADDRESS) == "IP_ADDRESS");
    CHECK(slot_type_name(SlotType::UUID) == "UUID");
    CHECK(slot_type_name(SlotType::GEO_COORDS) == "GEO_COORDS");
    CHECK(slot_type_name(static_cast<SlotType>(255)) == "TEXT");
}

TEST_CASE("QA hungarian_matcher: empty, truncated matrix, and crossing detection",
          "[qa][induction][hungarian]") {
    CHECK(solve_hungarian_assignment({}, 0, 0, 1000).empty());
    CHECK(solve_hungarian_assignment({1, 2}, 2, 0, 1000) == std::vector<int32_t>{-1, -1});
    CHECK(solve_hungarian_assignment({1, 2}, 2, 2, 1000) == std::vector<int32_t>{-1, -1}); // truncated

    CHECK_FALSE(has_permutation_crossing({0, 1, -1, 2, 3}));
    CHECK(has_permutation_crossing({2, 1, 3}));
    CHECK_FALSE(has_permutation_crossing({-1, -1}));

    const std::vector<int64_t> costs = {10, 1, 1, 10};
    const auto a = solve_hungarian_assignment(costs, 2, 2, 100);
    REQUIRE(a.size() == 2);
    CHECK(a[0] == 1);
    CHECK(a[1] == 0);
}

TEST_CASE("QA sais: boundary lengths n=0, n=1, n=2 ascending and descending",
          "[qa][induction][sais]") {
    CHECK(build_suffix_array_sais({}).empty());
    const std::vector<uint32_t> one = {42};
    CHECK(build_suffix_array_sais(one) == std::vector<uint32_t>{0});
    const std::vector<uint32_t> asc = {1, 2};
    CHECK(build_suffix_array_sais(asc) == std::vector<uint32_t>{0, 1});
    const std::vector<uint32_t> desc = {5, 2};
    CHECK(build_suffix_array_sais(desc) == std::vector<uint32_t>{1, 0});
    const std::vector<uint32_t> eq = {3, 3};
    CHECK(build_suffix_array_sais(eq) == std::vector<uint32_t>{1, 0});
}

TEST_CASE("QA disjunctive_aligner: early returns, single cluster, singleton outlier filter",
          "[qa][induction][disjunctive]") {
    StringInterner interner;
    const FlatDom dom = parse_dom(
        "<ul>"
        "<li class='a'><span>1</span></li>"
        "<li class='a'><span>2</span></li>"
        "<li class='a'><span>3</span></li>"
        "<li class='b'><div><a><img src='x'/></a><p>y</p></div></li>"
        "<li class='b'><div><a><img src='z'/></a><p>w</p></div></li>"
        "<li class='c'><article><h1>Title</h1><section><ul><li>Nested</li></ul></section></article></li>"
        "</ul>",
        interner);

    uint32_t outer_ul = EIDOS_NO_NODE;
    for (uint32_t i = 0; i < dom.nodes.size(); ++i) {
        if (dom.nodes[i].kind == FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[i].tag_id) == "ul") {
            outer_ul = i;
            break;
        }
    }
    REQUIRE(outer_ul != EIDOS_NO_NODE);
    std::vector<uint32_t> lis;
    for (uint32_t ch = dom.nodes[outer_ul].first_child_idx;
         ch != EIDOS_NO_NODE;
         ch = dom.nodes[ch].next_sibling_idx) {
        if (dom.nodes[ch].kind == FlatNodeKind::ELEMENT &&
            interner.resolve(dom.nodes[ch].tag_id) == "li") {
            lis.push_back(ch);
        }
    }
    REQUIRE(lis.size() == 6);

    AlignerConfig cfg;
    SchemaNode out;
    const std::vector<FlatDom> doms = {dom};

    auto make_inst = [](std::vector<uint32_t> roots) {
        RecordInstance inst;
        inst.doc_idx = 0;
        inst.root_node_indices = std::move(roots);
        return inst;
    };

    // Case 1: fewer than 2 instances -> false
    {
        ContainerCandidate c;
        c.stride = 1;
        c.instances.push_back(make_inst({lis[0]}));
        CHECK_FALSE(try_align_disjunctive_records(doms, interner, c, cfg, out));
    }

    // Case 2: stride != 1 -> false
    {
        ContainerCandidate c;
        c.stride = 2;
        c.instances.push_back(make_inst({lis[0], lis[1]}));
        c.instances.push_back(make_inst({lis[2], lis[3]}));
        CHECK_FALSE(try_align_disjunctive_records(doms, interner, c, cfg, out));
    }

    // Case 3: all identical -> single cluster -> false
    {
        ContainerCandidate c;
        c.stride = 1;
        c.instances.push_back(make_inst({lis[0]}));
        c.instances.push_back(make_inst({lis[1]}));
        c.instances.push_back(make_inst({lis[2]}));
        CHECK_FALSE(try_align_disjunctive_records(doms, interner, c, cfg, out));
    }

    // Case 4: >4 instances with 2 supported clusters + 1 singleton outlier -> true, outlier skipped
    {
        ContainerCandidate c;
        c.stride = 1;
        for (uint32_t idx : lis) {
            c.instances.push_back(make_inst({idx}));
        }
        c.instances.push_back(make_inst({}));
        const bool ok = try_align_disjunctive_records(doms, interner, c, cfg, out);
        CHECK(ok);
        if (ok) {
            CHECK(out.is_disjunction);
            CHECK(out.variants.size() == 2);
        }
    }
}
