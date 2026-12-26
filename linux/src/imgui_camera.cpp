#define GL_GLEXT_PROTOTYPES
#include <SDL3/SDL_opengl.h>
#include "imgui_camera.hpp"
#include "scene_shaders.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstdio>

namespace iw3xo::ui {
namespace {
void attach(GLuint program, GLenum type, const char *source) {
    auto shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint ok;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024]{};
        glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
        glDeleteShader(shader);
        throw std::runtime_error(log);
    }
    glAttachShader(program, shader);
    glDeleteShader(shader);
}
} // namespace

Camera::~Camera() {
    glDeleteProgram(program);
    glDeleteTextures(1, &color);
    glDeleteRenderbuffers(1, &depth);
    glDeleteFramebuffers(1, &frame);
    glDeleteBuffers(1, &buffer);
    glDeleteVertexArrays(1, &vao);
}

void Camera::upload(const Scene &scene, const std::filesystem::path &path) {
    program = glCreateProgram();
    attach(program, GL_VERTEX_SHADER, render::vertex);
    attach(program, GL_FRAGMENT_SHADER, render::fragment);
    glLinkProgram(program);
    GLint ok;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok)
        throw std::runtime_error("Failed to link camera shaders");
    glGenFramebuffers(1, &frame);
    glGenTextures(1, &color);
    glGenRenderbuffers(1, &depth);
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &buffer);

    // Retain one vertex range per unique mesh, including repeated prefab instances.
    std::vector<Vec3> vertices;
    std::map<const surfaces::Mesh *, Range> ranges;
    glm::vec3 lo(FLT_MAX), hi(-FLT_MAX);
    auto add = [&](const surfaces::Mesh &mesh, int owner, const glm::mat4 &model) {
        auto [it, added] = ranges.try_emplace(&mesh);
        if (added) {
            it->second.first = int(vertices.size());
            for (const auto &[name, batch] : mesh)
                if (!render::hidden(name))
                    for (auto &v : batch)
                        vertices.push_back(v.point);
            it->second.count = int(vertices.size()) - it->second.first;
        }
        auto range = it->second;
        if (!range.count)
            return;
        draws.push_back({range, owner, model});
        for (int i = range.first; i < range.first + range.count; ++i) {
            glm::vec3 point = model * glm::vec4(glm::make_vec3(vertices[i].data()), 1);
            lo = glm::min(lo, point);
            hi = glm::max(hi, point);
        }
    };
    for (auto &[owner, mesh] : scene.world)
        add(mesh, owner, glm::mat4(1));
    auto root = std::filesystem::absolute(path).parent_path();
    while (root.has_relative_path() && root.filename() != "map_source")
        root = root.parent_path();
    auto raw = root.parent_path() / "raw";
    bool models = root.filename() == "map_source" && std::filesystem::is_directory(raw);
    std::map<std::string, surfaces::Mesh> props;
    int missing = 0;
    for (auto &d : scene.draws) {
        auto &t = d.transform;
        auto mesh = d.geometry;
        if (!mesh && models) {
            auto [it, added] = props.try_emplace(t.path);
            if (added) {
                try {
                    it->second = surfaces::model(raw, t.path);
                } catch (const std::exception &) {
                    ++missing;
                }
            }
            mesh = &it->second;
        }
        if (!mesh)
            continue;
        glm::mat4 model(glm::make_mat3(t.pose.axis.data()));
        model[3] = glm::vec4(glm::make_vec3(t.pose.origin.data()), 1);
        add(*mesh, d.owner, glm::scale(model, glm::vec3(t.scale)));
    }
    if (!draws.empty()) {
        home = (hi + lo) * .5f;
        radius = std::max(1.f, glm::length(hi - lo) * .5f);
    }
    fit();
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, buffer);
    glBufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vec3), vertices.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vec3), nullptr);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    std::fprintf(stderr, "Camera: %zu draws, %zu vertices, %zu model paths (%d missing)\n",
                 draws.size(), vertices.size(), props.size(), missing);
}

void Camera::fit() {
    target = home;
    distance = radius * 2.2f;
    yaw = .7f;
    pitch = .68f;
    dirty = true;
}

