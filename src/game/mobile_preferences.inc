static int nativeOptions()
{
    NativePanel p;
    const char* labels[] = { "SAVE GAME", "LOAD GAME", "PREFERENCES", "PAUSE", "HELP", "CREDITS", "EXIT GAME", "DONE" };
    int codes[] = { 500, 501, 502, 900, 901, 902, 503, 504 };
    int pressed = -1, result = 504;
    auto rect = [&](int i) { return SDL_FRect { 470.f + (i % 2) * 835, 215.f + (i / 2) * 210, 780, 165 }; };
    auto hit = [&](float x, float y) {for(int i=0;i<8;++i)if(inside(rect(i),x,y))return i;return -1; };
    while (!p.done) {
        p.poll([&](int e) {
            if (e == 0) { pressed = hit(p.x, p.y); if (pressed >= 0) gsound_red_butt_press(0, 0); }
            if (e == 2 && !p.moved && pressed >= 0 && hit(p.x, p.y) == pressed) {
                int action = codes[pressed];
                gsound_red_butt_release(0, 0);
                if (action < 900) { result = action; p.done = true; }
                else p.engine([&] {
                    if (action == 900) nativeMessage("PAUSED", {}, "DONE");
                    else if (action == 901) nativeMessage("HELP", {"WORLD: Tap to walk or interact. Drag to pan. Pinch with two fingers to change the visible area.","ACTIONS: Hold an object and slide to an original action icon. Release to choose; slide to cancel to dismiss.","WEAPON: Tap to change mode. Hold to use or reload. Hold again to cancel targeting.","INVENTORY: Tap to inspect. Move before holding to scroll. Hold still, then drag to a highlighted destination. Invalid drops cancel.","STACKS: Hold + or - to repeat with acceleration. Release or leave the button to stop.","DIALOGUE: Tap an answer. Scroll long replies and history with a finger. Unconfirmed barter offers return when you leave.","SAVE / LOAD: Select a slot, then press the action button. Existing saves require confirmation."});
                });
                pressed = -1;
            }
            if (e == 4) p.done = true;
        });
        p.background("OPTIONS");
        for (int i = 0; i < 8; ++i)
            p.ui.plate(rect(i), labels[i], p.active && pressed == i, false, 59);
        p.present();
    }
    return result;
}
static void nativeLanguage()
{
    NativePanel p;
    SDL_FRect english { 470, 350, 1615, 145 }, russian { 470, 530, 1615, 145 }, done { 970, 900, 615, 125 };
    int pressed = -1;
    auto hit = [&](float x, float y) { return inside(english, x, y) ? 0 : inside(russian, x, y) ? 1 : inside(done, x, y) ? 2 : -1; };
    while (!p.done) {
        p.poll([&](int e) {
            if (e == 0) { pressed = hit(p.x, p.y); if (pressed >= 0) gsound_red_butt_press(0, 0); }
            if (e == 2 && !p.moved && pressed == hit(p.x, p.y)) {
                if (pressed >= 0) gsound_red_butt_release(0, 0);
                if (pressed == 1) p.engine([&] { nativeMessage("OFFICIAL 1C FILES REQUIRED", { "Russian text and voice cannot be selected until the original 1C game data is installed.", "Metal button labels remain in English." }); });
                else if (pressed == 2) p.done = true;
            }
            if (e == 4) p.done = true;
            if (e >= 2) pressed = -1;
        });
        p.background("LANGUAGE");
        p.ui.plate(english, "ENGLISH", p.active && pressed == 0);
        p.ui.fit("ACTIVE", { 1830, 400, 220, 50 }, 30, green, true);
        p.ui.plate(russian, "RUSSIAN / 1C", p.active && pressed == 1, true);
        p.ui.fit("ORIGINAL TEXT AND VOICE FILES REQUIRED", { 530, 725, 1510, 70 }, 32, muted, true);
        p.ui.plate(done, "DONE", p.active && pressed == 2);
        p.present();
    }
}
static int nativePreferences()
{
    NativePanel p;
    SDL_FRect list { 80, 160, 2395, 860 }, defaults { 90, 1050, 450, 85 }, test { 565, 1050, 450, 85 }, language { 1040, 1050, 395, 85 }, cancel { 1460, 1050, 475, 85 }, done { 1960, 1050, 515, 85 };
    float scroll = 0, start = 0;
    int pressed = -1, slider = -1;
    double before = 0;
    int result = 0;
    auto row = [&](int i) { int slot=i-(i>PREF_MOUSE_SENSITIVIY?1:0);return SDL_FRect { 100.f + (slot % 2) * 1200, 180.f + (slot / 2) * 205 - scroll, 1150, 190 }; };
    auto track = [&](int i) {auto r=row(i);return SDL_FRect{r.x+35,r.y+78,r.w-70,90}; };
    auto value = [&](int i) -> double {if(i==19)return player_speedup;if(i==PREF_TEXT_BASE_DELAY)return 7-text_delay;if(i==PREF_BRIGHTNESS)return gamma_value;if(i==PREF_MOUSE_SENSITIVIY)return mouse_sens;return *btndat[i].valuePtr; };
    auto set = [&](int i, double v) {if(i==19)player_speedup=int(v);else if(i==PREF_TEXT_BASE_DELAY)text_delay=7-v;else if(i==PREF_BRIGHTNESS)gamma_value=v;else if(i==PREF_MOUSE_SENSITIVIY)mouse_sens=v;else *btndat[i].valuePtr=int(std::round(v));changed=true;JustUpdate(); };
    auto moveSlider = [&] {auto r=track(slider);auto& meta=btndat[slider];set(slider,meta.minValue+std::clamp(double((p.x-r.x)/r.w),0.0,1.0)*(meta.maxValue-meta.minValue)); };
    auto hit = [&](float x, float y) {if(inside(defaults,x,y))return 1000;if(inside(test,x,y))return 1001;if(inside(language,x,y))return 1004;if(inside(cancel,x,y))return 1002;if(inside(done,x,y))return 1003;if(!inside(list,x,y))return -1;for(int i=0;i<20;++i){if(i==PREF_MOUSE_SENSITIVIY)continue;auto r=track(i);if(inside(r,x,y)){if(i>=FIRST_RANGE_PREF&&i<PREF_COUNT)return 500+i;int n=i==19?2:btndat[i].valuesCount;return i*10+std::clamp(int((x-r.x)/r.w*n),0,n-1);}}return -1; };
    while (!p.done && !game_user_wants_to_quit) {
        p.poll([&](int e) {if(e==0){pressed=hit(p.x,p.y);start=scroll;if(pressed>=0)gsound_red_butt_press(0,0);if(pressed>=500&&pressed<520){slider=pressed-500;before=value(slider);moveSlider();}}
        if(e==1){if(slider>=0)moveSlider();else if(p.moved&&inside(list,p.sx,p.sy))scroll=std::clamp(start-(p.y-p.sy),0.f,1220.f);}
        if(e==2){if(slider>=0){slider=-1;gsound_red_butt_release(0,0);}else if(!p.moved&&hit(p.x,p.y)==pressed){if(pressed>=0)gsound_red_butt_release(0,0);if(pressed==1000){SetDefaults(false);changed=true;JustUpdate();}else if(pressed==1001)gsound_play_sfx_file("ib1p1xx1");else if(pressed==1004)p.engine([&]{nativeLanguage();});else if(pressed==1002)p.done=true;else if(pressed==1003){result=1;p.done=true;}else if(pressed>=0&&pressed<200){set(pressed/10,pressed%10);}}pressed=-1;}
        if(e>=3){if(slider>=0){set(slider,before);slider=-1;}pressed=-1;if(e==4)p.done=true;} });
        p.background("GAME PREFERENCES");
        p.screen(list);
        SDL_Rect clip { int(list.x + 15), int(list.y + 15), int(list.w - 30), int(list.h - 30) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        for (int i = 0; i < 20; ++i) {
            if(i==PREF_MOUSE_SENSITIVIY)continue;
            auto r = row(i);
            if (r.y + r.h < list.y || r.y > list.y + list.h) continue;
            fill(r, { 23, 32, 17, 255 });
            outline(r, muted, 2);
            std::string name = i == 19 ? "AFFECT PLAYER SPEED" : btndat[i].name;
            for (char& c : name) {
                if (c == '_')
                    c = ' ';
                else
                    c = std::toupper(static_cast<unsigned char>(c));
            }
            p.ui.heading(name, { r.x + 30, r.y + 14, r.w - 60, 48 }, 35, gold, false);
            auto t = track(i);
            if (i >= FIRST_RANGE_PREF && i < PREF_COUNT) {
                auto& m = btndat[i];
                float f = float((value(i) - m.minValue) / (m.maxValue - m.minValue));
                fill({ t.x, t.y + 35, t.w, 20 }, { 6, 13, 4, 255 });
                outline({ t.x, t.y + 35, t.w, 20 }, muted, 2);
                fill({ t.x, t.y + 35, t.w * f, 20 }, green);
                p.ui.frame("plate-off", { t.x + t.w * f - 19, t.y + 12, 38, 70 }, 5, 8);
                p.ui.fit(std::to_string(int(f * 100)) + "%", { r.x + r.w - 160, r.y + 8, 130, 48 }, 27, green, true);
            } else {
                int n = i == 19 ? 2 : btndat[i].valuesCount;
                for (int j = 0; j < n; ++j) {
                    SDL_FRect b { t.x + j * t.w / n, t.y, t.w / n - 10, t.h };
                    bool selected = int(value(i)) == j;
                    fill(b, selected ? green : SDL_Color { 9, 20, 6, 255 });
                    outline(b, green, 2);
                    const char* text = i == 19 ? (j ? "ON" : "OFF") : getmsg(&optn_msgfl, &optnmesg, btndat[i].labelIds[j]);
                    auto words = p.ui.wrap(text, b.w - 20, 27);
                    float yy = b.y + (b.h - words.size() * 33) / 2;
                    for (auto& word : words) {
                        p.ui.fit(word, { b.x + 8, yy, b.w - 16, 33 }, 27, selected ? SDL_Color { 9, 20, 6, 255 } : green, true);
                        yy += 33;
                    }
                }
            }
        }
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        p.ui.plate(defaults, "DEFAULT", pressed == 1000, false, 45);
        p.ui.plate(test, "TEST SOUND", pressed == 1001, false, 45);
        p.ui.plate(language, "LANGUAGE", pressed == 1004, false, 43);
        p.ui.plate(cancel, "CANCEL", pressed == 1002, false, 45);
        p.ui.plate(done, "DONE", pressed == 1003, false, 45);
        p.present();
    }
    if (!result) RestoreSettings();
    return result;
}
