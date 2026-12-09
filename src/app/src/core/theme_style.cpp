// SPDX-License-Identifier: AGPL-3.0-only
// The application style sheet generated from the theme's design tokens (fos/app/theme.hpp).
// One sheet for the whole application: flat surfaces, 1 px separators, rounded controls, an
// 8 px spacing grid and the accent colour only for selection / active / focus states.
#include "fos/app/theme.hpp"

#include <QRegularExpression>

#include <algorithm>
#include <map>

namespace fos::app {
namespace {

using Vars = std::map<QString, QString>;

/// Replaces every "@{name}" in `sheet` with vars[name].
QString expand(QString sheet, const Vars& vars) {
    for (const auto& [name, value] : vars) sheet.replace(QStringLiteral("@{") + name + QLatin1Char('}'), value);
    return sheet;
}

/// Status-text roles (every mode).
constexpr const char* kRoleSheet = R"(
[fosRole="error"] { color: @{danger}; }
[fosRole="warning"] { color: @{warning}; }
[fosRole="muted"] { color: @{textMuted}; }
[fosRole="success"] { color: @{success}; }
)";

/// The complete look (Fusion modes). Paddings use the 8 px grid (4 / 8 / 12 / 16 px).
constexpr const char* kSheet = R"(
QMainWindow { background: @{surface0}; }
QMainWindow::separator { background: @{surface0}; width: 3px; height: 3px; }
QMainWindow::separator:hover { background: @{accent}; }
QDialog, QDockWidget > QWidget { background: @{surface1}; }

QDockWidget { color: @{textMuted}; font-weight: 600;
  titlebar-close-icon: url("@{icons}/close.svg"); titlebar-normal-icon: url("@{icons}/float.svg"); }
QDockWidget::title { background: @{surface1}; text-align: left; padding: 6px 8px;
  border-bottom: 1px solid @{border}; }
QDockWidget::close-button, QDockWidget::float-button { background: transparent; border: none;
  border-radius: 4px; padding: 2px; icon-size: 12px; }
QDockWidget::close-button:hover, QDockWidget::float-button:hover { background: @{surfaceHover}; }
QDockWidget::close-button:pressed, QDockWidget::float-button:pressed { background: @{surfacePressed}; }

QTabWidget::pane { border: none; border-top: 1px solid @{border}; top: -1px; }
QTabWidget::tab-bar { left: 4px; }
QTabBar { background: transparent; qproperty-drawBase: 0; }
QTabBar::tab { background: transparent; color: @{textMuted}; border: none;
  border-bottom: 2px solid transparent; padding: 6px 12px; margin: 0px 2px; }
QTabBar::tab:hover { color: @{text}; background: @{surfaceHover};
  border-top-left-radius: 4px; border-top-right-radius: 4px; }
QTabBar::tab:selected { color: @{text}; background: transparent; border-bottom: 2px solid @{accent}; }
QTabBar::tab:disabled { color: @{textDisabled}; }
QTabBar::tab:bottom { border-bottom: none; border-top: 2px solid transparent; border-radius: 0px; }
QTabBar::tab:bottom:hover { border-bottom-left-radius: 4px; border-bottom-right-radius: 4px; }
QTabBar::tab:bottom:selected { border-top: 2px solid @{accent}; }
QTabBar QToolButton { background: @{surface1}; border: none; border-radius: 4px; padding: 0px; }
QTabBar QToolButton:hover { background: @{surfaceHover}; }
QTabBar::close-button { image: url("@{icons}/close.svg"); subcontrol-position: right; border-radius: 3px; }
QTabBar::close-button:hover { background: @{surfacePressed}; }

QToolBar { background: @{surface1}; border: none; border-bottom: 1px solid @{border}; spacing: 2px;
  padding: 4px 8px; }
QToolBar::separator { background: @{border}; width: 1px; margin: 4px 6px; }
QToolBar::separator:vertical { height: 1px; margin: 6px 4px; }
QToolBar QLabel { color: @{textMuted}; padding: 0px 2px 0px 6px; }
QToolButton { background: transparent; color: @{text}; border: 1px solid transparent;
  border-radius: @{radius}px; padding: 3px; }
QToolButton:hover { background: @{surfaceHover}; }
QToolButton:pressed { background: @{surfacePressed}; }
QToolButton:checked { background: @{accentMuted}; }
QToolButton:checked:hover { background: @{accentMutedHover}; }
QToolButton:disabled { color: @{textDisabled}; }
QToolButton[popupMode="1"] { padding-right: 16px; }
QToolButton[popupMode="2"] { padding-right: 14px; }
QToolButton::menu-button { border: none; width: 14px; border-top-right-radius: @{radius}px;
  border-bottom-right-radius: @{radius}px; }
QToolButton::menu-button:hover { background: @{surfacePressed}; }
QToolButton::menu-indicator, QToolButton::menu-arrow { image: url("@{icons}/chevron-down.svg");
  subcontrol-origin: padding; subcontrol-position: center right; width: 8px; height: 8px; right: 3px; }

QToolButton[fosSection="true"] { background: transparent; color: @{text}; font-weight: 600;
  border: none; border-bottom: 1px solid @{border}; border-radius: 0px; padding: 6px 4px; margin-top: 4px; }
QToolButton[fosSection="true"]:hover { background: @{surfaceHover}; }
QToolButton[fosSection="true"]:checked { background: transparent; }
QToolButton[fosSection="true"]:checked:hover { background: @{surfaceHover}; }

QMenuBar { background: transparent; color: @{text}; border: none; }
QMenuBar::item { background: transparent; padding: 4px 8px; border-radius: 4px; }
QMenuBar::item:selected, QMenuBar::item:pressed { background: @{surfaceHover}; }
QMenu { background: @{surface2}; color: @{text}; border: 1px solid @{borderStrong};
  border-radius: @{radiusLarge}px; padding: 4px; }
QMenu::item { background: transparent; padding: 5px 24px 5px 8px; border-radius: 4px; margin: 0px; }
QMenu::item:selected { background: @{accentMuted}; color: @{text}; }
QMenu::item:disabled { color: @{textDisabled}; background: transparent; }
QMenu::separator { height: 1px; background: @{border}; margin: 4px 8px; }
QMenu::icon { padding-left: 4px; }
QMenu::indicator { width: 14px; height: 14px; padding-left: 4px; }
QMenu::indicator:checked { image: url("@{icons}/check-plain.svg"); }
QMenu::right-arrow { image: url("@{icons}/chevron-right.svg"); width: 10px; height: 10px; right: 6px; }

QLineEdit, QAbstractSpinBox, QComboBox, QTextEdit, QPlainTextEdit {
  background: @{field}; color: @{text}; border: 1px solid @{fieldBorder}; border-radius: 4px;
  selection-background-color: @{accent}; selection-color: @{onAccent}; }
QLineEdit, QAbstractSpinBox, QComboBox { padding: 3px 6px; }
QLineEdit:hover, QAbstractSpinBox:hover, QComboBox:hover, QTextEdit:hover, QPlainTextEdit:hover {
  border-color: @{borderStrong}; }
QLineEdit:focus, QAbstractSpinBox:focus, QComboBox:focus, QTextEdit:focus, QPlainTextEdit:focus,
QComboBox:on { border-color: @{focusRing}; }
QLineEdit:disabled, QAbstractSpinBox:disabled, QComboBox:disabled, QTextEdit:disabled,
QPlainTextEdit:disabled { color: @{textDisabled}; background: @{surface1}; border-color: @{border}; }
QLineEdit[readOnly="true"] { background: @{surface1}; }
QAbstractSpinBox { padding-right: 18px; }
QAbstractSpinBox::up-button, QAbstractSpinBox::down-button { subcontrol-origin: border; width: 16px;
  background: transparent; border: none; margin-right: 1px; }
QAbstractSpinBox::up-button { subcontrol-position: top right; margin-top: 1px; border-top-right-radius: 3px; }
QAbstractSpinBox::down-button { subcontrol-position: bottom right; margin-bottom: 1px;
  border-bottom-right-radius: 3px; }
QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover { background: @{surfaceHover}; }
QAbstractSpinBox::up-button:pressed, QAbstractSpinBox::down-button:pressed { background: @{surfacePressed}; }
QAbstractSpinBox::up-arrow { image: url("@{icons}/chevron-up.svg"); width: 8px; height: 8px; }
QAbstractSpinBox::down-arrow { image: url("@{icons}/chevron-down.svg"); width: 8px; height: 8px; }
QAbstractSpinBox::up-arrow:disabled, QAbstractSpinBox::up-arrow:off {
  image: url("@{icons}/chevron-up-disabled.svg"); }
QAbstractSpinBox::down-arrow:disabled, QAbstractSpinBox::down-arrow:off {
  image: url("@{icons}/chevron-down-disabled.svg"); }
QComboBox { padding-right: 22px; }
QComboBox::drop-down { subcontrol-origin: padding; subcontrol-position: center right; width: 20px;
  border: none; background: transparent; }
QComboBox::down-arrow { image: url("@{icons}/chevron-down.svg"); width: 10px; height: 10px; }
QComboBox::down-arrow:disabled { image: url("@{icons}/chevron-down-disabled.svg"); }
QComboBox QAbstractItemView { background: @{surface2}; color: @{text}; border: 1px solid @{borderStrong};
  selection-background-color: @{accentMuted}; selection-color: @{text}; outline: 0px; padding: 4px; }

QPushButton { background: @{button}; color: @{text}; border: 1px solid @{buttonBorder};
  border-radius: @{radius}px; padding: 5px 16px; min-width: 56px; }
QPushButton:hover { background: @{buttonHover}; }
QPushButton:pressed { background: @{surfacePressed}; }
QPushButton:checked { background: @{accentMuted}; border-color: @{accentMuted}; }
QPushButton:focus { border-color: @{focusRing}; }
QPushButton:default, QPushButton[fosPrimary="true"] { background: @{accent}; color: @{onAccent};
  border-color: @{accent}; }
QPushButton:default:hover, QPushButton[fosPrimary="true"]:hover { background: @{accentHover};
  border-color: @{accentHover}; }
QPushButton:default:focus, QPushButton[fosPrimary="true"]:focus { border-color: @{focusOnAccent}; }
QPushButton:disabled { color: @{textDisabled}; background: @{surface1}; border-color: @{border}; }
QPushButton:flat { background: transparent; border: none; }
QPushButton:flat:hover { background: @{surfaceHover}; }
QPushButton::menu-indicator { image: url("@{icons}/chevron-down.svg"); subcontrol-origin: padding;
  subcontrol-position: center right; width: 8px; height: 8px; left: 8px; }

QCheckBox, QRadioButton { spacing: 8px; color: @{text}; background: transparent; }
QCheckBox:disabled, QRadioButton:disabled { color: @{textDisabled}; }
QCheckBox::indicator, QRadioButton::indicator, QGroupBox::indicator, QAbstractItemView::indicator {
  width: 14px; height: 14px; border: 1px solid @{indicatorBorder}; background: @{field}; }
QCheckBox::indicator, QGroupBox::indicator, QAbstractItemView::indicator { border-radius: 3px; }
QRadioButton::indicator { border-radius: 8px; }
QCheckBox::indicator:hover, QRadioButton::indicator:hover, QGroupBox::indicator:hover {
  border-color: @{accent}; }
QCheckBox::indicator:checked, QGroupBox::indicator:checked, QAbstractItemView::indicator:checked {
  background: @{accent}; border-color: @{accent}; image: url("@{icons}/check.svg"); }
QCheckBox::indicator:indeterminate, QAbstractItemView::indicator:indeterminate {
  background: @{accent}; border-color: @{accent}; image: url("@{icons}/dash.svg"); }
QRadioButton::indicator:checked { background: @{accent}; border-color: @{accent};
  image: url("@{icons}/radio.svg"); }
QCheckBox::indicator:disabled, QRadioButton::indicator:disabled, QGroupBox::indicator:disabled {
  background: @{surface1}; border-color: @{border}; }
QCheckBox::indicator:checked:disabled, QRadioButton::indicator:checked:disabled,
QCheckBox::indicator:indeterminate:disabled { background: @{accentMuted}; border-color: @{accentMuted}; }

QAbstractScrollArea { border: none; }
QDialog QAbstractScrollArea, QDialog QTextEdit, QDialog QPlainTextEdit { border: 1px solid @{border}; }
QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }
QAbstractItemView { background: @{view}; alternate-background-color: @{viewAlternate}; color: @{text};
  selection-background-color: @{accentMuted}; selection-color: @{text}; outline: 0px; }
