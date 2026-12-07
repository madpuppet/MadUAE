#include "common.h"
#include "EmuScreenWindow.h"
#include "WindowLayout.h"
#include "UaeBridge.h"
#include "LogManager.h"
#include "WindowManager.h"
#include "Application.h"

EmuScreenWindow::EmuScreenWindow()
{
    m_name = "EmuScreen";
    for (auto& k : m_heldKeys)
        k = -1;
}

EmuScreenWindow::~EmuScreenWindow()
{
}

void EmuScreenWindow::MessageChild(WindowLayout* layout, struct WindowMessageStruct& msg)
{
    switch (msg.m_type)
    {
        case WindowMessage::Query_Highlight:
        {
            auto& fr = FontRenderer::Instance();
            auto& ir = IconRenderer::Instance();
            auto query = (WindowHighlightQuery*)msg.m_query;

            auto testIcon = [this, layout, query, &msg](Icons icon, int x, int y) -> bool
                {
                    Recti area = IconRenderer::Instance().CalcIconArea(icon, x, y);
                    if (area.Contains(msg.m_x, msg.m_y))
                    {
                        query->m_area = area;
                        query->m_highlight = WindowHighlightType::EmuScreenIcon;
                        query->m_id = 0;
                        query->m_emuScreen.m_icon = icon;
                        query->m_tree = msg.m_tree;
                        query->m_layout = layout;
                        query->m_window = this;
                        msg.m_response++;
                        return true;
                    }
                    return false;
                };

            if (testIcon(Icons::Run, m_clientArea.x + 16, m_clientArea.y + 12))
                return;
            if (testIcon(Icons::Pause, m_clientArea.x + 36, m_clientArea.y + 12))
                return;
            if (testIcon(Icons::SingleStep, m_clientArea.x + 56, m_clientArea.y + 12))
                return;
            if (testIcon(Icons::Zoom, m_clientArea.x + 76, m_clientArea.y + 12))
                return;

            if (m_clientArea.Contains(msg.m_x, msg.m_y))
            {
                msg.m_response++;
                query->m_area = m_clientArea;
                query->m_highlight = WindowHighlightType::ClientArea;
                query->m_tree = msg.m_tree;
                query->m_layout = layout;
                query->m_window = this;
                return;
            }
        }
        break;
    }
}

bool EmuScreenWindow::Tick()
{
    m_animTime += WINDOW_TICK_MS * (1.0f / 1000.0f);
    if (m_animTime > 1.0f)
        m_animTime -= 1.0f;
    return true;
}


