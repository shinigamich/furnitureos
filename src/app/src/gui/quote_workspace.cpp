// SPDX-License-Identifier: AGPL-3.0-only
#include "quote_workspace.hpp"
#include "fos/app/project_name.hpp"

#include "delete_key.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/session.hpp"
#include "fos/production/csv.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPageLayout>
#include <QPrintDialog>
#include <QPrinter>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextDocument>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <tuple>

namespace fos::app::gui {
namespace {

QDoubleSpinBox* percentBox(double value, QWidget* parent) {
    auto* box = new QDoubleSpinBox(parent);
    box->setRange(0.0, 1000.0); // production::checkPricingSettings limit
    box->setDecimals(2);
    box->setSuffix(QStringLiteral(" %"));
    box->setValue(value);
    return box;
}

/// Two-column table of names and number boxes; a box at its minimum shows `unset`.
template <class Id>
QTableWidget* valueTable(const QString& header, const QString& valueHeader, const QString& unset, double minimum,
                         double maximum, const QString& suffix,
                         const std::vector<std::pair<Id, std::string>>& entries, const std::map<Id, double>& values,
                         std::vector<std::pair<Id, QDoubleSpinBox*>>& boxes, QWidget* parent) {
    auto* table = new QTableWidget(static_cast<int>(entries.size()), 2, parent);
    table->setHorizontalHeaderLabels({header, valueHeader});
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Fixed);
    table->setColumnWidth(1, 170);
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& [id, name] = entries[i];
        table->setItem(static_cast<int>(i), 0, new QTableWidgetItem(QString::fromStdString(name)));
        auto* box = new QDoubleSpinBox(table);
        box->setRange(minimum, maximum);
        box->setDecimals(2);
        box->setSuffix(suffix);
        box->setSpecialValueText(unset);
        const auto it = values.find(id);
        box->setValue(it == values.end() ? minimum : it->second);
        table->setCellWidget(static_cast<int>(i), 1, box);
        boxes.emplace_back(id, box);
    }
    return table;
}

} // namespace

// ------------------------------------------------------------------ PricingSettingsDialog

