// SPDX-License-Identifier: AGPL-3.0-only
#include "render_workspace.hpp"
#include "fos/app/project_name.hpp"

#include "fos/app/engine_text.hpp"
#include "fos/app/generated_text.hpp"
#include "fos/app/session.hpp"

#include <algorithm>

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSplitter>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <chrono>

namespace fos::app::gui {
namespace {

enum Column { kName, kFinish, kTexture, kColour, kRoughness, kPicture, kReset, kColumns };

constexpr render::Finish kFinishes[] = {render::Finish::Matte,   render::Finish::Melamine, render::Finish::Lacquer,
                                        render::Finish::Wood,    render::Finish::Glass,    render::Finish::BrushedMetal,
                                        render::Finish::Metal};
constexpr render::TextureKind kTextures[] = {render::TextureKind::None,   render::TextureKind::Wood,
                                             render::TextureKind::Stone,  render::TextureKind::Marble,
                                             render::TextureKind::Concrete, render::TextureKind::Brick,
                                             render::TextureKind::Tiles};
constexpr render::LightPreset kPresets[] = {render::LightPreset::Day, render::LightPreset::Evening,
                                            render::LightPreset::Studio};

QImage toQImage(const render::Image8& img) {
    if (img.width <= 0 || img.height <= 0) return {};
    QImage q(img.rgba.data(), img.width, img.height, img.width * 4, QImage::Format_RGBA8888);
    return q.copy(); // own the pixels
}

RenderOverrides storedOverrides(const project::Project& p) {
    auto r = renderOverrides(p);
    return r.ok() ? std::move(r.value()) : RenderOverrides{};
}

QColor toQColor(render::V3 linear) {
    return QColor::fromRgbF(render::linearToSrgb(linear.x), render::linearToSrgb(linear.y), render::linearToSrgb(linear.z));
}

} // namespace

RenderView::RenderView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 180);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void RenderView::setImage(QImage image) {
    image_ = std::move(image);
    update();
}

void RenderView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), palette().window());
    if (image_.isNull()) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                   tr("Press Start to render the project from the current 3D view."));
        return;
    }
    const QSize s = image_.size().scaled(size(), Qt::KeepAspectRatio);
    const QRect r(QPoint((width() - s.width()) / 2, (height() - s.height()) / 2), s);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(r, image_);
}

