// SPDX-License-Identifier: AGPL-3.0-only
// Shelves and dividers by rule (definition.hpp SpacingRule, spacing.hpp): the pure offset
// function and the generator. Default cabinet: 600 x 720 x 560, 18 mm, inner width 564
// (x 18..582), interior z 18..702 (clear height 684), shelf_clearance 1, shelf setback 20.
#include "fos/furniture/spacing.hpp"
#include "test_support.hpp"

namespace fos::furniture::test {
using ::testing::DoubleNear;
using ::testing::ElementsAre;
using ::testing::HasSubstr;
using ::testing::IsEmpty;

namespace {
SpacingRule rule(SpacingMode mode, double value) {
    SpacingRule r;
    r.mode = mode;
    if (mode == SpacingMode::Count) r.count = static_cast<int>(value);
    if (mode == SpacingMode::Step) r.step = value;
    if (mode == SpacingMode::MinGap) r.minGap = value;
    return r;
}
SpacingRule positions(std::vector<double> p) {
    SpacingRule r;
    r.mode = SpacingMode::Positions;
    r.positions = std::move(p);
    return r;
}
std::vector<double> offsets(const SpacingRule& r, double span, double t = 18) {
    auto o = spacingOffsets(r, span, t, 100, "Test span");
    EXPECT_TRUE(o.ok()) << (o.ok() ? "" : o.error().message);
    return o.ok() ? o.value() : std::vector<double>{};
}
std::string failure(const SpacingRule& r, double span, double t = 18) {
    auto o = spacingOffsets(r, span, t, 100, "Test span");
    EXPECT_FALSE(o.ok());
    return o.ok() ? std::string() : o.error().message;
}
} // namespace

TEST(Spacing, CountLeavesEqualClearGaps) {
    // (684 - 2 * 18) / 3 = 216: undersides at 216 and 216 + 18 + 216 = 450.
    EXPECT_THAT(offsets(rule(SpacingMode::Count, 2), 684), ElementsAre(216, 450));
    EXPECT_THAT(offsets(rule(SpacingMode::Count, 0), 684), IsEmpty());
    EXPECT_THAT(failure(rule(SpacingMode::Count, 40), 684), HasSubstr("40 boards of 18 mm need more than 720 mm"));
}

TEST(Spacing, StepPutsTheTopFacesOnThePitchAndLeavesTheRestAtTheEnd) {
    // Step 320 in 684: top faces at 320 and 640 (a third at 960 would not fit) -> undersides
    // 302 and 622; clear gaps 302, 302 and 684 - 640 = 44 at the top.
    EXPECT_THAT(offsets(rule(SpacingMode::Step, 320), 684), ElementsAre(302, 622));
    // Exactly two pitches: the second board would touch the end, so only one fits.
    EXPECT_THAT(offsets(rule(SpacingMode::Step, 320), 640), ElementsAre(302));
    EXPECT_THAT(offsets(rule(SpacingMode::Step, 320), 300), IsEmpty());
    EXPECT_THAT(failure(rule(SpacingMode::Step, 18), 684), HasSubstr("greater than the board thickness (18 mm)"));
    // Step 19 in 10000 mm would give floor(9999.99 / 19) = 526 boards.
    EXPECT_THAT(failure(rule(SpacingMode::Step, 19), 10000), HasSubstr("gives 526 boards; the limit is 100"));
}

TEST(Spacing, MinGapFitsAsManyAsPossibleEvenly) {
    // n <= (684 - 250) / (250 + 18) = 1.62 -> 1 board, clear (684 - 18) / 2 = 333.
    EXPECT_THAT(offsets(rule(SpacingMode::MinGap, 250), 684), ElementsAre(333));
    // n <= (684 - 200) / 218 = 2.22 -> 2 boards, clear 216 >= 200 (3 would leave 157.5).
    EXPECT_THAT(offsets(rule(SpacingMode::MinGap, 200), 684), ElementsAre(216, 450));
    // Exactly 216 clear still fits 2 boards (n = (684 - 216) / 234 = 2).
    EXPECT_THAT(offsets(rule(SpacingMode::MinGap, 216), 684), ElementsAre(DoubleNear(216, 1e-9), DoubleNear(450, 1e-9)));
    EXPECT_THAT(offsets(rule(SpacingMode::MinGap, 700), 684), IsEmpty());
    EXPECT_THAT(failure(rule(SpacingMode::MinGap, 0), 684), HasSubstr("must be positive"));
}

TEST(Spacing, PositionsAreCheckedForClearGaps) {
    EXPECT_THAT(offsets(positions({300, 650}), 684), ElementsAre(300, 650));
    EXPECT_THAT(failure(positions({300, 310}), 684), HasSubstr("position 2 (310 mm) leaves no clear gap after the board at 300 mm"));
    // 670 + 18 = 688 > 684.
    EXPECT_THAT(failure(positions({300, 670}), 684), HasSubstr("the board at 670 mm (18 mm thick) leaves no clear gap at the end"));
    EXPECT_THAT(failure(positions({0}), 684), HasSubstr("leaves no clear gap at the start"));
}

TEST(Spacing, DescribeNamesTheRule) {
    EXPECT_EQ(describe(rule(SpacingMode::Step, 320)), "every 320 mm");
    EXPECT_EQ(describe(rule(SpacingMode::MinGap, 250)), "as many as fit with >= 250 mm clear");
    EXPECT_EQ(describe(positions({300, 650.5})), "at 300, 650.5 mm");
    EXPECT_EQ(std::string(toString(SpacingMode::MinGap)), "MinGap");
    EXPECT_EQ(fromString<SpacingMode>("Positions"), SpacingMode::Positions);
}

TEST(SpacingRules, ShelvesByStepFollowTheCabinetHeight) {
    const Libraries l = libs();
    CabinetDefinition d = defaultCabinet();
    d.interior.shelfRule = rule(SpacingMode::Step, 320);
    const GenerationResult r = gen(d);
    // Undersides 18 + 302 = 320 and 18 + 622 = 640; x 19..581, y 20..560.
    expectBox(part(r.assembly, "shelf.1"), {19, 20, 320}, {581, 560, 338});
    expectBox(part(r.assembly, "shelf.2"), {19, 20, 640}, {581, 560, 658});
    EXPECT_FALSE(has(r.assembly, "shelf.3"));
    EXPECT_NE(instance(r.assembly, "hw.pins.shelf.2"), nullptr);
    EXPECT_THAT(errorsOf(r.diagnostics), IsEmpty());
    EXPECT_THAT(interpenetrations(r.assembly), IsEmpty());

    // Height 1000: clear height 982 - 18 = 964 -> top faces at 320, 640, 960 (3 shelves, 4 mm left).
    auto taller = setParameter(d, l, "height", 1000);
    ASSERT_TRUE(taller.ok()) << taller.error().message;
    expectBox(part(taller.value().generated.assembly, "shelf.3"), {19, 20, 960}, {581, 560, 978});
    EXPECT_EQ(d.interior.shelfRule, rule(SpacingMode::Step, 320)); // the rule is kept, not frozen into a count
}

TEST(SpacingRules, PartitionsByMinGapRepeatTheTemplateCompartment) {
    CabinetDefinition d = defaultCabinet();
    d.interior.split = SplitDirection::Vertical;
    d.interior.dividerRule = rule(SpacingMode::MinGap, 250);
    d.interior.children = {sized(SectionSize::weight(1), 1)};
    const GenerationResult r = gen(d);
    // n <= (564 - 250) / 268 = 1.17 -> one partition, clear (564 - 18) / 2 = 273: x 291..309.
    expectBox(part(r.assembly, "partition.1"), {291, 0, 18}, {309, 560, 702});
    EXPECT_FALSE(has(r.assembly, "partition.2"));
    // Both compartments copy the template's single shelf: (684 - 18) / 2 = 333 -> z 351..369.
    expectBox(part(r.assembly, "shelf.1.1"), {19, 20, 351}, {290, 560, 369});
    expectBox(part(r.assembly, "shelf.2.1"), {310, 20, 351}, {581, 560, 369});
    EXPECT_THAT(errorsOf(r.diagnostics), IsEmpty());
    EXPECT_THAT(interpenetrations(r.assembly), IsEmpty());
}

TEST(SpacingRules, FixedShelvesByPositionsAndPartitionsByCount) {
    CabinetDefinition d = defaultCabinet();
    d.interior.split = SplitDirection::Horizontal;
    d.interior.dividerRule = positions({200});
    d.interior.children = {Section{}};
    GenerationResult r = gen(d);
    expectBox(part(r.assembly, "fixed_shelf.1"), {18, 0, 218}, {582, 560, 236});

    d.interior.split = SplitDirection::Vertical;
    d.interior.dividerRule = rule(SpacingMode::Count, 2);
    r = gen(d);
    // (564 - 36) / 3 = 176: partitions x 194..212 and 388..406.
    expectBox(part(r.assembly, "partition.1"), {194, 0, 18}, {212, 560, 702});
    expectBox(part(r.assembly, "partition.2"), {388, 0, 18}, {406, 560, 702});
    EXPECT_NE(instance(r.assembly, "hw.joint.partition.2.bottom"), nullptr);
}

TEST(SpacingRules, InconsistentSectionsAreRefused) {
    const Libraries l = libs();
    CabinetDefinition d = defaultCabinet();
    d.interior.shelfCount = 2;
    d.interior.shelfRule = rule(SpacingMode::Step, 320);
    auto r = generate(d, l);
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("has a shelf rule and a shelf count of 2"));