PricingSettingsDialog::PricingSettingsDialog(const PricingInput& current, const QString& currency, QWidget* parent,
                                             const furniture::Libraries* libraries)
    : QDialog(parent), initial_(current) {
    setObjectName(QStringLiteral("pricingSettingsDialog"));
    setWindowTitle(tr("Pricing settings"));
    auto* form = new QFormLayout;
    form->addRow(tr("Currency:"), new QLabel(currency.isEmpty() ? tr("(none)") : currency, this));
    waste_ = percentBox(current.wastePercent, this);
    waste_->setToolTip(tr("Extra board added to the cut area of materials priced by area (not used with cutting plan sheets)"));
    markup_ = percentBox(current.markupPercent, this);
    tax_ = percentBox(current.taxPercent, this);
    form->addRow(tr("Waste:"), waste_);
    form->addRow(tr("Markup:"), markup_);

    discountKind_ = new QComboBox(this);
    discountKind_->setObjectName(QStringLiteral("quoteDiscountKind"));
    discountKind_->addItems({tr("None"), tr("Percent"), tr("Fixed amount")});
    discountKind_->setCurrentIndex(static_cast<int>(current.discountKind));
    discount_ = new QDoubleSpinBox(this);
    discount_->setObjectName(QStringLiteral("quoteDiscount"));
    discount_->setRange(0.0, 1e9);
    discount_->setDecimals(2);
    discount_->setValue(current.discount);
    const auto discountUnit = [this, currency](int kind) {
        discount_->setEnabled(kind != 0);
        discount_->setMaximum(kind == 1 ? 100.0 : 1e9);
        discount_->setSuffix(kind == 1 ? QStringLiteral(" %")
                                       : (currency.isEmpty() ? QString() : QStringLiteral(" ") + currency));
    };
    discountUnit(discountKind_->currentIndex());
    discount_->setValue(current.discount);
    connect(discountKind_, &QComboBox::currentIndexChanged, this, discountUnit);
    auto* discountRow = new QHBoxLayout;
    discountRow->addWidget(discountKind_);
    discountRow->addWidget(discount_, 1);
    form->addRow(tr("Discount:"), discountRow);
    form->addRow(tr("Tax:"), tax_);
    rounding_ = new QComboBox(this);
    rounding_->setObjectName(QStringLiteral("quoteRounding"));
    rounding_->addItem(tr("Not rounded"), 0.0);
    for (const double step : {1.0, 10.0, 100.0}) rounding_->addItem(tr("To the nearest %1").arg(step), step);
    rounding_->setCurrentIndex(std::max(0, rounding_->findData(current.rounding)));
    form->addRow(tr("Round the total:"), rounding_);
    wholeSheets_ = new QCheckBox(tr("Charge boards by area as whole sheets"), this);
    wholeSheets_->setObjectName(QStringLiteral("quoteWholeSheets"));
    wholeSheets_->setChecked(current.wholeSheets);
    form->addRow(QString(), wholeSheets_);

    const std::array<std::optional<double>, 4> rates{current.labour.perCutMetre, current.labour.perEdgeMetre,
                                                      current.labour.perHole, current.labour.perPart};
    const std::array<QString, 4> names{tr("Labour per cut metre"), tr("Labour per edge banding metre"),
                                       tr("Labour per drilled hole"), tr("Labour per part")};
    const QString suffix = currency.isEmpty() ? QString() : QStringLiteral(" ") + currency;
    for (std::size_t i = 0; i < 4; ++i) {
        rateSet_[i] = new QCheckBox(names[i], this);
        rateSet_[i]->setChecked(rates[i].has_value());
        rate_[i] = new QDoubleSpinBox(this);
        rate_[i]->setRange(0.0, 1e9);
        rate_[i]->setDecimals(2);
        rate_[i]->setSuffix(suffix);
        rate_[i]->setValue(rates[i].value_or(0.0));
        rate_[i]->setEnabled(rates[i].has_value());
        connect(rateSet_[i], &QCheckBox::toggled, rate_[i], &QWidget::setEnabled);
        form->addRow(rateSet_[i], rate_[i]);
    }
    auto* note = new QLabel(tr("Unchecked labour rates produce no labour line. Material, edge band and hardware "
                               "prices come from the project libraries."),
                            this);
    note->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* tabs = new QTabWidget(this);
    auto* general = new QWidget(tabs);
    auto* generalLayout = new QVBoxLayout(general);
    generalLayout->addLayout(form);
    generalLayout->addWidget(note);
    generalLayout->addStretch(1);
    tabs->addTab(general, tr("General"));
    if (libraries) {
        auto* page = new QWidget(tabs);
        std::vector<std::pair<domain::MaterialId, std::string>> materials;
        for (const auto& m : libraries->materials) materials.emplace_back(m.id, m.name);
        std::vector<std::pair<domain::EdgeBandId, std::string>> bands;
        for (const auto& b : libraries->edgeBands) bands.emplace_back(b.id, b.name);
        auto* pageLayout = new QVBoxLayout(page);
        auto* materialTable = valueTable(tr("Material"), tr("Waste"), tr("general"), -1.0, 1000.0, QStringLiteral(" %"),
                                         materials, current.materialWaste, materialWaste_, page);
        materialTable->setObjectName(QStringLiteral("quoteMaterialWaste"));
        auto* bandTable = valueTable(tr("Edge band"), tr("Roll length"), tr("by the metre"), 0.0, 1e6,
                                     QStringLiteral(" ") + tr("m"), bands, current.rollLengthM, rolls_, page);
        bandTable->setObjectName(QStringLiteral("quoteRollLength"));
        pageLayout->addWidget(materialTable, 1);
        pageLayout->addWidget(bandTable, 1);
        tabs->addTab(page, tr("Materials and edge bands"));
    }
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs);
    layout->addWidget(buttons);
    resize(520, 560);
}

PricingInput PricingSettingsDialog::input() const {
    PricingInput in;
    in.wastePercent = waste_->value();
    in.markupPercent = markup_->value();
    in.taxPercent = tax_->value();
    auto rate = [this](std::size_t i) -> std::optional<double> {
        return rateSet_[i]->isChecked() ? std::optional<double>(rate_[i]->value()) : std::nullopt;
    };
    in.labour.perCutMetre = rate(0);
    in.labour.perEdgeMetre = rate(1);
    in.labour.perHole = rate(2);
    in.labour.perPart = rate(3);
    in.discountKind = static_cast<production::DiscountKind>(discountKind_->currentIndex());
    in.discount = in.discountKind == production::DiscountKind::None ? 0.0 : discount_->value();
    if (in.discount <= 0) in.discountKind = production::DiscountKind::None;
    in.rounding = rounding_->currentData().toDouble();
    in.wholeSheets = wholeSheets_->isChecked();
    in.materialWaste = initial_.materialWaste;
    for (const auto& [id, box] : materialWaste_)
        if (box->value() < 0)
            in.materialWaste.erase(id);
        else
            in.materialWaste[id] = box->value();
    in.rollLengthM = initial_.rollLengthM;
    for (const auto& [id, box] : rolls_)
        if (box->value() <= 0)
            in.rollLengthM.erase(id);
        else
            in.rollLengthM[id] = box->value();
    return in;
}