RenderWorkspace::RenderWorkspace(Session& session, std::function<render::RenderCamera()> camera, QWidget* parent)
    : QWidget(parent), session_(session), camera_(std::move(camera)) {
    view_ = new RenderView(this);
    view_->setObjectName(QStringLiteral("renderView"));

    auto* panel = new QWidget(this);
    auto* form = new QFormLayout;
    startStop_ = new QPushButton(tr("Start"), panel);
    startStop_->setObjectName(QStringLiteral("renderStartStop"));
    save_ = new QPushButton(tr("Save image…"), panel);
    save_->setEnabled(false);
    resolution_ = new QComboBox(panel);
    resolution_->addItem(tr("Preview (640 × 360)"), QSize(640, 360));
    for (const auto r : {render::ResolutionPreset::Hd, render::ResolutionPreset::FullHd, render::ResolutionPreset::Uhd4k}) {
        int w = 0, h = 0;
        render::resolutionOf(r, w, h);
        resolution_->addItem(RenderText::resolution(r), QSize(w, h));
    }
    resolution_->setCurrentIndex(1);
    preset_ = new QComboBox(panel);
    for (const auto p : kPresets) preset_->addItem(RenderText::preset(p), static_cast<int>(p));
    samplesLimit_ = new QComboBox(panel);
    for (const int n : {64, 256, 1024, 0}) samplesLimit_->addItem(n == 0 ? tr("Until stopped") : QString::number(n), n);
    samplesLimit_->setCurrentIndex(1);
    exposure_ = new QSlider(Qt::Horizontal, panel);
    exposure_->setRange(-40, 40); // tenths of an EV
    exposure_->setValue(0);
    exposureLabel_ = new QLabel(panel);
    denoise_ = new QCheckBox(tr("Denoise (edge-aware filter)"), panel);
    denoise_->setChecked(true);
    status_ = new QLabel(panel);
    status_->setWordWrap(true);
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(startStop_);
    buttons->addWidget(save_);
    form->addRow(buttons);
    form->addRow(tr("Resolution:"), resolution_);
    form->addRow(tr("Light:"), preset_);
    form->addRow(tr("Samples:"), samplesLimit_);
    auto* exp = new QHBoxLayout;
    exp->addWidget(exposure_, 1);
    exp->addWidget(exposureLabel_);
    form->addRow(tr("Exposure:"), exp);
    form->addRow(denoise_);
    form->addRow(status_);
    pictureProblems_ = new QLabel(panel);
    pictureProblems_->setObjectName(QStringLiteral("renderPictureProblems"));
    pictureProblems_->setWordWrap(true);
    pictureProblems_->setTextFormat(Qt::PlainText);
    pictureProblems_->hide();
    form->addRow(pictureProblems_);

    materials_ = new QTableWidget(0, kColumns, panel);
    materials_->setHorizontalHeaderLabels({tr("Material"), tr("Finish"), tr("Texture"), tr("Colour"), tr("Roughness"),
                                           tr("Picture"), QString()});
    materials_->verticalHeader()->hide();
    // The panel is narrow: the picture stands next to the name, in sight without scrolling.
    materials_->horizontalHeader()->moveSection(kPicture, kFinish);
    materials_->setSelectionMode(QAbstractItemView::NoSelection);

    auto* pl = new QVBoxLayout(panel);
    pl->addLayout(form);
    pl->addWidget(new QLabel(tr("Material appearance (saved with the project):"), panel));
    pl->addWidget(materials_, 1);

    auto* split = new QSplitter(Qt::Horizontal, this);
    split->addWidget(view_);
    split->addWidget(panel);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 1);
    auto* lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->addWidget(split);

    timer_ = new QTimer(this);
    timer_->setInterval(400);
    connect(timer_, &QTimer::timeout, this, &RenderWorkspace::poll);
    connect(startStop_, &QPushButton::clicked, this, [this] { isRendering() ? stop() : start(); });
    connect(save_, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(this, tr("Save rendered image"),
            exportBasePath(QString::fromStdString(session_.filePath().string()), QString::fromStdString(session_.project().metadata.name)) + QStringLiteral("-render.png"),
                                                          tr("PNG image (*.png);;JPEG image (*.jpg *.jpeg)"));
        if (!path.isEmpty()) saveImage(path);
    });
    connect(exposure_, &QSlider::valueChanged, this, [this] {
        updateStatus();
        requestSnapshot();
    });
    connect(denoise_, &QCheckBox::toggled, this, [this] { requestSnapshot(); });
    // Changing what is rendered restarts a running render.
    const auto restart = [this] {
        if (isRendering()) start();
    };
    connect(resolution_, &QComboBox::currentIndexChanged, this, restart);
    connect(preset_, &QComboBox::currentIndexChanged, this, restart);
    connect(&session_, &Session::projectChanged, this, &RenderWorkspace::projectChanged);
    refreshMaterials();
    updateStatus();
}

RenderWorkspace::~RenderWorkspace() {
    if (pending_.valid()) pending_.wait();
    if (renderer_) renderer_->stop();
}

render::ToneSettings RenderWorkspace::tone() const {
    render::ToneSettings t;
    t.exposureEv = static_cast<float>(exposure_->value()) / 10.0f;
    t.denoise = denoise_->isChecked();
    return t;
}

bool RenderWorkspace::isRendering() const { return renderer_ && renderer_->running(); }
int RenderWorkspace::samples() const { return renderer_ ? renderer_->samples() : 0; }
const QImage& RenderWorkspace::currentImage() const { return view_->image(); }

