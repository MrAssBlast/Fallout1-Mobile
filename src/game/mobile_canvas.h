#ifndef FALLOUT_GAME_MOBILE_CANVAS_H_
#define FALLOUT_GAME_MOBILE_CANVAS_H_
#include "game/mobile_ui.h"
namespace fallout {
namespace mobile {
    constexpr SDL_Color green { 57, 255, 0, 255 }, muted { 165, 193, 130, 255 }, ink { 30, 26, 12, 255 }, gold { 249, 205, 68, 255 };
    inline bool inside(SDL_FRect r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
    inline std::string two(int n) { return (n < 10 && n >= 0 ? "0" : "") + std::to_string(n); }
    inline void fill(SDL_FRect r, SDL_Color c)
    {
        SDL_SetRenderDrawColor(gSdlRenderer, c.r, c.g, c.b, c.a);
        SDL_RenderFillRectF(gSdlRenderer, &r);
    }
    inline void outline(SDL_FRect r, SDL_Color c, int n = 2)
    {
        SDL_SetRenderDrawColor(gSdlRenderer, c.r, c.g, c.b, c.a);
        for (int i = 0; i < n; ++i) {
            SDL_RenderDrawRectF(gSdlRenderer, &r);
            r.x++;
            r.y++;
            r.w -= 2;
            r.h -= 2;
        }
    }
    struct Canvas : mobile::Presentation {
        float headingWidths[95] {};
        Canvas(bool modal = true) : Presentation(modal)
        {
            std::istringstream in(mobile::assetText("m02/heading-widths.txt"));
            for (float& v : headingWidths)
                in >> v;
        }
        void heading(const std::string& str, SDL_FRect r, float size = 48, SDL_Color color = gold, bool center = true)
        {
            float width = 0;
            for (unsigned char c : str)
                width += headingWidths[c >= 32 && c < 127 ? c - 32 : '?' - 32];
            size = std::min(size, r.w * 32 / std::max(1.0f, width));
            auto* texture = tex("m02/heading");
            if (!texture) return;
            SDL_SetTextureColorMod(texture, color.r, color.g, color.b);
            float x = r.x + (center ? (r.w - width * size / 32) / 2 : 0), y = r.y + (r.h - size) / 2 - 2 * size / 32;
            for (unsigned char c : str) {
                int i = (c >= 32 && c < 127 ? c : '?') - 32;
                SDL_Rect src { (i % 16) * 64, (i / 16) * 64, 64, 64 };
                SDL_FRect dst { x - 2 * size / 32, y, 64 * size / 32, 64 * size / 32 };
                SDL_RenderCopyF(gSdlRenderer, texture, &src, &dst);
                x += headingWidths[i] * size / 32;
            }
        }
        void fit(const std::string& str, SDL_FRect r, float size = 28, SDL_Color color = green, bool center = false)
        {
            size = std::min(size, size * r.w / std::max(1.0f, width(str, size)));
            text(str, r.x + (center ? (r.w - width(str, size)) / 2 : 0), r.y + (r.h - size) / 2 - 2, size, color);
        }
        void tile(const std::string& name, SDL_FRect r, float tw, float th)
        {
            auto* t = tex("m02/" + name);
            if (!t) return;
            int w, h;
            SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
            for (float y = r.y; y < r.y + r.h; y += th)
                for (float x = r.x; x < r.x + r.w; x += tw) {
                    SDL_FRect dst { x, y, std::min(tw, r.x + r.w - x), std::min(th, r.y + r.h - y) };
                    SDL_Rect src { 0, 0, int(dst.w / tw * w), int(dst.h / th * h) };
                    SDL_RenderCopyF(gSdlRenderer, t, &src, &dst);
                }
        }
        void frame(const std::string& name, SDL_FRect r, int slice, float edge)
        {
            auto* t = tex("m02/" + name);
            if (!t) return;
            int w, h;
            SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
            int sx[] = { 0, slice, w - slice, w }, sy[] = { 0, slice, h - slice, h };
            float dx[] = { r.x, r.x + edge, r.x + r.w - edge, r.x + r.w }, dy[] = { r.y, r.y + edge, r.y + r.h - edge, r.y + r.h };
            for (int y = 0; y < 3; ++y)
                for (int x = 0; x < 3; ++x) {
                    if (x == 1 && y == 1) continue;
                    SDL_Rect src { sx[x], sy[y], sx[x + 1] - sx[x], sy[y + 1] - sy[y] };
                    SDL_FRect dst { dx[x], dy[y], dx[x + 1] - dx[x], dy[y + 1] - dy[y] };
                    SDL_RenderCopyF(gSdlRenderer, t, &src, &dst);
                }
        }
        void plate(SDL_FRect r, const std::string& label, bool down = false, bool disabled = false, float size = 48)
        {
            tile(down ? "plate-on-tile" : "plate-off-tile", r, 246, 40);
            frame(down ? "plate-on" : "plate-off", r, 6, 12);
            heading(label, { r.x + 14, r.y + 4, r.w - 28, r.h - 8 }, size);
            if (disabled) {
                SDL_SetRenderDrawBlendMode(gSdlRenderer, SDL_BLENDMODE_BLEND);
                fill(r, { 0, 0, 0, 140 });
                SDL_SetRenderDrawBlendMode(gSdlRenderer, SDL_BLENDMODE_NONE);
            }
        }
        void number(SDL_FRect r, const std::string& v)
        {
            for (int y = 0; y < int(r.h); ++y) {
                float f = float(y) / r.h;
                int c = f < .46f ? int(19 + 45 * f) : int(17 + 26 * (f - .46f));
                fill({ r.x, r.y + y, r.w, 1 }, { Uint8(c), Uint8(c + 3), Uint8(c - 3), 255 });
            }
            outline(r, { 111, 117, 96, 255 }, 3);
            heading(v, r, r.h * .8f, { 230, 233, 219, 255 });
        }
        void imageFit(const std::string& name, SDL_FRect r)
        {
            auto* t = tex("m02/" + name);
            if (!t) return;
            int w, h;
            SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
            float scale = std::min(r.w / w, r.h / h);
            SDL_FRect dst { r.x + (r.w - w * scale) / 2, r.y + (r.h - h * scale) / 2, w * scale, h * scale };
            SDL_RenderCopyF(gSdlRenderer, t, nullptr, &dst);
        }
    };
}
}
#endif
