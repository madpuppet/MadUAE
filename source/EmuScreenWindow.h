#pragma once

#include "WindowBase.h"

class EmuScreenWindow : public WindowBase
{
public:
    EmuScreenWindow();
    ~EmuScreenWindow();
    void Paint(SDL_Renderer* renderer, const Recti& dirtyArea) override;
    bool HandleEvent(SDL_Event* e) override;
    void MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg) override;
    bool Tick() override;

    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(struct WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);

    void UpdateTexture(SDL_Renderer* renderer, struct UaeFrame &frame);

protected:
    SDL_Renderer* m_renderer = nullptr;
    SDL_Texture* m_texture = nullptr;
    int m_textureWidth = 0;
    int m_textureHeight = 0;
    bool m_snapToClientArea = false;
    int m_zoom = 0;
    float m_animTime = 0.0f;
    bool m_warpMode = false;
    bool m_shift = false;
    bool m_beamKeyDown = false;     // F10 went down as a beam step (its release isn't the Amiga's)

    // the Amiga key each held PC key pressed (-1 = none), so the release goes to the same key
    int m_heldKeys[SDL_SCANCODE_COUNT];
};
