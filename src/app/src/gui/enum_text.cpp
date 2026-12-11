// SPDX-License-Identifier: AGPL-3.0-only
#include "enum_text.hpp"

#include "fos/app/appliance_text.hpp"

#include <QCoreApplication>

namespace fos::app::gui {
namespace {
QString t(const char* text) { return QCoreApplication::translate("fos::app::gui::EnumText", text); }
} // namespace

QString roleText(domain::PartRole role) {
    using R = domain::PartRole;
    switch (role) {
    case R::Side: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Side"));
    case R::Top: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Top"));
    case R::Bottom: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Bottom"));
    case R::Shelf: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Shelf"));
    case R::Partition: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Partition"));
    case R::Back: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Back panel"));
    case R::Door: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Door"));
    case R::DrawerFront: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Drawer front"));
    case R::DrawerSide: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Drawer side"));
    case R::DrawerBack: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Drawer back"));
    case R::DrawerBottom: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Drawer bottom"));
    case R::Plinth: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Plinth"));
    case R::Worktop: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Worktop"));
    case R::Rail: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Rail"));
    case R::Generic: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Panel"));
    }
    return {};
}

QString grainText(domain::GrainDirection grain) {
    switch (grain) {
    case domain::GrainDirection::None: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "none"));
    case domain::GrainDirection::AlongLength: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "along length"));
    case domain::GrainDirection::AlongWidth: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "along width"));
    }
    return {};
}

QString severityText(core::Severity severity) {
    switch (severity) {
    case core::Severity::Error: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Error"));
    case core::Severity::Warning: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Warning"));
    case core::Severity::Info: return t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Info"));
    }
    return {};
}

Choices<furniture::JointKind> jointChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Between the sides")), furniture::JointKind::BetweenSides},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Over the sides")), furniture::JointKind::OverSides}};
}

Choices<furniture::TopKind> topChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Full panel")), furniture::TopKind::Panel},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Stretcher rails")), furniture::TopKind::Rails}};
}

Choices<furniture::BackMount> backChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "No back")), furniture::BackMount::None},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Overlay (on the rear)")), furniture::BackMount::Overlay},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "In grooves")), furniture::BackMount::Grooved},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Inset")), furniture::BackMount::Inset}};
}

Choices<furniture::PlinthKind> plinthChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "No plinth")), furniture::PlinthKind::None},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Plinth panel, sides to the floor")),
             furniture::PlinthKind::SidesToFloor},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Adjustable feet")), furniture::PlinthKind::Feet}};
}

Choices<furniture::JointFastener> fastenerChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "None")), furniture::JointFastener::None},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Confirmat screws")), furniture::JointFastener::Confirmat},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Dowels")), furniture::JointFastener::Dowel}};
}

Choices<FrontInput::Choice> frontChoices() {
    using C = FrontInput::Choice;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "No front")), C::None},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Single door")), C::Door},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Door pair")), C::DoorPair},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Drawer stack")), C::DrawerStack},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Lift-up flap")), C::Flap},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Sliding doors")), C::SlidingDoors},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Appliance niche (open)")), C::ApplianceNiche},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Appliance decor front")), C::ApplianceFront}};
}

Choices<furniture::OverlayKind> overlayChoices() {
    using O = furniture::OverlayKind;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Full overlay")), O::Full},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Half overlay")), O::Half},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Inset (inside the opening)")), O::Inset}};
}

Choices<furniture::HingeSide> hingeSideChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Hinged left")), furniture::HingeSide::Left},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Hinged right")), furniture::HingeSide::Right}};
}

Choices<furniture::DrawerBottomMount> drawerBottomChoices() {
    using B = furniture::DrawerBottomMount;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Bottom in grooves")), B::Grooved},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Bottom nailed under")), B::NailedUnder}};
}

Choices<furniture::InnerDrawerFront> innerDrawerFrontChoices() {
    using F = furniture::InnerDrawerFront;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Box front (no separate front)")), F::Box},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Facia in front of the box")), F::Facia}};
}

Choices<furniture::InnerFaciaHandle> innerFaciaHandleChoices() {
    using H = furniture::InnerFaciaHandle;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Grip cut-out")), H::CutOut},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "No handle")), H::None}};
}

Choices<furniture::NicheVent> nicheVentChoices() {
    using V = furniture::NicheVent;
    return {{nicheVentTitle(V::None), V::None}, {nicheVentTitle(V::ShelfSlot), V::ShelfSlot},
            {nicheVentTitle(V::BackCutout), V::BackCutout}};
}

Choices<furniture::FrontStyle> frontStyleChoices() {
    using S = furniture::FrontStyle;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Slab")), S::Slab},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Frame and panel")), S::FramePanel}};
}

Choices<furniture::FrameJoint> frameJointChoices() {
    using J = furniture::FrameJoint;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Stub tenon")), J::StubTenon},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Dowels")), J::Dowel}};
}

Choices<furniture::HandlePosition> handleChoices() {
    using H = furniture::HandlePosition;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "No handle")), H::None},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Handle centred")), H::Center},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Handle at the top")), H::Top},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Handle at the bottom")), H::Bottom}};
}

Choices<cutting::Objective> objectiveChoices() {
    using O = cutting::Objective;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Fewest sheets")), O::MinimizeSheets},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Least waste")), O::MinimizeWaste},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Use remnants first")), O::PreferRemnants},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Fewest cuts")), O::MinimizeCuts}};
}

Choices<drawings::DimensionOrientation> orientationChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Horizontal")),
             drawings::DimensionOrientation::Horizontal},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Vertical")),
             drawings::DimensionOrientation::Vertical}};
}

Choices<furniture::ContourKind> contourKindChoices() {
    using K = furniture::ContourKind;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Rectangle")), K::Rectangle},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Rounded corners")), K::RoundedCorners},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Arc edge")), K::ArcEdge},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Custom outline")), K::Custom}};
}

Choices<furniture::ArcDirection> arcDirectionChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Convex (outwards)")), furniture::ArcDirection::Convex},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Concave (inwards)")), furniture::ArcDirection::Concave}};
}

Choices<furniture::CutoutKind> cutoutKindChoices() {
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Rectangle")), furniture::CutoutKind::Rectangle},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Circle")), furniture::CutoutKind::Circle}};
}

Choices<furniture::SpacingMode> spacingModeChoices() {
    using M = furniture::SpacingMode;
    return {{t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Count, evenly")), M::Count},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "Fixed step")), M::Step},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "As many as fit (minimum gap)")), M::MinGap},
            {t(QT_TRANSLATE_NOOP("fos::app::gui::EnumText", "At positions")), M::Positions}};
}

} // namespace fos::app::gui
