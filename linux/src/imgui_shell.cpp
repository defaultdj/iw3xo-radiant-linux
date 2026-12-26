#include "imgui_workspace.hpp"
#include "imgui_internal.h"
#include "backends/imgui_impl_opengl3.h"
#include "../../src/components/fonts.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace ImGui {
#include "../../src/common/imgui/devgui_style.inl"
}

namespace {
// IW3XO's pinned ImGui predates SDL3. Use its queued input API.
ImGuiKey key(SDL_Keycode k) {
    if (k >= SDLK_A && k <= SDLK_Z)
        return ImGuiKey(ImGuiKey_A + (k - SDLK_A));
    if (k >= SDLK_0 && k <= SDLK_9)
        return ImGuiKey(ImGuiKey_0 + (k - SDLK_0));
    if (k >= SDLK_F1 && k <= SDLK_F12)
        return ImGuiKey(ImGuiKey_F1 + (k - SDLK_F1));
    switch (k) {
    case SDLK_GRAVE: return ImGuiKey_GraveAccent;
    case SDLK_LEFTBRACKET: return ImGuiKey_LeftBracket;
    case SDLK_RIGHTBRACKET: return ImGuiKey_RightBracket;
    case SDLK_TAB: return ImGuiKey_Tab;
    case SDLK_LEFT: return ImGuiKey_LeftArrow;
    case SDLK_RIGHT: return ImGuiKey_RightArrow;
    case SDLK_UP: return ImGuiKey_UpArrow;
    case SDLK_DOWN: return ImGuiKey_DownArrow;
    case SDLK_PAGEUP: return ImGuiKey_PageUp;
    case SDLK_PAGEDOWN: return ImGuiKey_PageDown;
    case SDLK_HOME: return ImGuiKey_Home;
    case SDLK_END: return ImGuiKey_End;
    case SDLK_INSERT: return ImGuiKey_Insert;
    case SDLK_DELETE: return ImGuiKey_Delete;
    case SDLK_BACKSPACE: return ImGuiKey_Backspace;
    case SDLK_SPACE: return ImGuiKey_Space;
    case SDLK_RETURN: return ImGuiKey_Enter;
    case SDLK_KP_ENTER: return ImGuiKey_KeypadEnter;
    case SDLK_ESCAPE: return ImGuiKey_Escape;
    default: return ImGuiKey_None;
    }
}

void input(const SDL_Event &e) {
    auto &io = ImGui::GetIO();
    switch (e.type) {
    case SDL_EVENT_MOUSE_MOTION: io.AddMousePosEvent(e.motion.x, e.motion.y); break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        io.AddMousePosEvent(e.button.x, e.button.y);
        if (e.button.button >= 1 && e.button.button <= 5) {
            constexpr int buttons[] = {0, 2, 1, 3, 4};
            io.AddMouseButtonEvent(buttons[e.button.button - 1], e.button.down);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        float sign = e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f;
        io.AddMouseWheelEvent(sign * e.wheel.x, sign * e.wheel.y);
        break;
    }
    case SDL_EVENT_TEXT_INPUT: io.AddInputCharactersUTF8(e.text.text); break;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        io.AddKeyEvent(ImGuiKey_ModCtrl, e.key.mod & SDL_KMOD_CTRL);
        io.AddKeyEvent(ImGuiKey_ModShift, e.key.mod & SDL_KMOD_SHIFT);
        io.AddKeyEvent(ImGuiKey_ModAlt, e.key.mod & SDL_KMOD_ALT);
        io.AddKeyEvent(ImGuiKey_ModSuper, e.key.mod & SDL_KMOD_GUI);
        if (auto k = key(e.key.key); k != ImGuiKey_None)
            io.AddKeyEvent(k, e.key.down);
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        io.AddFocusEvent(e.type == SDL_EVENT_WINDOW_FOCUS_GAINED);
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        if (!ImGui::IsAnyMouseDown())
            io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        break;
    }
}

using namespace iw3xo::ui;
// Drive the same SDL event queue as a user, without changing desktop input.
void simulateInput(SDL_Window *window, const Workspace &workspace, int frame, int w, int h) {
    SDL_Event e{};
    auto click = [&](ImVec2 pos, bool down) {
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.down = down;
        e.button.button = SDL_BUTTON_LEFT;
        e.button.x = pos.x + 12;
        e.button.y = pos.y + 10;
        SDL_PushEvent(&e);
    };
    auto press = [&](SDL_Keycode code, bool down, SDL_Keymod mod = 0) {
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.down = down;
        e.key.key = code;
        e.key.mod = mod;
        SDL_PushEvent(&e);
    };
    switch (frame) {
    case 5:
    case 7: click(workspace.toolbarPos, frame == 5); break;
    case 9:
    case 11: click(workspace.viewPos, frame == 9); break;
    case 14:
    case 16: click(workspace.nextPos, frame == 14); break;
    case 19:
    case 21: press(SDLK_TAB, frame == 19, frame == 19 ? SDL_KMOD_CTRL : 0); break;
    case 23:
    case 25: click(workspace.filterPos, frame == 23); break;
    case 27:
        e.type = SDL_EVENT_TEXT_INPUT;
        e.text.text = "LinuxX";
        SDL_PushEvent(&e);
        break;
    case 29:
    case 31: press(SDLK_BACKSPACE, frame == 29); break;
    case 33: SDL_SetWindowSize(window, w - 100, h - 60); break;
    case 34:
        // Deliberately move a tab so a missing Reset layout cannot pass.
        ImGui::DockBuilderDockWindow(models, ImGui::FindWindowByName(filters)->DockId);
        break;
    case 38:
    case 40: click(workspace.viewPos, frame == 38); break;
    case 43:
    case 45: click(workspace.resetPos, frame == 43); break;
    case 48:
    case 49: press(SDLK_6, frame == 48); break;
    }
}

bool checkFrame(const Workspace &workspace, int initialWidth, int w) {
    auto dock = [](const char *name) { return ImGui::FindWindowByName(name)->DockId; };
    const auto left = dock(grid), top = dock(camera), right = dock(filters), bottom = dock(console);
    auto error = glGetError();
    std::fprintf(stderr, "Dock %u/%u/%u/%u, filter '%s', width %d -> %d, GL %x\n", left, top, right,
                 bottom, workspace.filter.InputBuf, initialWidth, w, error);
    return workspace.units() == 32 && left && top && right && bottom && left != top &&
           left != right && left != bottom && top != bottom && top != right && right != bottom &&
           dock(toolbox) == right && dock(textures) == bottom && dock(models) == bottom &&
           dock(prefabs) == bottom && std::string_view(workspace.filter.InputBuf) == "Linux" &&
           w != initialWidth && !error && ImGui::GetDrawData()->TotalVtxCount > 0;
}

bool capture(const char *path, int width, int height) {
    auto image = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
    if (!image)
        return false;
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, image->pixels);
    bool ok = SDL_FlipSurface(image, SDL_FLIP_VERTICAL) && SDL_SaveBMP(image, path);
    SDL_DestroySurface(image);
    return ok;
}