QTreeView, QTableView { qproperty-alternatingRowColors: 1; }
QTableView { gridline-color: @{view}; qproperty-showGrid: 0; }
QAbstractItemView::item { padding: 2px 4px; border: none; }
QTableView::item { padding: 0px 4px; }
QAbstractItemView::item:hover { background: @{surfaceHover}; }
QAbstractItemView::item:selected { background: @{accentMuted}; color: @{text}; }
QAbstractItemView::item:selected:!active { background: @{selectionInactive}; color: @{text}; }
QTreeView::branch { background: transparent; }
QTreeView::branch:selected { background: @{accentMuted}; }
QTreeView::branch:selected:!active { background: @{selectionInactive}; }
QTreeView::branch:has-children:!has-siblings:closed, QTreeView::branch:closed:has-children:has-siblings {
  border-image: none; image: url("@{icons}/chevron-right.svg"); }
QTreeView::branch:open:has-children:!has-siblings, QTreeView::branch:open:has-children:has-siblings {
  border-image: none; image: url("@{icons}/chevron-down.svg"); }
QHeaderView { background: @{view}; border: none; border-bottom: 1px solid @{border}; }
QHeaderView::section { background: @{view}; color: @{textMuted}; border: none;
  border-right: 1px solid @{border}; padding: 4px 8px; font-weight: 600; }
