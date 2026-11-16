/*
Author: Nels Frazier
Copyright (C) 2025 Lynker
------------------------------------------------------------------------
Tests for `ngen::serialization::id_predicates.hpp`. Each stock helper
and combinator is exercised against the id-composition conventions
the library promises to support.
*/
#include "gtest/gtest.h"

#include "utilities/serialization/id_predicates.hpp"

#include <cstddef>
#include <string>
#include <vector>

using namespace ngen::serialization;

TEST(IdPredicates, exact_id_matches_identical_string) {
    auto p = exact_id("cat-1:cfe");
    EXPECT_TRUE(p("cat-1:cfe"));
    EXPECT_FALSE(p("cat-1"));
    EXPECT_FALSE(p("cat-1:cfe:multi"));
    EXPECT_FALSE(p(""));
}

TEST(IdPredicates, segment_prefix_matches_a_whole_leading_segment) {
    auto p = segment_prefix("cat-1", ":.");
    // Plain colon split:
    EXPECT_TRUE(p("cat-1:cfe"));
    EXPECT_TRUE(p("cat-1:cfe:multi"));
    // Dot before colon — the delimiter set is order-independent:
    EXPECT_TRUE(p("cat-1.0:cfe:multi"));
    // And with the two delimiters interleaved, several segments deep:
    EXPECT_TRUE(p("cat-1:multi.0:cfe"));
    // No delimiter — full string is the primary:
    EXPECT_TRUE(p("cat-1"));
    // Different first segment:
    EXPECT_FALSE(p("cat-2:cfe"));
    EXPECT_FALSE(p("cat-1-extra:cfe")); // not a partial match
}

TEST(IdPredicates, segment_prefix_matches_a_whole_branch) {
    auto p = segment_prefix("a:x", ":.");
    // the prefix itself, and anything below it
    EXPECT_TRUE(p("a:x"));
    EXPECT_TRUE(p("a:x.0:y"));
    EXPECT_TRUE(p("a:x.0:y.1:z"));
    // a partial segment is not a branch -- this is what starts_with would wrongly admit
    EXPECT_FALSE(p("a:xx"));
    EXPECT_FALSE(p("a:xx.0:y"));
    // a different branch, and a shorter id than the prefix
    EXPECT_FALSE(p("a:w.0:y"));
    EXPECT_FALSE(p("a"));
}

TEST(IdPredicates, segment_prefix_with_no_separators_is_exact) {
    auto p = segment_prefix("a:x", "");
    EXPECT_TRUE(p("a:x"));
    EXPECT_FALSE(p("a:x.0:y")) << "with nothing to delimit a segment, only a whole key matches";
}

TEST(IdPredicates, contains_segment_matches_anywhere_in_chain) {
    auto p = contains_segment("key_1", ":.");
    EXPECT_TRUE(p("cat-1:some_model:key_1:hash:key_2"));
    EXPECT_TRUE(p("key_1:cat-1"));
    EXPECT_TRUE(p("cat-1:key_1"));
    EXPECT_TRUE(p("key_1")); // single segment
    // Substring-not-token must NOT match:
    EXPECT_FALSE(p("cat-1:key_10:other"));
    EXPECT_FALSE(p("cat-1:prefix_key_1:other"));
    // Different segment:
    EXPECT_FALSE(p("cat-1:cfe:multi"));
}

TEST(IdPredicates, at_position_matches_specific_segment_index) {
    auto p = at_position(2, "key_1", ":.");
    // Segments: [cat-1, some_model, key_1, hash, key_2] → index 2 is "key_1"
    EXPECT_TRUE(p("cat-1:some_model:key_1:hash:key_2"));
    // Same value but wrong index:
    EXPECT_FALSE(p("key_1:some_model:other:hash:key_2")); // at index 0
    // Id too short:
    EXPECT_FALSE(p("cat-1:some_model"));
    EXPECT_FALSE(p("cat-1"));
    EXPECT_FALSE(p(""));
}

TEST(IdPredicates, starts_with_matches_substring_prefix) {
    auto p = starts_with("rank-0:");
    EXPECT_TRUE(p("rank-0:cat-1:cfe"));
    EXPECT_TRUE(p("rank-0:")); // exact-prefix length match
    EXPECT_FALSE(p("rank-1:cat-1:cfe"));
    EXPECT_FALSE(p("rank-0")); // shorter than prefix
    EXPECT_FALSE(p(""));
}

TEST(IdPredicates, all_of_requires_every_predicate_true) {
    auto p = all_of({contains_segment("key_1", ":."), contains_segment("key_2", ":.")});
    EXPECT_TRUE(p("cat-1:key_1:key_2"));
    EXPECT_TRUE(p("key_2:key_1")); // order-independent
    EXPECT_FALSE(p("cat-1:key_1:other")); // missing key_2
    EXPECT_FALSE(p("cat-1:other:key_2")); // missing key_1
    EXPECT_FALSE(p("")); // missing both
}

TEST(IdPredicates, any_of_requires_one_predicate_true) {
    auto p = any_of({segment_prefix("cat-1", ":."), segment_prefix("cat-2", ":.")});
    EXPECT_TRUE(p("cat-1:cfe"));
    EXPECT_TRUE(p("cat-2:cfe"));
    EXPECT_FALSE(p("cat-3:cfe"));
    EXPECT_FALSE(p(""));
}