void RenderWorkspace::start() {
    const project::Resolved* resolved = session_.resolved();
    if (resolved == nullptr) {
        stop();
        status_->setText(tr("The project cannot be rendered: %1").arg(QString::fromStdString(session_.resolveError())));
        return;
    }
    // The renderer is replaced: drop its pending picture instead of asking it for a final one
    // (stop() would compute that picture on a worker thread while the renderer goes away).
    discardSnapshot();
    if (renderer_) renderer_->stop();
    render::SceneOptions options = renderSceneOptions(session_.project());
    QStringList problems;
    options.images = renderMaterialImages(session_.project(), projectFolder(), textures_, &problems);
    textures_.prune();
    pictureProblems_->setText(problems.join(QLatin1Char('\n')));
    pictureProblems_->setVisible(!problems.isEmpty());
    auto scene = std::make_shared<const render::Scene>(render::buildScene(resolved->model, options));
    const auto preset = static_cast<render::LightPreset>(preset_->currentData().toInt());
    auto lighting = std::make_shared<const render::Lighting>(render::makeLighting(preset, *scene));
    render::RenderSettings s;
    const QSize size = resolution_->currentData().toSize();
    s.width = size.width();
    s.height = size.height();
    s.maxSamples = samplesLimit_->currentData().toInt();
    renderer_ = std::make_shared<render::Renderer>(std::move(scene), std::move(lighting), camera_(), s);
    renderer_->start();
    snapshotSamples_ = -1;
    sinceSnapshot_.invalidate();
    stale_ = false;
    startStop_->setText(tr("Stop"));
    timer_->start();
    updateStatus();
}

void RenderWorkspace::stop() {
    if (pending_.valid()) pending_.wait();
    if (renderer_) renderer_->stop();
    startStop_->setText(tr("Start"));
    if (renderer_ && !pending_.valid()) requestSnapshot();
    updateStatus();
}

void RenderWorkspace::requestSnapshot(bool force) {
    if (!renderer_ || renderer_->samples() == 0 || pending_.valid()) return;
    // While rendering, refresh the picture at most every 1.5 s (the tone mapping and denoising
    // take CPU time from the render threads); always when forced.
    if (!force && (renderer_->samples() == snapshotSamples_ ||
                   (sinceSnapshot_.isValid() && sinceSnapshot_.elapsed() < 1500 && snapshotSamples_ > 0)))
        return;
    snapshotSamples_ = renderer_->samples();
    sinceSnapshot_.restart();
    // The task holds its own reference: the renderer outlives the picture even when a restart
    // replaces renderer_ meanwhile.
    pending_ = std::async(std::launch::async, [r = renderer_, t = tone()] { return r->snapshot(t); });
    timer_->start();
}

void RenderWorkspace::discardSnapshot() {
    if (!pending_.valid()) return;
    pending_.wait();
    pending_ = {};
}

void RenderWorkspace::poll() {
    if (pending_.valid() && pending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        view_->setImage(toQImage(pending_.get()));
        save_->setEnabled(!view_->image().isNull());
    }
    if (isRendering()) requestSnapshot(false);
    else if (renderer_ && !pending_.valid() && renderer_->samples() != snapshotSamples_) requestSnapshot(true);
    else if (!pending_.valid()) {
        timer_->stop();
        startStop_->setText(tr("Start"));
    }
    updateStatus();
}

void RenderWorkspace::updateStatus() {
    exposureLabel_->setText(tr("%1 EV").arg(static_cast<double>(exposure_->value()) / 10.0, 0, 'f', 1));
    if (!renderer_) {
        status_->setText(tr("Not rendered yet."));
        return;
    }
    const QString base = tr("%1 samples per pixel, %2 s").arg(renderer_->samples()).arg(renderer_->elapsedSeconds(), 0, 'f', 1);
    if (stale_) status_->setText(base + QStringLiteral("\n") + tr("The project changed: press Start to render it again."));
    else if (isRendering()) status_->setText(tr("Rendering… %1").arg(base));
    else status_->setText(base);
}

bool RenderWorkspace::saveImage(const QString& path) {
    if (view_->image().isNull() || !view_->image().save(path)) {
        QMessageBox::warning(this, tr("Save rendered image"), tr("The image could not be saved to %1.").arg(path));
        return false;
    }
    return true;
}

