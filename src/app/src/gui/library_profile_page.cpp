// SPDX-License-Identifier: AGPL-3.0-only
// Profile sections page of the library editor (ADR-0010): names, material and finish, stock
// length and price per metre, colour, and the section outline from a parametric shape or a DXF
// file, with a drawn preview.
#include "form_widgets.hpp"
#include "fos/app/engine_text.hpp"
#include "fos/app/generated_text.hpp"
#include "fos/app/profile_tools.hpp"
#include "fos/app/session.hpp"
#include "fos/geometry/contour.hpp"
#include "library_window.hpp"

#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

namespace fos::app::gui {
namespace {

QString pageTr(const char* text) { return QCoreApplication::translate("fos::app::gui::LibraryPage", text); }

/// Draws a section outline (holes as holes), scaled to fit, u to the right and v up.
class SectionPreview : public QWidget {
public:
    explicit SectionPreview(QWidget* parent) : QWidget(parent) {
        setObjectName(QStringLiteral("profileSectionPreview"));
        setMinimumSize(160, 140);
    }
    void setOutline(std::optional<domain::ProfileOutline> outline) {
        outline_ = std::move(outline);
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), palette().base());
        if (!outline_ || outline_->outer.vertices.empty()) return;
        const auto box = domain::sectionBounds(*outline_);
        const double w = box.max.x - box.min.x, h = box.max.y - box.min.y;
        if (!(w > 0) || !(h > 0)) return;
        const QRectF area = QRectF(rect()).adjusted(10, 10, -10, -10);
        const double k = std::min(area.width() / w, area.height() / h);
        const QPointF origin(area.center().x() - w * k / 2, area.center().y() + h * k / 2);
        auto toPath = [&](const geometry::Contour& c, QPainterPath& path) {
            const auto poly = geometry::tessellate(c, std::max(w, h) / 400.0);
            for (std::size_t i = 0; i < poly.vertices.size(); ++i) {
                const QPointF p(origin.x() + (poly.vertices[i].x - box.min.x) * k,
                                origin.y() - (poly.vertices[i].y - box.min.y) * k);
                if (i == 0) path.moveTo(p);
                else path.lineTo(p);
            }
            path.closeSubpath();
        };
        QPainterPath path;
        path.setFillRule(Qt::OddEvenFill);
        toPath(outline_->outer, path);
        for (const auto& hole : outline_->holes) toPath(hole, path);
        QColor fill = palette().highlight().color();
        fill.setAlpha(90);
        painter.setPen(QPen(palette().text().color(), 1.2));
        painter.setBrush(fill);
        painter.drawPath(path);
    }

private:
    std::optional<domain::ProfileOutline> outline_;
};

QDoubleSpinBox* mmBox(QWidget* parent, const char* name) {
    auto* box = new QDoubleSpinBox(parent);
    box->setObjectName(QString::fromLatin1(name));
    box->setRange(0.0, 100000.0);
    box->setDecimals(2);
    box->setSuffix(pageTr(" mm"));
    return box;
}

QLineEdit* line(QWidget* parent, const char* name) {
    auto* e = new QLineEdit(parent);
    e->setObjectName(QString::fromLatin1(name));
    return e;
}

std::string text(const QLineEdit* e) { return e->text().toStdString(); }
void setText(QLineEdit* e, const std::string& v) { e->setText(QString::fromStdString(v)); }

/// Shape combo data for "keep the current outline" (imported or stored).
constexpr int kCurrentOutline = -1;

