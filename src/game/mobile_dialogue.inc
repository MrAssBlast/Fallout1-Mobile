namespace {
struct NativeDialogue : NativePanel {
    float replies = 0, speech = 0, scrollStart = 0;
    int pressed = -1, region = 0;
    std::vector<SDL_FRect> rows;
    std::string lastReply;
    SDL_FRect options { 34, 690, 1930, 455 }, line { 90, 450, 2375, 160 };
    int finishOption()
    {
        for (int i = 0; i < gdNumOptions; ++i)
            if (dialogBlock.options[i].proc == 0) return i;
        return -1;
    }
    int hit(float x, float y)
    {
        if (inside(options, x, y))
            for (size_t i = 0; i < rows.size(); ++i)
                if (inside(rows[i], x, y)) return int(i);
        for (int i = 0; i < 4; ++i)
            if (inside({ 2000, 680.f + i * 116, 510, 104 }, x, y)) return 100 + i;
        return -1;
    }
    void draw()
    {
        if (lastReply != dialogBlock.replyText) {
            lastReply = dialogBlock.replyText;
            replies = speech = 0;
            cancel();
        }
        dialogueTop();
        auto words = ui.wrap(dialogBlock.replyText, line.w - 48, 32);
        speech = std::clamp(speech, 0.f, std::max(0.f, words.size() * 42.f - line.h + 20));
        SDL_Rect clip { int(line.x + 18), int(line.y + 10), int(line.w - 36), int(line.h - 20) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        for (size_t i = 0; i < words.size(); ++i)
            ui.text(words[i], line.x + 24, line.y + 12 + i * 42 - speech, 32, green);
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        ui.tile("metal-tile", { 0, 615, W, 564 }, 246, 180);
        ui.frame("plate-off", { 0, 615, W, 564 }, 6, 12);
        ui.heading(dialog_target ? object_name(dialog_target) : "DIALOGUE", { 44, 625, 1890, 50 }, 42, gold, false);
        screen(options);
        float y = options.y + 20 - replies;
        rows.clear();
        clip = { int(options.x + 18), int(options.y + 12), int(options.w - 36), int(options.h - 24) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        for (int i = 0; i < gdNumOptions; ++i) {
            std::string text = dialogBlock.options[i].text;
            for (char& c : text)
                if (static_cast<unsigned char>(c) == 149) c = '*';
            auto lines = ui.wrap(text, options.w - 80, 34);
            float h = std::max(100.f, lines.size() * 48.f + 35);
            SDL_FRect row { options.x + 20, y, options.w - 40, h };
            rows.push_back(row);
            if (active && !moved && pressed == i) fill(row, { 40, 65, 24, 255 });
            SDL_Color color = green;
            if (perk_level(PERK_EMPATHY)) {
                if (dialogBlock.options[i].reaction == GAME_DIALOG_REACTION_GOOD) color = { 65, 180, 255, 255 };
                if (dialogBlock.options[i].reaction == GAME_DIALOG_REACTION_BAD) color = { 255, 90, 65, 255 };
            }
            for (size_t n = 0; n < lines.size(); ++n)
                ui.text(lines[n], row.x + 18, y + 18 + n * 48, 34, color);
            fill({ row.x, y + h - 2, row.w, 2 }, { 55, 72, 35, 255 });
            y += h;
        }
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        float total = y + replies - options.y;
        replies = std::clamp(replies, 0.f, std::max(0.f, total - options.h + 20));
        const char* names[] = { "REVIEW", "TELL ME ABOUT", "BARTER", "DONE" };
        for (int i = 0; i < 4; ++i)
            ui.plate({ 2000, 680.f + i * 116, 510, 104 }, names[i], active && !moved && pressed == 100 + i, i == 3 && finishOption() < 0, 50);
    }
    int input()
    {
        int result = -1;
        poll([&](int e) {
            if (e == 0) {
                pressed = hit(x, y);
                region = inside(line, x, y) ? 1 : inside(options, x, y) ? 2
                                                                        : 0;
                scrollStart = region == 1 ? speech : replies;
                if (pressed >= 0) gsound_red_butt_press(0, 0);
            }
            if (e == 1 && moved) {
                if (region == 1) speech = std::max(0.f, scrollStart - (y - sy));
                if (region == 2) replies = std::max(0.f, scrollStart - (y - sy));
            }
            if (e == 2 && !moved && pressed >= 0 && hit(x, y) == pressed) {
                gsound_red_butt_release(0, 0);
                result = pressed < 100 ? 73000 + pressed : pressed == 100 ? 74000
                    : pressed == 101                                      ? KEY_LOWERCASE_A
                    : pressed == 102                                      ? KEY_LOWERCASE_B
                    : finishOption() < 0                                  ? -1
                                                                          : 73000 + finishOption();
            }
            if (e >= 3) {
                pressed = -1;
                if (e == 4 && finishOption() >= 0) result = 73000 + finishOption();
            }
        });
        int old = get_input();
        return result != -1 ? result : old;
    }
};
std::vector<std::unique_ptr<NativeDialogue>> nativeDialogs;
bool reviewingNative = false;
}
static void nativeDialogueBegin() { nativeDialogs.emplace_back(mobileStartEnabled() ? new NativeDialogue() : nullptr); }
static void nativeDialogueEnd()
{
    if (!nativeDialogs.empty()) nativeDialogs.pop_back();
}
static int nativeDialogueInput() { return !nativeDialogs.empty() && nativeDialogs.back() ? nativeDialogs.back()->input() : get_input(); }
bool mobileDialogueConsumesInput(const SDL_Event& e) { return !nativeDialogs.empty() && nativeDialogs.back() && !reviewingNative && dialogue_state == 1 && dialogue_switch_mode == 0 && (e.type == SDL_FINGERDOWN || e.type == SDL_FINGERMOTION || e.type == SDL_FINGERUP); }
bool mobileDialogueSuppressLegacyFrame()
{
    // Script-driven transitions still update the original buffers, but their old
    // sliding lower panels must never flash over a native panel or barter screen.
    return mobileStartEnabled() && dialog_state_fix && (nativeDialogs.empty() || !nativeDialogs.back() || reviewingNative || dialogue_state != 1 || dialogue_switch_mode != 0);
}
void mobileDialogueRender()
{
    if (!nativeDialogs.empty() && nativeDialogs.back() && !reviewingNative && dialogue_state == 1 && dialogue_switch_mode == 0) nativeDialogs.back()->draw();
}
static void nativeReview()
{
    reviewingNative = true;
    {
        NativePanel p;
        float scroll = 0, start = 0;
        SDL_FRect box { 80, 165, 1970, 855 }, done { 2120, 940, 340, 145 };
        std::vector<std::pair<std::string, SDL_Color>> lines;
        for (int i = 0; i < curReviewSlot; ++i) {
            auto& entry = reviewList[i];
            lines.push_back({ std::string(object_name(dialog_target)) + ":", green });
            auto* text = entry.replyMessageListId <= -3 ? entry.replyText : scr_get_msg_str(entry.replyMessageListId, entry.replyMessageId);
            if (text)
                for (auto& row : p.ui.wrap(text, box.w - 90, 33))
                    lines.push_back({ row, green });
            if (entry.optionMessageListId != -3) {
                lines.push_back({ std::string(object_name(obj_dude)) + ":", gold });
                text = entry.optionMessageListId <= -3 ? entry.optionText : scr_get_msg_str(entry.optionMessageListId, entry.optionMessageId);
                if (text)
                    for (auto& row : p.ui.wrap(text, box.w - 90, 33))
                        lines.push_back({ row, gold });
            }
            lines.push_back({ "", green });
        }
        while (!p.done) {
            p.poll([&](int e) {if(e==0)start=scroll;if(e==1&&p.moved)scroll=std::clamp(start-(p.y-p.sy),0.f,std::max(0.f,lines.size()*49.f-box.h+40));if(e==4||(e==2&&!p.moved&&inside(done,p.x,p.y)))p.done=true; });
            p.background("DIALOGUE HISTORY");
            p.screen(box);
            fill({ box.x + 17, box.y + 17, box.w - 34, box.h - 34 }, { 5, 16, 30, 255 });
            SDL_Rect clip { int(box.x + 25), int(box.y + 20), int(box.w - 50), int(box.h - 40) };
            SDL_RenderSetClipRect(gSdlRenderer, &clip);
            for (size_t i = 0; i < lines.size(); ++i)
                p.ui.text(lines[i].first, box.x + 40, box.y + 24 + i * 49 - scroll, 33, lines[i].second);
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            p.ui.plate(done, "DONE", p.active && inside(done, p.x, p.y), false, 56);
            p.present();
        }
    }
    reviewingNative = false;
}

static void nativeAbout()
{
    reviewingNative = true;
    {
        NativeDialogue p;
        SDL_FRect field { 260, 720, 2030, 110 }, ok { 1310, 930, 550, 130 }, cancel { 690, 930, 550, 130 };
        bool editing = false;
        SDL_Rect ime { int(field.x), int(field.y), int(field.w), int(field.h) };
        SDL_SetTextInputRect(&ime);
        p.raw = [&](const SDL_Event& e) {
            if (e.type == SDL_TEXTINPUT)
                for (const unsigned char* c = (const unsigned char*)e.text.text; *c; ++c)
                    if (*c >= 32 && *c < 127) about_process_input(*c);
            if (e.type == SDL_KEYDOWN) {
                if (e.key.keysym.sym == SDLK_BACKSPACE) about_process_input(KEY_BACKSPACE);
                if (e.key.keysym.sym == SDLK_RETURN) {
                    about_process_input(KEY_RETURN);
                    SDL_StopTextInput();
                    editing = false;
                }
            }
            if (e.type == SDL_APP_WILLENTERBACKGROUND) {
                SDL_StopTextInput();
                editing = false;
            }
        };
        while (!p.done && !game_user_wants_to_quit) {
            p.poll([&](int e) {if(e==0&&(inside(cancel,p.x,p.y)||inside(ok,p.x,p.y)))gsound_red_butt_press(0,0);if(e==4){if(editing){SDL_StopTextInput();editing=false;}else p.done=true;}
                if(e==2&&!p.moved){if(inside(cancel,p.x,p.y)){gsound_red_butt_release(0,0);p.done=true;}else if(inside(ok,p.x,p.y)){about_process_input(KEY_RETURN);SDL_StopTextInput();editing=false;gsound_red_butt_release(0,0);}else if(inside(field,p.x,p.y)){SDL_StartTextInput();editing=true;}} });
            get_input();
            p.draw();
            p.ui.tile("metal-tile", { 0, 615, W, 564 }, 246, 180);
            p.ui.heading("ASK ABOUT WHAT?", { 200, 630, 2160, 65 }, 50);
            p.screen(field);
            p.ui.fit(std::string(about_input_string, about_input_index) + (editing ? "_" : ""), { field.x + 30, field.y + 20, field.w - 60, field.h - 40 }, 40, green);
            p.ui.plate(ok, "DONE", p.active && inside(ok, p.x, p.y));
            p.ui.plate(cancel, "CANCEL", p.active && inside(cancel, p.x, p.y));
            p.present();
        }
        SDL_StopTextInput();
        about_process_input(KEY_ESCAPE);
    }
    reviewingNative = false;
}