void RenderWorkspace::projectChanged() {
    // Cancel on edit: the picture no longer shows the project.
    if (renderer_) {
        const bool was = isRendering();
        if (pending_.valid()) pending_.wait();
        renderer_->stop();
        stale_ = true;
        startStop_->setText(tr("Start"));
        if (was && isVisible()) {
            refreshMaterials();
            start(); // restart with the edit (e.g. a material appearance change)
            return;
        }
    }
    refreshMaterials();
    updateStatus();
}

void RenderWorkspace::refreshMaterials() {
    refreshing_ = true;
    const auto& mats = session_.project().libraries.materials;
    const RenderOverrides overrides = storedOverrides(session_.project());
    materials_->setRowCount(static_cast<int>(mats.size()));
    for (int row = 0; row < static_cast<int>(mats.size()); ++row) {
        const domain::Material& m = mats[static_cast<std::size_t>(row)];
        const auto it = overrides.find(m.id.str());
        const render::AppearanceOverride o = it != overrides.end() ? it->second : render::AppearanceOverride{};
        const render::Appearance shown = render::applyOverride(render::appearanceFor(m), o);
        auto* name = new QTableWidgetItem(QString::fromStdString(m.name.empty() ? m.id.str() : m.name));
        name->setData(Qt::UserRole, QString::fromStdString(m.id.str()));
        name->setFlags(Qt::ItemIsEnabled);
        name->setToolTip(name->text());
        materials_->setItem(row, kName, name);
        auto* finish = new QComboBox(materials_);
        finish->addItem(tr("Auto (%1)").arg(RenderText::finish(render::appearanceFor(m).finish)), -1);
        for (const auto f : kFinishes) finish->addItem(RenderText::finish(f), static_cast<int>(f));
        if (o.finish) finish->setCurrentIndex(finish->findData(static_cast<int>(*o.finish)));
        materials_->setCellWidget(row, kFinish, finish);
        auto* texture = new QComboBox(materials_);
        const auto picture = materialTexture(m);
        texture->addItem(tr("Auto (%1)").arg(picture ? tr("Picture") : RenderText::texture(render::appearanceFor(m).texture)),
                         -1);
        for (const auto t : kTextures) texture->addItem(RenderText::texture(t), static_cast<int>(t));
        if (o.texture) texture->setCurrentIndex(texture->findData(static_cast<int>(*o.texture)));
        materials_->setCellWidget(row, kTexture, texture);
        auto* colour = new QPushButton(materials_);
        const QColor c = toQColor(shown.albedo);
        colour->setText(o.color ? c.name() : tr("Auto"));
        colour->setStyleSheet(QStringLiteral("background-color: %1; color: %2;")
                                  .arg(c.name(), c.lightnessF() > 0.55 ? QStringLiteral("black") : QStringLiteral("white")));
        if (picture && !o.texture) {
            colour->setEnabled(false);
            colour->setToolTip(tr("The colour comes from the picture."));
        }
        materials_->setCellWidget(row, kColour, colour);
        auto* image = new QPushButton(materials_);
        image->setObjectName(QStringLiteral("renderPicture"));
        image->setText(picture ? QString::fromStdString(picture->file).section(QLatin1Char('/'), -1) : tr("Texture image…"));
        image->setToolTip(picture ? QString::fromStdString(picture->file)
                                  : tr("Show a photo of the decor on this material"));
        materials_->setCellWidget(row, kPicture, image);
        connect(image, &QPushButton::clicked, this, [this, row] { editPicture(row); });
        auto* rough = new QDoubleSpinBox(materials_);
        rough->setRange(-0.05, 1.0);
        rough->setSingleStep(0.05);
        rough->setDecimals(2);
        rough->setSpecialValueText(tr("Auto"));
        rough->setValue(o.roughness ? *o.roughness : -0.05);
        rough->setKeyboardTracking(false);
        materials_->setCellWidget(row, kRoughness, rough);
        auto* reset = new QPushButton(tr("Reset"), materials_);
        reset->setEnabled(!o.empty());
        materials_->setCellWidget(row, kReset, reset);
        connect(finish, &QComboBox::currentIndexChanged, this, [this, row] { applyOverride(row); });
        connect(texture, &QComboBox::currentIndexChanged, this, [this, row] { applyOverride(row); });
        connect(rough, &QDoubleSpinBox::valueChanged, this, [this, row] { applyOverride(row); });
        connect(colour, &QPushButton::clicked, this, [this, row] { chooseColor(row); });
        const std::string id = m.id.str();
        connect(reset, &QPushButton::clicked, this, [this, id] {
            if (auto r = session_.execute(setRenderOverrideCommand(id, std::nullopt)); !r)
                QMessageBox::warning(this, tr("Render"), engineText(r.error().message));
        });
    }
    materials_->resizeColumnsToContents();
    // Long names are shortened with "…" (full name in the tooltip) to leave room for the picture.
    constexpr int kNameWidth = 150;
    materials_->setColumnWidth(kName, std::min(materials_->columnWidth(kName), kNameWidth));
    refreshing_ = false;
}

