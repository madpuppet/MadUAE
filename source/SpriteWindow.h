#pragma once

#include "ChipWindow.h"

// The eight sprites: each one's pointer (as set, and now), position and lines, and a picture of the first sprite in its
// list, in its colours.
class SpriteWindow : public ChipWindow
{
public:
    SpriteWindow();

    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);

protected:
    int PaintBody(SDL_Renderer* renderer, int x, int y) override;
    void HashState(const UaeGraphics& g, const Hash& hash) override;
    int PaintSprites(SDL_Renderer* renderer, int x, int y);
};
