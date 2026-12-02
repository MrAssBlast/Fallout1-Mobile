static int nativeSlotSelect(bool saving)
{
    NativePanel p;
    SDL_FRect list { 85, 175, 1240, 850 }, preview { 1400, 185, 995, 590 }, ok { 1985, 1050, 490, 85 }, cancel { 1440, 1050, 490, 85 };
    float scroll = std::max(0.f, slot_cursor * 150.f - 650), start = 0;
    int pressed = -1, result = 501;
    auto row = [&](int i) { return SDL_FRect { list.x + 15, list.y + 15 + i * 150 - scroll, list.w - 30, 138 }; };
    auto select = [&](int i) {slot_cursor=i;if(LSstatus[i]==SLOT_STATE_OCCUPIED)LoadTumbSlot(i); };
    select(slot_cursor);
    auto hit = [&](float x, float y) {if(inside(ok,x,y))return 500;if(inside(cancel,x,y))return 501;if(inside(list,x,y))for(int i=0;i<10;++i)if(inside(row(i),x,y))return i;return -1; };
    while (!p.done && !game_user_wants_to_quit) {
        p.poll([&](int e) {if(e==0){pressed=hit(p.x,p.y);start=scroll;if(pressed>=0)gsound_red_butt_press(0,0);}
        if(e==1&&p.moved&&inside(list,p.sx,p.sy))scroll=std::clamp(start-(p.y-p.sy),0.f,680.f);
        if(e==2&&!p.moved&&hit(p.x,p.y)==pressed){if(pressed>=0&&pressed<10){select(pressed);gsound_red_butt_release(0,0);}else if(pressed==501){p.done=true;gsound_red_butt_release(0,0);}else if(pressed==500&&(saving||LSstatus[slot_cursor]==SLOT_STATE_OCCUPIED)){result=500;p.done=true;gsound_red_butt_release(0,0);}}
        if(e==4)p.done=true; });
        p.background(saving ? "SAVE GAME" : "LOAD GAME");
        p.screen(list);
        SDL_Rect clip { int(list.x + 12), int(list.y + 12), int(list.w - 24), int(list.h - 24) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        for (int i = 0; i < 10; ++i) {
            auto r = row(i);
            if (r.y + r.h < list.y || r.y > list.y + list.h) continue;
            bool selected = slot_cursor == i;
            fill(r, selected ? SDL_Color { 43, 58, 30, 255 } : SDL_Color { 14, 25, 10, 255 });
            outline(r, selected ? gold : muted, 3);
            p.ui.heading(two(i + 1), { r.x + 12, r.y + 25, 95, 60 }, 47);
            std::string text = LSstatus[i] == SLOT_STATE_OCCUPIED ? LSData[i].description : LSstatus[i] == SLOT_STATE_EMPTY ? "EMPTY"
                : LSstatus[i] == SLOT_STATE_ERROR                                                                           ? "CORRUPTED"
                                                                                                                            : "UNSUPPORTED VERSION";
            p.ui.fit(text, { r.x + 125, r.y + 12, r.w - 145, 70 }, 32, green);
            if (LSstatus[i] == SLOT_STATE_OCCUPIED) p.ui.fit(LSData[i].characterName, { r.x + 125, r.y + 80, r.w - 145, 35 }, 26, muted);
        }
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        p.screen({ 1370, 165, 1050, 850 });
        if (LSstatus[slot_cursor] == SLOT_STATE_OCCUPIED) {
            p.indexed(thumbnail_image[0], 224, 133, 224, preview);
            auto& d = LSData[slot_cursor];
            p.ui.fit(d.characterName, { 1410, 805, 960, 60 }, 38, green, true);
            p.ui.fit(two(d.gameDay) + "." + two(d.gameMonth) + "." + std::to_string(d.gameYear), { 1410, 880, 960, 50 }, 32, muted, true);
            const char* mapDescription = map_get_description_idx(d.map);
            std::string mapLabel;
            if (mapDescription != nullptr && mapDescription[0] != '\0') {
                mapLabel = mapDescription;
            } else {
                mapLabel.assign(d.fileName, std::find(d.fileName, d.fileName + sizeof(d.fileName), '\0'));
                if (mapLabel.empty()) mapLabel = std::to_string(d.map);
            }
            p.ui.fit(mapLabel, { 1410, 944, 960, 45 }, 28, muted, true);
        } else
            p.ui.fit("NO PREVIEW", preview, 50, muted, true);
        p.ui.plate(ok, saving ? "SAVE" : "LOAD", p.active && pressed == 500, !saving && LSstatus[slot_cursor] != SLOT_STATE_OCCUPIED, 47);
        p.ui.plate(cancel, "CANCEL", p.active && pressed == 501, false, 47);
        p.present();
    }
    return result;
}