void RenderWorkspace::applyOverride(int row) {
    if (refreshing_) return;
    const std::string id = materials_->item(row, kName)->data(Qt::UserRole).toString().toStdString();
    render::AppearanceOverride o = storedOverrides(session_.project())[id];
    const int f = static_cast<QComboBox*>(materials_->cellWidget(row, kFinish))->currentData().toInt();
    const int t = static_cast<QComboBox*>(materials_->cellWidget(row, kTexture))->currentData().toInt();
    const double r = static_cast<QDoubleSpinBox*>(materials_->cellWidget(row, kRoughness))->value();
    o.finish = f < 0 ? std::nullopt : std::optional(static_cast<render::Finish>(f));
    o.texture = t < 0 ? std::nullopt : std::optional(static_cast<render::TextureKind>(t));
    o.roughness = r < 0 ? std::nullopt : std::optional(r);
    if (auto res = session_.execute(setRenderOverrideCommand(id, o)); !res)
        QMessageBox::warning(this, tr("Render"), engineText(res.error().message));
}

void RenderWorkspace::chooseColor(int row) {
    const std::string id = materials_->item(row, kName)->data(Qt::UserRole).toString().toStdString();
    render::AppearanceOverride o = storedOverrides(session_.project())[id];
    const QColor current = static_cast<QPushButton*>(materials_->cellWidget(row, kColour))->palette().button().color();
    const QColor c = QColorDialog::getColor(current, this, tr("Render colour"));
    if (!c.isValid()) return;
    o.color = domain::Color{static_cast<std::uint8_t>(c.red()), static_cast<std::uint8_t>(c.green()),
                            static_cast<std::uint8_t>(c.blue())};
    if (auto res = session_.execute(setRenderOverrideCommand(id, o)); !res)
        QMessageBox::warning(this, tr("Render"), engineText(res.error().message));
}

std::filesystem::path RenderWorkspace::projectFolder() const { return session_.filePath().parent_path(); }

QString RenderWorkspace::pictureProblems() const { return pictureProblems_->text(); }

bool RenderWorkspace::setMaterialPicture(const std::string& materialId, const std::optional<MaterialTexture>& texture) {
    const auto refuse = [this](const std::string& message) {
        QMessageBox::warning(this, tr("Render"), engineText(message));
        return false;
    };
    auto command = setMaterialTextureCommand(session_.project(), materialId, texture);
    if (!command.ok()) return refuse(command.error().message);
    if (texture) {
        // Check the file before anything is stored.
        std::filesystem::path file(QString::fromStdString(texture->file).toStdU16String());
        if (file.is_relative() && !QString::fromStdString(texture->file).contains(QStringLiteral("://"))) {
            if (projectFolder().empty())
                return refuse(tr("Save the project first, or give the full path of the picture.").toStdString());
            file = projectFolder() / file;
        }
        if (auto image = textures_.get(file); !image.ok()) return refuse(image.error().message);
    }
    if (auto r = session_.execute(command.value()); !r) return refuse(r.error().message);
    return true;
}