QHeaderView::section:horizontal:last { border-right: none; }
QHeaderView::section:vertical { border-right: 1px solid @{border}; border-bottom: none; padding: 0px 6px; }
QHeaderView::section:hover { background: @{surfaceHover}; color: @{text}; }
QHeaderView::down-arrow { image: url("@{icons}/chevron-down.svg"); width: 8px; height: 8px;
  subcontrol-position: center right; right: 4px; }
QHeaderView::up-arrow { image: url("@{icons}/chevron-up.svg"); width: 8px; height: 8px;
  subcontrol-position: center right; right: 4px; }
QTableCornerButton::section { background: @{view}; border: none; }

QScrollBar:vertical { background: transparent; width: 10px; margin: 0px; border: none; }
QScrollBar:horizontal { background: transparent; height: 10px; margin: 0px; border: none; }
QScrollBar::handle { background: @{scrollHandle}; border-radius: 3px; }
QScrollBar::handle:vertical { min-height: 24px; margin: 2px 2px 2px 2px; }
QScrollBar::handle:horizontal { min-width: 24px; margin: 2px 2px 2px 2px; }
QScrollBar::handle:hover, QScrollBar::handle:pressed { background: @{scrollHandleHover}; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0px; height: 0px; border: none; background: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: none; }

QStatusBar { background: @{surface0}; color: @{textMuted}; border-top: 1px solid @{border}; }
QStatusBar::item { border: none; }
QStatusBar QLabel { color: @{textMuted}; padding: 0px 8px; }
QSizeGrip { width: 12px; height: 12px; }

