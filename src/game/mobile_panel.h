#ifndef FALLOUT_MOBILE_PANEL_H
#define FALLOUT_MOBILE_PANEL_H
#include "audio_engine.h"
#include "game/gsound.h"
#include "game/item.h"
#include "game/mobile_canvas.h"
#include "game/mobile_world.h"
#include "game/object.h"
#include "game/scripts.h"
#include "int/sound.h"
#include <cmath>
#include <functional>
#include <map>
#include <set>
namespace fallout {
namespace {
    using namespace mobile;
    struct NativePanel {
        Canvas ui;
        std::map<std::pair<int, int>, SDL_Texture*> artTextures;
        std::function<void(const SDL_Event&)> raw;
        ~NativePanel()
        {
            for (auto& entry : artTextures)
                SDL_DestroyTexture(entry.second);
            // In-game panels return to the current palette; menu transitions alone fade to black.
            ui.ownsSurface = false;
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            SDL_RenderSetLogicalSize(gSdlRenderer, ui.oldW, ui.oldH);
            if (ui.clipped) SDL_RenderSetClipRect(gSdlRenderer, &ui.oldClip);
            touch_cancel_gestures();
            kb_clear();
            SDL_FlushEvents(SDL_FINGERDOWN, SDL_FINGERMOTION);
        }
        std::set<TouchIdentity> fingers;
        TouchIdentity owner {};
        bool active = false, moved = false, focused = true, done = false;
        float x = 0, y = 0, sx = 0, sy = 0;
        Uint32 downAt = 0;
        unsigned generation = touch_platform_cancel_generation();
        void cancel()
        {
            active = false;
            moved = false;
        }
        template <class F>
        void poll(F event)
        {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                touch_process_platform_event(&e);
                if (raw) raw(e);
                if (generation != touch_platform_cancel_generation()) {
                    generation = touch_platform_cancel_generation();
                    cancel();
                    fingers.clear();
                    event(3);
                }
                if (e.type == SDL_QUIT) {
                    done = true;
                    continue;
                }
                if (e.type == SDL_APP_WILLENTERBACKGROUND) {
                    focused = false;
                    cancel();
                    fingers.clear();
                    event(3);
                    audioEnginePause();
                }
                if (e.type == SDL_APP_DIDENTERFOREGROUND) {
                    focused = true;
                    audioEngineResume();
                }
                if (e.type == SDL_WINDOWEVENT) {
                    if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                        focused = false;
                        cancel();
                        event(3);
                        audioEnginePause();
                    }
                    if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                        focused = true;
                        audioEngineResume();
                    }
                    if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                        cancel();
                        event(3);
                        SDL_RenderSetLogicalSize(gSdlRenderer, int(W), int(H));
                    }
                }
                if (e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_ESCAPE || e.key.keysym.sym == SDLK_AC_BACK)) {
                    cancel();
                    event(4);
                    continue;
                }
                if (!focused) continue;
                bool down = e.type == SDL_FINGERDOWN, up = e.type == SDL_FINGERUP, move = e.type == SDL_FINGERMOTION;
                if (!down && !up && !move) continue;
                if (e.tfinger.touchId == SDL_MOUSE_TOUCHID) continue;
                auto id = touch_identity(e.tfinger);
                x = e.tfinger.x * W;
                y = e.tfinger.y * H;
                if (down) {
                    fingers.insert(id);
                    if (fingers.size() != 1) {
                        cancel();
                        event(3);
                        continue;
                    }
                    if (x <= 0 || y <= 0 || x >= W || y >= H) continue;
                    owner = id;
                    active = true;
                    moved = false;
                    sx = x;
                    sy = y;
                    downAt = e.tfinger.timestamp;
                    event(0);
                } else if (id == owner && active) {
                    if (std::hypot(x - sx, y - sy) > touch_slop(W, H)) moved = true;
                    event(up ? 2 : 1);
                    if (up) cancel();
                }
                if (up) fingers.erase(id);
            }
        }
        void clock(SDL_FRect r)
        {
            int day, month, year;
            game_time_date(&month, &day, &year);
            int time = game_time_hour();
            const char* months[] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
            float u = r.w / 18;
            fill(r, { 14, 18, 12, 255 });
            outline(r, muted, 3);
            float x = r.x + u * .4f;
            auto digits = [&](std::string value) {for(char c:value){ui.draw(std::string("next/clock-digit-")+c,{x,r.y+6,u,r.h-12});x+=u;} };
            digits(two(day));
            ui.fit(".", { x, r.y, u * .5f, r.h }, r.h * .6f, muted);
            x += u * .6f;
            ui.number({ x, r.y + 6, u * 3.4f, r.h - 12 }, months[std::clamp(month, 1, 12) - 1]);
            x += u * 3.5f;
            ui.fit(".", { x, r.y, u * .5f, r.h }, r.h * .6f, muted);
            x += u * .6f;
            digits(std::to_string(year));
            x += u * .8f;
            digits(two(time / 100) + two(time % 100));
        }
        void dialogueTop()
        {
            ui.draw("next/dialogue-wings", { 0, 0, W, 615 });
            int left = (screenGetWidth() - 640) / 2, top = (screenGetHeight() - 480) / 2;
            indexed(static_cast<unsigned char*>(gSdlSurface->pixels) + top * gSdlSurface->pitch + left, 640, 225, gSdlSurface->pitch, { 638, 0, 1280, 450 });
            ui.draw("next/speech", { 90, 450, 2375, 165 });
        }
        void panel(const char* title, SDL_FRect area)
        {
            ui.tile("metal-tile", area, 246, 180);
            ui.frame("plate-off", area, 6, 14);
            ui.heading(title, { area.x + 36, area.y + 18, area.w - 72, 70 }, 53, gold, false);
            fill({ area.x + 36, area.y + 93, area.w - 72, 3 }, { 129, 120, 77, 255 });
        }
        void background(const char* title, SDL_FRect area = { 42, 30, 2472, 1119 })
        {
            SDL_SetRenderDrawColor(gSdlRenderer, 0, 0, 0, 255);
            SDL_RenderClear(gSdlRenderer);
            renderWorldBackground({ 0, 0, W, H });
            panel(title, area);
        }
        void screen(SDL_FRect r)
        {
            auto* t = ui.tex("m04/monitor");
            if (!t) return;
            int w, h;
            SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
            int xs[] = { 0, 24, w - 24, w }, ys[] = { 0, 24, h - 24, h };
            float dx[] = { r.x, r.x + 24, r.x + r.w - 24, r.x + r.w }, dy[] = { r.y, r.y + 24, r.y + r.h - 24, r.y + r.h };
            for (int y = 0; y < 3; ++y)
                for (int x = 0; x < 3; ++x) {
                    SDL_Rect src { xs[x], ys[y], xs[x + 1] - xs[x], ys[y + 1] - ys[y] };
                    SDL_FRect dst { dx[x], dy[y], dx[x + 1] - dx[x], dy[y + 1] - dy[y] };
                    SDL_RenderCopyF(gSdlRenderer, t, &src, &dst);
                }
        }
        SDL_Texture* indexedTexture(const unsigned char* bytes, int w, int h, int pitch, bool greenOnly = false)
        {
            auto* surface = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
            if (!surface) return nullptr;
            for (int yy = 0; yy < h; ++yy)
                for (int xx = 0; xx < w; ++xx) {
                    int c = bytes[yy * pitch + xx];
                    bool visible = c && (!greenOnly || c == colorTable[992]);
                    reinterpret_cast<Uint32*>(static_cast<unsigned char*>(surface->pixels) + yy * surface->pitch)[xx] = visible ? SDL_MapRGBA(surface->format, cmap[c * 3] * 4, cmap[c * 3 + 1] * 4, cmap[c * 3 + 2] * 4, 255) : 0;
                }
            auto* texture = SDL_CreateTextureFromSurface(gSdlRenderer, surface);
            SDL_FreeSurface(surface);
            if (texture) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
            return texture;
        }
        void indexed(const unsigned char* bytes, int w, int h, int pitch, SDL_FRect r, bool greenOnly = false)
        {
            if (auto* texture = indexedTexture(bytes, w, h, pitch, greenOnly)) {
                SDL_RenderCopyF(gSdlRenderer, texture, nullptr, &r);
                SDL_DestroyTexture(texture);
            }
        }
        void art(int fid, SDL_FRect r, int rotation = 0)
        {
            auto key = std::make_pair(fid, rotation);
            auto found = artTextures.find(key);
            SDL_Texture* texture = nullptr;
            if (found != artTextures.end())
                texture = found->second;
            else {
                CacheEntry* handle = nullptr;
                Art* a = art_ptr_lock(fid, &handle);
                if (!a) return;
                int w = art_frame_width(a, 0, rotation), h = art_frame_length(a, 0, rotation);
                if (w > 0 && h > 0) texture = indexedTexture(art_frame_data(a, 0, rotation), w, h, w);
                art_ptr_unlock(handle);
                if (!texture) return;
                // Avoid rebuilding each item texture on every drag frame; release with its panel.
                if (artTextures.size() >= 256) {
                    for (auto& entry : artTextures)
                        SDL_DestroyTexture(entry.second);
                    artTextures.clear();
                }
                artTextures[key] = texture;
            }
            int w, h;
            SDL_QueryTexture(texture, nullptr, nullptr, &w, &h);
            float k = std::min(r.w / w, r.h / h);
            SDL_FRect dest { r.x + (r.w - w * k) / 2, r.y + (r.h - h * k) / 2, w * k, h * k };
            SDL_RenderCopyF(gSdlRenderer, texture, nullptr, &dest);
        }
        void item(Object* o, SDL_FRect r)
        {
            if (o) art(item_inv_fid(o), r);
        }
        template <class F>
        void engine(F action)
        {
            cancel();
            fingers.clear();
            touch_cancel_gestures();
            SDL_RenderSetLogicalSize(gSdlRenderer, ui.oldW, ui.oldH);
            action();
            SDL_RenderSetLogicalSize(gSdlRenderer, int(W), int(H));
            SDL_FlushEvents(SDL_FINGERDOWN, SDL_FINGERMOTION);
        }
        void present()
        {
            SDL_RenderPresent(gSdlRenderer);
            soundUpdate();
            SDL_Delay(focused ? 16 : 40);
        }
    };
    static int nativeMessage(const std::string& title, const std::vector<std::string>& body, const char* yes = "DONE", const char* no = nullptr)
    {
        NativePanel p;
        SDL_FRect box { 380, 280, 1796, 560 }, ok { 1330, 920, 660, 130 }, cancel { 565, 920, 660, 130 };
        float scroll = 0, start = 0;
        int pressed = -1, result = 0;
        std::vector<std::string> lines = p.ui.wrap(title, 1660, 43);
        lines.push_back("");
        for (auto& t : body) {
            auto rows = p.ui.wrap(t, 1660, 36);
            lines.insert(lines.end(), rows.begin(), rows.end());
        }
        auto hit = [&](float x, float y) { return inside(ok, x, y) ? 1 : no && inside(cancel, x, y) ? 0
                                                                                                    : -1; };
        while (!p.done) {
            p.poll([&](int e) {if(e==0){pressed=hit(p.x,p.y);start=scroll;if(pressed>=0)gsound_red_butt_press(0,0);}if(e==1&&p.moved&&inside(box,p.sx,p.sy))scroll=std::clamp(start-(p.y-p.sy),0.f,std::max(0.f,lines.size()*58.f-box.h+60));if(e==2&&!p.moved&&pressed>=0&&hit(p.x,p.y)==pressed){result=pressed;p.done=true;gsound_red_butt_release(0,0);}if(e==4)p.done=true; });
            p.background(" ");
            p.screen(box);
            SDL_Rect clip { int(box.x + 25), int(box.y + 20), int(box.w - 50), int(box.h - 40) };
            SDL_RenderSetClipRect(gSdlRenderer, &clip);
            for (size_t i = 0; i < lines.size(); ++i)
                p.ui.text(lines[i], box.x + 50, box.y + 30 + i * 58 - scroll, 36, green);
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            p.ui.plate(ok, yes, p.active && pressed == 1);
            if (no) p.ui.plate(cancel, no, p.active && pressed == 0);
            p.present();
        }
        return result;
    }
    static bool nativeText(const char* title, std::string& value, size_t maximum)
    {
        NativePanel p;
        std::string draft = value;
        bool accepted = false, editing = false;
        SDL_FRect field { 400, 470, 1756, 145 }, ok { 1330, 820, 660, 130 }, cancel { 565, 820, 660, 130 };
        int pressed = -1;
        auto start = [&] {SDL_Rect r{400,470,1756,145};SDL_SetTextInputRect(&r);SDL_StartTextInput();editing=true; };
        p.raw = [&](const SDL_Event& e) {if(e.type==SDL_TEXTINPUT)for(const unsigned char* c=(const unsigned char*)e.text.text;*c;++c)if(*c>=32&&*c<127&&draft.size()<maximum)draft.push_back(*c);
        if(e.type==SDL_KEYDOWN){if(e.key.keysym.sym==SDLK_BACKSPACE&&!draft.empty())draft.pop_back();if(e.key.keysym.sym==SDLK_RETURN){SDL_StopTextInput();editing=false;}}
        if(e.type==SDL_APP_WILLENTERBACKGROUND){SDL_StopTextInput();editing=false;} };
        auto hit = [&](float x, float y) { return inside(field, x, y) ? 2 : inside(ok, x, y) ? 1
                                               : inside(cancel, x, y)                        ? 0
                                                                                             : -1; };
        while (!p.done) {
            p.poll([&](int e) {if(e==0){pressed=hit(p.x,p.y);if(pressed>=0)gsound_red_butt_press(0,0);}if(e==2&&!p.moved&&hit(p.x,p.y)==pressed){if(pressed>=0)gsound_red_butt_release(0,0);if(pressed==2)start();else if(pressed==1){accepted=true;p.done=true;}else if(pressed==0)p.done=true;}if(e==4){if(editing){SDL_StopTextInput();editing=false;}else p.done=true;} });
            p.background(title);
            p.screen(field);
            p.ui.fit(draft + (editing ? "_" : ""), { field.x + 40, field.y + 35, field.w - 80, 70 }, 43, green);
            p.ui.plate(ok, "DONE", p.active && pressed == 1);
            p.ui.plate(cancel, "CANCEL", p.active && pressed == 0);
            p.present();
        }
        SDL_StopTextInput();
        if (accepted) value = draft;
        return accepted;
    }

}
}
#endif
