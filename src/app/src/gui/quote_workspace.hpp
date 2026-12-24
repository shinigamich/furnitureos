// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Quote workspace (customer price estimate from production::quote, via app/quote_rows.hpp)
/// and the pricing settings dialog (Project > Pricing settings…).
#include "fos/app/quote_rows.hpp"

#include <QDialog>
#include <QWidget>

#include <array>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

namespace fos::furniture {
struct Libraries;
}

namespace fos::app {
class Session;
}

namespace fos::app::gui {

/// Waste / markup / discount / tax / rounding, the four optional labour rates, whole sheets and,
/// when `libraries` is given, waste per material and roll length per edge band.
class PricingSettingsDialog : public QDialog {
    Q_OBJECT
public:
    PricingSettingsDialog(const PricingInput& current, const QString& currency, QWidget* parent = nullptr,
                          const furniture::Libraries* libraries = nullptr);
    PricingInput input() const;

private:
    PricingInput initial_; ///< Keeps the entries of materials and bands that are not listed.
    QComboBox* discountKind_;
    QDoubleSpinBox* discount_;
    QComboBox* rounding_;
    QCheckBox* wholeSheets_;
    std::vector<std::pair<domain::MaterialId, QDoubleSpinBox*>> materialWaste_;
    std::vector<std::pair<domain::EdgeBandId, QDoubleSpinBox*>> rolls_;
    QDoubleSpinBox* waste_;
    QDoubleSpinBox* markup_;
    QDoubleSpinBox* tax_;
    std::array<QCheckBox*, 4> rateSet_{};
    std::array<QDoubleSpinBox*, 4> rate_{};
};

/// One own line of the quote (name, quantity, unit, price, markup).
class OwnLineDialog : public QDialog {
    Q_OBJECT
public:
    OwnLineDialog(const production::OwnLine& line, const QString& currency, QWidget* parent = nullptr);
    production::OwnLine line() const;

private:
    QLineEdit* name_;
    QDoubleSpinBox* quantity_;
    QLineEdit* unit_;
    QCheckBox* hasPrice_;
    QDoubleSpinBox* price_;
    QCheckBox* markup_;
};

class QuoteWorkspace : public QWidget {
    Q_OBJECT
public:
    explicit QuoteWorkspace(Session& session, QWidget* parent = nullptr);
    /// Opens the pricing settings dialog and applies it as one undoable command.
    void editPricingSettings();
    void exportCsv();
    void setUseCuttingPlans(bool on);

    enum class Output { Print, Pdf, Html };
    /// Prints or saves the detailed or the customer quote (asks for the printer or file). A
    /// customer version of a quote with unpriced lines is made only after the user confirms.
    void output(bool customer, Output kind);
    /// The document `output` would print; empty when there is no quote.
    QString documentHtml(bool customer);
    /// Suggested file name without extension: the quote number and the customer, when entered,
    /// with characters that file systems refuse replaced by "_".
    QString suggestedName(bool customer) const;
    /// Writes a document as an A4 PDF (the detailed one landscape).
    static bool writePdf(const QString& html, const QString& file, bool landscape);

    /// Own line actions (one undo step each); a refusal is shown to the user.
    void addOwnLine();
    void changeOwnLine();
    void deleteOwnLine();
    void duplicateOwnLine(); ///< The copy goes right below the line and is selected.
    void moveOwnLine(int delta);
    // Tests.
    int lineRows() const;
    bool incompleteShown() const;
    const QTableWidget* table() const noexcept { return view_; }

protected:
    void showEvent(QShowEvent* event) override;
    /// Keys of the own lines table; the main window would apply them to the selected cabinet.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void refresh();
    void showTerms();
    void commitCustomer();
    void run(const project::Command& command);
    int currentOwnLine() const;
    Session& session_;
    QTableWidget* ownView_;
    std::array<QLineEdit*, 6> customer_{};
    QPushButton* change_;
    QPushButton* remove_;
    QPushButton* up_;
    QPushButton* down_;
    QCheckBox* useSheets_;
    QLabel* banner_;
    QLabel* info_;
    QLabel* total_;
    QTableWidget* view_;
    std::optional<production::Quote> quote_;
    QuoteRows rows_;
    bool stale_ = true;
};

} // namespace fos::app::gui
