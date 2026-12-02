// SPDX-License-Identifier: AGPL-3.0-only
#include "empty_state_overlay.hpp"

#include "icons.hpp"
#include "theme_manager.hpp"

#include "fos/app/samples.hpp"

#include <QCheckBox>
#include <QEvent>
#include <QLabel>
#include <QMenu>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

namespace fos::app::gui {

namespace {
QToolButton* actionButton(QWidget* parent, const QString& icon, const QString& text, const QString& name) {
    auto* b = new QToolButton(parent);
    b->setObjectName(name);
    b->setIcon(fosIcon(icon));
    b->setIconSize(QSize(24, 24));
    b->setText(text);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    b->setAutoRaise(true);
    b->setCursor(Qt::PointingHandCursor);
    b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return b;
}

/// Opens `menu` under `button` on click. QToolButton::setMenu would draw a small menu arrow in
/// the corner of the wide text button; the trailing "…" already says that a choice follows.
void attachMenu(QToolButton* button, QMenu* menu) {
    QObject::connect(button, &QToolButton::clicked, menu, [button, menu] {
        menu->setMinimumWidth(button->width());
        menu->popup(button->mapToGlobal(QPoint(0, button->height())));
    });
}
} // namespace

EmptyStateOverlay::EmptyStateOverlay(QWidget* view) : QFrame(view) {
    setObjectName(QStringLiteral("emptyStateOverlay"));
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Window);

    auto* title = new QLabel(tr("<b>The project is empty.</b> Start with one of these:"), this);
    auto* draw = actionButton(this, QStringLiteral("tool-draw-panel"), tr("Draw a panel  (P)"),
                              QStringLiteral("emptyStateDrawPanel"));
    draw->setToolTip(tr("Click a start corner on the grid, then the opposite corner — or type a size such as 600x400"));
    auto* tmpl = actionButton(this, QStringLiteral("cabinet"), tr("Add a cabinet from a template…"),
                              QStringLiteral("emptyStateTemplate"));
    auto* tmplMenu = new QMenu(tmpl);
    for (TemplateKind kind : allTemplates())
        tmplMenu->addAction(templateTitle(kind) + QStringLiteral("…"), this, [this, kind] { emit templateRequested(kind); });
    attachMenu(tmpl, tmplMenu);
    auto* sample = actionButton(this, QStringLiteral("sample"), tr("Open a sample project…"),
                                QStringLiteral("emptyStateSample"));
    auto* sampleMenu = new QMenu(sample);
    for (const SampleProject& s : sampleProjects()) {
        QAction* a = sampleMenu->addAction(s.title, this, [this, key = s.key] { emit sampleRequested(key); });
        a->setToolTip(s.description);
    }
    attachMenu(sample, sampleMenu);
    auto* tip = new QLabel(tr("Tip: while a tool runs, type a size (600x400) or a distance and press Enter. "
                              "Panel between (B) fills the gap between two panels."),
                           this);
    tip->setWordWrap(true);
    setTextRole(tip, TextRole::Muted);
    dontShow_ = new QCheckBox(tr("Don't show again"), this);
    dontShow_->setObjectName(QStringLiteral("emptyStateDontShow"));

    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(16, 12, 16, 10);
    lay->setSpacing(4);
    lay->addWidget(title);
    lay->addSpacing(4);
    lay->addWidget(draw);
    lay->addWidget(tmpl);
    lay->addWidget(sample);
    lay->addSpacing(4);
    lay->addWidget(tip);
    lay->addWidget(dontShow_, 0, Qt::AlignRight);

    connect(draw, &QToolButton::clicked, this, &EmptyStateOverlay::drawPanelRequested);
    connect(dontShow_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(QString::fromLatin1(kEmptyStateHiddenKey), on);
        if (on) hide();
    });
    setFixedWidth(400);
    hide();
    view->installEventFilter(this);
}

bool EmptyStateOverlay::enabledByUser() const {
    return !QSettings().value(QString::fromLatin1(kEmptyStateHiddenKey), false).toBool();
}

void EmptyStateOverlay::refresh(bool projectEmpty, bool toolActive) {
    const bool show = projectEmpty && !toolActive && enabledByUser();
    if (show) {
        adjustSize();
        place();
        raise();
    }
    setVisible(show);
}

void EmptyStateOverlay::place() {
    if (!parentWidget()) return;
    const QSize s = sizeHint().expandedTo(QSize(width(), 0));
    resize(s);
    const QRect r = parentWidget()->rect();
    move(r.center().x() - s.width() / 2, r.center().y() - s.height() / 2);
}

bool EmptyStateOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (watched == parentWidget() && event->type() == QEvent::Resize) place();
    return QFrame::eventFilter(watched, event);
}

} // namespace fos::app::gui