class ProfileSectionPage final : public LibraryPage {
public:
    ProfileSectionPage(Session& session, QWidget* parent) : LibraryPage(session, LibraryCategory::ProfileSection, parent) {
        auto* form = new QWidget(this);
        auto* v = new QVBoxLayout(form);
        v->setContentsMargins(0, 0, 0, 0);
        auto* f = new QFormLayout;
        id_ = line(form, "libraryId");
        name_ = line(form, "libraryName");
        manufacturer_ = line(form, "libraryManufacturer");
        code_ = line(form, "libraryCode");
        supplier_ = line(form, "librarySupplier");
        material_ = line(form, "profileMaterial");
        material_->setPlaceholderText(LibraryPage::tr("e.g. Aluminium, Pine, MDF, Steel"));
        finish_ = line(form, "profileFinish");
        finish_->setPlaceholderText(LibraryPage::tr("e.g. anodised silver, raw, primed"));
        stock_ = mmBox(form, "profileStockLength");
        stock_->setToolTip(LibraryPage::tr("Length of a bought bar; 0 = unknown (no cutting plan)"));
        price_ = new QDoubleSpinBox(form);
        price_->setObjectName(QStringLiteral("profilePricePerMetre"));
        price_->setRange(0.0, 1e9);
        price_->setDecimals(2);
        price_->setSuffix(QStringLiteral(" ") + QString::fromStdString(session.project().metadata.currency));
        price_->setToolTip(LibraryPage::tr("Per metre of profile; 0 = unknown (quotes list the profile as unpriced)"));
        color_ = new QPushButton(form);
        color_->setObjectName(QStringLiteral("libraryColor"));
        connect(color_, &QPushButton::clicked, this, [this] {
            const QColor chosen = QColorDialog::getColor(QColor(base_.color.r, base_.color.g, base_.color.b), this);
            if (chosen.isValid())
                setColor({static_cast<std::uint8_t>(chosen.red()), static_cast<std::uint8_t>(chosen.green()),
                          static_cast<std::uint8_t>(chosen.blue())});
        });
        f->addRow(LibraryPage::tr("Id:"), id_);
        f->addRow(LibraryPage::tr("Name:"), name_);
        f->addRow(LibraryPage::tr("Manufacturer:"), manufacturer_);
        f->addRow(LibraryPage::tr("Code:"), code_);
        f->addRow(LibraryPage::tr("Supplier:"), supplier_);
        f->addRow(LibraryPage::tr("Material:"), material_);
        f->addRow(LibraryPage::tr("Finish:"), finish_);
        f->addRow(LibraryPage::tr("Stock length:"), stock_);
        f->addRow(LibraryPage::tr("Price per metre:"), price_);
        f->addRow(LibraryPage::tr("Colour:"), color_);
        v->addLayout(f);

        auto* geometryBox = new QGroupBox(LibraryPage::tr("Section shape"), form);
        auto* g = new QHBoxLayout(geometryBox);
        auto* gf = new QFormLayout;
        shape_ = narrowCombo(geometryBox, 16);
        shape_->setObjectName(QStringLiteral("profileShape"));
        shape_->addItem(LibraryPage::tr("Current outline (kept)"), kCurrentOutline);
        for (const auto& [caption, kind] : ProfileText::shapeKinds()) shape_->addItem(caption, static_cast<int>(kind));
        gf->addRow(LibraryPage::tr("Shape:"), shape_);
        const char* names[3] = {"profileShapeA", "profileShapeB", "profileShapeC"};
        for (int i = 0; i < 3; ++i) {
            values_[i] = mmBox(geometryBox, names[i]);
            valueLabels_[i] = new QLabel(geometryBox);
            gf->addRow(valueLabels_[i], values_[i]);
        }
        auto* importButton = new QPushButton(LibraryPage::tr("Import DXF outline…"), geometryBox);
        importButton->setObjectName(QStringLiteral("profileImportDxf"));
        importButton->setToolTip(LibraryPage::tr("The largest closed loop of the file is the outline, loops inside it "
                                                 "are holes (tubes). Units from the file ($INSUNITS), else mm."));
        gf->addRow(importButton);
        summary_ = new QLabel(geometryBox);
        summary_->setObjectName(QStringLiteral("profileSectionSummary"));
        summary_->setWordWrap(true);
        gf->addRow(summary_);
        g->addLayout(gf, 1);
        preview_ = new SectionPreview(geometryBox);
        g->addWidget(preview_, 1);
        v->addWidget(geometryBox);

        connect(shape_, &QComboBox::currentIndexChanged, this, [this] { shapeChanged(); });
        for (auto* box : values_) connect(box, &QDoubleSpinBox::valueChanged, this, [this] { updatePreview(); });
        connect(importButton, &QPushButton::clicked, this, [this] {
            const QString path = QFileDialog::getOpenFileName(this, LibraryPage::tr("Import DXF outline"), {},
                                                              LibraryPage::tr("DXF drawing (*.dxf);;All files (*)"));
            if (!path.isEmpty()) importDxf(path);
        });
        buildLayout(form, true);
    }

