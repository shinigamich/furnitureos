// SPDX-License-Identifier: AGPL-3.0-only
#include "room_dialog.hpp"
#include "fos/app/parameter_rows.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/room_edit.hpp"
#include "fos/geometry/polygon.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <vector>

namespace fos::app::gui {
namespace {

QDoubleSpinBox* mmBox(QWidget* parent, double min, double max, double value) {
    auto* b = new QDoubleSpinBox(parent);
    b->setRange(min, max);
    b->setDecimals(1);
    b->setSingleStep(10);
    b->setSuffix(QObject::tr(" mm"));
    b->setValue(value);
    b->setKeyboardTracking(false);
    return b;
}

} // namespace

ColorField::ColorField(QWidget* parent) : QWidget(parent) {
    pick_ = new QPushButton(this);
    reset_ = new QPushButton(tr("Default"), this);
    auto* l = new QHBoxLayout(this);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(pick_, 1);
    l->addWidget(reset_);
    connect(pick_, &QPushButton::clicked, this, [this] {
        const domain::Color c = color_.value_or(domain::Color{200, 200, 200});
        const QColor chosen = QColorDialog::getColor(QColor(c.r, c.g, c.b), this, tr("Choose colour"));
        if (!chosen.isValid()) return;
        setColor(domain::Color{static_cast<std::uint8_t>(chosen.red()), static_cast<std::uint8_t>(chosen.green()),
                               static_cast<std::uint8_t>(chosen.blue())});
        emit changed();
    });
    connect(reset_, &QPushButton::clicked, this, [this] {
        setColor(std::nullopt);
        emit changed();
    });
    refresh();
}

void ColorField::setColor(std::optional<domain::Color> color) {
    color_ = color;
    refresh();
}

void ColorField::refresh() {
    if (color_) {
        const QColor c(color_->r, color_->g, color_->b);
        pick_->setText(c.name());
        const QColor text = c.lightness() > 140 ? Qt::black : Qt::white;
        pick_->setStyleSheet(QStringLiteral("background-color: %1; color: %2;").arg(c.name(), text.name()));
    } else {
        pick_->setText(tr("Default colour"));
        pick_->setStyleSheet(QString());
    }
    reset_->setEnabled(color_.has_value());
}

OpeningDialog::OpeningDialog(const project::RoomOpening& o, const project::RoomSettings& room, QWidget* parent)
    : QDialog(parent), base_(o) {
    setObjectName(QStringLiteral("openingDialog"));
    const bool door = o.kind == project::RoomOpening::Kind::Door;
    setWindowTitle(door ? tr("Door") : tr("Window"));
    offset_ = mmBox(this, 0, project::kMaxRoomDimension, o.offset);
    width_ = mmBox(this, 1, 100000, o.width);
    height_ = mmBox(this, 1, 100000, o.height);
    sill_ = mmBox(this, 0, 100000, o.sill);
    sill_->setEnabled(!door);
    wall_ = new QSpinBox(this);
    wall_->setRange(1, static_cast<int>(room.wallCount()));
    wall_->setValue(o.wall + 1);
    wall_->setObjectName(QStringLiteral("openingWall"));
    auto* length = new QLabel(this);
    const auto showLength = [this, length, room] {
        length->setText(tr("%1 mm long").arg(QString::number(project::roomWallLength(room, wall_->value() - 1), 'f', 0)));
    };
    connect(wall_, &QSpinBox::valueChanged, this, showLength);
    showLength();
    offset_->setObjectName(QStringLiteral("openingOffset"));
    width_->setObjectName(QStringLiteral("openingWidth"));
    height_->setObjectName(QStringLiteral("openingHeight"));
    sill_->setObjectName(QStringLiteral("openingSill"));
    offset_->setToolTip(tr("Distance from the start corner of the wall to the near edge of the opening"));
    auto* form = new QFormLayout;
    form->addRow(tr("Wall"), wall_);
    form->addRow(QString(), length);
    form->addRow(tr("Offset along the wall"), offset_);
    form->addRow(tr("Width"), width_);
    form->addRow(tr("Height"), height_);
    form->addRow(tr("Sill height"), sill_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

project::RoomOpening OpeningDialog::opening() const {
    project::RoomOpening o = base_;
    o.wall = wall_->value() - 1;
    o.offset = offset_->value();
    o.width = width_->value();
    o.height = height_->value();
    o.sill = base_.kind == project::RoomOpening::Kind::Door ? 0.0 : sill_->value();
    return o;
}

RoomDialog::RoomDialog(const std::optional<project::RoomSettings>& room, QWidget* parent) : QDialog(parent) {
    setObjectName(QStringLiteral("roomDialog"));
    setWindowTitle(tr("Room"));
    state_ = room ? *room : project::RoomSettings{4000, 3000, 2500.0, 100, {0, 0}};
    width_ = mmBox(this, 1, project::kMaxRoomDimension, state_.width);
    depth_ = mmBox(this, 1, project::kMaxRoomDimension, state_.depth);
    height_ = mmBox(this, 0, project::kMaxRoomDimension, state_.height.value_or(0.0));
    height_->setSpecialValueText(tr("not set"));
    wall_ = mmBox(this, 0, project::kMaxRoomDimension, state_.wallThickness);
    x_ = mmBox(this, -project::kMaxRoomDimension, project::kMaxRoomDimension, state_.origin.x);
    y_ = mmBox(this, -project::kMaxRoomDimension, project::kMaxRoomDimension, state_.origin.y);
    skirting_ = mmBox(this, 0, 2000, state_.skirtingHeight);
    skirting_->setSpecialValueText(tr("none"));
    width_->setObjectName(QStringLiteral("roomWidth"));
    depth_->setObjectName(QStringLiteral("roomDepth"));
    height_->setObjectName(QStringLiteral("roomHeight"));
    wall_->setObjectName(QStringLiteral("roomWallThickness"));
    outline_ = new QPlainTextEdit(this);
    outline_->setObjectName(QStringLiteral("roomOutline"));
    outline_->setMaximumHeight(90);
    outline_->setPlaceholderText(tr("Empty = rectangle. Otherwise one corner per line: x, y (mm), going around the room."));
    QStringList lines;
    for (const auto& v : state_.outline)
        lines << QStringLiteral("%1, %2").arg(v.x, 0, 'f', 1).arg(v.y, 0, 'f', 1);
    outline_->setPlainText(lines.join(QLatin1Char('\n')));
    ceiling_ = new QCheckBox(tr("Ceiling (needs a room height)"), this);
    ceiling_->setChecked(state_.ceiling);
    floorColor_ = new ColorField(this);
    floorColor_->setColor(state_.floorColor);
    wallColor_ = new ColorField(this);
    wallColor_->setColor(state_.wallColor);
    floorName_ = new QLineEdit(QString::fromStdString(state_.floorName), this);
    wallName_ = new QLineEdit(QString::fromStdString(state_.wallName), this);
    floorName_->setPlaceholderText(tr("Finish name, e.g. Oak parquet"));
    wallName_->setPlaceholderText(tr("Finish name, e.g. Matt white paint"));
    walls_ = new QListWidget(this);
    walls_->setObjectName(QStringLiteral("roomWalls"));
    walls_->setMaximumHeight(110);
    openings_ = new QListWidget(this);
    openings_->setObjectName(QStringLiteral("roomOpenings"));
    openings_->setMaximumHeight(120);
    auto* addWindow = new QPushButton(tr("Add window"), this);
    auto* addDoor = new QPushButton(tr("Add door"), this);
    editOpening_ = new QPushButton(tr("Edit…"), this);
    removeOpening_ = new QPushButton(tr("Remove"), this);
    addWindow->setObjectName(QStringLiteral("roomAddWindow"));
    addDoor->setObjectName(QStringLiteral("roomAddDoor"));
    auto* remove = new QPushButton(tr("Remove room"), this);
    error_ = new QLabel(this);
    error_->setObjectName(QStringLiteral("roomError"));
    error_->setWordWrap(true);
    error_->setStyleSheet(QStringLiteral("color: #c0392b;"));
    buttons_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons_->addButton(remove, QDialogButtonBox::DestructiveRole);
    remove->setVisible(room.has_value());

    auto* form = new QFormLayout;
    form->addRow(tr("Width (inner, X)"), width_);
    form->addRow(tr("Depth (inner, Y)"), depth_);
    form->addRow(tr("Height"), height_);
    form->addRow(tr("Wall thickness"), wall_);
    form->addRow(tr("Corner X"), x_);
    form->addRow(tr("Corner Y"), y_);
    form->addRow(tr("Polygon outline"), outline_);
    form->addRow(QString(), ceiling_);
    form->addRow(tr("Skirting height"), skirting_);
    form->addRow(tr("Floor"), floorColor_);
    form->addRow(tr("Floor finish"), floorName_);
    form->addRow(tr("Walls"), wallColor_);
    form->addRow(tr("Wall finish"), wallName_);
    form->addRow(tr("Hidden walls (checked)"), walls_);
    auto* openingButtons = new QHBoxLayout;
    openingButtons->addWidget(addWindow);
    openingButtons->addWidget(addDoor);
    openingButtons->addWidget(editOpening_);
    openingButtons->addWidget(removeOpening_);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(new QLabel(tr("Windows and doors"), this));
    layout->addWidget(openings_);
    layout->addLayout(openingButtons);
    layout->addWidget(error_);
    layout->addWidget(buttons_);

    connect(buttons_, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(remove, &QPushButton::clicked, this, [this] {
        remove_ = true;
        accept();
    });
    for (QDoubleSpinBox* b : {width_, depth_, height_, wall_, x_, y_, skirting_})
        connect(b, &QDoubleSpinBox::valueChanged, this, [this] { revalidate(); });
    connect(outline_, &QPlainTextEdit::textChanged, this, [this] {
        rebuildWalls();
        revalidate();
    });
    connect(ceiling_, &QCheckBox::toggled, this, [this] { revalidate(); });
    connect(walls_, &QListWidget::itemChanged, this, [this] { revalidate(); });
    connect(floorColor_, &ColorField::changed, this, [this] { revalidate(); });
    connect(wallColor_, &ColorField::changed, this, [this] { revalidate(); });
    connect(addWindow, &QPushButton::clicked, this, [this] { addOpening(project::RoomOpening::Kind::Window); });
    connect(addDoor, &QPushButton::clicked, this, [this] { addOpening(project::RoomOpening::Kind::Door); });
    connect(editOpening_, &QPushButton::clicked, this, &RoomDialog::editOpening);
    connect(openings_, &QListWidget::itemDoubleClicked, this, [this] { editOpening(); });
    connect(removeOpening_, &QPushButton::clicked, this, [this] {
        const int row = openings_->currentRow();
        if (row < 0 || static_cast<std::size_t>(row) >= state_.openings.size()) return;
        state_.openings.erase(state_.openings.begin() + row);
        rebuildOpenings();
        revalidate();
    });
    connect(openings_, &QListWidget::currentRowChanged, this, [this] {
        editOpening_->setEnabled(openings_->currentRow() >= 0);
        removeOpening_->setEnabled(openings_->currentRow() >= 0);
    });
    rebuildWalls();
    rebuildOpenings();
    revalidate();
}

std::optional<std::vector<geometry::Vec2>> RoomDialog::parseOutline(QString* error) const {
    std::vector<geometry::Vec2> pts;
    const QStringList lines = outline_->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    // "x, y", "x y" or "x; y"; with a semicolon or only a blank between the numbers a comma is the
    // decimal comma ("3000,5; 2000"). A unit after a number is ignored.
    static const QRegularExpression blanks(QStringLiteral("\\s+"));
    static const QRegularExpression sep(QStringLiteral("[\\s,]+"));
    static const QRegularExpression units(QString::fromUtf8("(?<=[\\d\\s])(mm|мм)(?=$|[\\s;,])"),
                                          QRegularExpression::CaseInsensitiveOption);
    int n = 0;
    for (const QString& raw : lines) {
        ++n;
        const QString line = QString(raw).remove(units).trimmed();
        QStringList parts = line.split(line.contains(QLatin1Char(';')) ? QRegularExpression(QStringLiteral(";")) : blanks,
                                       Qt::SkipEmptyParts);
        if (!line.contains(QLatin1Char(';')) &&
            (parts.size() != 2 || parts[0].endsWith(QLatin1Char(',')) || parts[1].startsWith(QLatin1Char(','))))
            parts = line.split(sep, Qt::SkipEmptyParts);
        const auto x = parts.size() == 2 ? parsePlainNumber(parts[0]) : std::nullopt;
        const auto y = parts.size() == 2 ? parsePlainNumber(parts[1]) : std::nullopt;
        if (!x || !y) {
            if (error) *error = tr("Outline line %1 is not \"x, y\": %2").arg(n).arg(raw.trimmed());
            return std::nullopt;
        }
        pts.push_back({*x, *y});
    }
    return pts;
}

project::RoomSettings RoomDialog::room() const {
    project::RoomSettings r = state_;
    r.width = width_->value();
    r.depth = depth_->value();
    r.height = height_->value() > 0 ? std::optional<double>(height_->value()) : std::nullopt;
    r.wallThickness = wall_->value();
    r.origin = {x_->value(), y_->value()};
    r.ceiling = ceiling_->isChecked();
    r.skirtingHeight = skirting_->value();
    r.floorColor = floorColor_->color();
    r.wallColor = wallColor_->color();
    r.floorName = floorName_->text().trimmed().toStdString();
    r.wallName = wallName_->text().trimmed().toStdString();
    r.outline.clear();
    if (const auto pts = parseOutline(); pts && !pts->empty()) project::setRoomOutline(r, *pts);
    r.hiddenWalls.clear();
    for (int i = 0; i < walls_->count(); ++i)
        if (walls_->item(i)->checkState() == Qt::Checked) r.hiddenWalls.push_back(i);
    return r;
}

QString RoomDialog::problem() const {
    QString parseError;
    if (!parseOutline(&parseError)) return parseError;
    const auto ok = project::checkRoomSettings(room());
    return ok ? QString() : engineText(ok.error().message);
}

void RoomDialog::revalidate() {
    const bool polygon = !room().outline.empty();
    for (QDoubleSpinBox* b : {width_, depth_, x_, y_}) b->setEnabled(!polygon);
    if (polygon) { // the extent follows the outline
        const project::RoomSettings r = room();
        const QSignalBlocker b1(width_), b2(depth_), b3(x_), b4(y_);
        width_->setValue(r.width);
        depth_->setValue(r.depth);
        x_->setValue(r.origin.x);
        y_->setValue(r.origin.y);
    }
    const QString p = problem();
    error_->setText(p);
    if (auto* ok = buttons_->button(QDialogButtonBox::Ok)) ok->setEnabled(p.isEmpty());
}

void RoomDialog::rebuildWalls() {
    std::vector<bool> keep;
    for (int i = 0; i < walls_->count(); ++i) keep.push_back(walls_->item(i)->checkState() == Qt::Checked);
    std::size_t count = 4;
    if (const auto pts = parseOutline(); pts && !pts->empty()) count = pts->size();
    else if (!pts) count = static_cast<std::size_t>(std::max(walls_->count(), 4));
    const QSignalBlocker block(walls_);
    walls_->clear();
    // Hidden walls of the incoming room are shown checked the first time.
    for (std::size_t i = 0; i < count; ++i) {
        auto* item = new QListWidgetItem(tr("Wall %1").arg(i + 1), walls_);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        const bool hidden = i < keep.size() ? keep[i]
                                            : std::binary_search(state_.hiddenWalls.begin(), state_.hiddenWalls.end(),
                                                                 static_cast<int>(i));
        item->setCheckState(hidden ? Qt::Checked : Qt::Unchecked);
    }
}

void RoomDialog::rebuildOpenings() {
    const int current = openings_->currentRow();
    openings_->clear();
    for (const auto& o : state_.openings) openings_->addItem(describeOpening(o));
    if (openings_->count() > 0) openings_->setCurrentRow(std::min(std::max(current, 0), openings_->count() - 1));
    editOpening_->setEnabled(openings_->currentRow() >= 0);
    removeOpening_->setEnabled(openings_->currentRow() >= 0);
}

void RoomDialog::addOpening(project::RoomOpening::Kind kind) {
    const project::RoomSettings r = room();
    project::RoomOpening o = defaultOpening(r, kind, 0, project::roomWallLength(r, 0) / 2.0);
    // Next free spot along wall 0 when the centre is taken is left to the typed numbers in the dialog.
    OpeningDialog dialog(o, r, this);
    if (dialog.exec() != QDialog::Accepted) return;
    state_.openings.push_back(dialog.opening());
    rebuildOpenings();
    openings_->setCurrentRow(openings_->count() - 1);
    revalidate();
}

void RoomDialog::editOpening() {
    const int row = openings_->currentRow();
    if (row < 0 || static_cast<std::size_t>(row) >= state_.openings.size()) return;
    auto& o = state_.openings[static_cast<std::size_t>(row)];
    OpeningDialog dialog(o, room(), this);
    if (dialog.exec() != QDialog::Accepted) return;
    o = dialog.opening();
    rebuildOpenings();
    revalidate();
}

} // namespace fos::app::gui