QToolTip { background: @{surface2}; color: @{text}; border: 1px solid @{borderStrong};
  border-radius: 4px; padding: 4px 8px; }

QSplitter::handle { background: @{surface0}; }
QSplitter::handle:horizontal { width: 3px; }
QSplitter::handle:vertical { height: 3px; }
QSplitter::handle:hover { background: @{accent}; }

QGroupBox { border: none; border-top: 1px solid @{border}; margin-top: 18px; padding-top: 8px; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 0px;
  padding: 0px 8px 2px 0px; color: @{textMuted}; }
QGroupBox:flat { border: none; margin-top: 0px; padding-top: 0px; }
QGroupBox[title=""] { border: none; margin-top: 0px; padding-top: 4px; }

QFrame[frameShape="4"] { border: none; background: @{border}; max-height: 1px; min-height: 1px; }
QFrame[frameShape="5"] { border: none; background: @{border}; max-width: 1px; min-width: 1px; }

QProgressBar { background: @{field}; color: @{text}; border: 1px solid @{fieldBorder}; border-radius: 4px;
  text-align: center; min-height: 16px; }
QProgressBar::chunk { background: @{accent}; border-radius: 3px; }
QSlider::groove:horizontal { height: 4px; background: @{borderStrong}; border-radius: 2px; }
QSlider::sub-page:horizontal { background: @{accent}; border-radius: 2px; }
QSlider::handle:horizontal { width: 14px; height: 14px; margin: -5px 0px; border-radius: 7px;
  background: @{text}; }
