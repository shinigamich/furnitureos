// SPDX-License-Identifier: AGPL-3.0-only
// GUI step: Drawing Studio modify tools and ESKD marks driven on the canvas — trim pieces one
// after another (Esc returns to Select), fillet with a typed radius, chamfer, offset with the
// preselected object, explode with the X key, ordinate dimensions from a base on a model view and
// level marks with a unit switch. Every finished operation is ONE undo step.
#include "drawing_studio.hpp"
#include "drawing_studio_canvas.hpp"
#include "fos/app/session.hpp"

#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QMenu>
#include <QTest>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace fos::app::gui {
namespace {

using drawings::DraftEntity;
using geometry::Vec2;

void settle(int ms = 60) {
    QApplication::processEvents();
    QTest::qWait(ms);
}

bool same(Vec2 a, Vec2 b, double eps = 1e-6) { return std::fabs(a.x - b.x) <= eps && std::fabs(a.y - b.y) <= eps; }

class StudioFixture {
public:
    StudioFixture() {
        EXPECT_TRUE(s.newFromTemplate(TemplateKind::BaseCabinet).ok());
        studio.resize(1400, 900);
        studio.show();
        EXPECT_TRUE(QTest::qWaitForWindowExposed(&studio));
        settle(150);
        studio.addSheet();
        settle();
    }

    DraftCanvas* canvas() { return studio.canvas(); }
    const drawings::DraftSheet& sheet() { return studio.document().sheets.at(0); }
    std::size_t undo() const { return s.document().undoCount(); }
    QAction* action(const char* name) { return studio.findChild<QAction*>(QString::fromLatin1(name)); }

    /// Appends user entities as one commit (like drawing them).
    void add(std::vector<DraftEntity> entities) {
        drawings::DraftDocument d = studio.document();
        for (auto& e : entities) d.sheets[0].entities.push_back(std::move(e));
        canvas()->commit(std::move(d), {"Add drawing object", {}});
        settle();
    }
    static DraftEntity line(std::string id, Vec2 a, Vec2 b) {
        return DraftEntity{std::move(id), {}, drawings::DraftLine{{a, {}}, {b, {}}}};
    }
    const drawings::DraftLine* lineOf(const std::string& id) {
        const auto* e = drawings::findEntity(sheet(), id);
        return e ? std::get_if<drawings::DraftLine>(&e->shape) : nullptr;
    }
    /// Lines of the sheet with these end points (either direction).
    int countLines(Vec2 a, Vec2 b) {
        int n = 0;
        for (const auto& e : sheet().entities)
            if (const auto* l = std::get_if<drawings::DraftLine>(&e.shape))
                n += (same(l->a.paper, a) && same(l->b.paper, b)) || (same(l->a.paper, b) && same(l->b.paper, a));
        return n;
    }
    /// Places the base cabinet's front view at 1:10 and returns the end points of its part edges.
    std::vector<Vec2> placeFront() {
        drawings::DraftDocument d = studio.document();
        const auto r = placeView(d, 0, s.resolved()->model, {s.project().items.front().id()},
                                 drawings::SheetViewKind::Front, {1, 10}, {200, 150});
        EXPECT_TRUE(r.ok());
        canvas()->commit(std::move(d), {"Place drawing view", {}});
        settle();
        std::vector<Vec2> out;
        for (const auto& seg : canvas()->render()->segments)
            if (!seg.viewId.empty() && !seg.partId.empty()) {
                out.push_back(seg.a);
                out.push_back(seg.b);
            }
        return out;
    }
    void key(int k, Qt::KeyboardModifiers m = Qt::NoModifier) {
        canvas()->setFocus();
        QTest::keyClick(canvas(), static_cast<Qt::Key>(k), m);
        settle(30);
    }
    void type(const QString& text) {
        canvas()->setFocus();
        QTest::keyClicks(canvas(), text);
        settle(30);
    }