TEST(IdPredicates, not_fn_inverts_a_predicate) {
    auto p = not_fn(segment_prefix("cat-1", ":."));
    EXPECT_FALSE(p("cat-1:cfe"));
    EXPECT_TRUE(p("cat-2:cfe"));
    EXPECT_TRUE(p(""));
}

TEST(IdPredicates, custom_closure_works_as_application_seam) {
    // An application-defined predicate the library has no built-in for:
    // match any id whose third segment is a four-digit string.
    IdPredicate p = [](const std::string& id) {
        std::size_t start = 0;
        for (std::size_t i = 0; i < 2; ++i) {
            auto d = id.find_first_of(":.", start);
            if (d == std::string::npos) return false;
            start = d + 1;
        }
        auto end = id.find_first_of(":.", start);
        if (end == std::string::npos) end = id.size();
        if (end - start != 4) return false;
        for (auto i = start; i < end; ++i) {
            if (id[i] < '0' || id[i] > '9') return false;
        }
        return true;
    };
    EXPECT_TRUE(p("cat-1:cfe:1234"));
    EXPECT_TRUE(p("cat-1:cfe:0001:more"));
    EXPECT_FALSE(p("cat-1:cfe:abcd"));
    EXPECT_FALSE(p("cat-1:cfe:12345")); // wrong length
    EXPECT_FALSE(p("cat-1:cfe")); // too short
}

TEST(IdPredicates, default_constructed_predicate_is_empty) {
    // The abstract `RecordBackend::reader(IdPredicate)` accepts a
    // default-constructed `std::function` to mean "no scope." We
    // don't expect anyone to *invoke* an empty predicate; that
    // would throw. But the type should be default-constructible
    // and convert to bool meaningfully.
    IdPredicate p;
    EXPECT_FALSE(static_cast<bool>(p));
}

// ----- Separator views ----------------------------------------------
//
// One key read through several separator sets. A set is a view of the key
// rather than a property of it, so the same string comes apart differently
// depending on what it is cut on, and every segment helper answers
// consistently with whichever view it was handed.

/** A separator set, and the key cut on it. */
struct SeparatorView {
    std::string name;
    std::string separators;
    std::vector<std::string> expected;
};

class IdPredicateViews : public ::testing::TestWithParam<SeparatorView> {
  protected:
    // Deliberately irregular: the roles repeat, nest unevenly, and a `.`
    // falls both before and after the colons. None of that is the library's
    // business -- it has no expectation for a key to violate.
    const std::string key{"X.abc.123:Y:efg:456.done"};
};

TEST_P(IdPredicateViews, cuts_the_key_into_the_expected_segments) {
    const auto& view = GetParam();
    std::vector<std::string> got;
    for (const auto& s : segments(key, view.separators)) {
        got.emplace_back(s);
    }
    EXPECT_EQ(got, view.expected);
}

TEST_P(IdPredicateViews, segment_prefix_matches_the_leading_segment_of_the_view) {
    const auto& view = GetParam();
    EXPECT_TRUE(segment_prefix(view.expected.front(), view.separators)(key));
}

TEST_P(IdPredicateViews, each_segment_is_found_at_its_own_position) {
    const auto& view = GetParam();
    for (std::size_t i = 0; i < view.expected.size(); ++i) {
        EXPECT_TRUE(at_position(i, view.expected[i], view.separators)(key))
            << "expected \"" << view.expected[i] << "\" at position " << i;
    }
    EXPECT_FALSE(at_position(view.expected.size(), view.expected.back(), view.separators)(key))
        << "there is no segment past the last";
}

TEST_P(IdPredicateViews, each_segment_is_contained) {
    const auto& view = GetParam();
    for (const auto& segment : view.expected) {
        EXPECT_TRUE(contains_segment(segment, view.separators)(key)) << segment;
    }
}

INSTANTIATE_TEST_SUITE_P(
    SeparatorSets,
    IdPredicateViews,
    ::testing::Values(
        // Both roles: the finest reading, every piece on its own.
        SeparatorView{"both_roles", ":.", {"X", "abc", "123", "Y", "efg", "456", "done"}},
        // One role: coarser segments, each still holding what the other
        // separator would have divided.
        SeparatorView{"first_role_only", ".", {"X", "abc", "123:Y:efg:456", "done"}},
        SeparatorView{"second_role_only", ":", {"X.abc.123", "Y", "efg", "456.done"}},
        // A set is a set: neither order nor repetition tells. What orders the
        // segments is where the separators fall in the key.
        SeparatorView{"reversed_order", ".:", {"X", "abc", "123", "Y", "efg", "456", "done"}},
        SeparatorView{"duplicated", ".:.", {"X", "abc", "123", "Y", "efg", "456", "done"}},
        SeparatorView{"reordered_and_duplicated", ":..:", {"X", "abc", "123", "Y", "efg", "456", "done"}},
        // Which is also why a two-character delimiter cannot be expressed --
        // "::" is the single character ':', not the pair.
        SeparatorView{"repeated_character", "::", {"X.abc.123", "Y", "efg", "456.done"}},
        // Separators that do not occur cost nothing.
        SeparatorView{"superset_with_absent", "/#@:.", {"X", "abc", "123", "Y", "efg", "456", "done"}},
        SeparatorView{"absent_character", "z", {"X.abc.123:Y:efg:456.done"}},
        // Nothing to cut on: the key is one segment entire, which is what
        // makes segment_prefix exact matching here.
        SeparatorView{"none", "", {"X.abc.123:Y:efg:456.done"}}
    ),
    [](const ::testing::TestParamInfo<SeparatorView>& info) { return info.param.name; }
);
