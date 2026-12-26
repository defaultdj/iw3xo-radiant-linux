#pragma once
#include "iw3xo/iwi.hpp"
#include "iw3xo/text.hpp"
#include "imgui_camera.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <map>
#include <string>

namespace iw3xo::ui {
constexpr auto grid = "Grid Window##rtt";
constexpr auto camera = "Camera Window##rtt";
constexpr auto console = "Console##window";
constexpr auto filters = "Filters##window";
constexpr auto toolbox = "Toolbox##window";
constexpr auto textures = "Textures##rtt";
constexpr auto models = "Model Browser##rtt";
constexpr auto prefabs = "Prefab Browser##window";
constexpr const char *planes[] = {"XY", "YZ", "XZ"};

// IW3XO stores the normal and hovered images side by side in one IWI.
class ToolbarIcons {
    std::map<std::string, GLuint> images;
    static GLuint load(const std::string &name) {
        namespace fs = std::filesystem;
        fs::path dir = "assets/bin/IW3xRadiant/images";
        if (!fs::is_directory(dir))
            if (const char *base = SDL_GetBasePath())
                dir = fs::path(base) / "../.." / dir;
        auto image = iwi::read((dir / (name + ".iwi")).string());
        auto &mip = image.mip_levels.at(0);
        GLuint id;
        glGenTextures(1, &id);
        glBindTexture(GL_TEXTURE_2D, id);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, mip.width, mip.height, 0, GL_BGRA, GL_UNSIGNED_BYTE,
                     mip.pixels.data());
        glBindTexture(GL_TEXTURE_2D, 0);
        return id;
    }

  public:
    ~ToolbarIcons() {
        for (auto &[_, id] : images)
            glDeleteTextures(1, &id);
    }
    bool button(const char *name, const char *label, bool enabled = false) {
        auto [it, added] = images.try_emplace(name);
        if (added) {
            try {
                it->second = load(name);
            } catch (const std::exception &e) {
                SDL_Log("%s", e.what());
            }
        }
        ImGui::PushID(name);
        ImGui::BeginDisabled(!enabled);
        float u = enabled && ImGui::IsMouseHoveringRect(ImGui::GetCursorScreenPos(),
                                                        {ImGui::GetCursorScreenPos().x + 28,
                                                         ImGui::GetCursorScreenPos().y + 28})
                      ? .5f
                      : 0.f;
        bool clicked = it->second ? ImGui::ImageButton(ImTextureID(intptr_t(it->second)), {28, 28},
                                                       {u, 0}, {u + .5f, 1}, 0)
                                  : ImGui::Button(label, {0, 28});
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s%s", label, enabled ? "" : " (unavailable)");
        ImGui::PopID();
        return clicked;
    }
};

struct Workspace {
    ToolbarIcons icons;
    Scene scene;
    std::unique_ptr<Camera> view;
    std::string message;
    int fitPlane = -1;
    ImVec2 edgePoint{};
    bool load(const std::string &file) {
        try {
            auto source = text::read_file(file);
            auto doc = entities::parse(source, file);
            auto next = Scene::load(source, file, doc);
            auto nextView = std::make_unique<Camera>();
            nextView->upload(next, file);
            scene = std::move(next);
            view = std::move(nextView);
            message = std::filesystem::path(file).filename().string() + "  /  " +
                      std::to_string(scene.blocks.size()) + " brushes  /  " +
                      std::to_string(scene.instances) + " prefabs  /  " +
                      std::to_string(scene.missing) + " unresolved";
            center();
            SDL_Log("%s", message.c_str());
            return true;
        } catch (const std::exception &e) {
            message = e.what();
            SDL_Log("Open failed: %s", message.c_str());
            return false;
        }
    }