    d = defaultCabinet();
    d.interior.split = SplitDirection::Vertical;
    d.interior.dividerRule = rule(SpacingMode::Count, 1);
    d.interior.children = {Section{}, Section{}};
    r = generate(d, l);
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("must hold exactly one child section (the compartment template); it has 2"));

    d.interior.children = {Section{}};
    d.interior.dividerRule = rule(SpacingMode::Count, 40);
    r = generate(d, l);
    ASSERT_FALSE(r.ok());
    EXPECT_THAT(r.error().message, HasSubstr("40 boards of 18 mm need more than 720 mm"));
}

TEST(SpacingRules, EditsMoveTheContentIntoTheTemplateAndBack) {
    const Libraries l = libs();
    CabinetDefinition d = defaultCabinet();
    d.interior.shelfCount = 2;
    auto split = setDividerRule(d, l, "", SplitDirection::Vertical, rule(SpacingMode::Step, 300));
    ASSERT_TRUE(split.ok()) << split.error().message;
    ASSERT_EQ(d.interior.children.size(), 1u);
    EXPECT_EQ(d.interior.children.front().shelfCount, 2);
    EXPECT_EQ(d.interior.shelfCount, 0);
    // Step 300 in 564: one partition with its right face at 300 -> x 300..318; two compartments.
    expectBox(part(split.value().generated.assembly, "partition.1"), {300, 0, 18}, {318, 560, 702});
    EXPECT_TRUE(has(split.value().generated.assembly, "shelf.2.2"));

    auto back = setDividerRule(d, l, "", SplitDirection::None, std::nullopt);
    ASSERT_TRUE(back.ok()) << back.error().message;
    EXPECT_EQ(d.interior.split, SplitDirection::None);
    EXPECT_EQ(d.interior.shelfCount, 2);
    EXPECT_FALSE(d.interior.dividerRule.has_value());

    auto again = setDividerRule(d, l, "", SplitDirection::None, std::nullopt);
    ASSERT_FALSE(again.ok());
    EXPECT_THAT(again.error().message, HasSubstr("has no divider rule to remove"));

    ASSERT_TRUE(setShelfRule(d, l, "", rule(SpacingMode::MinGap, 250)).ok());
    EXPECT_EQ(d.interior.shelfCount, 0);
    ASSERT_TRUE(setShelfCount(d, l, "", 3).ok());
    EXPECT_FALSE(d.interior.shelfRule.has_value());
    EXPECT_EQ(d.interior.shelfCount, 3);
}

} // namespace fos::furniture::test