static const char* s_zoomText[] = { "Auto", "1x", "2x", "4x" };
void EmuScreenWindow::Paint(SDL_Renderer* renderer, const Recti& dirtyArea)
{
    bool fixed = (m_zoom != 0);
    float zoom = (float)(1 << (m_zoom - 1 < 0 ? 0 : m_zoom - 1));
    auto& wm = WindowManager::Instance();
    auto& highlight = wm.GetWindowHighlightQuery();

    // draw background
    auto& tp = Application::Instance().GetThemeProperties();
    auto window = WindowManager::Instance().GetActiveWindowBase();
    if (window == this)
        tp.SetRenderDrawColor(renderer, ThemeColor::SourceBackgroundSelected);
    else
        tp.SetRenderDrawColor(renderer, ThemeColor::SourceBackground);

    SDL_FRect body = m_clientArea.AsSDLFRect();
    body.y += LINE_HEIGHT;
    body.h -= LINE_HEIGHT;
    SDL_RenderFillRect(renderer, &body);

    auto& bridge = UaeBridge::Instance();
    UaeState state = bridge.GetState();
    if (m_texture)
    {
        // the core's frame is in hires pixels with lines doubled (e.g. 752x576 PAL), close enough to square pixels
        float frameW = (float)m_textureWidth;
        float frameH = (float)m_textureHeight;
        if (!fixed)
        {
            float frameAR = frameW / frameH;
            float clientAreaAR = body.w / body.h;
            if (clientAreaAR > frameAR)
                body.w = body.h * frameAR;      // widescreen - use full height, scale width
            else
                body.h = body.w / frameAR;      // tallscreen - use full width
        }
        else
        {
            body.w = frameW * zoom;
            body.h = frameH * zoom;
            body.x -= m_clientContentOffset.x;
            body.y -= m_clientContentOffset.y;
        }
        SDL_RenderTexture(renderer, m_texture, nullptr, &body);

        // while stopped, mark the pixels the beam is drawing this colour clock: a box, with a line across and down
        // the frame through it so it is easy to find
        if (bridge.HasStopped() && state.m_valid && state.m_beamW > 0)
        {
            float sx = body.w / frameW;
            float sy = body.h / frameH;
            SDL_FRect box = { body.x + state.m_beamX * sx, body.y + state.m_beamY * sy, state.m_beamW * sx, state.m_beamH * sy };
            float cx = box.x + box.w * 0.5f;
            float cy = box.y + box.h * 0.5f;

            SDL_Rect clip = { (int)body.x, (int)body.y, (int)body.w, (int)body.h };
            SDL_Rect client = { m_clientArea.x, m_clientArea.y + LINE_HEIGHT, m_clientArea.w, m_clientArea.h - LINE_HEIGHT };
            SDL_GetRectIntersection(&clip, &client, &clip);
            SDL_SetRenderClipRect(renderer, &clip);
            SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

            SDL_SetRenderDrawColor(renderer, 255, 255, 0, 110);
            if (box.y + box.h >= body.y && box.y <= body.y + body.h)
                SDL_RenderLine(renderer, body.x, cy, body.x + body.w, cy);
            if (box.x + box.w >= body.x && box.x <= body.x + body.w)
                SDL_RenderLine(renderer, cx, body.y, cx, body.y + body.h);

            // the box: at least a few pixels across at any zoom, with a dark edge so it shows on any colour
            float minSize = 6.0f;
            SDL_FRect outer = box;
            if (outer.w < minSize) { outer.x -= (minSize - outer.w) * 0.5f; outer.w = minSize; }
            if (outer.h < minSize) { outer.y -= (minSize - outer.h) * 0.5f; outer.h = minSize; }
            SDL_FRect edge = { outer.x - 1, outer.y - 1, outer.w + 2, outer.h + 2 };
            SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
            SDL_RenderRect(renderer, &edge);
            SDL_SetRenderDrawColor(renderer, 255, 255, 0, 255);
            SDL_RenderRect(renderer, &outer);

            SDL_SetRenderClipRect(renderer, nullptr);
        }

        m_clientContentSize.x = (int)body.w;
        m_clientContentSize.y = (int)body.h;
        LayoutScrollbars();
    }

    // draw icons
    auto& ir = IconRenderer::Instance();

    SDL_FRect headerArea = m_clientArea.AsSDLFRect();
    headerArea.h = LINE_HEIGHT;
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer, &headerArea);
    ir.DrawIcon(renderer, Icons::Run, m_clientArea.x + 16, m_clientArea.y + 12);
    ir.DrawIcon(renderer, Icons::Pause, m_clientArea.x + 36, m_clientArea.y + 12);
    ir.DrawIcon(renderer, Icons::SingleStep, m_clientArea.x + 56, m_clientArea.y + 12);
    ir.DrawIcon(renderer, Icons::Zoom, m_clientArea.x + 76, m_clientArea.y + 12);

    if (highlight.m_highlight == WindowHighlightType::EmuScreenIcon)
    {
        int ix = highlight.m_area.x + 8;
        int iy = highlight.m_area.y + 8;
        ir.DrawIcon(renderer, Icons::Highlight, ix, iy);
    }

    // draw emulator state
    auto& fr = FontRenderer::Instance();
    SDL_Color stateCol{ 255,255,255,255 };
    std::string text;
    if (!bridge.IsRunning())
        text = "not running";
    else if (!state.m_valid)
        text = "starting...";
    else
    {
        u16 sr = state.m_cpu.sr;
        text = std::format("{} PC {:08x} SR {:04x} {}{}{}{}{} VPOS {:3d} HPOS {:3d} Zoom {}{}{}",
            bridge.HasStopped() ? "STOPPED" : "RUNNING",
            state.m_cpu.pc, sr,
            sr & 0x10 ? 'X' : 'x', sr & 0x08 ? 'N' : 'n', sr & 0x04 ? 'Z' : 'z', sr & 0x02 ? 'V' : 'v', sr & 0x01 ? 'C' : 'c',
            state.m_vpos, state.m_hpos,
            s_zoomText[m_zoom],
            m_warpMode ? " WARP" : "",
            bridge.HasStopped() ? "  (F10 next hpos, Shift+F10 next line, Ctrl+F10 next frame)" :
            bridge.IsMouseCaptured() ? "  (middle click / Ctrl+M releases the mouse)" : "  (click the screen to use the mouse)");
    }
    fr.RenderText(renderer, text, stateCol, m_clientArea.x + 100, m_clientArea.y, FontType::UI);
}

