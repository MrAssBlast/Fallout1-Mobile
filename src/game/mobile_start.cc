// Local M01 presentation adapter. Game rules, profiles, movies and audio remain CE-owned.
#include "game/mobile_start.h"
#include "game/mobile_ui.h"
#include "audio_engine.h"
#include "game/art.h"
#include "game/critter.h"
#include "game/editor.h"
#include "game/game.h"
#include "game/gconfig.h"
#include "game/gsound.h"
#include "game/mainmenu.h"
#include "game/object.h"
#include "game/palette.h"
#include "game/proto.h"
#include "game/skill.h"
#include "game/stat.h"
#include "game/trait.h"
#include "plib/color/color.h"
#include "plib/db/db.h"
#include "plib/gnw/gnw.h"
#include "plib/gnw/input.h"
#include "plib/gnw/mouse.h"
#include "plib/gnw/svga.h"
#include "plib/gnw/touch.h"
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fallout {
namespace {
    using mobile::Presentation;
    constexpr float W = 2556, H = 1179, CARD = 1986;
    const char* paths[] = { "premade\\combat.gcd", "premade\\stealth.gcd", "premade\\diplomat.gcd" };
    const char* bios[] = { "premade\\combat.bio", "premade\\stealth.bio", "premade\\diplomat.bio" };
    const char* vids[] = { "208-197-88-125", "208-206-49-229", "208-206-49-227" };
    struct Profile {
        std::string name, bio;
        int stats[SAVEABLE_STAT_COUNT] {}, tags[NUM_TAGGED_SKILLS] {}, traits[2] {}, rates[NUM_TAGGED_SKILLS] {};
    };
    bool readProfile(int index, Profile& out)
    {
        DB_FILE* f = db_fopen(paths[index], "rb");
        if (!f) return false;
        CritterProtoData data {};
        char name[DUDE_NAME_MAX_LENGTH + 1] {};
        int points = 0;
        bool ok = critter_read_data(f, &data) == 0
            && db_fread(name, DUDE_NAME_MAX_LENGTH, 1, f) == 1
            && db_freadIntCount(f, out.tags, NUM_TAGGED_SKILLS) == 0
            && db_freadIntCount(f, out.traits, 2) == 0 && db_freadInt(f, &points) == 0;
        db_fclose(f);
        if (!ok) return false;
        for (int t : out.tags)
            if (t < -1 || t >= SKILL_COUNT) return false;
        for (int t : out.traits)
            if (t < -1 || t >= TRAIT_COUNT) return false;
        out.name = name;
        // Synchronous, scoped engine evaluation: no event pumping, inventory free,
        // proto_dude_init, PC name/level/perk mutation or rendering while installed.
        Proto* proto = nullptr;
        if (proto_ptr(obj_dude->pid, &proto) != 0) return false;
        auto savedData = proto->critter.data;
        Object* savedDude = obj_dude;
        Object preview = *savedDude;
        preview.data.critter.combat.results = 0;
        int savedTags[NUM_TAGGED_SKILLS], t0, t1;
        skill_get_tags(savedTags, NUM_TAGGED_SKILLS);
        trait_get(&t0, &t1);
        proto->critter.data = data;
        obj_dude = &preview;
        skill_set_tags(out.tags, NUM_TAGGED_SKILLS);
        trait_set(out.traits[0], out.traits[1]);
        stat_recalc_derived(obj_dude);
        for (int s = 0; s < SAVEABLE_STAT_COUNT; ++s)
            out.stats[s] = stat_level(obj_dude, s);
        for (int t = 0; t < NUM_TAGGED_SKILLS; ++t)
            out.rates[t] = out.tags[t] >= 0 ? skill_level(obj_dude, out.tags[t]) : 0;
        obj_dude = savedDude;
        proto->critter.data = savedData;
        skill_set_tags(savedTags, NUM_TAGGED_SKILLS);
        trait_set(t0, t1);
        f = db_fopen(bios[index], "rt");
        if (!f) return false;
        char line[512];
        while (db_fgets(line, sizeof(line), f))
            out.bio += line;
        db_fclose(f);
        auto colon = out.bio.find(':');
        if (colon != std::string::npos) out.bio.erase(0, colon + 1);
        for (const std::string split : { "-\r\n", "-\n" }) {
            size_t pos;
            while ((pos = out.bio.find(split)) != std::string::npos)
                out.bio.replace(pos, split.size(), "-");
        }
        for (char& c : out.bio)
            if (c == '\r' || c == '\n') c = ' ';
        SDL_Log("M01 profile read %d %s ST=%d HP=%d (global preview restored)", index, out.name.c_str(), out.stats[0], out.stats[STAT_MAXIMUM_HIT_POINTS]);
        return true;
    }
    struct Button {
        std::string name;
        SDL_FRect rect;
        int action;
    };
    bool inside(SDL_FRect r, float x, float y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }
    void clickSound(bool selection, bool release, const char* control)
    {
        const char* file = selection ? (release ? "ib1lu1x1" : "ib1p1xx1") : (release ? "nmselec1" : "nmselec0");
        int result = gsound_play_sfx_file(file);
        SDL_Log("M01 audio %s %s resource=%s result=%d", control, release ? "up" : "down", file, result);
    }
    void renderProfile(Presentation& ui, const Profile& p, int index, float left, float bioScroll)
    {
        SDL_Rect cardClip = { int(std::max(105.0f, left)), 112, int(std::min(2091.0f, left + CARD) - std::max(105.0f, left)), 820 };
        if (cardClip.w <= 0) return;
        SDL_RenderSetClipRect(gSdlRenderer, &cardClip);
        ui.text(p.name, left + (CARD - ui.width(p.name, 38)) / 2, 120, 38);
        ui.portrait(index, { left + 24, 202, 660, 625 });
        ui.text(std::string("VID ") + vids[index], left + 350 - ui.width(std::string("VID ") + vids[index], 24) / 2, 862, 24);
        float x = left + 738, y = 216;
        for (int s = 0; s < 7; ++s) {
            char value[16];
            snprintf(value, sizeof(value), "%02d", p.stats[s]);
            ui.text(stat_name(s), x, y);
            ui.text(value, x + 370, y);
            ui.text(stat_level_description(p.stats[s]), x + 438, y, 22, { 165, 213, 128, 255 });
            y += 34.16f;
        }
        y += 30;
        const int secondary[] = { STAT_MAXIMUM_HIT_POINTS, STAT_ARMOR_CLASS, STAT_MAXIMUM_ACTION_POINTS, STAT_MELEE_DAMAGE };
        const char* labels[] = { "Hit Points", "Armor Class", "Action Points", "Melee Damage" };
        for (int j = 0; j < 4; ++j) {
            std::string val = std::to_string(p.stats[secondary[j]]);
            if (j == 0) val += "/" + val;
            ui.text(labels[j], x, y);
            ui.text(val, x + 590 - ui.width(val, 28), y);
            y += 34.16f;
        }
        y += 30;
        for (int j = 0; j < 3; ++j)
            if (p.tags[j] >= 0) {
                std::string val = std::to_string(p.rates[j]) + "%";
                ui.text(skill_name(p.tags[j]), x, y);
                ui.text(val, x + 590 - ui.width(val, 28), y);
                y += 34.16f;
            }
        y += 30;
        for (int t : p.traits)
            if (t >= 0) {
                ui.text(trait_name(t), x, y, 28, { 165, 213, 128, 255 });
                y += 39;
            }
        SDL_Rect bioClip = { int(std::max(105.0f, left + 1370)), 190, int(std::min(2091.0f, left + 1962) - std::max(105.0f, left + 1370)), 727 };
        if (bioClip.w > 0) {
            SDL_RenderSetClipRect(gSdlRenderer, &bioClip);
            ui.text("PERSONAL BIO DATA", left + 1370, 216 - bioScroll, 27, { 165, 213, 128, 255 });
            y = 280 - bioScroll;
            for (const auto& line : ui.wrap(p.bio, 590, 30)) {
                ui.text(line, left + 1370, y, 30);
                y += 37.5f;
            }
        }
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
    }
    // Own raw finger stream while an initial Mobile screen is open. No legacy mouse
    // synthesis/callback is active here. On exit the Classic event path resumes.
    int screen(bool selection, const Profile* profiles, int& selected)
    {
        Presentation ui;
        if (!ui.tex(selection ? "select-chassis" : "menu-chassis") || !ui.tex("font") || ui.advances[0] <= 0) return -1;
        std::vector<Button> buttons;
        if (!selection) {
            const int actions[] = { MAIN_MENU_INTRO, MAIN_MENU_NEW_GAME, MAIN_MENU_LOAD_GAME, MAIN_MENU_OPTIONS, MAIN_MENU_CREDITS, MAIN_MENU_EXIT };
            for (int i = 0; i < 6; ++i)
                buttons.push_back({ "menu-" + std::to_string(i), { 1950.33f, 102.57f + i * 100.706f, 470.42f, 83.52f }, actions[i] });
        } else {
            buttons = { { "modify", { 2212, 169.53f, 322, 153.45f }, 10 }, { "create", { 2212, 348.95f, 322, 143 }, 11 },
                { "select-back", { 2212, 539.29f, 322, 152.89f }, 3 }, { "take", { 2212, 994.75f, 322, 153.45f }, 2 } };
        }
        float offset = selected * CARD, startOffset = offset, startX = 0, startY = 0, bio[3] = {}, startBio = 0, snapFrom = offset, snapTo = offset;
        Uint32 snapTick = 0;
        bool snapping = false, focused = true, active = false, cancelled = false;
        int pressed = -1, axis = 0;
        TouchIdentity owner {};
        std::set<TouchIdentity> fingers;
        auto cancel = [&]() {active=false;pressed=-1;cancelled=true;axis=0;offset=selected*CARD;snapping=false; };
        auto settle = [&]() {
            float best = -1;
            int next = selected;
            // Equality preserves the current selection; velocity is intentionally unused.
            for (int i = 0; i < 3; ++i) {
                float visible = std::max(0.0f, std::min(offset + CARD, (i + 1) * CARD) - std::max(offset, i * CARD));
                if (visible > best + 0.01f) {
                    best = visible;
                    next = i;
                } else if (std::abs(visible - best) <= 0.01f && i == selected)
                    next = i;
            }
            selected = next;
            snapFrom = offset;
            snapTo = next * CARD;
            snapTick = SDL_GetTicks();
            snapping = true;
        };
        auto move = [&](float x, float y) {
            if (!active || cancelled) return;
            float dx = x - startX, dy = y - startY;
            if (pressed >= 0) {
                if (std::hypot(dx, dy) > touch_slop(W, H) || !inside(buttons[pressed].rect, x, y)) {
                    pressed = -1;
                    cancelled = true;
                }
                return;
            }
            if (!selection) return;
            if (!axis && std::hypot(dx, dy) > touch_slop(W, H)) axis = (startX >= 1475 && std::abs(dy) > std::abs(dx)) ? 2 : 1;
            if (axis == 1) offset = std::clamp(startOffset - dx, 0.0f, 2 * CARD);
            if (axis == 2) {
                float max = std::max(0.0f, 90 + ui.wrap(profiles[selected].bio, 590, 30).size() * 37.5f - 727);
                bio[selected] = std::clamp(startBio - dy, 0.0f, max);
            }
        };
        int pendingAction = -1;
        Uint32 enteredAt = SDL_GetTicks(), leavingAt = 0;
        auto finish = [&](int action) {
            if (pendingAction < 0) {
                pendingAction = action;
                leavingAt = SDL_GetTicks();
                cancel();
            }
        };
        unsigned int cancelGeneration = touch_platform_cancel_generation();
        SDL_Log("M01 screen %s enter", selection ? "select" : "menu");
        for (;;) {
            Uint32 tick = SDL_GetTicks();
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                touch_process_platform_event(&event);
                unsigned int generation = touch_platform_cancel_generation();
                if (cancelGeneration != generation) {
                    cancelGeneration = generation;
                    cancel();
                    fingers.clear();
                    SDL_Log("M01 platform gesture cancelled");
                }
                if (event.type == SDL_QUIT) {
                    cancel();
                    finish(selection ? 3 : MAIN_MENU_EXIT);
                    continue;
                }
                if (event.type == SDL_WINDOWEVENT) {
                    if (event.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                        cancel();
                        fingers.clear();
                        focused = false;
                        audioEnginePause();
                    }
                    if (event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                        cancel();
                        focused = true;
                        audioEngineResume();
                    }
                    if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                        cancel();
                        SDL_RenderSetLogicalSize(gSdlRenderer, int(W), int(H));
                    }
                }
                if (event.type == SDL_APP_WILLENTERBACKGROUND) {
                    cancel();
                    fingers.clear();
                    focused = false;
                    audioEnginePause();
                }
                if (event.type == SDL_APP_DIDENTERFOREGROUND) {
                    cancel();
                    focused = true;
                    audioEngineResume();
                }
                if (!focused || pendingAction >= 0) continue;
                if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                    if (event.key.keysym.sym == SDLK_ESCAPE || event.key.keysym.sym == SDLK_AC_BACK) {
                        cancel();
                        finish(selection ? 3 : MAIN_MENU_EXIT);
                        continue;
                    }
                    if (!selection && event.key.keysym.sym == SDLK_F6) {
                        cancel();
                        mobileStartToggle();
                        finish(MAIN_MENU_MOBILE_TOGGLE);
                        continue;
                    }
                    if (selection && !active && !snapping && (event.key.keysym.sym == SDLK_LEFT || event.key.keysym.sym == SDLK_RIGHT)) {
                        selected = std::clamp(selected + (event.key.keysym.sym == SDLK_RIGHT ? 1 : -1), 0, 2);
                        snapFrom = offset;
                        snapTo = selected * CARD;
                        snapTick = tick;
                        snapping = true;
                    }
                }
                if (event.type != SDL_FINGERDOWN && event.type != SDL_FINGERMOTION && event.type != SDL_FINGERUP) continue;
                float x = event.tfinger.x * W, y = event.tfinger.y * H;
                if (event.type == SDL_FINGERDOWN) {
                    fingers.insert(touch_identity(event.tfinger));
                    if (fingers.size() != 1) {
                        cancel();
                        continue;
                    }
                    if (x <= 0 || x >= W || y <= 0 || y >= H) continue;
                    owner = touch_identity(event.tfinger);
                    active = true;
                    cancelled = false;
                    axis = 0;
                    pressed = -1;
                    startX = x;
                    startY = y;
                    startOffset = offset;
                    startBio = bio[selected];
                    bool busy = snapping;
                    for (int i = 0; i < int(buttons.size()); ++i)
                        if (inside(buttons[i].rect, x, y)) {
                            if (selection && busy) {
                                cancelled = true;
                                break;
                            }
                            pressed = i;
                            clickSound(selection, false, buttons[i].name.c_str());
                            break;
                        }
                    if (selection && pressed < 0 && !inside({ 105, 112, CARD, 820 }, x, y)) cancelled = true;
                    if (!cancelled && pressed < 0) snapping = false;
                } else if (event.type == SDL_FINGERMOTION) {
                    if (touch_identity(event.tfinger) == owner) move(x, y);
                } else {
                    if (touch_identity(event.tfinger) == owner && active) {
                        move(x, y);
                        if (!cancelled && pressed >= 0) {
                            int i = pressed;
                            clickSound(selection, true, buttons[i].name.c_str());
                            SDL_Log("M01 action %s", buttons[i].name.c_str());
                            finish(buttons[i].action);
                        }
                        if (!cancelled && selection && axis == 1) settle();
                        active = false;
                        pressed = -1;
                    }
                    fingers.erase(touch_identity(event.tfinger));
                }
            }
            tick = SDL_GetTicks();
            if (snapping) {
                float t = std::min(1.0f, (tick - snapTick) / 220.0f);
                float eased = 1 - std::pow(1 - t, 3);
                offset = snapFrom + (snapTo - snapFrom) * eased;
                if (t >= 1) {
                    offset = snapTo;
                    snapping = false;
                    SDL_Log("M01 centered profile=%d", selected);
                }
            }
            if (focused) {
                SDL_SetRenderDrawColor(gSdlRenderer, 0, 0, 0, 255);
                SDL_RenderClear(gSdlRenderer);
                ui.draw(selection ? "select-chassis" : "menu-chassis", { 0, 0, W, H });
                if (selection) {
                    for (int i = 0; i < 3; ++i)
                        renderProfile(ui, profiles[i], i, 105 + i * CARD - offset, bio[i]);
                    for (int i = 0; i < 3; ++i) {
                        SDL_SetRenderDrawColor(gSdlRenderer, i == selected ? 199 : 18, i == selected ? 178 : 26, i == selected ? 74 : 12, 255);
                        for (int dy = -7; dy <= 7; ++dy) {
                            float half = std::sqrt(float(49 - dy * dy));
                            SDL_RenderDrawLineF(gSdlRenderer, 1043 + i * 36 - half, 1095 + dy, 1043 + i * 36 + half, 1095 + dy);
                        }
                    }
                }
                for (int i = 0; i < int(buttons.size()); ++i) {
                    bool disabled = selection && (snapping || (active && pressed < 0));
                    ui.draw(buttons[i].name + (disabled ? "-disabled" : pressed == i ? "-pressed"
                                                                                     : "-normal"),
                        buttons[i].rect);
                }
                float shade = pendingAction >= 0
                    ? std::min(1.0f, (tick - leavingAt) / 180.0f)
                    : 1.0f - std::min(1.0f, (tick - enteredAt) / 220.0f);
                SDL_SetRenderDrawBlendMode(gSdlRenderer, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(gSdlRenderer, 0, 0, 0, Uint8(shade * 255));
                SDL_RenderFillRect(gSdlRenderer, nullptr);
                SDL_SetRenderDrawBlendMode(gSdlRenderer, SDL_BLENDMODE_NONE);
                SDL_RenderPresent(gSdlRenderer);
            }
            if (pendingAction >= 0 && SDL_GetTicks() - leavingAt >= 180) return pendingAction;
            soundUpdate();
            SDL_Delay(focused ? 16 : 40);
        }
    }
} // namespace

