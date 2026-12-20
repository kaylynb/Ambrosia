#include "debugui/game_folder_screen.h"

#include "core/config.h"
#include "core/files.h"
#include "core/game_folder.h"
#include "core/log.h"
#include "core/platform.h"
#include "debugui/imgui_setup.h"

#include <glad/gl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace dx::debugui {
    namespace {
        // What the system's folder dialog gave. SDL may call back on another thread, and after
        // the screen has closed, so each dialog holds its own share of this.
        struct Picked {
            std::mutex mutex;
            bool open = false;
            bool failed = false;
            std::optional<std::string> folder;
        };

        void SDLCALL folderPicked(void* data, const char* const* folders, int)
        {
            std::unique_ptr<std::shared_ptr<Picked>> picked(static_cast<std::shared_ptr<Picked>*>(data));
            std::lock_guard lock((*picked)->mutex);
            (*picked)->open = false;
            if (!folders) {
                (*picked)->failed = true;
                log::warn("Init", "the folder dialog did not open: {}", SDL_GetError());
            } else if (folders[0]) {
                (*picked)->folder = folders[0];
            }
        }

        class Screen {
        public:
            explicit Screen(SDL_Window* shownIn)
                : window(shownIn)
                , looked(platform::gameDataCandidates())
            {
            }

            void drop(const char* path)
            {
                setFolder(path);
            }

            void draw()
            {
                takePicked();
                const ImGuiViewport* viewport = ImGui::GetMainViewport();
                ImGui::SetNextWindowPos(viewport->Pos);
                ImGui::SetNextWindowSize(viewport->Size);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(scaled(28.0f), scaled(24.0f)));
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(scaled(10.0f), scaled(6.0f)));
                ImGui::Begin("Find Deus Ex", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
                float footer = ImGui::GetFrameHeight() + scaled(12.0f);
                ImGui::BeginChild("Content", ImVec2(0, -footer), ImGuiChildFlags_NavFlattened);
                content();
                ImGui::EndChild();
                buttons();
                ImGui::End();
                ImGui::PopStyleVar(2);
            }

            bool done = false;
            bool found = false;

        private:
            void setFolder(const std::string& path)
            {
                size_t length = std::min(path.size(), text.size() - 1);
                std::copy_n(path.begin(), length, text.begin());
                text[length] = '\0';
                recheck();
            }

            void recheck()
            {
                std::string path(text.data());
                // Windows' "Copy as path" puts quotes around it.
                if (path.size() >= 2 && path.front() == '"' && path.back() == '"') {
                    path = path.substr(1, path.size() - 2);
                }
                result = gamefolder::check(files::utf8Path(path));
                stillMissing = false;
            }

            void browse()
            {
                {
                    std::lock_guard lock(picked->mutex);
                    picked->open = true;
                    picked->failed = false;
                }
                SDL_ShowOpenFolderDialog(folderPicked, new std::shared_ptr<Picked>(picked), window, nullptr, false);
            }

            void takePicked()
            {
                std::optional<std::string> folder;
                {
                    std::lock_guard lock(picked->mutex);
                    browsing = picked->open;
                    browseFailed = picked->failed;
                    folder.swap(picked->folder);
                }
                if (folder) {
                    setFolder(*folder);
                }
            }

            void play()
            {
                // Looked at again, as the folder may have changed since.
                recheck();
                if (!result.root.empty()) {
                    config::chooseGameRoot(result.root);
                    done = found = true;
                }
            }

            void content()
            {
                ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.8f);
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.4f, 1.0f), "Find Deus Ex");
                ImGui::PopFont();
                ImGui::Spacing();
                ImGui::TextWrapped("Ambrosia needs the files from your copy of Deus Ex, and couldn't find them. Choose the folder the game is installed in, or drop it on this window.");
                ImGui::Dummy(ImVec2(0, scaled(8.0f)));

                ImGui::BeginDisabled(browsing);
                if (ImGui::Button("Browse...")) {
                    browse();
                }
                ImGui::SetItemDefaultFocus();
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::SetNextItemWidth(-1.0f);
                bool entered = ImGui::InputTextWithHint("##folder", "or type the folder's path here", text.data(), text.size(), ImGuiInputTextFlags_EnterReturnsTrue);
                if (ImGui::IsItemEdited()) {
                    recheck();
                }
                if (entered) {
                    play();
                }

                ImGui::Spacing();
                const ImVec4 good(0.5f, 0.9f, 0.5f, 1.0f);
                const ImVec4 bad(1.0f, 0.6f, 0.45f, 1.0f);
                if (!result.root.empty()) {
                    message(good, "Found Deus Ex in " + files::utf8String(result.root));
                } else if (!result.problem.empty()) {
                    message(bad, result.problem);
                } else if (browseFailed) {
                    message(bad, "The folder picker couldn't be opened here. Type the folder's path instead.");
                } else if (stillMissing) {
                    message(bad, "Still not found in the places Ambrosia looks.");
                } else {
                    // The line is kept, so nothing below moves when a message comes.
                    ImGui::NewLine();
                }

                ImGui::Dummy(ImVec2(0, scaled(8.0f)));
                if (ImGui::TreeNodeEx("Where Ambrosia looked", ImGuiTreeNodeFlags_NoTreePushOnOpen)) {
                    for (const std::filesystem::path& place : looked) {
                        ImGui::Bullet();
                        message(ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled), files::utf8String(place));
                    }
                }
            }

            void buttons()
            {
                ImGui::SetCursorPosY(ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - ImGui::GetFrameHeight());
                if (ImGui::Button("Check again")) {
                    if (config::findGameRoot().empty()) {
                        setFolder("");
                        looked = platform::gameDataCandidates();
                        stillMissing = true;
                    } else {
                        done = found = true;
                    }
                }
                itemHelp("Looks in the usual places again, for when you have just installed the game.");
                float width = scaled(100.0f);
                ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - 2 * width - ImGui::GetStyle().ItemSpacing.x);
                ImGui::BeginDisabled(result.root.empty());
                if (ImGui::Button("Continue", ImVec2(width, 0))) {
                    play();
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Quit", ImVec2(width, 0))) {
                    done = true;
                }
            }

            static void message(const ImVec4& colour, const std::string& text)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, colour);
                ImGui::TextWrapped("%s", text.c_str());
                ImGui::PopStyleColor();
            }

            SDL_Window* window;
            std::vector<std::filesystem::path> looked;
            std::shared_ptr<Picked> picked = std::make_shared<Picked>();
            std::array<char, 4096> text {};
            gamefolder::Check result;
            bool browsing = false;
            bool browseFailed = false;
            bool stillMissing = false;
        };

        // A size that suits the screen's few lines, on the display the window is on.
        void fitWindow(SDL_Window* window)
        {
            float scale = std::max(SDL_GetWindowDisplayScale(window), 1.0f);
            int width = static_cast<int>(680.0f * scale);
            int height = static_cast<int>(400.0f * scale);
            SDL_Rect usable {};
            if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(window), &usable)) {
                width = std::min(width, usable.w);
                height = std::min(height, usable.h);
            }
            SDL_SetWindowSize(window, width, height);
            SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        }

        // SDL says once that a gamepad is there, and this screen has taken those events; the game
        // opens its pads on them, so they are sent again.
        void announceGamepads()
        {
            SDL_FlushEvents(SDL_EVENT_GAMEPAD_ADDED, SDL_EVENT_GAMEPAD_REMOVED);
            int count = 0;
            std::unique_ptr<SDL_JoystickID[], decltype(&SDL_free)> pads(SDL_GetGamepads(&count), &SDL_free);
            for (int i = 0; pads && i < count; i++) {
                SDL_Event event {};
                event.type = SDL_EVENT_GAMEPAD_ADDED;
                event.gdevice.which = pads[static_cast<size_t>(i)];
                SDL_PushEvent(&event);
            }
        }
    }

    bool askForGameFolder(SDL_Window* window, SDL_GLContext context)
    {
        log::info("Init", "game data not found, asking for the folder");
        int oldWidth = 0;
        int oldHeight = 0;
        SDL_GetWindowSize(window, &oldWidth, &oldHeight);
        const bool wasHidden = (SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN) != 0;
        fitWindow(window);
        SDL_ShowWindow(window);

        startImGui(window, context);
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        bool found = false;
        {
            Screen screen(window);
            while (!screen.done) {
                SDL_Event event;
                while (SDL_PollEvent(&event)) {
                    ImGui_ImplSDL3_ProcessEvent(&event);
                    if (event.type == SDL_EVENT_QUIT) {
                        screen.done = true;
                    } else if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) {
                        screen.drop(event.drop.data);
                    }
                }
                if (screen.done) {
                    break;
                }
                int width = 0;
                int height = 0;
                SDL_GetWindowSizeInPixels(window, &width, &height);
                setScale(autoScale(window));
                ImGui_ImplOpenGL3_NewFrame();
                ImGui_ImplSDL3_NewFrame();
                ImGui::NewFrame();
                screen.draw();
                ImGui::Render();
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glViewport(0, 0, width, height);
                glClearColor(0, 0, 0, 1);
                glClear(GL_COLOR_BUFFER_BIT);
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
                SDL_GL_SwapWindow(window);
            }
            found = screen.found;
        }
        stopImGui();

        if (wasHidden) {
            SDL_HideWindow(window);
        }
        SDL_SetWindowSize(window, oldWidth, oldHeight);
        SDL_SetWindowPosition(window, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        SDL_SyncWindow(window);
        announceGamepads();
        return found;
    }
}
