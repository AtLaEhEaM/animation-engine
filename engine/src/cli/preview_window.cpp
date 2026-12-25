#include "cli/preview_window.h"

#include <algorithm>
#include <memory>

#include <SDL3/SDL.h>

namespace ae {
namespace {

struct Closer {
    void operator()(SDL_Window* window) const { SDL_DestroyWindow(window); }
    void operator()(SDL_Renderer* renderer) const { SDL_DestroyRenderer(renderer); }
    void operator()(SDL_Texture* texture) const { SDL_DestroyTexture(texture); }
};
template <typename T>
using Handle = std::unique_ptr<T, Closer>;

struct Video {
    Video() : ready(SDL_InitSubSystem(SDL_INIT_VIDEO)) {}
    // The GPU renderer uses SDL too, so this must not shut all of it down.
    ~Video() {
        if (ready) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
    bool ready;
};

}  // namespace

void show_preview_window(const Session& session, const std::string& folder, std::int64_t at_ms, Outcome& outcome) {
    auto project = open_project(session, folder, outcome);
    if (!project) return;
    const int width = static_cast<int>(project->project().width);
    const int height = static_cast<int>(project->project().height);
    const bool vertical = height > width;

    const Video video;
    Handle<SDL_Window> window;
    Handle<SDL_Renderer> renderer;
    Handle<SDL_Texture> texture;
    if (video.ready) window.reset(SDL_CreateWindow("Animation Engine", vertical ? 450 : 1280, vertical ? 800 : 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
    if (window) renderer.reset(SDL_CreateRenderer(window.get(), nullptr));
    if (renderer) texture.reset(SDL_CreateTexture(renderer.get(), SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, width, height));
    if (!texture) {
        outcome.exit_code = Exit::internal_error;
        outcome.diagnostics.add("E_INTERNAL", std::string("The preview window could not open: ") + SDL_GetError());
        return;
    }
    SDL_SetRenderLogicalPresentation(renderer.get(), width, height, SDL_LOGICAL_PRESENTATION_LETTERBOX);

    std::int64_t frame = std::clamp<std::int64_t>(frame_at(std::max<std::int64_t>(at_ms, 0), project->project().fps), 0, project->project().frames - 1);
    std::string note;
    bool stale = true;
    for (bool open = true; open;) {
        if (stale) {
            const BLImage image = project->render(frame, width, height);
            BLImageData pixels;
            image.get_data(&pixels);
            SDL_UpdateTexture(texture.get(), nullptr, pixels.pixel_data, static_cast<int>(pixels.stride));
            const FrameRate fps = project->project().fps;
            const std::string title = project->project().id + " - frame " + std::to_string(frame) + " of " + std::to_string(project->project().frames) + " - " +
                                      std::to_string(frame * fps.den * 1000 / fps.num) + " ms" + note;
            SDL_SetWindowTitle(window.get(), title.c_str());
            stale = false;
        }
        SDL_SetRenderDrawColor(renderer.get(), 0, 0, 0, 255);
        SDL_RenderClear(renderer.get());
        SDL_RenderTexture(renderer.get(), texture.get(), nullptr, nullptr);
        SDL_RenderPresent(renderer.get());

        SDL_Event event;
        if (!SDL_WaitEvent(&event)) break;
        do {
            if (event.type == SDL_EVENT_QUIT) open = false;
            if (event.type != SDL_EVENT_KEY_DOWN) continue;
            const std::int64_t second = std::max<std::int64_t>(1, project->project().fps.num / project->project().fps.den);
            const std::int64_t step = (event.key.mod & SDL_KMOD_SHIFT) != 0 ? second : 1;
            switch (event.key.key) {
                case SDLK_ESCAPE: open = false; break;
                case SDLK_LEFT: frame -= step; break;
                case SDLK_RIGHT: frame += step; break;
                case SDLK_HOME: frame = 0; break;
                case SDLK_END: frame = project->project().frames - 1; break;
                case SDLK_R: {
                    // Keep showing the last good version if the files are broken at the moment.
                    Outcome attempt;
                    if (auto fresh = open_project(session, folder, attempt)) {
                        project = std::move(fresh);
                        note.clear();
                    } else {
                        note = " - NOT RELOADED: " + attempt.diagnostics.errors().front().message;
                    }
                    break;
                }
                default: continue;
            }
            frame = std::clamp<std::int64_t>(frame, 0, project->project().frames - 1);
            stale = true;
        } while (SDL_PollEvent(&event));
    }
    outcome.data = {{"window", "closed"}, {"frame", frame}, {"renderer", describe_renderer(*project)}};
}

}  // namespace ae