    bool openRequested = false;
    ImVec2 project(const Vec3 &v) const {
        return {v[planes[plane][0] - 'X'], -v[planes[plane][1] - 'X']};
    }
    void fitPlan(ImVec2 size) {
        ImVec2 lo(FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX);
        auto include = [&](const Vec3 &v) {
            auto p = project(v);
            for (int i = 0; i < 2; i++) {
                lo[i] = std::min(lo[i], p[i]);
                hi[i] = std::max(hi[i], p[i]);
            }
        };
        for (auto &line : scene.visible())
            for (auto &v : line.edge)
                include(v);
        for (auto &m : scene.markers)
            include(m.point);
        if (lo.x <= hi.x) {
            zoom = .88f * std::min(size.x / std::max(64.f, hi.x - lo.x),
                                   size.y / std::max(64.f, hi.y - lo.y));
            pan = {-(lo.x + hi.x) * zoom * .5f, -(lo.y + hi.y) * zoom * .5f};
        }
        zoom = std::clamp(zoom, .00001f, 128.f);
        fitPlane = plane;
    }
    void plan(ImDrawList *list, ImVec2 origin, ImVec2 p, ImVec2 end, bool click) {
        auto screen = [&](const Vec3 &v) {
            auto q = project(v);
            return ImVec2(origin.x + q.x * zoom, origin.y + q.y * zoom);
        };
        auto mouse = ImGui::GetIO().MousePos;
        float best = 64;
        int hit = -1;
        auto test = [&](ImVec2 a, int owner) {
            float dx = mouse.x - a.x, dy = mouse.y - a.y;
            if (dx * dx + dy * dy < best) {
                best = dx * dx + dy * dy;
                hit = owner;
            }
        };
        if (click) {
            for (auto &m : scene.markers)
                test(screen(m.point), m.owner);
            if (hit < 0)
                for (auto &l : scene.visible()) {
                    auto a = screen(l.edge[0]), b = screen(l.edge[1]);
                    test(a.x == b.x && a.y == b.y ? a : ImLineClosestPoint(a, b, mouse), l.owner);
                }
            scene.selected = scene.pick(hit, ImGui::GetIO().KeyShift);
        }
        auto active = IM_COL32(255, 181, 80, 255);
        auto lines = scene.visible();
        if (!lines.empty())
            edgePoint = screen(lines.front().edge[0]);
        for (auto &l : lines) {
            auto a = screen(l.edge[0]), b = screen(l.edge[1]);
            if (std::max(a.x, b.x) < p.x || std::min(a.x, b.x) > end.x ||
                std::max(a.y, b.y) < p.y || std::min(a.y, b.y) > end.y)
                continue;
            bool selected = scene.highlighted(l.owner);
            list->AddLine(a, b,
                          selected ? active
                          : l.mesh ? IM_COL32(97, 184, 157, 255)
                                   : IM_COL32(163, 196, 218, 255),
                          selected ? 2.f : 1.f);
        }
        for (auto &m : scene.markers) {
            auto a = screen(m.point);
            if (a.x < p.x || a.x > end.x || a.y < p.y || a.y > end.y)
                continue;
            bool selected = scene.highlighted(m.owner);
            list->AddCircleFilled(a, selected ? 5.f : 2.f,
                                  selected ? active : IM_COL32(223, 141, 172, 255));
        }
    }

