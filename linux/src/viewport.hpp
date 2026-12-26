#pragma once
#include "iw3xo/prefabs.hpp"
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLWidget>
#include <QVector3D>
#include <functional>
#include <memory>

class Viewport final : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
  public:
    Viewport();
    ~Viewport() override;
    void scene(const std::filesystem::path &root, const std::map<int, iw3xo::surfaces::Mesh> &world,
               const std::vector<iw3xo::prefabs::Draw> &draws, bool prefabs, bool reset);
    void fit();
    std::function<void(int, bool)> select;
    std::function<bool(int)> highlighted;
    bool textures = true, models = true;

  private:
    struct Storage;
    std::unique_ptr<Storage> data;
    QVector3D target, home;
    float distance = 1000, radius = 500, yaw = .7f, pitch = .68f;
    QPoint last, pick{-1, -1};
    bool dirty = true, togglePick = false;
    void initializeGL() override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void release();
};
