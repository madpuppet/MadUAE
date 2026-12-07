#pragma once

#include "ChipWindow.h"

// The blitter: busy or idle, the latest blits, and the selected blit decoded (channels, shifts, minterm, fill / line mode)
// with each channel's memory drawn as a bitmap. F10 runs to the next blit start, Shift+F10 to the next blit end; F9 (or a
// click on its row) toggles a breakpoint that stops the emulator each time a blit starts, F5 continues; Up / Down (or a
// click in the list) pick an older / newer blit, Home follows the latest.
class BlitterWindow : public ChipWindow
{
public:
    BlitterWindow();
    ~BlitterWindow();

    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);
    bool HandleEvent(SDL_Event* e) override;

protected:
    int PaintBody(SDL_Renderer* renderer, int x, int y) override;
    void HashState(const UaeGraphics& g, const Hash& hash) override;
    std::string HeaderHint() const override;
    const maduae_blit* SelectedBlit() const;
    int PaintBlitter(SDL_Renderer* renderer, int x, int y);
    int PaintBlitImages(SDL_Renderer* renderer, const maduae_blit& b, bool running, int x, int y);
    void ToggleBreakOnStart();
    u32 m_selectedSeq = 0;          // the blit picked with Up / Down, 0 = the latest
    bool m_breakOnStart = false;    // the breakpoint on blits starting is set
    int m_breakRowY = -1;           // screen y of the breakpoint row (for clicks)
    std::vector<std::pair<int, u32>> m_historyRows;     // screen y of each blit history row, and its seq
};