QSlider::groove:vertical { width: 4px; background: @{borderStrong}; border-radius: 2px; }
QSlider::handle:vertical { width: 14px; height: 14px; margin: 0px -5px; border-radius: 7px; background: @{text}; }
)";

Vars tokenVars(const ThemeColors& colors, const QString& iconDir) {
    const ThemeTokens t = themeTokens(colors);
    const bool dark = isDarkTheme(colors);
    const auto n = [](const QColor& c) { return c.name(); };
    return {
        {QStringLiteral("surface0"), n(t.surface0)},
        {QStringLiteral("surface1"), n(t.surface1)},
        {QStringLiteral("surface2"), n(t.surface2)},
        {QStringLiteral("surfaceHover"), n(t.surfaceHover)},
        {QStringLiteral("surfacePressed"), n(t.surfacePressed)},
        {QStringLiteral("field"), n(t.field)},
        {QStringLiteral("view"), n(t.view)},
        {QStringLiteral("viewAlternate"), n(t.viewAlternate)},
        {QStringLiteral("border"), n(t.border)},
        {QStringLiteral("borderStrong"), n(t.borderStrong)},
        {QStringLiteral("text"), n(t.text)},
        {QStringLiteral("textMuted"), n(t.textMuted)},
        {QStringLiteral("textDisabled"), n(t.textDisabled)},
        {QStringLiteral("accent"), n(t.accent)},
        {QStringLiteral("accentHover"), n(t.accentHover)},
        {QStringLiteral("accentMuted"), n(t.accentMuted)},
        {QStringLiteral("accentMutedHover"), n(mixColors(t.accentMuted, t.accent, 0.2))},
        {QStringLiteral("selectionInactive"), n(mixColors(t.accentMuted, t.view, 0.45))},
        {QStringLiteral("onAccent"), n(t.onAccent)},
        {QStringLiteral("focusRing"), n(t.focusRing)},
        {QStringLiteral("focusOnAccent"), n(mixColors(t.accent, t.onAccent, 0.5))},
        {QStringLiteral("danger"), n(t.danger)},
        {QStringLiteral("warning"), n(t.warning)},
        {QStringLiteral("success"), n(t.success)},
        // Dark themes: fields are darker than the panel, a quiet outline is enough; light themes
        // have white fields on a light panel and need a visible outline.
        {QStringLiteral("fieldBorder"), n(dark ? t.border : t.borderStrong)},
        {QStringLiteral("indicatorBorder"), n(dark ? t.borderStrong : mixColors(t.borderStrong, t.text, 0.15))},
        {QStringLiteral("button"), n(dark ? t.surfaceHover : t.surface2)},
        {QStringLiteral("buttonHover"), n(dark ? t.surfacePressed : t.surfaceHover)},
        {QStringLiteral("buttonBorder"), n(dark ? t.surfaceHover : t.borderStrong)},
        {QStringLiteral("scrollHandle"), n(mixColors(t.surface1, t.text, dark ? 0.22 : 0.25))},
        {QStringLiteral("scrollHandleHover"), n(mixColors(t.surface1, t.text, dark ? 0.38 : 0.42))},
        {QStringLiteral("radius"), QString::number(t.radius)},
        {QStringLiteral("radiusLarge"), QString::number(t.radiusLarge)},
        {QStringLiteral("icons"), iconDir},
    };
}