void Camera::resize(int w, int h) {
    width = w;
    height = h;
    glBindTexture(GL_TEXTURE_2D, color);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    glBindTexture(GL_TEXTURE_2D, 0);
    glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    glBindRenderbuffer(GL_RENDERBUFFER, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        throw std::runtime_error("Incomplete camera framebuffer");
    dirty = true;
}

void Camera::render(const Scene &scene, bool picking) {
    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_DITHER);
    glPolygonOffset(0, -4);
    if (picking)
        glClearColor(0, 0, 0, 1);
    else
        glClearColor(.13f, .175f, .22f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glm::vec3 dir(std::sin(yaw) * std::cos(pitch), -std::cos(yaw) * std::cos(pitch),
                  std::sin(pitch));
    auto vp = glm::perspective(glm::radians(56.f), float(width) / height,
                               std::max(.1f, distance * .0005f), distance + radius * 6 + 10000) *
              glm::lookAt(target + dir * distance, target, glm::vec3(0, 0, 1));
    glUseProgram(program);
    glBindVertexArray(vao);
    glUniformMatrix4fv(glGetUniformLocation(program, "vp"), 1, GL_FALSE, glm::value_ptr(vp));
    auto model = glGetUniformLocation(program, "model"),
         selected = glGetUniformLocation(program, "selected"),
         id = glGetUniformLocation(program, "id");
    for (auto &d : draws) {
        bool active = scene.highlighted(d.owner);
        glUniformMatrix4fv(model, 1, GL_FALSE, glm::value_ptr(d.model));
        glUniform1i(selected, active);
        glUniform1i(id, picking ? d.owner + 1 : 0);
        if (active)
            glEnable(GL_POLYGON_OFFSET_FILL);
        glDrawArrays(GL_TRIANGLES, d.range.first, d.range.count);
        if (active)
            glDisable(GL_POLYGON_OFFSET_FILL);
    }
    glBindVertexArray(0);
    glUseProgram(0);
    glDisable(GL_DEPTH_TEST);
}

void Camera::draw(Scene &scene) {
    auto &io = ImGui::GetIO();
    auto p = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
    int w = int(size.x * io.DisplayFramebufferScale.x),
        h = int(size.y * io.DisplayFramebufferScale.y);
    if (w < 1 || h < 1)
        return;
    center = {p.x + size.x * .5f, p.y + size.y * .5f};
    ImGui::InvisibleButton("##camera", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                               ImGuiButtonFlags_MouseButtonMiddle);
    bool pick = ImGui::IsItemClicked();
    glm::vec3 right(std::cos(yaw), std::sin(yaw), 0), forward(-std::sin(yaw), std::cos(yaw), 0);
    if (ImGui::IsItemActive() && (io.MouseDelta.x || io.MouseDelta.y)) {
        if (io.MouseDown[1]) {
            yaw -= io.MouseDelta.x * .008f;
            pitch = std::clamp(pitch + io.MouseDelta.y * .008f, -1.54f, 1.54f);
        } else if (io.MouseDown[2]) {
            auto up = forward * std::sin(pitch) + glm::vec3(0, 0, std::cos(pitch));
            target += (up * io.MouseDelta.y - right * io.MouseDelta.x) * distance / size.y;
        }
        dirty = true;
    }
    if (ImGui::IsItemHovered()) {
        if (io.MouseWheel) {
            distance = std::clamp(distance * std::pow(1.2f, -io.MouseWheel), 1.f, 1000000.f);
            dirty = true;
        }
        if (!io.WantTextInput && !io.KeyCtrl && !io.KeyAlt) {
            auto axis = [](ImGuiKey plus, ImGuiKey minus) {
                return float(ImGui::IsKeyDown(plus) - ImGui::IsKeyDown(minus));
            };
            auto delta = forward * axis(ImGuiKey_W, ImGuiKey_S) +
                         right * axis(ImGuiKey_D, ImGuiKey_A) +
                         glm::vec3(0, 0, axis(ImGuiKey_E, ImGuiKey_Q));
            if (glm::length(delta) > 0) {
                target += delta * std::clamp(distance * .6f, 32.f, 4000.f) *
                          std::min(io.DeltaTime, .1f) * (io.KeyShift ? 4.f : 1.f);
                dirty = true;
            }
        }
    }
    if (w != width || h != height || dirty || pick || selection != scene.selected) {
        glBindFramebuffer(GL_FRAMEBUFFER, frame);
        if (w != width || h != height)
            resize(w, h);
        if (pick) {
            render(scene, true);
            int x = std::clamp(int((io.MousePos.x - p.x) * w / size.x), 0, w - 1);
            int y = h - 1 - std::clamp(int((io.MousePos.y - p.y) * h / size.y), 0, h - 1);
            unsigned char pixel[4]{};
            glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            scene.selected =
                scene.pick(pixel[0] + 256 * pixel[1] + 65536 * pixel[2] - 1, io.KeyShift);
        }
        render(scene, false);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        selection = scene.selected;
        dirty = false;
    }
    ImGui::GetWindowDrawList()->AddImage(ImTextureID(intptr_t(color)), p,
                                         {p.x + size.x, p.y + size.y}, {0, 1}, {1, 0});
}
} // namespace iw3xo::ui
