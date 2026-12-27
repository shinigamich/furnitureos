// SPDX-License-Identifier: AGPL-3.0-only
#include "theme_editor.hpp"

#include "theme_manager.hpp"
#include "fos/app/engine_text.hpp"

#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSaveFile>
#include <QVBoxLayout>

#include <algorithm>
#include <array>

namespace fos::app::gui {
namespace {

using Member = QColor ThemeColors::*;
constexpr std::array<Member, 8> kMembers{&ThemeColors::window, &ThemeColors::base,    &ThemeColors::text,
                                         &ThemeColors::highlight, &ThemeColors::button, &ThemeColors::viewTop,
                                         &ThemeColors::viewBottom, &ThemeColors::paper};

QString memberLabel(std::size_t i) {
    switch (i) {
    case 0: return ThemeEditorDialog::tr("Window:");
    case 1: return ThemeEditorDialog::tr("Fields and lists:");
    case 2: return ThemeEditorDialog::tr("Text:");
    case 3: return ThemeEditorDialog::tr("Accent / selection:");
    case 4: return ThemeEditorDialog::tr("Buttons:");
    case 5: return ThemeEditorDialog::tr("3D view background, top:");
    case 6: return ThemeEditorDialog::tr("3D view background, bottom:");
    default: return ThemeEditorDialog::tr("Drawing paper:");
    }
}

QPixmap swatch(const QColor& c) {
    QPixmap pm(28, 16);
    pm.fill(c);
    QPainter p(&pm);
    p.setPen(QColor(128, 128, 128));
    p.drawRect(0, 0, pm.width() - 1, pm.height() - 1);
    return pm;
}

} // namespace

ThemeEditorDialog::ThemeEditorDialog(const QString& select, QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Custom themes"));
    setObjectName(QStringLiteral("themeEditor"));
    themes_ = ThemeManager::instance().customThemes();

    list_ = new QListWidget(this);
    list_->setObjectName(QStringLiteral("themeList"));
    list_->setMinimumWidth(170);
    auto* newButton = new QPushButton(tr("New"), this);
    auto* newMenu = new QMenu(newButton);
    newMenu->addAction(tr("From the Light theme"), this, [this] { addTheme(lightTheme(), tr("My light theme")); });
    newMenu->addAction(tr("From the Dark theme"), this, [this] { addTheme(darkTheme(), tr("My dark theme")); });
    newButton->setMenu(newMenu);
    duplicate_ = new QPushButton(tr("Duplicate"), this);
    delete_ = new QPushButton(tr("Delete"), this);
    auto* importButton = new QPushButton(tr("Import…"), this);
    export_ = new QPushButton(tr("Export…"), this);
    connect(duplicate_, &QPushButton::clicked, this, [this] {
        if (const Theme* t = current()) addTheme(*t, tr("%1 copy").arg(t->name));
    });
    connect(delete_, &QPushButton::clicked, this, &ThemeEditorDialog::deleteCurrent);
    connect(importButton, &QPushButton::clicked, this, &ThemeEditorDialog::importTheme);
    connect(export_, &QPushButton::clicked, this, &ThemeEditorDialog::exportTheme);
    auto* listButtons = new QHBoxLayout;
    for (QPushButton* b : {newButton, duplicate_, delete_}) listButtons->addWidget(b);
    auto* fileButtons = new QHBoxLayout;
    fileButtons->addWidget(importButton);
    fileButtons->addWidget(export_);
    auto* left = new QVBoxLayout;
    left->addWidget(list_, 1);
    left->addLayout(listButtons);
    left->addLayout(fileButtons);

    name_ = new QLineEdit(this);
    name_->setObjectName(QStringLiteral("themeName"));
    name_->setMaxLength(kMaxThemeNameLength);
    connect(name_, &QLineEdit::editingFinished, this, &ThemeEditorDialog::renameCurrent);
    auto* form = new QFormLayout;
    form->addRow(tr("Name:"), name_);
    for (std::size_t i = 0; i < kMembers.size(); ++i) {
        auto* b = new QPushButton(this);
        b->setObjectName(QStringLiteral("themeColor%1").arg(i));
        connect(b, &QPushButton::clicked, this, [this, i] { editColor(static_cast<int>(i)); });
        colorButtons_.push_back(b);
        form->addRow(memberLabel(i), b);
    }
    sample3d_ = new QLabel(this);
    samplePaper_ = new QLabel(this);
    auto* samples = new QHBoxLayout;
    samples->addWidget(sample3d_);
    samples->addWidget(samplePaper_);
    samples->addStretch(1);
    form->addRow(tr("Preview:"), samples);
    auto* note = new QLabel(tr("Changes are previewed in the whole application at once. OK keeps the themes; "
                               "Cancel undoes all changes."),
                            this);
    note->setWordWrap(true);
    setTextRole(note, TextRole::Muted);
    form->addRow(note);

    auto* columns = new QHBoxLayout;
    columns->addLayout(left);
    columns->addLayout(form, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(columns, 1);
    layout->addWidget(buttons);

    connect(list_, &QListWidget::currentRowChanged, this, [this] { showCurrent(); });
    rebuildList(select);
    if (themes_.empty()) addTheme(darkTheme(), tr("My dark theme"));
}

QString ThemeEditorDialog::selectedTheme() const {
    const int row = list_->currentRow();
    return row >= 0 && row < static_cast<int>(themes_.size()) ? themes_[static_cast<std::size_t>(row)].name : QString();
}

Theme* ThemeEditorDialog::current() {
    const int row = list_->currentRow();
    return row >= 0 && row < static_cast<int>(themes_.size()) ? &themes_[static_cast<std::size_t>(row)] : nullptr;
}

void ThemeEditorDialog::rebuildList(const QString& select) {
    std::stable_sort(themes_.begin(), themes_.end(),
                     [](const Theme& a, const Theme& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
    updating_ = true;
    list_->clear();
    int row = themes_.empty() ? -1 : 0;
    for (std::size_t i = 0; i < themes_.size(); ++i) {
        list_->addItem(themes_[i].name);
        if (themes_[i].name == select) row = static_cast<int>(i);
    }
    list_->setCurrentRow(row);
    updating_ = false;
    showCurrent();
}

void ThemeEditorDialog::showCurrent() {
    if (updating_) return;
    const Theme* t = current();
    for (QWidget* w : std::initializer_list<QWidget*>{name_, duplicate_, delete_, export_}) w->setEnabled(t != nullptr);
    for (QPushButton* b : colorButtons_) b->setEnabled(t != nullptr);
    if (!t) {
        name_->clear();
        ThemeManager::instance().restore();
        return;
    }
    name_->setText(t->name);
    for (std::size_t i = 0; i < kMembers.size(); ++i) {
        const QColor c = t->colors.*kMembers[i];
        colorButtons_[i]->setIcon(swatch(c));
        colorButtons_[i]->setText(c.name().toUpper());
    }
    QPixmap view(120, 64);
    {
        QPainter p(&view);
        QLinearGradient g(0, 0, 0, view.height());
        g.setColorAt(0, t->colors.viewTop);
        g.setColorAt(1, t->colors.viewBottom);
        p.fillRect(view.rect(), g);
        p.fillRect(QRect(44, 18, 32, 34), QColor(205, 170, 125)); // a cabinet
        p.setPen(QColor(60, 45, 30));
        p.drawRect(QRect(44, 18, 32, 34));
    }
    sample3d_->setPixmap(view);
    QPixmap paper(90, 64);
    paper.fill(t->colors.paper);
    {
        QPainter p(&paper);
        p.setPen(QPen(Qt::black, 1.2));
        p.drawRect(QRect(16, 14, 40, 36));
        p.drawLine(16, 58, 56, 58);
        p.drawLine(66, 14, 66, 50);
    }
    samplePaper_->setPixmap(paper);
    ThemeManager::instance().preview(t->colors);
}

void ThemeEditorDialog::editColor(int index) {
    Theme* t = current();
    if (!t) return;
    QColor& c = t->colors.*kMembers[static_cast<std::size_t>(index)];
    const QColor chosen = QColorDialog::getColor(c, this, memberLabel(static_cast<std::size_t>(index)).remove(QLatin1Char(':')));
    if (!chosen.isValid()) return;
    c = QColor(chosen.red(), chosen.green(), chosen.blue()); // opaque
    showCurrent();
}

void ThemeEditorDialog::renameCurrent() {
    Theme* t = current();
    if (!t || name_->text().trimmed() == t->name) return;
    auto name = checkThemeName(name_->text());
    if (!name) {
        QMessageBox::warning(this, tr("Theme name"), engineText(name.error().message));
        name_->setText(t->name);
        return;
    }
    std::vector<Theme> others;
    for (const Theme& o : themes_)
        if (&o != t) others.push_back(o);
    t->name = uniqueThemeName(name.value(), others);
    rebuildList(t->name);
}

void ThemeEditorDialog::addTheme(const Theme& base, const QString& name) {
    Theme t = base;
    t.name = uniqueThemeName(name.left(kMaxThemeNameLength), themes_);
    themes_.push_back(t);
    rebuildList(t.name);
}

void ThemeEditorDialog::deleteCurrent() {
    const int row = list_->currentRow();
    if (row < 0 || row >= static_cast<int>(themes_.size())) return;
    themes_.erase(themes_.begin() + row);
    rebuildList(themes_.empty() ? QString() : themes_[static_cast<std::size_t>(std::max(0, row - 1))].name);
}

void ThemeEditorDialog::importTheme() {
    const QString path = QFileDialog::getOpenFileName(this, tr("Import theme"), QString(), tr("Themes (*.json)"));
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Import theme"), tr("%1 could not be read: %2").arg(path, file.errorString()));
        return;
    }
    auto theme = themeFromJson(file.read(64 * 1024));
    if (!theme) {
        QMessageBox::warning(this, tr("Import theme"),
                             tr("%1 is not a usable theme: %2").arg(path, engineText(theme.error().message)));
        return;
    }
    addTheme(theme.value(), theme.value().name);
}

void ThemeEditorDialog::exportTheme() {
    const Theme* t = current();
    if (!t) return;
    QString path = QFileDialog::getSaveFileName(this, tr("Export theme"), t->name + QStringLiteral(".json"),
                                                tr("Themes (*.json)"));
    if (path.isEmpty()) return;
    if (!path.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive)) path += QStringLiteral(".json");
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(themeToJson(*t)) < 0 || !file.commit())
        QMessageBox::warning(this, tr("Export theme"), tr("%1 could not be written: %2").arg(path, file.errorString()));
}

void ThemeEditorDialog::done(int result) {
    if (result == QDialog::Accepted) {
        renameCurrent();
        ThemeManager::instance().setCustomThemes(themes_);
    }
    ThemeManager::instance().restore();
    QDialog::done(result);
}

} // namespace fos::app::gui
