#pragma once

#include "ChipWindow.h"

// The display registers: DMACON, BPLCON0-4, the display window and fetch, the modulos and FMODE, decoded, each with who
// wrote it last (the CPU or the copper), and the bitplane pointers as set and where DMA is now.
class DisplayWindow : public ChipWindow
{
public:
    DisplayWindow();

    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);

protected:
    int PaintBody(SDL_Renderer* renderer, int x, int y) override;
    void HashState(const UaeGraphics& g, const Hash& hash) override;
    int PaintDisplay(SDL_Renderer* renderer, int x, int y);
};
