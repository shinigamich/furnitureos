// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// Render workspace: photorealistic path-traced picture of the project (fos::render) from the
/// current 3D view camera. The renderer runs on its own threads; this widget only polls it.
#include "fos/app/render_setup.hpp"
#include "fos/render/renderer.hpp"

#include <QElapsedTimer>
#include <QImage>
#include <QWidget>

#include <functional>
#include <future>
#include <memory>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSlider;
class QTableWidget;
class QTimer;

namespace fos::app {
class Session;
}

namespace fos::app::gui {

/// Displays the image scaled to fit, keeping the aspect ratio.
class RenderView : public QWidget {
    Q_OBJECT
public:
    explicit RenderView(QWidget* parent = nullptr);
    void setImage(QImage image);
    const QImage& image() const noexcept { return image_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage image_;
};

class RenderWorkspace : public QWidget {
    Q_OBJECT
public:
    /// `camera` returns the current 3D view camera (eye, target, up, 30 degree field of view).
    RenderWorkspace(Session& session, std::function<render::RenderCamera()> camera, QWidget* parent = nullptr);
    ~RenderWorkspace() override;

    void start();
    void stop();
    bool isRendering() const;
    /// Saves the current picture (PNG or JPEG by extension); false with a message box on failure.
    bool saveImage(const QString& path);
    // Tests.
    int samples() const;
    const QImage& currentImage() const;
    QTableWidget* materialTable() const noexcept { return materials_; }
    QString pictureProblems() const;
    /// Stores (nullopt: removes) the picture of a material as one undo step. A file that cannot
    /// be read is refused with a message box and nothing changes.
    bool setMaterialPicture(const std::string& materialId, const std::optional<MaterialTexture>& texture);

private:
    void projectChanged();
    void refreshMaterials();
    void poll();
    void updateStatus();
    /// `force`: also when the samples did not change (exposure / denoise toggled).
    void requestSnapshot(bool force = true);
    /// Waits for the pending picture, if any, and drops it (its renderer is being replaced).
    void discardSnapshot();
    void applyOverride(int row);
    void chooseColor(int row);
    void editPicture(int row);
    std::filesystem::path projectFolder() const;
    render::ToneSettings tone() const;

    Session& session_;
    std::function<render::RenderCamera()> camera_;
    RenderView* view_;
    QPushButton* startStop_;
    QPushButton* save_;
    QComboBox* resolution_;
    QComboBox* preset_;
    QComboBox* samplesLimit_;
    QSlider* exposure_;
    QLabel* exposureLabel_;
    QCheckBox* denoise_;
    QLabel* status_;
    QLabel* pictureProblems_;
    TextureCache textures_;
    QTableWidget* materials_;
    QTimer* timer_;
    /// Shared with the thread computing a picture (requestSnapshot()), so that replacing the
    /// renderer never destroys it while that thread still reads its buffers.
    std::shared_ptr<render::Renderer> renderer_;
    std::future<render::Image8> pending_;
    QElapsedTimer sinceSnapshot_;
    int snapshotSamples_ = -1;
    bool stale_ = false;
    bool refreshing_ = false;
};

} // namespace fos::app::gui
