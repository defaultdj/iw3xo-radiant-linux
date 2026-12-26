#pragma once
#include "iw3xo/iwi.hpp"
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
    void unavailable(const char *name, const char *label) {
        auto [it, added] = images.try_emplace(name);
        if (added) {
            try {
                it->second = load(name);
            } catch (const std::exception &e) {
                SDL_Log("%s", e.what());
            }
        }
        ImGui::PushID(name);
        ImGui::BeginDisabled();
        if (it->second)
            ImGui::ImageButton(ImTextureID(intptr_t(it->second)), {28, 28}, {0, 0}, {.5f, 1}, 0);
        else
            ImGui::Button(label, {0, 28});
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s (unavailable)", label);
        ImGui::PopID();
    }
};

struct Workspace {
    ToolbarIcons icons;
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
        pan = {};
        zoom = 4;
    }
    void shortcuts() {
        auto &io = ImGui::GetIO();
        if (io.WantTextInput || io.KeyAlt || io.KeySuper || io.KeyCtrl)
            return;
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
            zoom = std::max(.125f, zoom / 1.2f);
        if (ImGui::IsKeyPressed(ImGuiKey_Delete))
            zoom = std::min(128.f, zoom * 1.2f);
    }

    void menu() {
        if (!ImGui::BeginMainMenuBar())
            return;
        if (ImGui::BeginMenu("File")) {
            ImGui::MenuItem("New Map", nullptr, false, false);
            ImGui::MenuItem("Open ..", "Ctrl+O", false, false);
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
        const bool view = ImGui::BeginMenu("View");
        if (!view)
            viewPos = ImGui::GetItemRectMin();
        if (view) {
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
            static constexpr Tool tools[] = {{"open", "Open"},
                                             {"save", "Save"},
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
                    icons.unavailable(tool.icon, tool.label);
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
        for (auto name : {camera, filters, toolbox, textures, models, prefabs}) {
            if (ImGui::Begin(name))
                ImGui::TextDisabled("No map loaded");
            ImGui::End();
        }
        if (ImGui::Begin(grid, nullptr, ImGuiWindowFlags_NoScrollbar)) {

            ImVec2 p = ImGui::GetCursorScreenPos(), size = ImGui::GetContentRegionAvail();
            if (size.x > 0 && size.y > 0) {
                ImGui::InvisibleButton("##grid", size, ImGuiButtonFlags_MouseButtonMiddle);
                if (ImGui::IsItemActive()) {
                    pan.x += io.MouseDelta.x;
                    pan.y += io.MouseDelta.y;
                }
                if (ImGui::IsItemHovered())
                    zoom = std::clamp(zoom * std::pow(1.2f, io.MouseWheel), .125f, 128.f);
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
                list->AddText({p.x + 10, p.y + 8}, IM_COL32_WHITE, planes[plane]);
                list->PopClipRect();
            }
        }
        ImGui::End();
        if (ImGui::Begin(console)) {

            filter.Draw("Filter", -70);
            filterPos = ImGui::GetItemRectMin();
            ImGui::Separator();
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