    Session s;
    DrawingStudio studio{s};
};

TEST(DrawingStudioGui, TrimRemovesClickedPiecesOneAfterAnotherAndEscStops) {
    StudioFixture f;
    f.add({StudioFixture::line("h", {50, 100}, {150, 100}), StudioFixture::line("v1", {80, 60}, {80, 140}),
           StudioFixture::line("v2", {120, 60}, {120, 140}), StudioFixture::line("g", {60, 120}, {140, 120})});
    ASSERT_EQ(f.sheet().entities.size(), 4u);
    QAction* trim = f.action("draftToolTrim");
    ASSERT_NE(trim, nullptr);
    EXPECT_FALSE(trim->icon().isNull());
    trim->trigger();
    ASSERT_EQ(f.canvas()->tool(), DraftCanvas::Tool::Trim);
    const std::size_t undo0 = f.undo();
    // 1. The middle of h between the two verticals: h is cut into two lines.
    f.canvas()->clickPaper({100, 100});
    settle();
    EXPECT_EQ(f.undo(), undo0 + 1);
    EXPECT_EQ(f.sheet().entities.size(), 5u);
    EXPECT_EQ(f.countLines({50, 100}, {80, 100}), 1);
    EXPECT_EQ(f.countLines({120, 100}, {150, 100}), 1);
    EXPECT_FALSE(f.canvas()->selection().empty());
    // 2. The tool stays: the top of v1 above g goes, up to the crossing at y 120.
    f.canvas()->clickPaper({80, 130});
    settle();
    EXPECT_EQ(f.undo(), undo0 + 2);
    ASSERT_NE(f.lineOf("v1"), nullptr);
    EXPECT_EQ(f.countLines({80, 60}, {80, 120}), 1);
    // A click on empty paper explains itself in the status line and changes nothing.
    f.canvas()->clickPaper({300, 250});
    settle();
    EXPECT_EQ(f.undo(), undo0 + 2);
    EXPECT_FALSE(f.canvas()->message().isEmpty());
    auto* status = f.studio.findChild<QLabel*>(QStringLiteral("drawingStudioStatus"));
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text(), f.canvas()->message());
    // A line with nothing crossing it: the engine's reason goes to the status line.
    f.add({StudioFixture::line("lone", {200, 250}, {260, 250})});
    f.canvas()->clickPaper({230, 250});
    settle();
    EXPECT_NE(f.canvas()->message().indexOf(QStringLiteral("cross"), 0, Qt::CaseInsensitive), -1)
        << f.canvas()->message().toStdString();
    // Esc ends trimming: back to Select, and the Select button follows.
    f.key(Qt::Key_Escape);
    EXPECT_EQ(f.canvas()->tool(), DraftCanvas::Tool::Select);
    EXPECT_FALSE(trim->isChecked());
    // Undo takes back the added "lone" line, then the second trim restores v1 in one step.
    ASSERT_TRUE(f.s.undo().ok());
    settle();
    EXPECT_EQ(drawings::findEntity(f.sheet(), "lone"), nullptr);
    EXPECT_EQ(f.countLines({80, 60}, {80, 140}), 0);
    ASSERT_TRUE(f.s.undo().ok());
    settle();
    EXPECT_EQ(f.countLines({80, 60}, {80, 140}), 1);
}