bool run(SDL_Window *window, bool test, const char *screenshot, bool vsync) {
    auto &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.BackendPlatformName = "iw3xo_sdl3";
    io.GetClipboardTextFn = [](void *) -> const char * {
        static std::string text;
        char *data = SDL_GetClipboardText();
        text = data ? data : "";
        SDL_free(data);
        return text.c_str();
    };
    io.SetClipboardTextFn = [](void *, const char *text) { SDL_SetClipboardText(text); };
    using namespace components::fonts;
    io.Fonts->AddFontFromMemoryCompressedTTF(opensans_regular_compressed_data,
                                             opensans_regular_compressed_size, 18.f);
    ImGui::StyleColorsDevgui(nullptr);
    // SDL has no embedded host toolbar above the main menu.
    ImGui::GetStyle().DisplaySafeAreaPadding.y = 0;
    Workspace workspace;
    auto previous = SDL_GetTicksNS();
    int initialWidth = 0;
    for (int frame = 0;; ++frame) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
                return !test;
            // Ctrl+Tab belongs to NextView, before ImGui navigation can consume it.
            if (event.type == SDL_EVENT_KEY_DOWN && !io.WantTextInput &&
                (event.key.mod & SDL_KMOD_CTRL) &&
                (event.key.key == SDLK_TAB || event.key.key == SDLK_END)) {
                if (!event.key.repeat) {
                    if (event.key.key == SDLK_TAB)
                        workspace.nextView();
                    else
                        workspace.center();
                }
                continue;
            }
            input(event);
        }
        int w, h, width, height;
        SDL_GetWindowSize(window, &w, &h);
        SDL_GetWindowSizeInPixels(window, &width, &height);
        if (w <= 0 || h <= 0 || width <= 0 || height <= 0) {
            SDL_Delay(25);
            continue;
        }
        if (!initialWidth)
            initialWidth = w;
        io.DisplaySize = {float(w), float(h)};
        io.DisplayFramebufferScale = {float(width) / w, float(height) / h};
        const auto now = SDL_GetTicksNS();
        io.DeltaTime = std::max(0.00001f, float(now - previous) / 1e9f);
        previous = now;
        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();
        workspace.draw();
        if (workspace.quit)
            return !test;
        ImGui::Render();
        glViewport(0, 0, width, height);
        glClearColor(.17f, .17f, .17f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        if (test) {
            if (frame == 4 && screenshot && !capture(screenshot, width, height))
                return false;
            if ((frame == 9 && workspace.plane != 1) || (frame == 19 && workspace.plane != 2) ||
                (frame == 23 && workspace.plane != 0)) {
                std::fprintf(stderr, "NextView failed at frame %d: %s\n", frame,
                             planes[workspace.plane]);
                return false;
            }
            if (frame == 38 &&
                ImGui::FindWindowByName(models)->DockId != ImGui::FindWindowByName(filters)->DockId)
                return false;
            if (frame == 52)
                return checkFrame(workspace, initialWidth, w);
            simulateInput(window, workspace, frame, w, h);
        }
        if (!SDL_GL_SwapWindow(window))
            return false;
        if (test || !vsync)
            SDL_Delay(10);
    }
}
} // namespace

