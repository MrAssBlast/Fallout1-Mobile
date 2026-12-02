static void nativePipLoop(int intent)
{
    NativePanel p;
    SDL_FRect body { 450, 160, 2030, 860 }, tabs[4];
    for (int i = 0; i < 4; ++i)
        tabs[i] = { 80.f + i * 605, 1050, 585, 80 };
    SDL_FRect rest { 90, 930, 320, 90 }, back { 460, 935, 360, 70 }, prev { 900, 935, 360, 70 }, next { 1900, 935, 500, 70 };
    float scroll = 0, start = 0, maxScroll = 0;
    int pressed = -1;
    std::vector<std::pair<SDL_FRect, int>> actions;
    auto call = [&](int page, int arg) {crnt_func=page;nativePipText.clear();nativePipCapture=true;renderBlockLegacy(true);p.engine([&]{PipFnctn[page](arg);});renderBlockLegacy(false);nativePipCapture=false;scroll=0; };
    call(intent == PIPBOY_OPEN_INTENT_REST ? 4 : 0, 1024);
    auto hit = [&](float x, float y) {for(int i=0;i<4;++i)if(inside(tabs[i],x,y))return 100+i;if(inside(rest,x,y))return 104;
        if(inside(back,x,y))return 105;if(holo_flag&&inside(prev,x,y))return 106;if(holo_flag&&inside(next,x,y))return 107;
        if(inside(body,x,y))for(size_t i=0;i<actions.size();++i)if(inside(actions[i].first,x,y))return int(i);return -1; };
    while (!p.done && !proc_bail_flag && !game_user_wants_to_quit) {
        p.poll([&](int e) {if(e==0){pressed=hit(p.x,p.y);start=scroll;if(pressed>=0)gsound_red_butt_press(0,0);}if(e==1&&p.moved&&inside(body,p.sx,p.sy))scroll=std::clamp(start-(p.y-p.sy),0.f,maxScroll);
            if(e==2&&!p.moved&&pressed==hit(p.x,p.y)){
                if(pressed>=0)gsound_red_butt_release(0,0);
                if(pressed>=100&&pressed<=102)call(pressed-100,1024);else if(pressed==103)p.done=true;else if(pressed==104)call(4,1024);
                else if(pressed==105)call(crnt_func,1024);else if(pressed==106)call(0,1027);else if(pressed==107)call(0,1026);
                else if(pressed>=0&&pressed<int(actions.size())){mouse_x=p.x>body.x+body.w/2?500:300;int value=actions[pressed].second;call(crnt_func,value);}
            }if(e==4)p.done=true;if(e>=2)pressed=-1; });
        p.background("PIP-BOY 2000");
        p.clock({ 85, 170, 330, 60 });
        p.ui.draw("next/world-pipx", { 110, 255, 280, 190 });
        if (game_global_vars[GVAR_FIND_WATER_CHIP] != 2 && game_global_vars[GVAR_VAULT_WATER] > 0) {
            fill({ 95, 480, 310, 420 }, { 32, 34, 22, 255 });
            outline({ 95, 480, 310, 420 }, muted, 2);
            p.ui.draw("next/note", { 105, 485, 290, 370 });
            p.ui.fit(std::to_string(game_global_vars[GVAR_VAULT_WATER]) + " DAYS LEFT", { 110, 855, 280, 40 }, 25, gold, true);
        }
        p.screen(body);
        actions.clear();
        SDL_Rect clip { int(body.x + 20), int(body.y + 20), int(body.w - 40), int(body.h - 120) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        bool amap = crnt_func == 1 && amlst_mode;
        bool archives = crnt_func == 2;
        float bottom = 0;
        for (auto& row : nativePipText) {
            if (row.line == bottom_line) continue;
            float x = body.x + 45, w = body.w - 90, y = body.y + 30 + row.line * 43 - scroll;
            bool right = row.flags & (PIPBOY_TEXT_ALIGNMENT_RIGHT_COLUMN | PIPBOY_TEXT_ALIGNMENT_RIGHT_COLUMN_CENTER);
            if (crnt_func == 0 && !stat_flag && !holo_flag && holocount) {
                w = (body.w - 120) / 2;
                if (right) x += body.w / 2;
            }
            if ((amap || archives) && row.line > 0) w = 650;
            SDL_FRect r { x, y, w, 75 };
            bool clickable = false;
            int value = -1;
            if (!(row.flags & PIPBOY_TEXT_STYLE_UNDERLINE) && row.line >= hot_line_start && (row.line - hot_line_start) % 2 == 0) {
                int n = (row.line - hot_line_start) / 2;
                if (n < hot_line_count) {
                    clickable = true;
                    value = hot_line_start + n - 1;
                }
            }
            if (clickable) {
                fill(r, { 14, 26, 10, 255 });
                outline(r, green, 2);
                actions.push_back({ r, value });
            }
            SDL_Color c = (row.flags & PIPBOY_TEXT_STYLE_STRIKE_THROUGH) ? muted : green;
            if (clickable)
                p.ui.fit(row.text, { x + 16, y + 12, w - 32, 51 }, 32, c, false);
            else
                p.ui.fit(row.text, { x, y, w, 55 }, 34, c, row.flags & PIPBOY_TEXT_ALIGNMENT_CENTER);
            if (row.flags & PIPBOY_TEXT_STYLE_STRIKE_THROUGH) fill({ x, y + 27, std::min(w, float(row.text.size() * 20)), 2 }, muted);
            bottom = std::max(bottom, row.line * 43.f + 110);
        }
        if (amap) p.indexed(automapNativePixels(), 400, 400, 400, { 1210, 280, 710, 710 });
        if (archives) p.ui.draw("next/world-pipx", { 1370, 370, 770, 530 });
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        maxScroll = std::max(0.f, bottom - body.h + 130);
        scroll = std::min(scroll, maxScroll);
        p.ui.plate(back, "BACK", pressed == 105, false, 38);
        if (holo_flag) {
            p.ui.plate(prev, "PREVIOUS", pressed == 106, false, 36);
            p.ui.plate(next, "NEXT", pressed == 107, false, 40);
        }
        p.ui.plate(rest, "REST", pressed == 104, false, 44);
        const char* names[] = { "STATUS", "AUTOMAPS", "ARCHIVES", "CLOSE" };
        for (int i = 0; i < 4; ++i)
            p.ui.plate(tabs[i], names[i], pressed == 100 + i, false, 47);
        p.present();
    }
}