// ------------------------------------------------------------------ OwnLineDialog

OwnLineDialog::OwnLineDialog(const production::OwnLine& line, const QString& currency, QWidget* parent)
    : QDialog(parent) {
    setObjectName(QStringLiteral("quoteOwnLineDialog"));
    setWindowTitle(tr("Quote line"));
    auto* form = new QFormLayout;
    name_ = new QLineEdit(QString::fromStdString(line.name), this);
    name_->setObjectName(QStringLiteral("ownLineName"));
    name_->setPlaceholderText(tr("Delivery, installation, lighting …"));
    quantity_ = new QDoubleSpinBox(this);
    quantity_->setObjectName(QStringLiteral("ownLineQuantity"));
    quantity_->setRange(0.0, 1e9);
    quantity_->setDecimals(3);
    quantity_->setValue(line.quantity);
    unit_ = new QLineEdit(QString::fromStdString(line.unit), this);
    unit_->setObjectName(QStringLiteral("ownLineUnit"));
    hasPrice_ = new QCheckBox(tr("Price per unit"), this);
    hasPrice_->setChecked(line.price.has_value());
    price_ = new QDoubleSpinBox(this);
    price_->setObjectName(QStringLiteral("ownLinePrice"));
    price_->setRange(0.0, 1e9);
    price_->setDecimals(2);
    if (!currency.isEmpty()) price_->setSuffix(QStringLiteral(" ") + currency);
    price_->setValue(line.price.value_or(0.0));
    price_->setEnabled(line.price.has_value());
    connect(hasPrice_, &QCheckBox::toggled, price_, &QWidget::setEnabled);
    markup_ = new QCheckBox(tr("Apply the markup to this line"), this);
    markup_->setObjectName(QStringLiteral("ownLineMarkup"));
    markup_->setChecked(line.markup);
    form->addRow(tr("Name:"), name_);
    form->addRow(tr("Quantity:"), quantity_);
    form->addRow(tr("Unit:"), unit_);
    form->addRow(hasPrice_, price_);
    form->addRow(QString(), markup_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* ok = buttons->button(QDialogButtonBox::Ok);
    const auto update = [ok](const QString& text) { ok->setEnabled(!text.trimmed().isEmpty()); };
    connect(name_, &QLineEdit::textChanged, this, update);
    update(name_->text());
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(buttons);
}

production::OwnLine OwnLineDialog::line() const {
    production::OwnLine l;
    l.name = name_->text().trimmed().toStdString();
    l.quantity = quantity_->value();
    l.unit = unit_->text().trimmed().toStdString();
    if (hasPrice_->isChecked()) l.price = price_->value();
    l.markup = markup_->isChecked();
    return l;
}

// ------------------------------------------------------------------ QuoteWorkspace

QuoteWorkspace::QuoteWorkspace(Session& session, QWidget* parent) : QWidget(parent), session_(session) {
    setObjectName(QStringLiteral("quoteWorkspace"));
    useSheets_ = new QCheckBox(tr("Use cutting plan sheets"), this);
    useSheets_->setObjectName(QStringLiteral("quoteUseSheets"));
    useSheets_->setToolTip(tr("Price materials per sheet from the cutting plans of the Cutting workspace (heuristic "
                              "optimiser) instead of by cut area plus waste; also gives the cut length for labour"));
    auto* settings = new QPushButton(tr("Pricing settings…"), this);
    settings->setObjectName(QStringLiteral("quoteSettings"));
    auto* detailed = new QToolButton(this);
    detailed->setObjectName(QStringLiteral("quoteDetailed"));
    detailed->setText(tr("Detailed quote"));
    detailed->setToolButtonStyle(Qt::ToolButtonTextOnly);
    detailed->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(detailed);
    menu->addAction(tr("Print…"), this, [this] { output(false, Output::Print); });
    menu->addAction(tr("Save as PDF…"), this, [this] { output(false, Output::Pdf); });
    menu->addAction(tr("Save as HTML…"), this, [this] { output(false, Output::Html); });
    menu->addAction(tr("Export CSV…"), this, &QuoteWorkspace::exportCsv);
    detailed->setMenu(menu);
    banner_ = new QLabel(this);
    banner_->setObjectName(QStringLiteral("quoteIncompleteBanner"));
    banner_->setWordWrap(true);
    banner_->setStyleSheet(QStringLiteral("QLabel { background: #c62828; color: white; font-weight: bold; padding: 6px; }"));
    banner_->hide();
    info_ = new QLabel(this);
    info_->setWordWrap(true);
    view_ = new QTableWidget(this);
    view_->setObjectName(QStringLiteral("quoteTable"));
    view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view_->verticalHeader()->hide();
    view_->setSortingEnabled(false);

    auto* bar = new QHBoxLayout;
    total_ = new QLabel(this);
    total_->setObjectName(QStringLiteral("quoteTotal"));
    QFont bold = total_->font();
    bold.setBold(true);
    total_->setFont(bold);
    bar->addWidget(useSheets_);
    bar->addStretch(1);
    bar->addWidget(settings);
    bar->addWidget(detailed);

    // Below the quote: own lines and the customer version, each in its tab.
    auto* lower = new QTabWidget(this);
    lower->setObjectName(QStringLiteral("quoteTabs"));
    auto* ownBox = new QWidget(lower);
    ownBox->setToolTip(tr("Delivery, installation, lighting, bought items …"));
    ownView_ = new QTableWidget(0, 5, ownBox);
    ownView_->setObjectName(QStringLiteral("quoteOwnLines"));
    ownView_->setHorizontalHeaderLabels({tr("Name"), tr("Quantity"), tr("Unit"), tr("Unit price"), tr("Markup")});
    ownView_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    ownView_->setSelectionBehavior(QAbstractItemView::SelectRows);
    ownView_->setSelectionMode(QAbstractItemView::SingleSelection);
    ownView_->verticalHeader()->hide();
    ownView_->installEventFilter(this);
    ownView_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    auto* ownButtons = new QVBoxLayout;
    ownButtons->setSpacing(2);
    auto button = [&](const QString& text, const char* name) {
        auto* b = new QPushButton(text, ownBox);
        b->setObjectName(QString::fromLatin1(name));
        ownButtons->addWidget(b);
        return b;
    };
    auto* add = button(tr("Add…"), "quoteOwnAdd");
    change_ = button(tr("Change…"), "quoteOwnChange");
    remove_ = button(tr("Delete"), "quoteOwnDelete");
    up_ = button(tr("Move up"), "quoteOwnUp");
    down_ = button(tr("Move down"), "quoteOwnDown");
    ownButtons->addStretch(1);
    auto* ownLayout = new QHBoxLayout(ownBox);
    ownLayout->addWidget(ownView_, 1);
    ownLayout->addLayout(ownButtons);
    ownLayout->setContentsMargins(4, 4, 4, 4);

    auto* customerBox = new QWidget(lower);
    auto* grid = new QGridLayout;
    const std::array<QString, 6> labels{tr("Customer name"), tr("Phone"), tr("Address"),
                                        tr("Quote number"), tr("Date"), tr("Valid until")};
    const std::array<const char*, 6> names{"quoteCustomerName", "quoteCustomerPhone", "quoteCustomerAddress",
                                           "quoteNumber", "quoteDate", "quoteValidUntil"};
    for (std::size_t i = 0; i < customer_.size(); ++i) {
        customer_[i] = new QLineEdit(customerBox);
        customer_[i]->setObjectName(QString::fromLatin1(names[i]));
        const int row = static_cast<int>(i % 3), column = i < 3 ? 0 : 2;
        grid->addWidget(new QLabel(labels[i], customerBox), row, column);
        grid->addWidget(customer_[i], row, column + 1);
        connect(customer_[i], &QLineEdit::editingFinished, this, &QuoteWorkspace::commitCustomer);
    }
    grid->setColumnStretch(1, 3);
    grid->setColumnStretch(3, 2);
    auto* printRow = new QHBoxLayout;
    for (const auto& [text, kind, name] :
         {std::tuple{tr("Print…"), Output::Print, "quoteCustomerPrint"},
          std::tuple{tr("Save as PDF…"), Output::Pdf, "quoteCustomerPdf"},
          std::tuple{tr("Save as HTML…"), Output::Html, "quoteCustomerHtml"}}) {
        auto* b = new QPushButton(text, customerBox);
        b->setObjectName(QString::fromLatin1(name));
        b->setToolTip(tr("The furniture, your own lines and the total: no purchase prices, markup or notes."));
        connect(b, &QPushButton::clicked, this, [this, kind] { output(true, kind); });
        printRow->addWidget(b);
    }
    printRow->addStretch(1);
    auto* saved = new QLabel(tr("Customer data is saved in the project file."), customerBox);
    saved->setWordWrap(true);
    auto* customerLayout = new QVBoxLayout(customerBox);
    customerLayout->setContentsMargins(4, 4, 4, 4);
    customerLayout->addLayout(grid);
    customerLayout->addLayout(printRow);
    customerLayout->addWidget(saved);
    customerLayout->addStretch(1);

    lower->addTab(ownBox, tr("Own lines"));
    lower->addTab(customerBox, tr("Customer quote"));
    lower->setFixedHeight(210);

    auto* layout = new QVBoxLayout(this);
    layout->addLayout(bar);
    layout->addWidget(banner_);
    auto* summary = new QHBoxLayout;
    summary->addWidget(info_, 1);
    summary->addWidget(total_, 0, Qt::AlignRight | Qt::AlignBottom);
    layout->addLayout(summary);
    layout->addWidget(view_, 1);
    layout->addWidget(lower);

    connect(add, &QPushButton::clicked, this, &QuoteWorkspace::addOwnLine);
    connect(change_, &QPushButton::clicked, this, &QuoteWorkspace::changeOwnLine);
    connect(remove_, &QPushButton::clicked, this, &QuoteWorkspace::deleteOwnLine);
    connect(up_, &QPushButton::clicked, this, [this] { moveOwnLine(-1); });
    connect(down_, &QPushButton::clicked, this, [this] { moveOwnLine(1); });
    connect(ownView_, &QTableWidget::cellDoubleClicked, this, [this] { changeOwnLine(); });
    connect(ownView_, &QTableWidget::itemSelectionChanged, this, [this] {
        const int row = currentOwnLine();
        change_->setEnabled(row >= 0);
        remove_->setEnabled(row >= 0);
        up_->setEnabled(row > 0);
        down_->setEnabled(row >= 0 && row + 1 < ownView_->rowCount());
    });

    connect(useSheets_, &QCheckBox::toggled, this, [this] { refresh(); });
    connect(settings, &QPushButton::clicked, this, &QuoteWorkspace::editPricingSettings);
    connect(&session_, &Session::projectChanged, this, [this] {
        stale_ = true;
        if (isVisible()) refresh();
    });
}

void QuoteWorkspace::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (stale_) refresh();
}

