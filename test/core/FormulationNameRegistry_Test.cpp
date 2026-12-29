/*
Author: Nels Frazier
Copyright (C) 2026 Lynker
------------------------------------------------------------------------
Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

    http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
------------------------------------------------------------------------
What the registry promises about names and ids: the unnamed formulation is always id
0, one name is one id however often it is registered, distinct names take distinct
ids, and an id nothing was assigned is refused.
*/

#include "gtest/gtest.h"

#include "FormulationNameRegistry.hpp"

#include <string>
#include <vector>

using ngen::FormulationNameRegistry;

/** The empty name is registered before anything else runs, and holds id 0. */
TEST(FormulationNameRegistry_Test, TheUnnamedFormulationIsAlwaysRegistered)
{
    EXPECT_EQ(FormulationNameRegistry::unnamed, 0u);
    EXPECT_GE(FormulationNameRegistry::count(), 1u);
    EXPECT_EQ(FormulationNameRegistry::name(FormulationNameRegistry::unnamed), "");
    EXPECT_EQ(FormulationNameRegistry::register_name(""), FormulationNameRegistry::unnamed)
        << "the empty name is the unnamed id";
}

/** A name registered again takes no second id, and comes back as it was given. */
TEST(FormulationNameRegistry_Test, OneNameIsOneId)
{
    const auto first = FormulationNameRegistry::register_name("ens:multi/member_a:cfe");
    const auto again = FormulationNameRegistry::register_name("ens:multi/member_a:cfe");

    EXPECT_EQ(first, again);
    EXPECT_NE(first, FormulationNameRegistry::unnamed);
    EXPECT_EQ(FormulationNameRegistry::name(first), "ens:multi/member_a:cfe")
        << "a registered name comes back as it was given";
}

/** Two different names take two different ids, each one below the count. */
TEST(FormulationNameRegistry_Test, DistinctNamesAreDistinctIds)
{
    const auto a = FormulationNameRegistry::register_name("ens:multi/distinct_a:cfe");
    const auto b = FormulationNameRegistry::register_name("ens:multi/distinct_b:cfe");

    EXPECT_NE(a, b);
    EXPECT_LT(a, FormulationNameRegistry::count()) << "every id is below the count";
    EXPECT_LT(b, FormulationNameRegistry::count()) << "every id is below the count";
}

/** An id nothing was registered for is refused, rather than answered with some other name. */
TEST(FormulationNameRegistry_Test, AnUnassignedIdIsRefused)
{
    EXPECT_THROW(FormulationNameRegistry::name(static_cast<FormulationNameRegistry::Id>(FormulationNameRegistry::count())),
                 std::out_of_range);
}
