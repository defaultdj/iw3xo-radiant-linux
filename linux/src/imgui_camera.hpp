#pragma once
#include "scene.hpp"
#include "imgui.h"
#include <glm/glm.hpp>

namespace iw3xo::ui {
class Camera {
    struct Range {
        int first, count;
    };
    struct Draw {
        Range range;
        int owner;
        glm::mat4 model;
    };
    std::vector<Draw> draws;
    unsigned program = 0, vao = 0, buffer = 0, frame = 0, color = 0, depth = 0;
    int width = 0, height = 0;
    glm::vec3 home{};
    float radius = 1, distance = 1, yaw = 0, pitch = 0;
    Selection selection;
    bool dirty = true;

    void resize(int w, int h);
    void render(const Scene &scene, bool picking);

  public:
    glm::vec3 target{};
    ImVec2 center{};
    Camera() = default;
    Camera(const Camera &) = delete;
    Camera &operator=(const Camera &) = delete;
    ~Camera();
    void upload(const Scene &scene, const std::filesystem::path &path);
    void fit();
    void draw(Scene &scene);
};
} // namespace iw3xo::ui
