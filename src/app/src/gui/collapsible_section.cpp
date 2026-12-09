// SPDX-License-Identifier: AGPL-3.0-only
#include "collapsible_section.hpp"

#include <QGroupBox>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

namespace fos::app::gui {

namespace {
QString settingsKey(const QString& key) { return QStringLiteral("inspector/sections/") + key; }
} // namespace

bool sectionOpen(const QString& key, bool openByDefault) {
    return QSettings().value(settingsKey(key), openByDefault).toBool();
}

QWidget* collapsibleSection(QGroupBox* box, const QString& key, bool openByDefault) {
    auto* section = new QWidget(box->parentWidget());
    section->setObjectName(QStringLiteral("section:") + key);
    auto* layout = new QVBoxLayout(section);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* header = new QToolButton(section);
    header->setObjectName(QStringLiteral("sectionHeader:") + key);
    // "Material & edges": a lone '&' before a space is meant literally (as a button mnemonic it
    // showed as "Material_edges").
    header->setText(QString(box->title()).replace(QStringLiteral("& "), QStringLiteral("&& ")));
    header->setCheckable(true);
    header->setAutoRaise(true);
    header->setProperty("fosSection", true); // styled by the application style sheet
    header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    QFont bold = header->font();
    bold.setBold(true);
    header->setFont(bold);

    box->setTitle(QString());
    box->setFlat(true);
    box->setParent(section);
    layout->addWidget(header);
    layout->addWidget(box);

    const bool open = sectionOpen(key, openByDefault);
    header->setChecked(open);
    header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    box->setVisible(open);
    QObject::connect(header, &QToolButton::toggled, section, [header, box, key](bool on) {
        header->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
        box->setVisible(on);
        QSettings().setValue(settingsKey(key), on);
    });
    return section;
}

} // namespace fos::app::gui