QByteArray svg(const QString& body) {
    return QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"16\" height=\"16\" viewBox=\"0 0 16 16\">"
                          "%1</svg>")
        .arg(body)
        .toUtf8();
}

QByteArray strokeSvg(const QString& path, const QColor& color, double width = 1.6) {
    return svg(QStringLiteral("<path d=\"%1\" fill=\"none\" stroke=\"%2\" stroke-width=\"%3\" "
                              "stroke-linecap=\"round\" stroke-linejoin=\"round\"/>")
                   .arg(path, color.name())
                   .arg(width));
}

} // namespace

QString themeStyleSheet(const ThemeColors& colors, bool fusion, const QString& iconDir) {
    const Vars vars = tokenVars(colors, iconDir);
    QString css = expand(QString::fromLatin1(kRoleSheet), vars);
    if (!fusion) return css;
    QString sheet = expand(QString::fromLatin1(kSheet), vars);
    if (iconDir.isEmpty()) {
        // No indicator images: drop the declarations that would point at them.
        static const QRegularExpression urlDeclaration(QStringLiteral("[A-Za-z-]+:\\s*url\\(\"/[^\"]*\"\\);?"));
        sheet.remove(urlDeclaration);
    }
    return css + sheet;
}

std::vector<std::pair<QString, QByteArray>> themeIndicatorSvgs(const ThemeColors& colors) {
    const ThemeTokens t = themeTokens(colors);
    const QString down = QStringLiteral("M4 6 L8 10 L12 6"), up = QStringLiteral("M4 10 L8 6 L12 10");
    const QString right = QStringLiteral("M6 4 L10 8 L6 12");
    const QString check = QStringLiteral("M3.5 8.5 L6.5 11.5 L12.5 4.5");
    return {
        {QStringLiteral("chevron-down.svg"), strokeSvg(down, t.textMuted)},
        {QStringLiteral("chevron-up.svg"), strokeSvg(up, t.textMuted)},
        {QStringLiteral("chevron-right.svg"), strokeSvg(right, t.textMuted)},
        {QStringLiteral("chevron-down-disabled.svg"), strokeSvg(down, t.textDisabled)},
        {QStringLiteral("chevron-up-disabled.svg"), strokeSvg(up, t.textDisabled)},
        {QStringLiteral("check.svg"), strokeSvg(check, t.onAccent, 2.0)},
        {QStringLiteral("check-plain.svg"), strokeSvg(check, t.text, 1.8)},
        {QStringLiteral("dash.svg"), strokeSvg(QStringLiteral("M4 8 L12 8"), t.onAccent, 2.0)},
        {QStringLiteral("radio.svg"), svg(QStringLiteral("<circle cx=\"8\" cy=\"8\" r=\"3\" fill=\"%1\"/>")
                                              .arg(t.onAccent.name()))},
        {QStringLiteral("close.svg"), strokeSvg(QStringLiteral("M4.5 4.5 L11.5 11.5 M11.5 4.5 L4.5 11.5"),
                                                t.textMuted, 1.4)},
        {QStringLiteral("float.svg"),
         strokeSvg(QStringLiteral("M6 3.5 H12.5 V10 M3.5 6 H10 V12.5 H3.5 Z"), t.textMuted, 1.3)},
    };
}

} // namespace fos::app