TEST(DrawingStudioGui, FilletWithTypedRadiusAndChamferJoinTwoLines) {
    StudioFixture f;
    f.add({StudioFixture::line("a", {40, 50}, {120, 50}), StudioFixture::line("b", {40, 50}, {40, 130}),
           StudioFixture::line("c", {200, 50}, {280, 50}), StudioFixture::line("d", {200, 50}, {200, 130})});
    // F on the canvas starts the fillet tool (the button follows); typing 10 Enter sets the radius.
    f.key(Qt::Key_F);
    ASSERT_EQ(f.canvas()->tool(), DraftCanvas::Tool::Fillet);
    EXPECT_TRUE(f.action("draftToolFillet")->isChecked());
    f.type(QStringLiteral("10"));
    EXPECT_TRUE(f.canvas()->toolValues().anyTyped());
    f.key(Qt::Key_Return);
    EXPECT_DOUBLE_EQ(f.canvas()->filletRadius(), 10.0);
    const std::size_t undo0 = f.undo();
    EXPECT_EQ(f.undo(), undo0); // typing a value is not an edit
    f.canvas()->clickPaper({100, 50});
    EXPECT_EQ(f.canvas()->pendingEntity(), "a");
    f.canvas()->clickPaper({40, 110});
    settle();
    EXPECT_EQ(f.undo(), undo0 + 1);
    EXPECT_TRUE(f.canvas()->pendingEntity().empty());
    // Tangent points 10 mm from the corner; arc R10 centred at (50, 60).
    EXPECT_EQ(f.countLines({50, 50}, {120, 50}), 1);
    EXPECT_EQ(f.countLines({40, 60}, {40, 130}), 1);
    const drawings::DraftArc* arc = nullptr;
    std::string arcId;
    for (const auto& e : f.sheet().entities)
        if (const auto* a = std::get_if<drawings::DraftArc>(&e.shape)) {
            arc = a;
            arcId = e.id;
        }
    ASSERT_NE(arc, nullptr);
    EXPECT_NEAR(arc->radius, 10.0, 1e-9);
    EXPECT_TRUE(same(arc->center.paper, {50, 60}));
    const auto& sel = f.canvas()->selection();
    EXPECT_NE(std::find(sel.begin(), sel.end(), arcId), sel.end());

    // The radius is remembered across tools.
    f.action("draftToolTrim")->trigger();
    f.action("draftToolFillet")->trigger();
    EXPECT_DOUBLE_EQ(f.canvas()->filletRadius(), 10.0);

    // Shift+F: chamfer; "5x8" fills both distances (Tab or the separator moves to B).
    f.key(Qt::Key_F, Qt::ShiftModifier);
    ASSERT_EQ(f.canvas()->tool(), DraftCanvas::Tool::Chamfer);
    f.type(QStringLiteral("5x8"));
    f.key(Qt::Key_Return);
    EXPECT_DOUBLE_EQ(f.canvas()->chamferDistanceA(), 5.0);
    EXPECT_DOUBLE_EQ(f.canvas()->chamferDistanceB(), 8.0);
    f.canvas()->clickPaper({260, 50});
    f.canvas()->clickPaper({200, 110});
    settle();
    EXPECT_EQ(f.undo(), undo0 + 2);
    EXPECT_EQ(f.countLines({205, 50}, {280, 50}), 1);
    EXPECT_EQ(f.countLines({200, 58}, {200, 130}), 1);
    EXPECT_EQ(f.countLines({205, 50}, {200, 58}), 1);
    // A negative radius typed is not taken; the status line says why.
    f.action("draftToolFillet")->trigger();
    f.type(QStringLiteral("-3"));
    f.key(Qt::Key_Return);
    EXPECT_DOUBLE_EQ(f.canvas()->filletRadius(), 10.0);
    EXPECT_FALSE(f.canvas()->message().isEmpty());
}

