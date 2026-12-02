// Small shared SDL presentation surface for the accepted native UI screens.
#ifndef FALLOUT_GAME_MOBILE_UI_H_
#define FALLOUT_GAME_MOBILE_UI_H_
#include "game/art.h"
#include "game/palette.h"
#include "plib/color/color.h"
#include "plib/gnw/input.h"
#include "plib/gnw/svga.h"
#include "plib/gnw/touch.h"
#include <SDL.h>
#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <vector>
namespace fallout {
namespace mobile {
    constexpr float W = 2556, H = 1179;
    inline std::string assetText(const char* name)
    {
        std::string path = "mobile-ui/";
        path += name;
        SDL_RWops* f = SDL_RWFromFile(path.c_str(), "rb");
        if (!f) return {};
        Sint64 n = SDL_RWsize(f);
        std::string s;
        if (n > 0 && n < 100000) {
            s.resize(static_cast<size_t>(n));
            if (SDL_RWread(f, &s[0], 1, s.size()) != s.size()) s.clear();
        }
        SDL_RWclose(f);
        return s;
    }
    struct Presentation {
        int oldW = 0, oldH = 0;
        SDL_Rect oldClip {};
        SDL_bool clipped;
        std::map<std::string, SDL_Texture*> textures;
        float advances[95] {};
        bool ownsSurface;
        Presentation(bool modal = true) : ownsSurface(modal)
        {
            if (modal) {
            touch_cancel_gestures();
            kb_clear();
            SDL_RenderGetLogicalSize(gSdlRenderer, &oldW, &oldH);
            clipped = SDL_RenderIsClipEnabled(gSdlRenderer);
            SDL_RenderGetClipRect(gSdlRenderer, &oldClip);
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            SDL_RenderSetLogicalSize(gSdlRenderer, int(W), int(H));
            // Events queued during a Classic transition have the old coordinate transform.
            SDL_PumpEvents();
            SDL_FlushEvents(SDL_FINGERDOWN, SDL_FINGERMOTION);
            }
            std::istringstream in(assetText("font-widths.txt"));
            for (float& a : advances)
                in >> a;
        }
        ~Presentation()
        {
            for (auto& pair : textures)
                SDL_DestroyTexture(pair.second);
            if (!ownsSurface) return;
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            SDL_RenderSetLogicalSize(gSdlRenderer, oldW, oldH);
            if (clipped) SDL_RenderSetClipRect(gSdlRenderer, &oldClip);
            touch_cancel_gestures();
            kb_clear();
            SDL_FlushEvents(SDL_FINGERDOWN, SDL_FINGERMOTION);
            // Palette state and the indexed renderer must also leave a black
            // frame for legacy dialogs/movies; restoring SDL state alone exposes
            // the last Classic framebuffer on its next palette update.
            palette_set_to(black_palette);
            SDL_SetRenderDrawColor(gSdlRenderer, 0, 0, 0, 255);
            SDL_RenderClear(gSdlRenderer);
            SDL_RenderPresent(gSdlRenderer);
        }
        SDL_Texture* tex(const std::string& name)
        {
            auto it = textures.find(name);
            if (it != textures.end()) return it->second;
            std::string path = "mobile-ui/" + name + ".bmp";
            SDL_Surface* s = SDL_LoadBMP(path.c_str());
            if (!s) {
                SDL_Log("M01 missing asset %s: %s", path.c_str(), SDL_GetError());
                return nullptr;
            }
            if (name == "font" || name == "m02/heading")
                SDL_SetColorKey(s, SDL_TRUE, SDL_MapRGB(s->format, 0, 0, 0));
            SDL_Texture* t = SDL_CreateTextureFromSurface(gSdlRenderer, s);
            SDL_FreeSurface(s);
            if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
            textures[name] = t;
            return t;
        }
        void draw(const std::string& name, SDL_FRect r)
        {
            auto t = tex(name);
            if (t) SDL_RenderCopyF(gSdlRenderer, t, nullptr, &r);
        }
        float width(const std::string& s, float size)
        {
            float w = 0;
            for (unsigned char c : s)
                w += advances[c >= 32 && c < 127 ? c - 32 : '?' - 32] * size / 32;
            return w;
        }
        void text(const std::string& s, float x, float y, float size = 28, SDL_Color color = { 57, 255, 0, 255 })
        {
            SDL_Texture* t = tex("font");
            if (!t) return;
            SDL_SetTextureColorMod(t, color.r, color.g, color.b);
            for (unsigned char c : s) {
                if (c < 32 || c >= 127) c = '?';
                int i = c - 32;
                SDL_Rect src = { (i % 16) * 64, (i / 16) * 64, 64, 64 };
                SDL_FRect dst = { x - 2 * size / 32, y - 2 * size / 32, 64 * size / 32, 64 * size / 32 };
                SDL_RenderCopyF(gSdlRenderer, t, &src, &dst);
                x += advances[i] * size / 32;
            }
        }
        std::vector<std::string> wrap(const std::string& s, float available, float size)
        {
            std::istringstream input(s);
            std::string word, line;
            std::vector<std::string> lines;
            while (input >> word) {
                std::string next = line.empty() ? word : line + " " + word;
                if (!line.empty() && width(next, size) > available) {
                    lines.push_back(line);
                    line = word;
                } else
                    line = next;
            }
            if (!line.empty()) lines.push_back(line);
            return lines;
        }
        void portrait(int index, SDL_FRect area)
        {
            std::string key = "portrait" + std::to_string(index);
            auto it = textures.find(key);
            SDL_Texture* t = nullptr;
            int w = 0, h = 0;
            if (it == textures.end()) {
                CacheEntry* handle = nullptr;
                Art* art = art_ptr_lock(art_id(OBJ_TYPE_INTERFACE, 201 + index, 0, 0, 0), &handle);
                if (!art) return;
                w = art_frame_width(art, 0, 0);
                h = art_frame_length(art, 0, 0);
                auto pixels = art_frame_data(art, 0, 0);
                SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
                for (int y = 0; y < h; ++y)
                    for (int x = 0; x < w; ++x) {
                        int c = pixels[y * w + x];
                        auto* dst = static_cast<Uint32*>(s->pixels) + y * w + x;
                        *dst = (c == 0 || y % 2) ? 0 : SDL_MapRGBA(s->format, cmap[c * 3] * 4, cmap[c * 3 + 1] * 4, cmap[c * 3 + 2] * 4, 255);
                    }
                t = SDL_CreateTextureFromSurface(gSdlRenderer, s);
                SDL_FreeSurface(s);
                art_ptr_unlock(handle);
                SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
                textures[key] = t;
            } else
                t = it->second;
            SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
            float scale = std::min(area.w / w, area.h / h);
            SDL_FRect dst = { area.x + (area.w - w * scale) / 2, area.y + (area.h - h * scale) / 2, w * scale, h * scale };
            SDL_RenderCopyF(gSdlRenderer, t, nullptr, &dst);
        }
    };
} // namespace mobile
} // namespace fallout
#endif
