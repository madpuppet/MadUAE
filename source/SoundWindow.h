#pragma once

#include "ChipWindow.h"

// Paula's four audio channels: for each one its registers decoded (sample start and length, period as a frequency and
// note, volume), who set the sample, DMA and interrupt state, a level meter, a scope of what it puts into the mix, and
// the sample in memory with the play position. 1-4 (or a click on a channel's box) mute / unmute a channel.
class SoundWindow : public ChipWindow
{
public:
    SoundWindow();
    ~SoundWindow();

    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);
    bool HandleEvent(SDL_Event* e) override;

protected:
    int PaintBody(SDL_Renderer* renderer, int x, int y) override;
    void HashState(const UaeGraphics& g, const Hash& hash) override;
    std::string HeaderHint() const override;
    int PaintChannel(SDL_Renderer* renderer, int ch, int x, int y);
    void PaintScope(SDL_Renderer* renderer, int ch, int x, int y, int w, int h);
    void PaintSample(SDL_Renderer* renderer, int ch, int x, int y, int w, int h);
    int Peak(int ch) const;
    void ToggleMute(int ch);

    UaeAudio m_audio;               // what Paint shows
    UaeAudio m_tickAudio;           // what Tick compares
    int m_mask = 15;                // channels heard (bit n: channel n)
    SDL_FRect m_muteBox[4] = {};    // screen rects of the mute boxes (for clicks)
};
