// SPDX-License-Identifier: AGPL-3.0-only
#include "fos/app/generated_text.hpp"

#include "fos/project/project.hpp"
#include "fos/project/resolve.hpp"

#include <QCoreApplication>
#include <QHash>

#include <algorithm>
#include <array>

namespace fos::app {
namespace {

/// "{0} left stile": a piece of the front {0}.
constexpr std::array kNames = {
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Left side"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Right side"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Side A"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Side B"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Bottom"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Top"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Front rail"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Rear rail"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Plinth"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Plinth A"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Plinth B"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Back panel"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Back panel A"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Back panel B"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Shelf"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Fixed shelf"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Partition"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Door"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Door A"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Door B"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Left door"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Right door"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Sliding door"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Flap"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Drawer front"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Blind panel"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Drawer box left side"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Drawer box right side"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Drawer box front"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Drawer box back"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Drawer box bottom"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Inner drawer facia"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Inner drawer packer left"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Inner drawer packer right"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Desk top"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Left end panel"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Right end panel"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Modesty panel"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Appliance decor front"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "ABS 0.4 x 22 mm (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "ABS 2 x 22 mm (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Generic ABS 2 x 45 (placeholder)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Generic worktop 38 mm (placeholder)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Particleboard 18 mm (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "MDF 18 mm (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "HDF 3 mm (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Clear float glass 4 mm (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Adjustable cabinet foot 100 mm (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Ball-bearing drawer slide, side-mounted (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Concealed undermount runner (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Bar handle, 128 mm hole spacing (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Cam connector 15 mm with 8 mm bolt hole (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Chipboard screw 4x30 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Confirmat screw 7x50 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Wooden dowel 8x30 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Shelf support pin 5 mm (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Cup hinge 35 mm with mounting plate (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Cup hinge 35 mm, half overlay, 9.5 mm crank (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Cup hinge 35 mm, inset, 16 mm crank (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Lift mechanism for top-hinged flaps (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Sliding door system, two-lane top and bottom track (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Concealed cabinet hanger for a wall rail (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Steel wall rail for cabinet hangers, per metre (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Oval wardrobe rail 30x15, per metre (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "End support for oval wardrobe rail, screw-fixed (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Table leg with square mounting plate, cut to length (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Angle 30 x 30 x 3 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Cove cornice 60 x 60 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Quarter round R20 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Rectangle bar 40 x 20 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Round tube 25 x 2 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Square tube 20 x 20 x 2 (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Aluminium (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Steel (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "Wood (generic)"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} left stile"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} right stile"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} top rail"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} bottom rail"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} top glazing bead"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} bottom glazing bead"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} left glazing bead"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} right glazing bead"),
    QT_TRANSLATE_NOOP("fos::app::GeneratedText", "{0} panel"),
};

/// English name -> text of kNames.
const QHash<QString, const char*>& names() {
    static const QHash<QString, const char*> all = [] {
        QHash<QString, const char*> out;
        for (const char* name : kNames) out.insert(QString::fromUtf8(name), name);
        return out;
    }();
    return all;
}

/// Translation of a whole entry; null when there is none.
QString entryText(const QString& name) {
    const auto it = names().constFind(name);
    return it == names().constEnd() ? QString() : QCoreApplication::translate("fos::app::GeneratedText", it.value());
}

/// "Drawer front 2" = entry and number; null when it is not one.
QString numberedText(const QString& name) {
    if (const QString text = entryText(name); !text.isNull()) return text;
    const qsizetype space = name.lastIndexOf(QLatin1Char(' '));
    bool number = false;
    if (space > 0) name.mid(space + 1).toUInt(&number);
    const QString text = number ? entryText(name.left(space)) : QString();
    return text.isNull() ? text : text + name.mid(space);
}

QString pieceText(const QString& name) {
    for (const char* entry : kNames) {
        const QString form = QString::fromUtf8(entry);
        if (!form.startsWith(QLatin1String("{0}")) || !name.endsWith(QStringView(form).mid(3))) continue;
        const QString front = numberedText(name.left(name.size() - form.size() + 3));
        if (!front.isNull()) return entryText(form).replace(QLatin1String("{0}"), front);
    }
    return {};
}

template <class Entries> void localizeEntries(Entries& entries) {
    for (auto& e : entries) e.name = generatedText(e.name).toStdString();
}

} // namespace

QString generatedText(const std::string& name) {
    const QString plain = QString::fromStdString(name);
    QString text = numberedText(plain);
    if (text.isNull()) text = pieceText(plain);
    return text.isNull() ? plain : text;
}

std::string storedName(const std::string& edited, const std::string& original) {
    return edited == generatedText(original).toStdString() ? original : edited;
}

void localizeNames(project::Resolved& resolved) {
    for (auto& assembly : resolved.model.assemblies) localizeEntries(assembly.parts);
    localizeEntries(resolved.model.materials);
    localizeEntries(resolved.model.edgeBands);
    localizeEntries(resolved.model.hardwareCatalog);
    localizeEntries(resolved.model.profileSections);
}

void localizeNewPanels(const project::Project& before, project::Project& after) {
    const bool converted = std::any_of(before.items.begin(), before.items.end(), [&](const project::Item& item) {
        return item.isCabinet() && after.findItem(item.id()) == nullptr;
    });
    if (!converted) return;
    for (project::Item& item : after.items)
        if (project::PanelItem* panel = item.panel(); panel != nullptr && before.findItem(item.id()) == nullptr)
            panel->panel.name = generatedText(panel->panel.name).toStdString();
}

QStringList generatedNames() {
    QStringList out;
    for (const char* name : kNames) out << QString::fromUtf8(name);
    return out;
}

} // namespace fos::app