bool mobileStartEnabled()
{
#ifdef __ANDROID__
    int enabled = 1;
#else
    int enabled = 0;
#endif
    config_get_value(&game_config, GAME_CONFIG_PREFERENCES_KEY, "mobile_start_ui", &enabled);
    return enabled != 0;
}
void mobileStartToggle()
{
    config_set_value(&game_config, GAME_CONFIG_PREFERENCES_KEY, "mobile_start_ui", mobileStartEnabled() ? 0 : 1);
    gconfig_save();
    SDL_Log("M01 starting UI mode=%s", mobileStartEnabled() ? "Mobile" : "Classic");
}
int mobileMainMenu()
{
    int unused = 0;
    return screen(false, nullptr, unused);
}
int mobileSelectCharacter()
{
    Profile profiles[3];
    loadColorTable("color.pal");
    for (int i = 0; i < 3; ++i)
        if (!readProfile(i, profiles[i])) return -1;
    int selected = 0;
    for (;;) {
        int action = screen(true, profiles, selected);
        if (action == -1 || action == 3) return action;
        if (action == 2 || action == 10) {
            // Only explicit TAKE/MODIFY commits a real profile. A swipe never does.
            if (proto_dude_init(paths[selected]) != 0) return -1;
            SDL_Log("M01 committed profile=%d name=%s ST=%d HP=%d", selected, critter_name(obj_dude), stat_level(obj_dude, STAT_STRENGTH), stat_level(obj_dude, STAT_MAXIMUM_HIT_POINTS));
            if (action == 2) return 2;
        } else if (action == 11)
            ResetPlayer();
        loadColorTable("color.pal");
        palette_set_to(cmap);
        // Engine's successful editor route completes selection directly. Do not
        // reload the preset after successful MODIFY, which would discard edits.
        bool cursorWasHidden = mouse_hidden();
        if (cursorWasHidden) mouse_show();
        int result = editor_design(true);
        if (cursorWasHidden) mouse_hide();
        if (result == 0) return 2;
        SDL_Log("M01 character editor cancelled; return to selection");
    }
}
} // namespace fallout