    ImVec2 pan{};
    float zoom = 4;
    int plane = 0, step = 4;
    bool visible = true, reset = false, quit = false;
    ImGuiTextFilter filter;
    ImVec2 filterPos{}, viewPos{}, nextPos{}, resetPos{}, toolbarPos{};
    static constexpr const char *bindings[] = {"~", "1", "2",     "3", "4", "5",
                                               "6", "7", nullptr, "8", "9"};
    float units() const { return std::ldexp(.5f, step); }
    void nextView() { plane = (plane + 1) % 3; }
    void center() {
        fitPlane = -1;
        if (view)
            view->fit();
        pan = {};
        zoom = 4;
    }
    void shortcuts() {
        auto &io = ImGui::GetIO();
        if (io.WantTextInput || io.KeyAlt || io.KeySuper || io.KeyCtrl)
            return;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
            scene.selected.clear();
        if (ImGui::IsKeyPressed(ImGuiKey_Home))
            center();
        if (ImGui::IsKeyPressed(ImGuiKey_0, false))
            visible = !visible;
        if (ImGui::IsKeyPressed(ImGuiKey_GraveAccent))
            step = 0;
        for (int i = 1; i <= 9; ++i)
            if (ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_0 + i)))
                step = i < 8 ? i : i + 1;
        if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket))
            step = std::max(step - 1, 0);
        if (ImGui::IsKeyPressed(ImGuiKey_RightBracket))
            step = std::min(step + 1, 10);
        if (ImGui::IsKeyPressed(ImGuiKey_Insert))
            zoom = std::max(.00001f, zoom / 1.2f);
        if (ImGui::IsKeyPressed(ImGuiKey_Delete))
            zoom = std::min(128.f, zoom * 1.2f);
    }

    void menu() {
        if (!ImGui::BeginMainMenuBar())
            return;
        if (ImGui::BeginMenu("File")) {
            ImGui::MenuItem("New Map", nullptr, false, false);
            if (ImGui::MenuItem("Open ..", "Ctrl+O"))
                openRequested = true;
            ImGui::MenuItem("Save", "Ctrl+S", false, false);
            ImGui::Separator();
            quit = ImGui::MenuItem("Exit");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Edit")) {
            for (auto label : {"Undo", "Redo", "Copy", "Paste", "Delete"})
                ImGui::MenuItem(label, nullptr, false, false);
            ImGui::EndMenu();
        }
        const bool viewMenu = ImGui::BeginMenu("View");
        if (!viewMenu)
            viewPos = ImGui::GetItemRectMin();
        if (viewMenu) {
            if (ImGui::MenuItem("Center", "Ctrl+End"))
                center();
            if (ImGui::MenuItem("Next (XY, YZ, XZ)", "Ctrl+Tab"))
                nextView();
            nextPos = ImGui::GetItemRectMin();
            if (ImGui::BeginMenu("Grid Window")) {
                for (int i = 0; i < 3; ++i)
                    if (ImGui::MenuItem(planes[i], nullptr, plane == i))
                        plane = i;
                ImGui::EndMenu();
            }
            ImGui::Separator();
            reset = ImGui::MenuItem("Reset layout");
            resetPos = ImGui::GetItemRectMin();
            ImGui::EndMenu();
        }
        for (auto name : {"Renderer", "Effects", "d3dbsp", "Selection"})
            ImGui::BeginMenu(name, false);
        if (ImGui::BeginMenu("Grid")) {
            ImGui::MenuItem("Show Grid", "0", &visible);
            ImGui::Separator();
            for (int i = 0; i <= 10; ++i) {
                char label[24];
                std::snprintf(label, sizeof(label), "Grid %g", std::ldexp(.5, i));
                if (ImGui::MenuItem(label, bindings[i], step == i))
                    step = i;
            }
            ImGui::EndMenu();
        }
        for (auto name : {"Textures", "Tools", "Misc", "Region", "Brush", "Patch"})
            ImGui::BeginMenu(name, false);
        ImGui::EndMainMenuBar();
    }

    void toolbar() {
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {4, 4});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {3, 0});
        if (ImGui::BeginViewportSideBar(
                "toolbar##window", ImGui::GetMainViewport(), ImGuiDir_Up, 36,
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoDocking |
                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse)) {
            if (ImGui::Button(planes[plane], {42, 28}))
                nextView();
            toolbarPos = ImGui::GetItemRectMin();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Cycle Grid Window View (Ctrl+Tab)");
            ImGui::SameLine();
            char label[32];
            std::snprintf(label, sizeof(label), "Grid %g", units());
            if (ImGui::Button(label, {90, 28}))
                visible = !visible;
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Toggle grid (0)   Smaller [   Larger ]");
            struct Tool {
                const char *icon, *label;
            };
            ImGui::SameLine();
            if (icons.button("open", "Open (Ctrl+O)", true))
                openRequested = true;
            static constexpr Tool tools[] = {{"save", "Save"},
                                             {},
                                             {"flip_x", "Flip X"},
                                             {"flip_y", "Flip Y"},
                                             {"flip_z", "Flip Z"},
                                             {},
                                             {"rotate_x", "Rotate X"},
                                             {"rotate_y", "Rotate Y"},
                                             {"rotate_z", "Rotate Z"},
                                             {},
                                             {"select_complete_tall", "Select Complete Tall"},
                                             {"select_touching", "Select Touching"},
                                             {"select_partial_tall", "Select Partial Tall"},
                                             {"select_inside", "Select Inside"},
                                             {},
                                             {"clipper", "Clipper"},
                                             {"csg_merge", "CSG Merge"},
                                             {"csg_hollow", "CSG Hollow"},
                                             {"texflip_x", "Flip Texture X"},
                                             {"texflip_y", "Flip Texture Y"},
                                             {"texflip_90", "Rotate Texture"}};
            for (auto &tool : tools) {
                ImGui::SameLine();
                if (tool.icon)
                    icons.button(tool.icon, tool.label);
                else
                    ImGui::Dummy({9, 28});
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }

    void layout() {
        auto root = ImGui::DockSpaceOverViewport();
        if (!reset &&
            (ImGui::FindWindowByName(camera) || ImGui::FindWindowSettings(ImHashStr(camera))))
            return;
        // Keep the UI-01 grid/console split when adding the new panels.
        auto oldGrid = ImGui::FindWindowSettings(ImHashStr(grid));
        auto oldConsole = ImGui::FindWindowSettings(ImHashStr(console));
        ImGuiID left, right, top, bottom;
        if (!reset && oldGrid && oldConsole) {
            auto node = ImGui::DockBuilderGetNode(oldConsole->DockId);
            if (node && node->IsLeafNode() && node->ID != oldGrid->DockId)
                bottom = node->ID;
            else
                bottom = ImGui::DockBuilderGetCentralNode(root)->ID;
        } else {
            ImGui::DockBuilderRemoveNodeChildNodes(root);
            ImGui::DockBuilderSplitNode(root, ImGuiDir_Left, .45f, &left, &bottom);
            ImGui::DockBuilderDockWindow(grid, left);
            ImGui::DockBuilderDockWindow(console, bottom);
        }
        ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Right, .325f, &right, &bottom);
        ImGui::DockBuilderSplitNode(bottom, ImGuiDir_Up, .6f, &top, &bottom);
        ImGui::DockBuilderDockWindow(camera, top);
        for (auto name : {filters, toolbox})
            ImGui::DockBuilderDockWindow(name, right);
        for (auto name : {textures, models, prefabs})
            ImGui::DockBuilderDockWindow(name, bottom);
        ImGui::DockBuilderFinish(root);
        reset = false;
    }

    void draw() {
        auto &io = ImGui::GetIO();
        shortcuts();
        menu();
        toolbar();
        layout();
        for (auto name : {filters, toolbox, textures, models, prefabs}) {
            if (ImGui::Begin(name))
                ImGui::TextDisabled("%s", view ? "Unavailable" : "No map loaded");
            ImGui::End();
        }
        if (ImGui::Begin(grid, nullptr, ImGuiWindowFlags_NoScrollbar)) {

            ImVec2 p = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
            if (size.x > 0 && size.y > 0) {
                if (fitPlane != plane)
                    fitPlan(size);
                ImGui::InvisibleButton("##grid", size,
                                       ImGuiButtonFlags_MouseButtonMiddle |
                                           ImGuiButtonFlags_MouseButtonLeft);
                if (ImGui::IsItemActive() && io.MouseDown[2]) {
                    pan.x += io.MouseDelta.x;
                    pan.y += io.MouseDelta.y;
                }
                if (ImGui::IsItemHovered())
                    zoom = std::clamp(zoom * std::pow(1.2f, io.MouseWheel), .00001f, 128.f);
                float spacing = units() * zoom;
                while (spacing < 8)
                    spacing *= 2;
                auto list = ImGui::GetWindowDrawList();
                ImVec2 end(p.x + size.x, p.y + size.y);
                ImVec2 origin(p.x + size.x / 2 + pan.x, p.y + size.y / 2 + pan.y);
                list->PushClipRect(p, end, true);
                list->AddRectFilled(p, end, IM_COL32(36, 36, 36, 255));
                for (int axis = 0; visible && axis < 2; ++axis) {
                    int first = int(std::ceil((p[axis] - origin[axis]) / spacing));
                    for (int i = first; origin[axis] + i * spacing < end[axis]; ++i) {
                        auto a = p, b = end;
                        a[axis] = b[axis] = origin[axis] + i * spacing;
                        int c = i % 8 ? 48 : 66;
                        constexpr ImU32 colors[] = {IM_COL32(170, 85, 78, 255),
                                                    IM_COL32(102, 150, 95, 255),
                                                    IM_COL32(94, 145, 209, 255)};
                        auto color = colors[planes[plane][1 - axis] - 'X'];
                        list->AddLine(a, b, i ? IM_COL32(c, c, c, 255) : color);
                    }
                }
                plan(list, origin, p, end, ImGui::IsItemClicked());
                list->AddText({p.x + 10, p.y + 8}, IM_COL32_WHITE, planes[plane]);
                list->PopClipRect();
            }
        }
        ImGui::End();
        if (ImGui::Begin(camera, nullptr, ImGuiWindowFlags_NoScrollbar)) {
            if (view)
                view->draw(scene);
            else
                ImGui::TextDisabled("Open a map with Ctrl+O");
        }
        ImGui::End();
        if (ImGui::Begin(console)) {

            filter.Draw("Filter", -70);
            filterPos = ImGui::GetItemRectMin();
            ImGui::Separator();
            if (!message.empty() && filter.PassFilter(message.c_str()))
                ImGui::TextWrapped("%s", message.c_str());
            if (view && !filter.IsActive())
                ImGui::Text("Selected: %zu", scene.selected.size());
            const char *lines[] = {"IW3XO Radiant / Linux", "Dear ImGui " IMGUI_VERSION,
                                   SDL_GetCurrentVideoDriver(),
                                   reinterpret_cast<const char *>(glGetString(GL_RENDERER)),
                                   reinterpret_cast<const char *>(glGetString(GL_VERSION))};
            for (auto line : lines)
                if (line && filter.PassFilter(line))
                    ImGui::TextWrapped("%s", line);
        }
        ImGui::End();
    }
};

} // namespace iw3xo::ui