bool QuoteWorkspace::eventFilter(QObject* watched, QEvent* event) {
    if (watched == ownView_ && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (isDeleteKey(*key)) {
            if (event->type() == QEvent::KeyPress) deleteOwnLine();
            event->accept();
            return true;
        }
        if (key->key() == Qt::Key_D && key->modifiers() == Qt::ControlModifier) {
            if (event->type() == QEvent::KeyPress) duplicateOwnLine();
            event->accept();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void QuoteWorkspace::setUseCuttingPlans(bool on) {
    if (useSheets_->isChecked() == on) refresh();
    else useSheets_->setChecked(on); // toggled() refreshes
}

void QuoteWorkspace::refresh() {
    stale_ = false;
    quote_.reset();
    rows_ = {};
    view_->clear();
    view_->setRowCount(0);
    banner_->hide();
    total_->clear();
    showTerms();
    const project::Resolved* resolved = session_.resolved();
    if (!resolved) {
        info_->setText(tr("No quote: the project could not be generated (%1).")
                           .arg(QString::fromStdString(session_.resolveError())));
        return;
    }
    const project::CuttingPlans* plans = useSheets_->isChecked() ? &session_.cuttingPlans() : nullptr;
    auto q = projectQuote(session_.project(), resolved->model, plans);
    if (!q) {
        const QString refused = QuoteText::discountRefusal(session_.project(), resolved->model, plans,
                                                           pricingInput(session_.project()));
        info_->setText(tr("No quote: %1").arg(refused.isEmpty() ? engineText(q.error().message) : refused));
        return;
    }
    quote_ = std::move(q.value());
    rows_ = QuoteText::rows(*quote_);

    QStringList info;
    info << (quote_->bySheets ? tr("Materials priced by sheets from the cutting plans (heuristic).")
                              : tr("Materials priced by cut area plus waste."));
    info << tr("Currency %1 (label only, no conversion).").arg(QString::fromStdString(quote_->currency));
    if (!session_.project().settings.pricing) info << tr("Pricing settings are not configured (no markup, tax or labour).");
    for (const auto& d : quote_->diagnostics)
        if (d.severity != core::Severity::Info && d.code != "production.quote.unpriced")
            info << engineText(d.message);
    info_->setText(info.join(QLatin1Char('\n')));
    const QString banner = QuoteText::incompleteBanner(*quote_);
    banner_->setText(banner);
    banner_->setVisible(!banner.isEmpty());

    const auto& t = rows_.table;
    view_->setColumnCount(static_cast<int>(t.header.size()));
    view_->setRowCount(static_cast<int>(t.rows.size()));
    QStringList header;
    for (const auto& h : t.header) header << QString::fromStdString(h);
    view_->setHorizontalHeaderLabels(header);
    const QColor unpricedColor(255, 205, 210);
    for (std::size_t r = 0; r < t.rows.size(); ++r) {
        const bool unpriced = rows_.unpriced[r];
        const bool summary = r >= rows_.summaryStart;
        const bool total = r + 1 == t.rows.size();
        for (std::size_t c = 0; c < t.rows[r].size(); ++c) {
            auto* item = new QTableWidgetItem(QString::fromStdString(t.rows[r][c]));
            if (c == 2 || c == 4 || c == 5) item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (unpriced) {
                item->setBackground(unpricedColor);
                item->setForeground(Qt::black);
            }
            if (total || (summary && c == 1 && r == rows_.subtotalRow)) {
                QFont f = item->font();
                f.setBold(true);
                item->setFont(f);
            }
            view_->setItem(static_cast<int>(r), static_cast<int>(c), item);
        }
    }
    view_->resizeColumnsToContents();
    // Long names must not push the prices out of sight; the full text is in the tooltip.
    constexpr int kMaxItemWidth = 210;
    view_->setColumnWidth(1, std::min(view_->columnWidth(1), kMaxItemWidth));
    for (std::size_t r = 0; r < rows_.summaryStart; ++r)
        view_->item(static_cast<int>(r), 1)->setToolTip(view_->item(static_cast<int>(r), 1)->text());
    total_->setText(QString::fromStdString(t.rows.back()[1] + ": " + t.rows.back()[5]));
}

void QuoteWorkspace::showTerms() {
    const production::QuoteTerms& terms = session_.project().settings.quote;
    const int selected = currentOwnLine();
    ownView_->setRowCount(0);
    ownView_->setRowCount(static_cast<int>(terms.ownLines.size()));
    for (std::size_t i = 0; i < terms.ownLines.size(); ++i) {
        const production::OwnLine& l = terms.ownLines[i];
        const std::array<QString, 5> cells{
            QString::fromStdString(l.name), locale().toString(l.quantity, 'g', 10), QString::fromStdString(l.unit),
            l.price ? QString::fromStdString(production::formatMoney(*l.price)) : tr("UNPRICED"),
            l.markup ? tr("yes") : tr("no")};
        for (std::size_t c = 0; c < cells.size(); ++c)
            ownView_->setItem(static_cast<int>(i), static_cast<int>(c), new QTableWidgetItem(cells[c]));
    }
    ownView_->resizeColumnsToContents();
    if (selected >= 0 && ownView_->rowCount() > 0) ownView_->selectRow(std::min(selected, ownView_->rowCount() - 1));
    const int row = currentOwnLine();
    change_->setEnabled(row >= 0);
    remove_->setEnabled(row >= 0);
    up_->setEnabled(row > 0);
    down_->setEnabled(row >= 0 && row + 1 < ownView_->rowCount());

    const production::QuoteCustomer& c = terms.customer;
    const std::array<const std::string*, 6> values{&c.name, &c.phone, &c.address, &c.number, &c.date, &c.validUntil};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const QString text = QString::fromStdString(*values[i]);
        if (customer_[i]->text() != text) customer_[i]->setText(text);
    }
}

int QuoteWorkspace::currentOwnLine() const {
    const auto rows = ownView_->selectionModel()->selectedRows();
    return rows.isEmpty() ? -1 : rows.first().row();
}

void QuoteWorkspace::commitCustomer() {
    production::QuoteCustomer c;
    const std::array<std::string*, 6> values{&c.name, &c.phone, &c.address, &c.number, &c.date, &c.validUntil};
    for (std::size_t i = 0; i < values.size(); ++i) *values[i] = customer_[i]->text().trimmed().toStdString();
    if (c != session_.project().settings.quote.customer) run(quoteCustomerCommand(c));
}

void QuoteWorkspace::run(const project::Command& command) {
    if (auto r = session_.execute(command); !r)
        QMessageBox::warning(this, tr("Quote"), engineText(r.error().message));
}

void QuoteWorkspace::addOwnLine() {
    OwnLineDialog dialog({}, QString::fromStdString(session_.project().metadata.currency), this);
    if (dialog.exec() != QDialog::Accepted) return;
    run(addOwnLineCommand(dialog.line()));
    if (ownView_->rowCount() > 0) ownView_->selectRow(ownView_->rowCount() - 1);
}

void QuoteWorkspace::changeOwnLine() {
    const int row = currentOwnLine();
    const auto& lines = session_.project().settings.quote.ownLines;
    if (row < 0 || row >= static_cast<int>(lines.size())) return;
    const production::OwnLine before = lines[static_cast<std::size_t>(row)];
    OwnLineDialog dialog(before, QString::fromStdString(session_.project().metadata.currency), this);
    if (dialog.exec() != QDialog::Accepted || dialog.line() == before) return;
    run(changeOwnLineCommand(static_cast<std::size_t>(row), dialog.line()));
}

void QuoteWorkspace::deleteOwnLine() {
    if (const int row = currentOwnLine(); row >= 0) run(removeOwnLineCommand(static_cast<std::size_t>(row)));
}

void QuoteWorkspace::duplicateOwnLine() {
    const int row = currentOwnLine();
    const auto& lines = session_.project().settings.quote.ownLines;
    if (row < 0 || row >= static_cast<int>(lines.size())) return;
    const production::OwnLine copy = lines[static_cast<std::size_t>(row)];
    const std::size_t end = lines.size(), below = static_cast<std::size_t>(row) + 1;
    project::Command command = addOwnLineCommand(copy);
    command.apply = [copy, end, below](project::Project& p) -> core::Result<project::Affected> {
        auto added = addOwnLineCommand(copy).apply(p);
        return !added || below == end ? added : moveOwnLineCommand(end, below).apply(p);
    };
    run(command);
    if (row + 1 < ownView_->rowCount()) ownView_->selectRow(row + 1);
}

void QuoteWorkspace::moveOwnLine(int delta) {
    const int row = currentOwnLine(), to = row + delta;
    if (row < 0 || to < 0 || to >= ownView_->rowCount()) return;
    run(moveOwnLineCommand(static_cast<std::size_t>(row), static_cast<std::size_t>(to)));
    ownView_->selectRow(to);
}

QString QuoteWorkspace::documentHtml(bool customer) {
    if (stale_) refresh();
    if (!quote_) return {};
    return customer ? QuoteText::customerHtml(session_.project(), *quote_)
                    : QuoteText::detailedHtml(session_.project(), *quote_);
}

QString QuoteWorkspace::suggestedName(bool customer) const {
    const production::QuoteCustomer& c = session_.project().settings.quote.customer;
    QString name = customer ? tr("customer-quote") : tr("quote");
    for (const std::string* part : {&c.number, &c.name}) {
        QString text = QString::fromStdString(*part).simplified().left(60);
        for (QChar& ch : text)
            if (ch.unicode() < 32 || QStringLiteral("<>:\"/\\|?*").contains(ch)) ch = QLatin1Char('_');
        while (text.endsWith(QLatin1Char('.')) || text.endsWith(QLatin1Char(' '))) text.chop(1);
        if (!text.isEmpty()) name += QLatin1Char(' ') + text;
    }
    return name;
}

bool QuoteWorkspace::writePdf(const QString& html, const QString& file, bool landscape) {
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(file);
    printer.setPageSize(QPageSize(QPageSize::A4));
    if (landscape) printer.setPageOrientation(QPageLayout::Landscape);
    QTextDocument document;
    document.setHtml(html);
    QFile::remove(file);
    document.print(&printer);
    return QFileInfo(file).size() > 0;
}

void QuoteWorkspace::output(bool customer, Output kind) {
    if (stale_) refresh();
    if (!quote_) {
        QMessageBox::information(this, tr("Export quote"), info_->text());
        return;
    }
    if (customer && !quote_->complete) {
        QStringList lines = QuoteText::unpricedLines(*quote_);
        if (lines.size() > 15) lines = lines.mid(0, 15) << tr("…");
        if (QMessageBox::warning(this, tr("Unpriced lines"),
                                 tr("These items have no price and are not in the total:\n\n%1\n\nThe customer quote "
                                    "will be marked as preliminary. Continue?")
                                     .arg(lines.join(QLatin1Char('\n'))),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
    }
    const QString html = documentHtml(customer);
    if (kind == Output::Print) {
        QPrinter printer(QPrinter::HighResolution);
        printer.setPageSize(QPageSize(QPageSize::A4));
        if (!customer) printer.setPageOrientation(QPageLayout::Landscape);
        QPrintDialog dialog(&printer, this);
        if (dialog.exec() != QDialog::Accepted) return;
        QTextDocument document;
        document.setHtml(html);
        document.print(&printer);
        return;
    }
    const bool pdf = kind == Output::Pdf;
    const QString name = suggestedName(customer) +
                         (pdf ? QStringLiteral(".pdf") : QStringLiteral(".html"));
    const QString file = QFileDialog::getSaveFileName(this, tr("Export quote"), exportPath(QString::fromStdString(session_.filePath().string()), name),
                                                      pdf ? tr("PDF files (*.pdf)") : tr("HTML files (*.html)"));
    if (file.isEmpty()) return;
    if (pdf) {
        if (!writePdf(html, file, !customer))
            QMessageBox::critical(this, tr("Export failed"), tr("Cannot write %1.").arg(file));
    } else if (auto r = production::writeTextFile(file.toStdString(), html.toStdString()); !r) {
        QMessageBox::critical(this, tr("Export failed"), engineText(r.error().message));
    }
}

void QuoteWorkspace::editPricingSettings() {
    PricingSettingsDialog dialog(pricingInput(session_.project()),
                                 QString::fromStdString(session_.project().metadata.currency), this,
                                 &session_.project().libraries);
    PricingInput in;
    for (;;) {
        if (dialog.exec() != QDialog::Accepted) return;
        in = dialog.input();
        const project::Resolved* resolved = session_.resolved();
        const QString refused =
            resolved ? QuoteText::discountRefusal(session_.project(), resolved->model,
                                                  useSheets_->isChecked() ? &session_.cuttingPlans() : nullptr, in)
                     : QString();
        if (refused.isEmpty()) break;
        QMessageBox::warning(this, tr("Pricing settings"), refused);
    }
    if (session_.project().settings.pricing && in == pricingInput(session_.project())) return; // nothing changed
    if (auto r = session_.execute(pricingSettingsCommand(in)); !r)
        QMessageBox::warning(this, tr("Pricing settings"), engineText(r.error().message));
}

void QuoteWorkspace::exportCsv() {
    if (stale_) refresh();
    if (!quote_) {
        QMessageBox::information(this, tr("Export quote"), info_->text());
        return;
    }
    const QString file = QFileDialog::getSaveFileName(this, tr("Export quote as CSV"), 
        exportPath(QString::fromStdString(session_.filePath().string()), suggestedName(false) + QStringLiteral(".csv")),
                                                      tr("CSV files (*.csv)"));
    if (file.isEmpty()) return;
    production::CsvOptions options;
    options.utf8Bom = true; // spreadsheet programs detect UTF-8 (Ukrainian captions)
    auto r = production::writeTextFile(file.toStdString(), production::toCsv(rows_.table, options));
    if (!r) QMessageBox::critical(this, tr("Export failed"), engineText(r.error().message));
}

int QuoteWorkspace::lineRows() const { return quote_ ? static_cast<int>(quote_->lines.size()) : 0; }

bool QuoteWorkspace::incompleteShown() const { return !banner_->isHidden(); }

} // namespace fos::app::gui
