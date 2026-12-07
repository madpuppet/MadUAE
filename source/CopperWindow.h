#pragma once

#include "WindowBase.h"
#include <set>
#include <string>
#include <vector>
#include "UaeBridge.h"

// The copper list the copper is running (from COP1LC, or COP2LC when the copper is in that list), decoded one instruction
// per row, with the instruction the copper ran last highlighted. Clicking the gutter (or F9 on the selected row) toggles a
// copper breakpoint; F10 runs the copper one instruction, F5 continues.
class CopperWindow : public WindowBase
{
public:
    CopperWindow();
    ~CopperWindow();

    void Paint(SDL_Renderer* renderer, const Recti& dirtyArea) override;
    bool HandleEvent(SDL_Event* e) override;
    bool Tick() override;
    void SaveTokens(std::vector<std::string>& layoutTokens) override;
    static bool CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx);
    void MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg) override;

protected:
    struct Instr
    {
        u32 m_addr;
        u16 m_w1;
        u16 m_w2;
    };
    struct List
    {
        int m_watchID = 0;
        UaeWatch m_watch;
        u32 m_watchVersion = 0;
        std::vector<Instr> m_instrs;
    };

    void Decode(List& list);
    std::string Describe(const Instr& in) const;
    int RowAt(int y) const;
    void ToggleBreakpoint(u32 addr);
    void ScrollToRow(int row);

    List m_lists[2];                    // from COP1LC, COP2LC
    int m_shown = 0;                    // which list is shown
    std::set<u32> m_breakpoints;
    u32 m_selected = 0;                 // the selected instruction (F9), 0 = none
    u64 m_tickSeen = 0;                 // what Tick saw last
    u32 m_followedAddr = 0;             // the copper's instruction last scrolled to
    std::string m_regNames[256];        // custom register names by offset / 2
};