TEST(DrawingStudioGui, OffsetRepeatsAndExplodeSplitsARectangle) {
    StudioFixture f;
    drawings::DraftPolyline rect;
    rect.closed = true;
    for (Vec2 p : {Vec2{50, 50}, Vec2{150, 50}, Vec2{150, 100}, Vec2{50, 100}}) rect.points.push_back({p, {}});
    f.add({DraftEntity{"r", {}, rect}, StudioFixture::line("l", {50, 150}, {150, 150})});
    // The selected rectangle is the object: one click on the side makes the copy (default 10 mm).
    f.canvas()->setSelection({"r"});
    f.action("draftToolOffset")->trigger();
    EXPECT_EQ(f.canvas()->pendingEntity(), "r");
    const std::size_t undo0 = f.undo();
    f.canvas()->clickPaper({100, 30});
    settle();
    EXPECT_EQ(f.undo(), undo0 + 1);
    ASSERT_EQ(f.sheet().entities.size(), 3u);
    const auto* copy = std::get_if<drawings::DraftPolyline>(&f.sheet().entities.back().shape);
    ASSERT_NE(copy, nullptr);
    EXPECT_TRUE(copy->closed);
    EXPECT_TRUE(same(copy->points[0].paper, {40, 40}));
    EXPECT_TRUE(same(copy->points[2].paper, {160, 110}));
    EXPECT_EQ(f.canvas()->selection(), std::vector<std::string>{f.sheet().entities.back().id});
    // Repeatable: pick the line, then the side, with a typed distance of 5.
    EXPECT_TRUE(f.canvas()->pendingEntity().empty());
    f.type(QStringLiteral("5"));
    f.canvas()->clickPaper({100, 150});
    EXPECT_EQ(f.canvas()->pendingEntity(), "l");
    f.canvas()->clickPaper({100, 170});
    settle();
    EXPECT_EQ(f.undo(), undo0 + 2);
    EXPECT_DOUBLE_EQ(f.canvas()->offsetDistance(), 5.0);
    EXPECT_EQ(f.countLines({50, 155}, {150, 155}), 1);

    // X explodes the selected rectangle into 4 lines in one step.
    f.action("draftExplode")->trigger(); // nothing that can be exploded is selected
    EXPECT_FALSE(f.canvas()->message().isEmpty());
    f.canvas()->setSelection({"r"});
    f.key(Qt::Key_X);
    EXPECT_EQ(f.undo(), undo0 + 3);
    EXPECT_EQ(f.sheet().entities.size(), 4u + 4u - 1u);
    EXPECT_EQ(f.canvas()->selection().size(), 4u);
    EXPECT_EQ(drawings::findEntity(f.sheet(), "r"), nullptr);
    EXPECT_EQ(f.countLines({50, 50}, {150, 50}), 1);
}

