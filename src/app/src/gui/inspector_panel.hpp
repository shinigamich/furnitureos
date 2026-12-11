// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Properties inspector. Cabinet: parameters (grouped by kind, editable as numbers or
/// expressions), construction options, materials by role. Panel item: parameters. Part:
/// read-only facts from the resolved model. Every edit is a project::Document command;
/// errors are shown inline with the engine's message and change nothing.
#include "fos/app/parameter_rows.hpp"

#include <QLabel>
#include <QPointer>
#include <QScrollArea>

#include <map>
#include <string>

class QAction;
class QLineEdit;
class QTabWidget;
class QVBoxLayout;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

class InteriorEditor;
class ShapeEditor;

class InspectorPanel : public QScrollArea {
    Q_OBJECT
public:
    explicit InspectorPanel(Session& session, QWidget* parent = nullptr);

    /// Types `text` into the editor of parameter `name` and commits it, exactly as the user
    /// would (Enter). Returns false when no such editor is shown or the edit was refused.
    bool submitParameter(const QString& name, const QString& text);
    /// Inline error currently shown under parameter `name` (empty = none).
    QString parameterError(const QString& name) const;
    /// Tabs of the cabinet inspector (Parameters, Construction, Interior); null otherwise.
    QTabWidget* cabinetTabs() const;
    /// Interior tab of the selected cabinet (null when no cabinet is shown).
    InteriorEditor* interiorEditor() const;
    /// Shape section of the selected part / panel item (null when none is shown).
    ShapeEditor* shapeEditor() const;
    /// Actions offered as buttons while several items are selected ("N items selected").
    void setMultiSelectionActions(QList<QAction*> actions);

private:
    void rebuild();
    void buildCabinet(QVBoxLayout* layout, const std::string& itemId);
    void buildPanelItem(QVBoxLayout* layout, const std::string& itemId);
    /// A profile item (ADR-0010): name, placement and the Profile section (profile_editor.hpp).
    void buildProfileItem(QVBoxLayout* layout, const std::string& itemId);
    void buildPart(QVBoxLayout* layout, const std::string& partId);
    void buildParameters(QVBoxLayout* layout, const std::string& itemId, const std::vector<ParameterGroup>& groups,
                         bool cabinet);
    void buildConstruction(QVBoxLayout* layout, const std::string& itemId);
    void buildMaterials(QVBoxLayout* layout, const std::string& itemId);
    void buildHardware(QVBoxLayout* layout, const std::string& itemId);
    /// Corner group of a corner cabinet (kind, blind side, corner parameters).
    void buildCorner(QVBoxLayout* layout, const std::string& itemId);
    /// Desk group of a desk / table (support, corner radius, modesty panel, cable slot,
    /// pedestal; inspector_desk.cpp).
    void buildDesk(QVBoxLayout* layout, const std::string& itemId);
    void buildShape(QVBoxLayout* layout, const std::string& itemId, const std::string& partId);
    void buildPartOverride(QVBoxLayout* layout, const std::string& itemId, const std::string& partId);
    void buildNameEditor(QVBoxLayout* layout, const std::string& itemId);
    /// Group section (GroupInspector), only when the selection is a group or one of its members.
    void buildGroup(QVBoxLayout* layout);
    /// Placement group: X / Y / Z, rotation, free-panel size (inspector_placement.cpp).
    void buildPlacement(QVBoxLayout* layout, const std::string& itemId);
    bool commitParameter(const std::string& itemId, const std::string& name, QLineEdit* editor);
    /// Runs the command; on error shows it in `errorLabel` and returns false.
    bool run(const project::Command& command, QLabel* errorLabel);

    struct Editor {
        QPointer<QLineEdit> edit;
        QPointer<QLabel> error;
    };

    Session& session_;
    QList<QAction*> multiActions_;
    QString filter_;
    std::map<std::string, Editor> editors_;
    QPointer<QTabWidget> cabinetTabs_;
    QPointer<InteriorEditor> interior_;
    bool groupBuilt_ = false; ///< The Group section is in the current content (shown once).
    int cabinetTab_ = 0;          ///< Kept across rebuilds.
    std::string interiorItem_;    ///< Cabinet whose interior selection interiorPath_ is.
    std::string interiorPath_;
};

/// Red, word-wrapped label for inline error messages (hidden while empty).
QLabel* makeErrorLabel(QWidget* parent);
void showError(QLabel* label, const QString& message);

} // namespace fos::app::gui
