#pragma once

#include "WindowBase.h"
#include <filesystem>
#include <map>
#include "UaeBridge.h"

class DisAssemblyWindow : public WindowBase
{
public:
    DisAssemblyWindow();
    ~DisAssemblyWindow();

    void Paint(SDL_Renderer* renderer, const Recti& dirtyArea) override;
    bool HandleEvent(SDL_Event* e) override;
    bool Tick() override;
    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);
    void MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg) override;

protected:
    // 68k disassembly from the PC down, produced on the emulator thread (UaeBridge watch). Clicking a line toggles a
    // breakpoint on it.
    int LineAt(int y);

    int m_watchID = 0;
    UaeWatch m_watch;
    u32 m_watchVersion = 0;
    std::map<u32, int> m_breakpoints;   // address -> UaeBridge breakpoint id
};