TEST(DrawingStudioGui, OrdinatesFromABaseOnAModelViewAndLevelMarks) {
    StudioFixture f;
    const std::vector<Vec2> corners = f.placeFront();
    ASSERT_FALSE(corners.empty());
    // Model corners: the lowest-left one (base), the farthest right one at the same height and the
    // highest-right one.
    auto best = [&](auto score) {
        return *std::max_element(corners.begin(), corners.end(), [&](Vec2 a, Vec2 b) { return score(a) < score(b); });
    };
    const Vec2 base = best([](Vec2 p) { return -(p.x + p.y); });
    const Vec2 right = best([&](Vec2 p) { return std::fabs(p.y - base.y) < 1e-6 ? p.x : -1e9; });
    const Vec2 top = best([](Vec2 p) { return p.x + p.y; });
    ASSERT_GT(right.x - base.x, 30.0);
    // Ordinate X: the base (0), then the bottom-right corner and the top-right corner. The first
    // point adds the "0" too: ONE undo step.
    f.action("draftToolOrdinateX")->trigger();
    const std::size_t undo0 = f.undo();
    const std::size_t n0 = f.sheet().entities.size();
    f.canvas()->clickPaper(base);
    EXPECT_TRUE(f.canvas()->hasBase());
    EXPECT_EQ(f.undo(), undo0);
    f.canvas()->clickPaper(right);
    settle();
    EXPECT_EQ(f.undo(), undo0 + 1);
    ASSERT_EQ(f.sheet().entities.size(), n0 + 2);
    f.canvas()->clickPaper(top);
    settle();
    EXPECT_EQ(f.undo(), undo0 + 2);
    ASSERT_EQ(f.sheet().entities.size(), n0 + 3);
    std::vector<double> values;
    for (std::size_t i = n0; i < n0 + 3; ++i) {
        const auto& e = f.sheet().entities[i];
        const auto* d = std::get_if<drawings::DraftDimension>(&e.shape);
        ASSERT_NE(d, nullptr);
        EXPECT_EQ(d->kind, drawings::DraftDimensionKind::OrdinateX);
        EXPECT_NEAR(d->offset, -10.0, 1e-9); // all leaders end 10 mm below the base
        EXPECT_FALSE(d->viewId.empty());
        EXPECT_TRUE(d->points[0].anchor.has_value()) << "the base follows the model";
        values.push_back(f.canvas()->render()->findEntity(e.id)->measure->value);
    }
    // Model mm at 1:10.
    EXPECT_NEAR(values[0], 0.0, 1e-6);
    EXPECT_NEAR(values[1], (right.x - base.x) * 10.0, 1e-6);
    EXPECT_NEAR(values[2], (top.x - base.x) * 10.0, 1e-6);
    // Enter ends the run; stored with the project.
    f.key(Qt::Key_Return);
    EXPECT_FALSE(f.canvas()->hasBase());
    EXPECT_EQ(draftDocument(f.s.project()).value(), f.studio.document());

    // Level mark: base = the lowest corner (zero level), point = the top corner, mark 20 mm to the
    // right of the cabinet.
    f.action("draftToolLevel")->trigger();
    const std::size_t undo1 = f.undo();
    f.canvas()->clickPaper(base);
    f.canvas()->clickPaper(top);
    EXPECT_EQ(f.undo(), undo1);
    f.canvas()->clickPaper({top.x + 20, top.y});
    settle();
    EXPECT_EQ(f.undo(), undo1 + 1);
    const auto& le = f.sheet().entities.back();
    const auto* level = std::get_if<drawings::DraftDimension>(&le.shape);
    ASSERT_NE(level, nullptr);
    EXPECT_EQ(level->kind, drawings::DraftDimensionKind::Level);
    EXPECT_NEAR(level->offset, 20.0, 1e-6);
    EXPECT_EQ(level->levelUnit, drawings::DraftLevelUnit::Metres);
    const double height = (top.y - base.y) * 10.0;
    EXPECT_GT(height, 300.0);
    const auto* st = f.canvas()->render()->findEntity(le.id);
    ASSERT_NE(st, nullptr);
    EXPECT_NEAR(st->measure->value, height, 0.01);
    const std::string metres = drawings::formatLevel(height, drawings::DraftLevelUnit::Metres);
    bool shown = false;
    for (const auto& p : f.canvas()->render()->sheet.primitives)
        if (const auto* t = std::get_if<drawings::Text>(&p)) shown = shown || (t->text == metres);
    EXPECT_TRUE(shown) << metres;
    EXPECT_EQ(metres.front(), '+');
    // The unit menu switches new marks and converts the selected one in one step.
    EXPECT_EQ(f.canvas()->selection(), std::vector<std::string>{le.id});
    QAction* mmUnit = nullptr;
    for (QAction* a : f.studio.findChildren<QAction*>())
        if (a->text().contains(QStringLiteral("millimetres"))) mmUnit = a;
    ASSERT_NE(mmUnit, nullptr);
    mmUnit->trigger();
    settle();
    EXPECT_EQ(f.undo(), undo1 + 2);
    EXPECT_EQ(f.canvas()->levelUnit(), drawings::DraftLevelUnit::Millimetres);
    EXPECT_EQ(std::get<drawings::DraftDimension>(f.sheet().entities.back().shape).levelUnit,
              drawings::DraftLevelUnit::Millimetres);
    // Esc twice: ends the run, then back to Select.
    f.key(Qt::Key_Escape);
    EXPECT_FALSE(f.canvas()->hasBase());
    EXPECT_EQ(f.canvas()->tool(), DraftCanvas::Tool::Level);
    f.key(Qt::Key_Escape);
    EXPECT_EQ(f.canvas()->tool(), DraftCanvas::Tool::Select);
}

} // namespace
} // namespace fos::app::gui
