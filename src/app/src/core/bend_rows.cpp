// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/bend_rows.hpp"

#include "fos/app/parameter_rows.hpp"
#include "fos/app/session.hpp"
#include "fos/core/units.hpp"

#include <QCoreApplication>

#include <algorithm>

namespace fos::app {
namespace {

[[maybe_unused]] const char* const kBendKeys[] = {
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Bend panel {0}"),
    QT_TRANSLATE_NOOP("fos::app::CommandText", "Remove bend of panel {0}"),
};

class BendText {
    Q_DECLARE_TR_FUNCTIONS(BendText)
};

QString number(double v) { return QString::fromStdString(core::formatLength(v)); }

/// Plain number with an optional trailing degree sign.
std::optional<double> parseValue(QString text) {
    text = text.trimmed();
    if (text.endsWith(QChar(0x00B0))) text.chop(1);
    return parsePlainNumber(text.trimmed());
}

core::Error invalid(const QString& message) {
    return core::makeError(core::ErrorCode::InvalidArgument, message.toStdString());
}

} // namespace

BendInput bendInput(const std::optional<project::PanelBendInfo>& info) {
    BendInput in;
    if (!info) return in;
    in.bent = true;
    in.radius = number(info->bend.radius);
    in.angle = number(info->bend.angle);
    in.straightBefore = number(info->bend.straightBefore);
    in.straightAfter = number(std::max(0.0, info->straightAfter));
    in.direction = info->bend.direction;
    in.radiusOn = info->bend.radiusOn;
    in.developedOn = info->bend.developedOn;
    return in;
}

core::Result<BendRequest> bendRequest(const BendInput& input) {
    BendRequest req;
    if (!input.bent) return req;
    const auto need = [](const QString& text, const QString& field) -> core::Result<double> {
        if (text.trimmed().isEmpty()) return invalid(BendText::tr("Enter the %1.").arg(field));
        const auto v = parseValue(text);
        if (!v) return invalid(BendText::tr("The %1 “%2” is not a number.").arg(field, text.trimmed()));
        return *v;
    };
    domain::PartBend b;
    auto r = need(input.radius, BendText::tr("bend radius"));
    if (!r) return r.error();
    b.radius = r.value();
    auto a = need(input.angle, BendText::tr("bend angle"));
    if (!a) return a.error();
    b.angle = a.value();
    auto s = need(input.straightBefore, BendText::tr("straight before the bend"));
    if (!s) return s.error();
    b.straightBefore = s.value();
    b.direction = input.direction;
    b.radiusOn = input.radiusOn;
    b.developedOn = input.developedOn;
    req.bend = b;
    if (!input.straightAfter.trimmed().isEmpty()) {
        auto after = need(input.straightAfter, BendText::tr("straight after the bend"));
        if (!after) return after.error();
        req.straightAfter = after.value();
    }
    return req;
}

core::Result<void> applyBend(Session& session, const std::string& itemId, const BendInput& input) {
    auto req = bendRequest(input);
    if (!req) return req.error();
    return session.execute(project::commands::setPanelBend(itemId, req.value().bend, req.value().straightAfter));
}

QString bendSurfaceText(domain::BendSurface surface) {
    switch (surface) {
    case domain::BendSurface::Inner: return BendText::tr("inner surface");
    case domain::BendSurface::Neutral: return BendText::tr("neutral layer (middle)");
    case domain::BendSurface::Outer: return BendText::tr("outer surface");
    }
    return {};
}

QString bendDirectionText(domain::BendDirection direction) {
    return direction == domain::BendDirection::TowardA ? BendText::tr("Face A inside") : BendText::tr("Face B inside");
}

QString bendSummary(const std::optional<project::PanelBendInfo>& info) {
    if (!info) return {};
    return BendText::tr("Flat blank %1 mm; arc %2 mm on the %3; lead-out %4 mm")
        .arg(number(info->length), number(info->arcLength), bendSurfaceText(info->bend.developedOn),
             number(info->straightAfter));
}

} // namespace fos::app
