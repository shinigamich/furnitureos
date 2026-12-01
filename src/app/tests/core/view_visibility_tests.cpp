// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/view_visibility.hpp"

#include "fos/domain/fixtures.hpp"

#include <gtest/gtest.h>

using namespace fos;
using app::Selection;
using app::ViewVisibility;

TEST(ViewVisibility, SelectedPartsFollowTheViewportHighlightRule) {
    const domain::Model m = domain::fixtures::basicCabinet();
    const auto& cab = m.assemblies.at(0);
    // Item only: all its parts in model order.
    auto ids = app::selectedPartIds(Selection{cab.id.str(), {}}, m);
    ASSERT_EQ(ids.size(), cab.parts.size());
    EXPECT_EQ(ids.front(), cab.parts.front().id.str());
    // Explicit parts win over the item; duplicates are dropped.
    ids = app::selectedPartIds(Selection{cab.id.str(), {"cab1/shelf.1", "cab1/shelf.1"}}, m);
    EXPECT_EQ(ids, std::vector<std::string>{"cab1/shelf.1"});
    // Unknown item: nothing.
    EXPECT_TRUE(app::selectedPartIds(Selection{"nope", {}}, m).empty());
    EXPECT_TRUE(app::selectedPartIds(Selection{}, m).empty());
}

TEST(ViewVisibility, HideIsolateShowAllAndPrune) {
    ViewVisibility v;
    EXPECT_FALSE(v.hide({}));
    EXPECT_FALSE(v.active());
    EXPECT_TRUE(v.hide({"cab1/top", "cab1/back"}));
    EXPECT_TRUE(v.hide({"cab1/back"}));
    EXPECT_EQ(v.hidden(), (std::vector<std::string>{"cab1/back", "cab1/top"})); // sorted, unique
    EXPECT_TRUE(v.isolate({"cab1/shelf.1"}));
    EXPECT_TRUE(v.hidden().empty()); // isolation starts from a clean slate
    EXPECT_EQ(v.isolated(), std::vector<std::string>{"cab1/shelf.1"});
    v.hide({"gone/part"});
    // Pruning against the fixture drops the unknown id but keeps the real one.
    EXPECT_TRUE(v.prune(domain::fixtures::basicCabinet()));
    EXPECT_TRUE(v.hidden().empty());
    EXPECT_EQ(v.isolated().size(), 1u);
    EXPECT_FALSE(v.prune(domain::fixtures::basicCabinet()));
    // An empty model removes the isolation too: everything is shown again.
    EXPECT_TRUE(v.prune(domain::Model{}));
    EXPECT_FALSE(v.active());
    v.hide({"a"});
    v.showAll();
    EXPECT_FALSE(v.active());
}
