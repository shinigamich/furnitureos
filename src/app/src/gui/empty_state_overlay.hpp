// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Guidance card shown in the middle of the 3D view while the project has no items: short
/// hints with clickable actions (draw a panel, add a cabinet from a template, open a sample)
/// and a one-line tip about typed sizes. It only emits requests; the main window carries them
/// out. "Don't show again" is stored in QSettings (kEmptyStateHiddenKey).
#include "fos/app/templates.hpp"

#include <QFrame>

class QCheckBox;

namespace fos::app::gui {

inline constexpr const char* kEmptyStateHiddenKey = "view/emptyStateHidden";

class EmptyStateOverlay : public QFrame {
    Q_OBJECT
public:
    /// Creates the (hidden) card as a child of `view` and keeps it centred in it.
    explicit EmptyStateOverlay(QWidget* view);

    /// Shows the card when `projectEmpty`, no tool is running (`toolActive` false) and the user
    /// did not choose "Don't show again"; hides it otherwise.
    void refresh(bool projectEmpty, bool toolActive);
    /// Whether the card would be shown for an empty project (not dismissed for good).
    bool enabledByUser() const;

signals:
    void drawPanelRequested();
    void templateRequested(fos::app::TemplateKind kind);
    void sampleRequested(const QString& key);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void place();
    QCheckBox* dontShow_ = nullptr;
};

} // namespace fos::app::gui
