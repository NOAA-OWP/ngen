#include <gtest/gtest.h>

#include "HY_Features_Ids.hpp"

namespace ids = hy_features::identifiers;

// The type is everything before the first separator, whatever follows it.
TEST(HY_Features_Ids_Test, id_type_is_the_text_before_the_first_separator)
{
    EXPECT_EQ(ids::id_type("cat-27"), "cat");
    EXPECT_EQ(ids::id_type("tnx-1000000001"), "tnx");
    EXPECT_EQ(ids::id_type("nexus-5"), "nexus");
    EXPECT_EQ(ids::id_type("nex-1-2"), "nex");
    EXPECT_EQ(ids::id_type("gage-"), "gage");
}

// An id with no separator, or nothing before it, has no type, which is neither a nexus's nor a catchment's.
TEST(HY_Features_Ids_Test, id_without_a_type_has_an_empty_type)
{
    for (const char* id : {"nex68", "26", "-1", ""}) {
        EXPECT_EQ(ids::id_type(id), "") << id;
        EXPECT_FALSE(ids::isNexus(ids::id_type(id))) << id;
        EXPECT_FALSE(ids::isCatchment(ids::id_type(id))) << id;
    }
}

TEST(HY_Features_Ids_Test, id_number_is_the_number_after_the_separator)
{
    EXPECT_EQ(ids::id_number("cat-27"), 27);
    EXPECT_EQ(ids::id_number("nex-0"), 0);
    EXPECT_EQ(ids::id_number("tnx-1000000001"), 1000000001LL);
    EXPECT_EQ(ids::id_number("wb-007"), 7);
}

// Anything but a whole number of decimal digits after the separator is refused, rather than read as far
// as it goes.
TEST(HY_Features_Ids_Test, id_number_refuses_what_is_not_a_number)
{
    for (const char* id : {"nex-26x", "nex-", "nex--1", "nex-+1", "nex- 1", "nex-1-2", "nex-1.5", "nex68", "-1", ""}) {
        EXPECT_ANY_THROW(ids::id_number(id)) << id;
    }
}

TEST(HY_Features_Ids_Test, id_number_refuses_a_number_too_large)
{
    EXPECT_ANY_THROW(ids::id_number("nex-99999999999999999999"));
}
