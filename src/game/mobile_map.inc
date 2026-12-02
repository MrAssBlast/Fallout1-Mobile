namespace {
struct NativeMapPanel;
NativeMapPanel* activeNativeMap = nullptr;
struct NativeMapPanel : NativePanel {
    NativeMapPanel* previous = nullptr;
    unsigned char** picture = nullptr;
    short* city = nullptr;
    int* count = nullptr;
    SDL_FRect map { 560, 165, 890, 873 }, toggle { 1510, 1020, 360, 95 }, close { 1900, 1020, 360, 95 }, side { 1510, 310, 750, 665 };
    float listScroll = 0, startScroll = 0;
    int pressed = -1, mapX = 250, mapY = 240, vx = 0, vy = 0, viewX = 0, viewY = 0;
    std::vector<int> towns;
    NativeMapPanel(unsigned char** pixels = nullptr, short* town = nullptr, int* n = nullptr)
        : picture(pixels)
        , city(town)
        , count(n)
    {
        previous = activeNativeMap;
        activeNativeMap = this;
        for (int i = 0; i < TOWN_COUNT && i < 12; ++i)
            if (first_visit_flag & (1 << i)) towns.push_back(i);
    }
    ~NativeMapPanel() { activeNativeMap = previous; }
    SDL_FRect townRect(int i) { return { side.x, side.y + i * 100 - listScroll, side.w, 85 }; }
    int hit(float x, float y)
    {
        if (inside(toggle, x, y)) return 512;
        if (inside(close, x, y)) return KEY_ESCAPE;
        if (inside(side, x, y))
            for (size_t i = 0; i < towns.size(); ++i)
                if (inside(townRect(i), x, y)) return 500 + towns[i];
        if (inside(map, x, y)) {
            if (picture) {
                int nearest = -1;
                float distance = 55;
                for (int i = 0; i < *count; ++i) {
                    auto& entry = TownHotSpots[*city][tcode_xref[i]];
                    float cx = map.x + (entry.x - 20.f) * map.w / 453, cy = map.y + (entry.y - 20.f) * map.h / 444;
                    float d = std::hypot(x - cx, y - cy);
                    if (d < distance) { distance = d; nearest = i; }
                }
                if (nearest >= 0) return 514 + nearest;
            } else if (dropbtn) {
                float cx = map.x + (world_xpos - viewX) * map.w / 450;
                float cy = map.y + (world_ypos - viewY) * map.h / 442;
                if (std::hypot(x - cx, y - cy) < 55) return 73002;
                return 73001;
            } else
                return 73001;
        }
        return -1;
    }
    int input(int* px = nullptr, int* py = nullptr, int* follow = nullptr, int* redraw = nullptr)
    {
        int result = -1;
        if (px && py) { viewX = *px; viewY = *py; }
        poll([&](int e) {if(e==0){pressed=hit(x,y);startScroll=listScroll;if(px){vx=*px;vy=*py;}}
            if(e==1&&moved){if(inside(side,sx,sy))listScroll=std::clamp(startScroll-(y-sy),0.f,std::max(0.f,towns.size()*100.f-side.h));
                else if(px&&inside(map,sx,sy)){*px=std::clamp(vx-int((x-sx)*450/map.w),0,VIEWPORT_MAX_X);*py=std::clamp(vy-int((y-sy)*442/map.h),0,VIEWPORT_MAX_Y);*follow=0;*redraw=1;}}
            if(e==2&&!moved&&hit(x,y)==pressed){result=pressed;if(result==73002){result=73001;mapX=world_xpos-viewX+22;mapY=world_ypos-viewY+21;}else if(result==73001){mapX=22+int((x-map.x)*450/map.w);mapY=21+int((y-map.y)*442/map.h);}if(result!=-1)gsound_med_butt_press(0,0);}
            if(e==4)result=KEY_ESCAPE;if(e>=2)pressed=-1; });
        // The touch result must reach town_map before another background-script
        // tick. Running get_input here after selecting an entrance can resume a
        // script while the previous map is being torn down.
        return result != -1 ? result : get_input();
    }
    void draw()
    {
        SDL_SetRenderDrawColor(gSdlRenderer, 0, 0, 0, 255);
        SDL_RenderClear(gSdlRenderer);
        ui.tile("metal-tile", { 500, 30, 1820, 1119 }, 246, 180);
        ui.frame("plate-off", { 500, 30, 1820, 1119 }, 6, 14);
        ui.heading("MAP", { 550, 55, 800, 70 }, 53, gold, false);
        outline(map, muted, 6);
        if (picture)
            indexed(*picture, 453, 444, 453, map);
        else if (world_buf)
            indexed(world_buf + 21 * 640 + 22, 450, 442, 640, map);
        clock({ 1510, 170, 750, 85 });
        ui.heading("LOCATIONS", { 1510, 260, 750, 48 }, 40, gold, false);
        SDL_Rect clip { int(side.x), int(side.y), int(side.w), int(side.h) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        for (size_t i = 0; i < towns.size(); ++i) {
            auto r = townRect(i);
            fill(r, pressed == 500 + towns[i] ? SDL_Color { 62, 97, 113, 255 } : SDL_Color { 26, 54, 75, 255 });
            outline(r, { 151, 187, 202, 255 }, 3);
            MessageListItem m;
            auto* text = getmsg(&map_msg_file, &m, 500 + towns[i]);
            ui.fit(text ? text : "", { r.x + 20, r.y + 15, r.w - 40, r.h - 30 }, 34, { 164, 208, 232, 255 }, true);
        }
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        if (picture) {
            for (int i = 0; i < *count; ++i) {
                auto& entry = TownHotSpots[*city][tcode_xref[i]];
                float cx = map.x + (entry.x - 20.f) * map.w / 453, cy = map.y + (entry.y - 20.f) * map.h / 444;
                for (int radius = 30; radius <= 36; ++radius) {
                    SDL_SetRenderDrawColor(gSdlRenderer, 70, 255, 0, 255);
                    for (int n = 0; n < 90; ++n) {
                        float a = n * 6.283185f / 90, b = (n + 1) * 6.283185f / 90;
                        SDL_RenderDrawLineF(gSdlRenderer, cx + std::cos(a) * radius, cy + std::sin(a) * radius, cx + std::cos(b) * radius, cy + std::sin(b) * radius);
                    }
                }
                fill({ cx - 6, cy - 6, 12, 12 }, green);
            }
        } else if (dropbtn) {
            float cx = map.x + (world_xpos - viewX) * map.w / 450;
            float cy = map.y + (world_ypos - viewY) * map.h / 442;
            for (int radius = 30; radius <= 36; ++radius) {
                SDL_SetRenderDrawColor(gSdlRenderer, 70, 255, 0, 255);
                for (int n = 0; n < 90; ++n) {
                    float a = n * 6.283185f / 90, b = (n + 1) * 6.283185f / 90;
                    SDL_RenderDrawLineF(gSdlRenderer, cx + std::cos(a) * radius, cy + std::sin(a) * radius, cx + std::cos(b) * radius, cy + std::sin(b) * radius);
                }
            }
            fill({ cx - 6, cy - 6, 12, 12 }, green);
        }
        ui.plate(toggle, picture ? "WORLD" : "TOWN", pressed == 512, false, 47);
        ui.plate(close, "CLOSE", pressed == KEY_ESCAPE, false, 47);
    }
};
}
void mobileMapRender()
{
    if (activeNativeMap) activeNativeMap->draw();
}
bool mobileMapConsumesInput() { return activeNativeMap != nullptr; }
