#pragma once
#include <imgui.h>
#include <SDL3/SDL.h>
#include <vector>
#include <memory>

namespace ml::ui {
// The input is the same ImGui draw data for either backend. The CPU path keeps
// the antialiased mesh and bilinear text, then presents with a single SDL copy.
struct NativeDraw {
    explicit NativeDraw(SDL_Renderer*);
    ~NativeDraw();
    bool software{};
    std::vector<ImU32> waterfall;
    SDL_Texture* preview{};
    void setPicture(int width,int height,std::vector<ImU32> rgba);
    void render(ImDrawData*,int width,int height,float zoom,SDL_Texture* spectrum);
private:
    struct Helper;
    std::unique_ptr<Helper> worker;
    SDL_Renderer* renderer;
    SDL_Texture* pixels{};
    std::vector<ImU32> picture;
    std::vector<SDL_FColor> colors;
    void gpu(ImDrawData*,int,int,float);
    bool cpu(ImDrawData*,int,int,float,SDL_Texture*);
};
}