void RenderWorkspace::editPicture(int row) {
    const std::string id = materials_->item(row, kName)->data(Qt::UserRole).toString().toStdString();
    const auto& mats = session_.project().libraries.materials;
    const auto m = std::find_if(mats.begin(), mats.end(), [&](const auto& x) { return x.id.str() == id; });
    if (m == mats.end()) return;
    const std::optional<MaterialTexture> current = materialTexture(*m);

    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("renderPictureDialog"));
    dialog.setWindowTitle(tr("Texture image: %1").arg(generatedText(m->name)));
    auto* form = new QFormLayout(&dialog);
    auto* file = new QLineEdit(&dialog);
    file->setObjectName(QStringLiteral("pictureFile"));
    file->setMinimumWidth(320);
    if (current) file->setText(QString::fromStdString(current->file));
    auto* browse = new QPushButton(tr("Browse…"), &dialog);
    auto* fileRow = new QHBoxLayout;
    fileRow->addWidget(file, 1);
    fileRow->addWidget(browse);
    form->addRow(tr("Picture file:"), fileRow);
    auto* width = new QDoubleSpinBox(&dialog);
    width->setObjectName(QStringLiteral("pictureWidth"));
    width->setRange(0, kMaxTextureMm);
    width->setDecimals(1);
    width->setSuffix(tr(" mm"));
    width->setSpecialValueText(tr("Auto (shorter side = sheet width)"));
    width->setValue(current ? current->widthMm : 0);
    form->addRow(tr("Real width of the picture:"), width);
    auto* mirrored = new QCheckBox(tr("Mirror every other repeat (hides the seams)"), &dialog);
    mirrored->setObjectName(QStringLiteral("pictureMirrored"));
    mirrored->setChecked(current && current->mirrored);
    form->addRow(mirrored);
    auto* rotated = new QCheckBox(tr("Turn the picture by 90°"), &dialog);
    rotated->setObjectName(QStringLiteral("pictureRotated"));
    rotated->setChecked(current && current->rotated);
    form->addRow(rotated);
    auto* hint = new QLabel(tr("The longer side of the picture is laid along the grain of each part."), &dialog);
    hint->setWordWrap(true);
    form->addRow(hint);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    auto* clear = box->addButton(tr("Remove picture"), QDialogButtonBox::DestructiveRole);
    clear->setObjectName(QStringLiteral("pictureClear"));
    clear->setEnabled(current.has_value());
    form->addRow(box);
    constexpr int kClear = 2;
    connect(box, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(clear, &QPushButton::clicked, &dialog, [&dialog] { dialog.done(kClear); });
    connect(browse, &QPushButton::clicked, &dialog, [this, &dialog, file] {
        const QString start = QString::fromStdU16String(projectFolder().u16string());
        const QString path = QFileDialog::getOpenFileName(&dialog, tr("Choose a texture image"), start,
                                                          tr("Pictures (*.jpg *.jpeg *.png *.bmp)"));
        if (path.isEmpty()) return;
        file->setText(QString::fromStdString(
            storedTexturePath(std::filesystem::path(path.toStdU16String()), projectFolder())));
    });

    // Reopen the dialog after a refusal so that nothing typed is lost.
    for (;;) {
        const int result = dialog.exec();
        if (result == kClear) {
            setMaterialPicture(id, std::nullopt);
            return;
        }
        if (result != QDialog::Accepted) return;
        const QString name = file->text().trimmed();
        if (name.isEmpty()) return;
        const MaterialTexture chosen{
            storedTexturePath(std::filesystem::path(name.toStdU16String()), projectFolder()), width->value(),
            mirrored->isChecked(), rotated->isChecked()};
        if (current && chosen == *current) return;
        if (setMaterialPicture(id, chosen)) return;
    }
}

} // namespace fos::app::gui