bool EmuScreenWindow::HandleEvent(SDL_Event* e)
{
    switch (e->type)
    {
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
        {
            m_shift = (e->key.mod & SDL_KMOD_SHIFT);

            // F10 steps the beam while stopped: one colour clock, Shift: one line, Ctrl: one frame (to the same position).
            // While running, F10 is the Amiga's.
            if (e->key.scancode == SDL_SCANCODE_F10 && (UaeBridge::Instance().HasStopped() || m_beamKeyDown))
            {
                m_beamKeyDown = e->type == SDL_EVENT_KEY_DOWN;
                if (e->type == SDL_EVENT_KEY_DOWN)
                {
                    int mode = (e->key.mod & SDL_KMOD_CTRL) ? MADUAE_BEAM_NEXT_FRAME :
                        (e->key.mod & SDL_KMOD_SHIFT) ? MADUAE_BEAM_NEXT_LINE : MADUAE_BEAM_NEXT_HPOS;
                    UaeBridge::Instance().BeamStep(mode);
                }
                return true;
            }

            // Ctrl+W (warp) and Ctrl+M (release a captured mouse) are MadUAE shortcuts; every other key goes to the Amiga
            if ((e->key.mod & SDL_KMOD_CTRL) && (e->key.scancode == SDL_SCANCODE_W || e->key.scancode == SDL_SCANCODE_M))
            {
                if (e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat)
                {
                    if (e->key.scancode == SDL_SCANCODE_W)
                    {
                        m_warpMode = !m_warpMode;
                        UaeBridge::Instance().SetWarp(m_warpMode);
                    }
                    else
                    {
                        UaeBridge::Instance().ReleaseMouse();
                    }
                }
                return true;
            }

            // the Amiga keyboard matrix is position based, as is WinUAE's: send the key at the same place on a US layout
            int key = UaeBridge::AmigaKeyFromScancode(e->key.scancode);
            if (key < 0)
                return false;

            // forward transitions only, the Amiga does its own key repeat
            if (e->key.repeat)
                return true;

            int sc = (int)e->key.scancode;
            if (sc >= 0 && sc < SDL_SCANCODE_COUNT)
            {
                if (e->key.down)
                    m_heldKeys[sc] = key;
                else if (m_heldKeys[sc] >= 0)
                {
                    key = m_heldKeys[sc];
                    m_heldKeys[sc] = -1;
                }
                else
                    return true;    // released a key that went down before this window had focus
            }
            UaeBridge::Instance().Key(key, e->key.down);
        }
        return true;

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        {
            auto& selected = WindowManager::Instance().GetWindowSelectionQuery();
            if (selected.m_highlight == WindowHighlightType::EmuScreenIcon && selected.m_window == this)
            {
                switch (selected.m_emuScreen.m_icon)
                {
                    case Icons::Run:
                        UaeBridge::Instance().Continue();
                        break;

                    case Icons::Pause:
                        UaeBridge::Instance().Pause();
                        break;

                    case Icons::SingleStep:
                        if (m_shift)
                            UaeBridge::Instance().MultiStep();
                        else
                            UaeBridge::Instance().SingleStep();
                        break;

                    case Icons::Zoom:
                        m_zoom = (m_zoom + 1) % 4;
                        break;
                }
            }
            else if (e->button.button == SDL_BUTTON_LEFT && m_clientArea.Contains((int)e->button.x, (int)e->button.y + 0) &&
                (int)e->button.y >= m_clientArea.y + LINE_HEIGHT)
            {
                // clicking the screen hands the mouse to the Amiga until released
                UaeBridge::Instance().CaptureMouse(SDL_GetWindowFromID(e->button.windowID));
                return true;
            }
        }
    }
    return false;
}

void EmuScreenWindow::SaveTokens(std::vector<std::string>& layoutTokens)
{
    layoutTokens.push_back("EMUSCREEN");
}

void EmuScreenWindow::UpdateTexture(SDL_Renderer* renderer, struct UaeFrame& frame)
{
    if (renderer != m_renderer || !m_texture || m_textureWidth != frame.m_width || m_textureHeight != frame.m_height)
    {
        if (m_texture)
            SDL_DestroyTexture(m_texture);

        m_renderer = renderer;
        m_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, frame.m_width, frame.m_height);
        m_textureWidth = frame.m_width;
        m_textureHeight = frame.m_height;

        SDL_SetTextureScaleMode(m_texture, SDL_SCALEMODE_NEAREST);
        // the core leaves the alpha byte at 0: draw the frame opaque
        SDL_SetTextureBlendMode(m_texture, SDL_BLENDMODE_NONE);
    }

    if (!SDL_UpdateTexture(m_texture, nullptr, frame.m_pixels, frame.m_width * 4))
    {
        Log(LogGroup::System, "Frame upload: {}\n", SDL_GetError());
    }
}

bool EmuScreenWindow::CreateFromLayoutTokens(WindowLayout* layout, const std::vector<std::string>& layoutTokens, size_t& idx)
{
    if (layoutTokens[idx] != "EMUSCREEN")
        return false;

    idx++;
    auto win = new EmuScreenWindow();
    layout->m_tabs.push_back(win);
    return true;
}