int main(int argc, char **argv) {
    bool test = argc >= 2 && std::string_view(argv[1]) == "--smoke-test";
    if (argc > 3 || (argc > 1 && !test)) {
        std::fprintf(stderr, "Usage: iw3xo-imgui [--smoke-test [frame.bmp]]\n");
        return 2;
    }
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    auto window =
        SDL_CreateWindow("IW3XO Radiant / Linux", 1200, 760,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    auto context = window ? SDL_GL_CreateContext(window) : nullptr;
    bool ok = false;
    if (context) {
        bool vsync = SDL_GL_SetSwapInterval(1);
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        std::string ini;
        if (!test) {
            if (char *dir = SDL_GetPrefPath("iw3xo", "radiant")) {
                ini = std::string(dir) + "imgui.ini";
                SDL_free(dir);
            }
        }
        ImGui::GetIO().IniFilename = ini.empty() ? nullptr : ini.c_str();
        if (ImGui_ImplOpenGL3_Init("#version 330 core")) {
            SDL_StartTextInput(window);
            ok = run(window, test, argc == 3 ? argv[2] : nullptr, vsync);
            SDL_StopTextInput(window);
            ImGui_ImplOpenGL3_Shutdown();
        }
        ImGui::DestroyContext();
        SDL_GL_DestroyContext(context);
    }
    if (!ok)
        std::fprintf(stderr, "IW3XO ImGui failed: %s\n", SDL_GetError());
    if (window)
        SDL_DestroyWindow(window);
    SDL_Quit();
    return ok ? 0 : 1;
}