    /// Reads a DXF outline into the form (not applied); returns false with the message shown.
    bool importDxf(const QString& path) {
        auto r = importProfileSectionDxf(path.toStdString());
        if (!r) {
            messageLabel()->setText(engineText(r.error().message));
            return false;
        }
        base_.outline = r.value().outline;
        QStringList notes;
        for (const auto& d : r.value().diagnostics) notes << engineText(d.message);
        messageLabel()->setText(notes.join(QLatin1Char('\n')));
        selectData(shape_, kCurrentOutline);
        updatePreview();
        return true;
    }

protected:
    void showEntry(const std::string& id) override {
        if (const auto* s = session_.project().libraries.findProfileSection(domain::ProfileSectionId(id))) fill(*s);
    }
    void showNew() override {
        fill(newProfileSection(session_.project()));
        selectData(shape_, static_cast<int>(ProfileShapeKind::RectangleBar));
        values_[0]->setValue(40.0);
        values_[1]->setValue(20.0);
    }
    void showDuplicate(const std::string& id) override {
        if (const auto* s = session_.project().libraries.findProfileSection(domain::ProfileSectionId(id)))
            fill(duplicateProfileSection(session_.project(), *s));
    }
    void clearForm() override { fill(domain::ProfileSection{}); }
    std::string formId() const override { return text(id_); }
    void setIdEditable(bool editable) override { id_->setReadOnly(!editable); }
    LibraryEditResult applyForm(bool isNew) override {
        domain::ProfileSection s = base_;
        s.id = domain::ProfileSectionId(text(id_));
        s.name = storedName(text(name_), base_.name);
        s.manufacturer = text(manufacturer_);
        s.code = text(code_);
        s.supplier = text(supplier_);
        s.material = text(material_);
        s.finish = text(finish_);
        s.stockLength = stock_->value();
        s.pricePerMetre = price_->value();
        if (const auto kind = shapeInput()) {
            auto outline = profileShapeOutline(*kind);
            if (!outline) return {engineText(outline.error().message)};
            s.outline = std::move(outline).value();
        }
        return applyProfileSection(session_, s, isNew);
    }

private:
    std::optional<ProfileShapeInput> shapeInput() const {
        const int choice = shape_->currentData().toInt();
        if (choice == kCurrentOutline) return std::nullopt;
        return ProfileShapeInput{static_cast<ProfileShapeKind>(choice), values_[0]->value(), values_[1]->value(),
                                 values_[2]->value()};
    }

    void shapeChanged() {
        const int choice = shape_->currentData().toInt();
        const QStringList labels = choice == kCurrentOutline ? QStringList{QString(), QString(), QString()}
                                                           : ProfileText::shapeValueLabels(static_cast<ProfileShapeKind>(choice));
        for (int i = 0; i < 3; ++i) {
            const bool used = i < labels.size() && !labels[i].isEmpty();
            valueLabels_[i]->setText(used ? labels[i] : QString());
            valueLabels_[i]->setVisible(used);
            values_[i]->setVisible(used);
        }
        updatePreview();
    }

    void updatePreview() {
        std::optional<domain::ProfileOutline> outline;
        QString note;
        if (const auto input = shapeInput()) {
            if (auto r = profileShapeOutline(*input)) outline = std::move(r).value();
            else note = engineText(r.error().message);
        } else if (!base_.outline.outer.vertices.empty()) {
            outline = base_.outline;
        }
        preview_->setOutline(outline);
        summary_->setText(outline ? ProfileText::sectionSummary(*outline) : note);
    }

    void setColor(const domain::Color& c) {
        base_.color = c;
        const QString hex = QString::fromStdString(colorText(c));
        color_->setText(hex);
        color_->setStyleSheet(QStringLiteral("QPushButton { background-color: %1; color: %2; }")
                                  .arg(hex, (c.r * 299 + c.g * 587 + c.b * 114) / 1000 > 128 ? QStringLiteral("black")
                                                                                            : QStringLiteral("white")));
    }

    void fill(const domain::ProfileSection& s) {
        base_ = s; // outline, custom data and the generic mark are kept as they are
        setText(id_, s.id.str());
        setText(name_, generatedText(s.name).toStdString());
        setText(manufacturer_, s.manufacturer);
        setText(code_, s.code);
        setText(supplier_, s.supplier);
        setText(material_, s.material);
        setText(finish_, s.finish);
        stock_->setValue(s.stockLength);
        price_->setValue(s.pricePerMetre);
        setColor(s.color);
        {
            const QSignalBlocker block(shape_);
            selectData(shape_, kCurrentOutline);
        }
        shapeChanged();
    }

    domain::ProfileSection base_;
    QLineEdit *id_, *name_, *manufacturer_, *code_, *supplier_, *material_, *finish_;
    QDoubleSpinBox *stock_, *price_;
    QPushButton* color_;
    QComboBox* shape_;
    QDoubleSpinBox* values_[3] = {};
    QLabel* valueLabels_[3] = {};
    QLabel* summary_;
    SectionPreview* preview_;
};

} // namespace

LibraryPage* makeProfileSectionPage(Session& session, QWidget* parent) { return new ProfileSectionPage(session, parent); }

bool importProfileSectionDxfIntoPage(LibraryPage* page, const QString& path) {
    auto* p = dynamic_cast<ProfileSectionPage*>(page);
    return p != nullptr && p->importDxf(path);
}

} // namespace fos::app::gui
