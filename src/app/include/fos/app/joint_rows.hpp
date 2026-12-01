// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// View-model of the "Connect panels" dialog and of the joint list in the panel inspector
/// (project/joints.hpp). Widget-free and testable. Lengths in mm.
#include "fos/project/joint_commands.hpp"
#include "fos/project/resolve.hpp"

#include <QString>

#include <optional>
#include <string>
#include <vector>

namespace fos::app {

/// Translated connector name ("Confirmat", "Dowels", "Cam lock", "Shelf pins", "Screws", "None").
QString connectorTypeText(project::ConnectorType type);
/// Translated contact kind ("Edge to face", "Face to face", "Edge to edge").
QString contactKindText(project::ContactKind kind);
/// Connector types offered for a contact kind (None first, then project::connectorSupported ones).
std::vector<project::ConnectorType> connectorChoices(project::ContactKind kind);
/// Suggested connector of a NEW contact: Confirmat (edge to face), Screw (face to face), Dowel
/// (edge to edge).
project::ConnectorType suggestedConnector(project::ContactKind kind) noexcept;

/// One detected contact of the dialog.
struct JointRow {
    project::Contact contact;
    std::optional<std::string> jointId;  ///< Saved joint on these ends.
    project::ConnectorSettings settings;  ///< Of the saved joint, or the suggestion.
    QString panelA, panelB;              ///< Part names (ids when unnamed).
    QString description;                 ///< e.g. "Edge to face: W2 of 'Side' on B of 'Top', 560 × 18 mm".
};

/// Contacts between the items (empty = all non-cabinet items; ContactOptions semantics) merged
/// with the saved joints.
std::vector<JointRow> jointRows(const project::Project& project, const project::Resolved& resolved,
                                const std::vector<std::string>& items, double tolerance);

/// Joint of a row with connector `type` (other settings of the row kept; id of the saved joint).
project::Joint rowJoint(const JointRow& row, project::ConnectorType type, double tolerance);

/// Preview of one row: connectors and holes the joint would generate, or the reason it cannot.
struct JointPreview {
    int connectors = 0;
    int holes = 0;
    QString problem; ///< Empty = OK.
};
JointPreview previewJoint(const project::Resolved& resolved, const project::Joint& joint);
/// "3 connectors, 6 holes" / the problem.
QString previewText(const JointPreview& preview);

/// One undoable command saving the rows with the chosen types (`types[i]` for `rows[i]`); rows
/// typed None that have no saved joint are skipped. nullopt when nothing is to be saved.
std::optional<project::Command> applyJointRows(const std::vector<JointRow>& rows,
                                               const std::vector<project::ConnectorType>& types, double tolerance);

/// A saved joint of a panel (inspector list).
struct ItemJointRow {
    std::string jointId;
    std::string otherItem;
    QString text;    ///< "Confirmat with 'Top' (W2 on B)".
    QString status;  ///< Empty = generated; otherwise the resolve diagnostic message.
};
std::vector<ItemJointRow> itemJointRows(const project::Project& project, const project::Resolved* resolved,
                                        const std::string& itemId);

} // namespace fos::app
