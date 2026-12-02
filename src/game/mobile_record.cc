// Accepted character record and development presentation. Game rules live in CE.
#include "game/mobile_record.h"
#include "audio_engine.h"
#include "game/critter.h"
#include "game/editor.h"
#include "game/game.h"
#include "game/gsound.h"
#include "game/mobile_canvas.h"
#include "game/object.h"
#include "game/perk.h"
#include "game/skill.h"
#include "game/stat.h"
#include "game/trait.h"
#include <array>
#include <cmath>
#include <fstream>
#include <numeric>
#include <set>

namespace fallout {
namespace {
    using namespace mobile;
    enum Action { None = -1,
        Done = 1,
        Cancel,
        Toggle,
        Print,
        Minus,
        Plus,
        Choose,
        Back,
        Select,
        Apply,
        Discard,
        Health,
        Tab = 20,
        Stat = 100,
        Derived = 120,
        Skill = 200,
        Perk = 300,
        Trait = 400,
        Row = 500 };
    enum Mode { Main,
        Pick,
        TagSkill,
        RemoveTrait,
        AddTrait,
        Confirm,
        DiscardConfirm,
        Notice };
    struct Control {
        int id;
        SDL_FRect r;
        bool enabled;
    };
    struct Scroll {
        SDL_FRect r {};
        float offset = 0, maximum = 0;
        bool horizontal = false;
    };
    const int derivedStats[] = { STAT_ARMOR_CLASS, STAT_MAXIMUM_ACTION_POINTS, STAT_CARRY_WEIGHT, STAT_MELEE_DAMAGE,
        STAT_DAMAGE_RESISTANCE, STAT_POISON_RESISTANCE, STAT_RADIATION_RESISTANCE, STAT_SEQUENCE, STAT_HEALING_RATE, STAT_CRITICAL_CHANCE };
    const char* derivedKeys[] = { "ac", "ap", "carry", "melee", "damage", "poison", "radiation", "sequence", "healing", "critical" };
    const char* abbr[] = { "ST", "PE", "EN", "CH", "IN", "AG", "LK" };
    struct Record {
        Canvas ui;
        MessageList messages {};
        bool loadedMessages = false, editing = false, active = false, moved = false, repeated = false, focused = true;
        int result = -1, tab = 0, skill = 0, detail = Stat, chosen = -1, candidate = -1, tagSkill = -1, loseTrait = -1, newTrait = -1, rowChoice = -1, candidateLose = -1;
        int pressed = None, scrollOwner = -1;
        Mode mode = Main;
        std::array<int, SKILL_COUNT> spent {}, baseline {};
        std::vector<Control> controls;
        std::vector<int> rows;
        std::array<Scroll, 4> scrolls;
        std::set<TouchIdentity> fingers;
        TouchIdentity owner {};
        float startX = 0, startY = 0, startOffset = 0;
        Uint32 downAt = 0, nextRepeat = 0;
        unsigned int cancelGeneration = touch_platform_cancel_generation();
        std::string notice;
        Record()
        {
            loadedMessages = message_init(&messages) && message_load(&messages, (std::string(msg_path) + "editor.msg").c_str());
        }
        ~Record()
        {
            if (loadedMessages) message_exit(&messages);
        }
        std::string msg(int id)
        {
            MessageListItem entry {};
            entry.num = id;
            return loadedMessages && message_search(&messages, &entry) && entry.text ? entry.text : "";
        }
        int points() { return stat_pc_get(PC_STAT_UNSPENT_SKILL_POINTS); }
        bool tagged(int id)
        {
            int tags[4];
            skill_get_tags(tags, 4);
            return std::find(tags, tags + 4, id) != tags + 4;
        }
        bool available(int id)
        {
            int list[PERK_COUNT];
            int n = perk_make_list(list);
            return std::find(list, list + n, id) != list + n;
        }
        bool dirty() { return chosen >= 0 || std::accumulate(spent.begin(), spent.end(), 0) > 0; }
        void cancelGesture()
        {
            active = false;
            pressed = None;
            scrollOwner = -1;
            repeated = false;
        }
        void changeMode(Mode next)
        {
            cancelGesture();
            controls.clear();
            mode = next;
            scrolls[2].offset = 0;
            scrolls[3].offset = 0;
            rowChoice = -1;
        }
        void clip(SDL_FRect r)
        {
            SDL_Rect box { int(r.x), int(r.y), int(r.w), int(r.h) };
            SDL_RenderSetClipRect(gSdlRenderer, &box);
        }
        void add(int id, SDL_FRect r, bool enabled = true)
        {
            if (SDL_RenderIsClipEnabled(gSdlRenderer)) {
                SDL_Rect c;
                SDL_RenderGetClipRect(gSdlRenderer, &c);
                float right = std::min(r.x + r.w, float(c.x + c.w)), bottom = std::min(r.y + r.h, float(c.y + c.h));
                r.x = std::max(r.x, float(c.x));
                r.y = std::max(r.y, float(c.y));
                r.w = right - r.x;
                r.h = bottom - r.y;
            }
            if (r.w > 0 && r.h > 0) controls.push_back({ id, r, enabled });
        }
        void image(const std::string& name, SDL_FRect r)
        {
            auto t = ui.tex(name);
            if (!t) return;
            int w, h;
            SDL_QueryTexture(t, nullptr, nullptr, &w, &h);
            float scale = std::min(r.w / w, r.h / h);
            SDL_FRect dst { r.x + (r.w - w * scale) / 2, r.y + (r.h - h * scale) / 2, w * scale, h * scale };
            SDL_RenderCopyF(gSdlRenderer, t, nullptr, &dst);
        }
        void button(int id, SDL_FRect r, const std::string& label, bool enabled = true, bool terminal = false, float size = 48)
        {
            bool down = active && pressed == id && !moved;
            if (terminal) {
                fill(r, down ? green : SDL_Color { 3, 14, 2, 255 });
                outline(r, enabled ? green : muted, 3);
                ui.fit(label, { r.x + 12, r.y, r.w - 24, r.h }, size, down ? SDL_Color { 0, 0, 0, 255 } : enabled ? green
                                                                                                                  : muted,
                    true);
            } else
                ui.plate(r, label, down, !enabled, size);
            add(id, r, enabled);
        }
        void paragraph(const std::string& text, SDL_FRect r, int scrollIndex, float size, SDL_Color color)
        {
            auto lines = ui.wrap(text, r.w - 10, size);
            auto& s = scrolls[scrollIndex];
            s.r = r;
            s.horizontal = false;
            s.maximum = std::max(0.0f, lines.size() * size * 1.45f - r.h);
            s.offset = std::clamp(s.offset, 0.0f, s.maximum);
            clip(r);
            float y = r.y - s.offset;
            for (auto& l : lines) {
                ui.text(l, r.x, y, size, color);
                y += size * 1.45f;
            }
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        }
        std::string requirements(int id)
        {
            PerkRequirements r {};
            if (!perk_requirements(id, r)) return "";
            std::string s = "LEVEL " + std::to_string(r.minLevel) + " / RANK " + std::to_string(perk_level(id)) + "/" + std::to_string(r.maxRank);
            for (int i = 0; i < 7; ++i)
                if (r.stats[i] > 0) s += " / " + std::string(abbr[i]) + " " + std::to_string(r.stats[i]);
            if (r.skill >= 0) s += " / " + std::string(skill_name(r.skill)) + " " + std::to_string(r.skillLevel) + "%";
            return s;
        }
        void describe(int id, std::string& title, std::string& copy, std::string& art)
        {
            if (id >= Stat && id < Stat + 7) {
                int n = id - Stat;
                title = stat_name(n);
                copy = stat_description(n);
                art = "m02/detail-stats-" + std::to_string(n);
            } else if (id >= Derived && id < Derived + 10) {
                int n = id - Derived;
                title = stat_name(derivedStats[n]);
                copy = stat_description(derivedStats[n]);
                art = "m03/detail-" + std::string(derivedKeys[n]);
            } else if (id >= Skill && id < Skill + SKILL_COUNT) {
                int n = id - Skill;
                title = skill_name(n);
                copy = skill_description(n);
                art = "m02/detail-skills-" + std::to_string(n);
            } else if (id >= Perk && id < Perk + PERK_COUNT) {
                int n = id - Perk;
                title = perk_name(n);
                copy = perk_description(n);
                art = "m03/perk-detail-" + std::to_string(n);
            } else if (id >= Trait && id < Trait + TRAIT_COUNT) {
                int n = id - Trait;
                title = trait_name(n);
                copy = trait_description(n);
                art = "m02/detail-traits-" + std::to_string(n);
            } else {
                int n = std::clamp(id - Tab, 0, 2);
                title = msg(124 + n);
                copy = msg(127 + n);
                art = "m03/detail-" + std::string(n == 0 ? "perks" : n == 1 ? "karma"
                                                                            : "kills");
            }
        }
        void details()
        {
            ui.tile("paper", { 958, 126, 639, 384 }, 639, 384);
            std::string title, copy, art;
            describe(detail, title, copy, art);
            ui.heading(title, { 967, 127, 605, 66 }, 54, ink, false);
            fill({ 971, 205, 606, 2 }, ink);
            paragraph(copy, { 973, 228, 352, 262 }, 1, 28, ink);
            image(art, { 1340, 220, 247, 285 });
        }
        void skills()
        {
            ui.heading("SKILLS", { 1657, 22, 337, 66 }, 58);
            ui.heading("SKILL POINTS", { 2023, 25, 357, 58 }, 40);
            ui.number({ 2418, 24, 88, 66 }, two(points()));
            add(Toggle, { 2003, 12, 514, 84 });
            for (int i = 0; i < SKILL_COUNT; ++i) {
                SDL_FRect r = i < 16 ? SDL_FRect { 1708.f + (i % 4) * 183, 108.f + (i / 4) * 178, 177, 172 } : SDL_FRect { 1708.f + (i - 16) * 366, 820, 360, 181 };
                bool selected = editing && i == skill;
                ui.draw("m02/tags-" + std::to_string(i) + (selected ? "-on" : "-off"), r);
                // The selected FRM has a black backing strip behind the percentage.
                ui.fit(std::to_string(skill_level(obj_dude, i)) + "%", { r.x + 8, r.y + r.h - 45, r.w - 16, 36 }, 35, green, true);
                if (tagged(i)) ui.text("T", r.x + 9, r.y + 5, 24, selected ? SDL_Color { 0, 0, 0, 255 } : green);
                if (spent[i]) ui.fit("+" + std::to_string(spent[i]), { r.x + r.w - 58, r.y + 5, 50, 28 }, 24, selected ? SDL_Color { 0, 0, 0, 255 } : gold, true);
                if (detail == Skill + i) outline(r, gold, 3);
                add(Skill + i, r);
            }
        }
        void mainView()
        {
            ui.draw("m03/record-chassis", { 0, 0, W, H });
            ui.heading(critter_name(obj_dude), { 20, 12, 520, 88 }, 70);
            ui.fit("AGE " + std::to_string(stat_level(obj_dude, STAT_AGE)) + " / " + (stat_level(obj_dude, STAT_GENDER) ? "FEMALE" : "MALE"), { 564, 22, 338, 70 }, 28, gold, true);
            button(Toggle, { 945, 12, 655, 86 }, editing ? "LEVEL " + std::to_string(stat_pc_get(PC_STAT_LEVEL)) + " / VIEW RECORD" : "LEVEL " + std::to_string(stat_pc_get(PC_STAT_LEVEL)) + " / DEVELOP", true, false, 38);
            ui.heading("DERIVED STATS", { 574, 132, 326, 56 }, 43);
            for (int i = 0; i < 7; ++i) {
                SDL_FRect r { 32, 136.f + i * 81, 483, 77 };
                int value = stat_level(obj_dude, i);
                ui.heading(abbr[i], { r.x, r.y, 90, r.h }, 56);
                ui.number({ r.x + 102, r.y + 3, 110, 70 }, two(value));
                ui.fit(stat_level_description(std::clamp(value, 1, 10)), { r.x + 239, r.y, 233, r.h }, 27);
                if (detail == Stat + i) outline(r, gold, 2);
                add(Stat + i, r);
            }
            for (int i = 0; i < 10; ++i) {
                int st = derivedStats[i];
                SDL_FRect r { 572, 198.f + i * 49, 331, 45 };
                ui.fit(stat_name(st), { r.x, r.y, 247, 45 }, 24);
                std::string v = std::to_string(stat_level(obj_dude, st)) + (st >= 24 || st == 15 ? "%" : "");
                ui.fit(v, { r.x + 250, r.y, 80, 45 }, 25, green, true);
                if (detail == Derived + i) outline(r, gold, 2);
                add(Derived + i, r);
            }
            details();
            skills();
            ui.fit("HIT POINTS " + std::to_string(critter_get_hits(obj_dude)) + " / " + std::to_string(stat_level(obj_dude, STAT_MAXIMUM_HIT_POINTS)), { 960, 554, 630, 58 }, 33);
            std::string condition = "POISON " + std::to_string(critter_get_poison(obj_dude)) + " / RADIATION " + std::to_string(critter_get_rads(obj_dude));
            if (critter_is_crippled(obj_dude)) condition += " / INJURED";
            ui.fit(condition, { 960, 616, 630, 43 }, 24);
            add(Health, { 960, 554, 630, 110 });
            int next = stat_pc_min_exp();
            ui.fit("EXP " + std::to_string(stat_pc_get(PC_STAT_EXPERIENCE)) + " / NEXT " + (next < 0 ? std::string("MAX") : std::to_string(next)), { 960, 671, 630, 39 }, 25, muted);
            if (editing)
                allocation();
            else
                recordTabs();
            bool development = editing || dirty();
            button(development ? Done : Print, { 1644, 1054, 431, 108 }, development ? "DONE" : "PRINT", true, false, 67);
            button(development ? Cancel : Done, { 2090, 1054, 447, 108 }, development ? "CANCEL" : "DONE", true, false, 67);
        }
        void allocation()
        {
            ui.heading(skill_name(skill), { 40, 764, 840, 75 }, 61, green, false);
            ui.fit(tagged(skill) ? "TAG SKILL / ALLOCATE SKILL POINTS" : "ALLOCATE SKILL POINTS", { 50, 851, 842, 48 }, 29, muted);
            ui.fit("BASE " + std::to_string(baseline[skill]) + "%", { 50, 949, 290, 68 }, 36, muted);
            fill({ 360, 930, 220, 140 }, { 3, 14, 2, 255 });
            outline({ 360, 930, 220, 140 }, green, 3);
            ui.fit(std::to_string(skill_level(obj_dude, skill)) + "%", { 370, 930, 200, 140 }, 51, green, true);
            button(Minus, { 600, 930, 140, 140 }, "-", spent[skill] > 0, true, 72);
            button(Plus, { 760, 930, 140, 140 }, "+", points() > 0 && skill_level(obj_dude, skill) < 200, true, 65);
            ui.fit(std::to_string(spent[skill]) + " POINTS ALLOCATED TO THIS SKILL", { 50, 1092, 842, 43 }, 27, muted);
            bool pending = editorHasPendingPerk();
            ui.heading(pending ? "PERK AVAILABLE" : "PERKS", { 968, 772, 595, 70 }, 51, green, false);
            ui.fit(chosen >= 0 ? perk_name(chosen) : pending ? "Choose now or keep it for later"
                                                             : "No new perk available",
                { 968, 859, 595, 65 }, 28, muted);
            button(Choose, { 968, 930, 595, 140 }, chosen >= 0 ? "CHANGE PERK" : "CHOOSE PERK", pending, true, 36);
        }
        void recordTabs()
        {
            for (int i = 0; i < 3; ++i) {
                button(Tab + i, { 32.f + i * 522, 756, 510, 98 }, i == 0 ? "PERKS" : i == 1 ? "KARMA"
                                                                                            : "KILLS",
                    true, false, 65);
                if (tab == i) outline({ 32.f + i * 522, 756, 510, 98 }, gold, 3);
            }
            fill({ 32, 874, 1560, 275 }, { 3, 14, 2, 255 });
            auto& s = scrolls[0];
            if (tab == 0) {
                ui.text("PERKS", 50, 886, 26, muted);
                ui.text("TRAITS", 862, 886, 26, muted);
                std::vector<int> acquired;
                for (int p = 0; p < PERK_COUNT; ++p)
                    if (perk_level(p) > 0) acquired.push_back(p);
                s.r = { 50, 922, 754, 220 };
                s.horizontal = true;
                s.maximum = std::max(0.f, float(acquired.size() * 366 - 18) - s.r.w);
                s.offset = std::clamp(s.offset, 0.f, s.maximum);
                clip(s.r);
                if (acquired.empty()) ui.text("No perks yet.", 64, 994, 29, muted);
                for (size_t n = 0; n < acquired.size(); ++n) {
                    int p = acquired[n];
                    SDL_FRect r { 50 + 366.f * n - s.offset, 925, 348, 210 };
                    outline(r, green, 2);
                    image("m03/perk-" + std::to_string(p), { r.x + 75, r.y + 10, 198, 136 });
                    ui.fit(perk_name(p), { r.x + 9, r.y + 146, r.w - 18, 31 }, 27, green, true);
                    ui.fit("RANK " + std::to_string(perk_level(p)), { r.x + 9, r.y + 179, r.w - 18, 26 }, 21, muted, true);
                    add(Perk + p, r);
                }
                SDL_RenderSetClipRect(gSdlRenderer, nullptr);
                int traits[2];
                trait_get(&traits[0], &traits[1]);
                for (int i = 0; i < 2; ++i) {
                    SDL_FRect r { 862.f + i * 348, 925, 324, 210 };
                    if (traits[i] >= 0) {
                        outline(r, green, 2);
                        image("m02/traits-" + std::to_string(traits[i]) + "-off", { r.x + 77, r.y + 8, 170, 146 });
                        ui.fit(trait_name(traits[i]), { r.x + 6, r.y + 162, 312, 37 }, 27, green, true);
                        add(Trait + traits[i], r);
                    } else
                        ui.fit("NO TRAIT", { r.x, r.y + 85, 324, 38 }, 28, muted, true);
                }
            } else {
                std::vector<std::string> lines;
                if (tab == 1) {
                    lines.push_back(msg(1000) + "  " + std::to_string(game_get_global_var(GVAR_PLAYER_REPUATION)));
                    const int vars[] = { GVAR_BERSERKER_REPUTATION, GVAR_CHAMPION_REPUTATION, GVAR_CHILDKILLER_REPUATION, GVAR_NUKA_COLA_ADDICT, GVAR_BUFF_OUT_ADDICT, GVAR_MENTATS_ADDICT, GVAR_PSYCHO_ADDICT, GVAR_RADAWAY_ADDICT, GVAR_ALCOHOL_ADDICT };
                    for (int i = 0; i < 9; ++i)
                        if (game_get_global_var(vars[i])) lines.push_back(msg(1001 + i));
                } else {
                    for (int i = 0; i < KILL_TYPE_COUNT; ++i)
                        if (critter_kill_count(i) > 0) lines.push_back(std::string(critter_kill_name(i)) + "  " + std::to_string(critter_kill_count(i)));
                    std::sort(lines.begin(), lines.end());
                    if (lines.empty()) lines.push_back("No kills recorded.");
                }
                s.r = { 54, 889, 1514, 242 };
                s.horizontal = false;
                s.maximum = std::max(0.f, lines.size() * 60.f - 242);
                s.offset = std::clamp(s.offset, 0.f, s.maximum);
                clip(s.r);
                float y = s.r.y - s.offset;
                for (auto& l : lines) {
                    ui.text(l, 60, y, 32);
                    y += 60;
                }
                SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            }
        }
        void makeRows()
        {
            rows.clear();
            if (mode == Pick) {
                for (int p = 0; p < PERK_COUNT; ++p) {
                    PerkRequirements r {};
                    if (perk_requirements(p, r) && r.maxRank > 0) rows.push_back(p);
                }
                std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) {if(available(a)!=available(b))return available(a)>available(b);return std::string(perk_name(a))<perk_name(b); });
            } else if (mode == TagSkill) {
                for (int i = 0; i < SKILL_COUNT; ++i)
                    if (!tagged(i)) rows.push_back(i);
            } else {
                int t[2];
                trait_get(&t[0], &t[1]);
                if (mode == RemoveTrait) {
                    for (int i : t)
                        if (i >= 0) rows.push_back(i);
                } else
                    for (int i = 0; i < TRAIT_COUNT; ++i)
                        if (i != t[0] && i != t[1]) rows.push_back(i);
            }
            if (!rows.empty()) rowChoice = rows[0];
            if (mode == Pick && chosen >= 0) rowChoice = chosen;
        }
        void modal()
        {
            controls.clear();
            SDL_SetRenderDrawBlendMode(gSdlRenderer, SDL_BLENDMODE_BLEND);
            fill({ 0, 0, W, H }, { 0, 0, 0, 177 });
            SDL_SetRenderDrawBlendMode(gSdlRenderer, SDL_BLENDMODE_NONE);
            SDL_FRect box { 432, 130, 1692, 940 };
            ui.tile("metal-tile", box, 240, 240);
            ui.frame("panel-frame", box, 12, 20);
            std::string title = mode == Pick ? "PICK A PERK" : mode == TagSkill ? "TAG! / CHOOSE A SKILL"
                : mode == RemoveTrait                                           ? "MUTATE! / REMOVE A TRAIT"
                : mode == AddTrait                                              ? "MUTATE! / ADD A TRAIT"
                : mode == Confirm                                               ? "CONFIRM DEVELOPMENT"
                : mode == DiscardConfirm                                        ? "DISCARD CHANGES?"
                                                                                : "CHARACTER RECORD";
            ui.heading(title, { 474, 156, 1608, 88 }, 62);
            bool list = mode == Pick || mode == TagSkill || mode == RemoveTrait || mode == AddTrait;
            if (list) {
                auto& s = scrolls[2];
                s.r = { 478, 270, 666, 640 };
                s.horizontal = false;
                s.maximum = std::max(0.f, rows.size() * 132.f - 640);
                s.offset = std::clamp(s.offset, 0.f, s.maximum);
                fill(s.r, { 3, 14, 2, 255 });
                clip(s.r);
                for (size_t i = 0; i < rows.size(); ++i) {
                    int id = rows[i];
                    SDL_FRect r { 490, 278 + i * 132.f - s.offset, 638, 120 };
                    bool can = mode != Pick || available(id), sel = id == rowChoice;
                    fill(r, sel ? SDL_Color { 23, 50, 12, 255 } : SDL_Color { 5, 19, 4, 255 });
                    outline(r, sel ? green : SDL_Color { 68, 96, 46, 255 }, sel ? 3 : 1);
                    if (mode == Pick)
                        image("m03/perk-" + std::to_string(id), { r.x + 12, r.y + 8, 106, 98 });
                    else
                        image("m02/" + std::string(mode == TagSkill ? "tags-" : "traits-") + std::to_string(id) + "-off", { r.x + 12, r.y + 8, 106, 98 });
                    std::string name = mode == Pick ? perk_name(id) : mode == TagSkill ? skill_name(id)
                                                                                       : trait_name(id);
                    ui.fit(name, { r.x + 132, r.y + 15, 485, 45 }, 32, can ? green : muted);
                    ui.fit(mode == Pick ? (can ? "AVAILABLE" : perk_level(id) > 0 ? "RANK LIMIT / REQUIREMENTS"
                                                                                  : "LOCKED")
                                        : "SELECT",
                        { r.x + 132, r.y + 68, 485, 32 }, 24, muted);
                    add(Row + id, r);
                }
                SDL_RenderSetClipRect(gSdlRenderer, nullptr);
                ui.tile("paper", { 1174, 270, 900, 640 }, 900, 640);
                if (rowChoice >= 0) {
                    std::string name, copy, art;
                    describe((mode == Pick ? Perk : mode == TagSkill ? Skill
                                                                     : Trait)
                            + rowChoice,
                        name, copy, art);
                    ui.heading(name, { 1204, 287, 830, 68 }, 62, ink, false);
                    ui.fit(mode == Pick ? requirements(rowChoice) : mode == TagSkill ? "FOURTH TAG SKILL"
                                                                                     : "OPTIONAL TRAIT",
                        { 1204, 374, 830, 50 }, 23, ink);
                    paragraph(copy, { 1204, 447, 470, 413 }, 3, 31, ink);
                    image(art, { 1702, 475, 335, 333 });
                }
                button(Back, { 478, 954, 700, 82 }, mode == Pick ? "LATER" : "BACK", true, false, 55);
                button(Select, { 1212, 954, 862, 82 }, "SELECT", rowChoice >= 0 && (mode != Pick || available(rowChoice)), false, 55);
            } else {
                std::string text;
                if (mode == DiscardConfirm)
                    text = "Discard skill point assignments and the selected perk? Your character will return to the state before this screen was opened.";
                else if (mode == Notice)
                    text = notice;
                else {
                    for (int i = 0; i < SKILL_COUNT; ++i)
                        if (spent[i]) text += std::string(skill_name(i)) + ": " + std::to_string(baseline[i]) + "% > " + std::to_string(skill_level(obj_dude, i)) + "% (" + std::to_string(spent[i]) + " points). ";
                    text += "Unspent points kept: " + std::to_string(points()) + ". ";
                    text += chosen >= 0 ? "Perk: " + std::string(perk_name(chosen)) + ". " : "Perk choice kept for later. ";
                    if (chosen == PERK_TAG) text += "Tag skill: " + std::string(skill_name(tagSkill)) + ".";
                    if (chosen == PERK_MUTATE) text += "Trait: " + std::string(loseTrait < 0 ? "None" : trait_name(loseTrait)) + " > " + trait_name(newTrait) + ".";
                    if (chosen == PERK_EDUCATED) text += "Educated applies its original bonus on confirmation.";
                }
                fill({ 478, 270, 1596, 640 }, { 3, 14, 2, 255 });
                paragraph(text, { 518, 310, 1516, 560 }, 2, 37, green);
                button(Back, { 478, 954, 700, 82 }, mode == DiscardConfirm ? "KEEP EDITING" : mode == Notice ? "DONE"
                                                                                                             : "BACK",
                    true, false, 53);
                if (mode != Notice) button(mode == Confirm ? Apply : Discard, { 1212, 954, 862, 82 }, mode == Confirm ? "APPLY" : "DISCARD", true, false, 55);
            }
        }
        bool adjust(int id)
        {
            if (!editing || mode != Main) return false;
            int before = skill_level(obj_dude, skill), rc = -1;
            if (id == Plus && points() > 0 && before < 200) rc = skill_inc_point(obj_dude, skill);
            if (id == Minus && spent[skill] > 0 && points() < 99) rc = skill_dec_point(obj_dude, skill);
            if (rc != 0) return false;
            spent[skill] += id == Plus ? 1 : -1;
            if (chosen >= 0 && !available(chosen)) {
                chosen = -1;
                tagSkill = newTrait = loseTrait = -1;
            }
            gsound_play_sfx_file("ib1p1xx1");
            SDL_Log("M03 step skill=%d delta=%d value=%d points=%d spent=%d", skill, id == Plus ? 1 : -1, skill_level(obj_dude, skill), points(), spent[skill]);
            return true;
        }
        void activate(int id)
        {
            if (id == Back) {
                if (mode == Pick || mode == Confirm || mode == DiscardConfirm || mode == Notice)
                    changeMode(Main);
                else {
                    changeMode(Pick);
                    makeRows();
                }
            } else if (id == Cancel) {
                if (dirty())
                    changeMode(DiscardConfirm);
                else
                    result = 1;
            } else if (id == Done) {
                if (dirty())
                    changeMode(Confirm);
                else
                    result = 0;
            } else if (id == Toggle) {
                editing = !editing;
                scrolls[0].offset = 0;
            } else if (id >= Tab && id < Tab + 3) {
                tab = id - Tab;
                detail = id;
                scrolls[0].offset = 0;
                scrolls[1].offset = 0;
            } else if (id == Choose) {
                if (editorHasPendingPerk()) {
                    changeMode(Pick);
                    makeRows();
                }
            } else if (id >= Row) {
                rowChoice = id - Row;
                scrolls[3].offset = 0;
            } else if (id == Select) {
                if (mode == Pick && available(rowChoice)) {
                    candidate = rowChoice;
                    if (candidate == PERK_TAG) {
                        changeMode(TagSkill);
                        makeRows();
                    } else if (candidate == PERK_MUTATE) {
                        int t[2];
                        trait_get(&t[0], &t[1]);
                        candidateLose = -1;
                        changeMode(t[0] >= 0 || t[1] >= 0 ? RemoveTrait : AddTrait);
                        makeRows();
                    } else {
                        chosen = candidate;
                        tagSkill = newTrait = loseTrait = -1;
                        changeMode(Main);
                    }
                } else if (mode == TagSkill) {
                    tagSkill = rowChoice;
                    chosen = candidate;
                    changeMode(Main);
                } else if (mode == RemoveTrait) {
                    candidateLose = rowChoice;
                    changeMode(AddTrait);
                    makeRows();
                } else if (mode == AddTrait) {
                    newTrait = rowChoice;
                    loseTrait = candidateLose;
                    chosen = candidate;
                    changeMode(Main);
                }
            } else if (id == Discard)
                result = 1;
            else if (id == Apply) {
                if (chosen < 0 || editorApplyPendingPerk(chosen, tagSkill, loseTrait, newTrait)) {
                    SDL_Log("M03 apply perk=%d tag=%d removed=%d added=%d points=%d", chosen, tagSkill, loseTrait, newTrait, points());
                    result = 0;
                } else {
                    notice = "This perk is no longer available. Review its requirements and choose again.";
                    chosen = -1;
                    changeMode(Notice);
                }
            } else if (id == Health) {
                notice = "Hit Points: " + std::to_string(critter_get_hits(obj_dude)) + " / " + std::to_string(stat_level(obj_dude, STAT_MAXIMUM_HIT_POINTS)) + ". Poison: " + std::to_string(critter_get_poison(obj_dude)) + ". Radiation: " + std::to_string(critter_get_rads(obj_dude)) + ". ";
                int flags = obj_dude->data.critter.combat.results;
                const int masks[] = { DAM_BLIND, DAM_CRIP_ARM_LEFT, DAM_CRIP_ARM_RIGHT, DAM_CRIP_LEG_LEFT, DAM_CRIP_LEG_RIGHT };
                const char* names[] = { "Eye damage. ", "Crippled left arm. ", "Crippled right arm. ", "Crippled left leg. ", "Crippled right leg. " };
                for (int i = 0; i < 5; ++i)
                    if (flags & masks[i]) notice += names[i];
                if (!(flags & DAM_CRIP)) notice += "No crippled limbs or eye damage.";
                changeMode(Notice);
            } else if (id == Print) {
                std::ofstream file("character-record.txt", std::ios::trunc);
                file << critter_name(obj_dude) << "\nLevel " << stat_pc_get(PC_STAT_LEVEL) << "\n";
                for (int i = 0; i < 7; ++i)
                    file << stat_name(i) << ": " << stat_level(obj_dude, i) << "\n";
                for (int i = 0; i < SKILL_COUNT; ++i)
                    file << skill_name(i) << ": " << skill_level(obj_dude, i) << "%\n";
                for (int i = 0; i < PERK_COUNT; ++i)
                    if (perk_level(i)) file << perk_name(i) << ": " << perk_level(i) << "\n";
                file.flush();
                notice = file ? "Character record saved to character-record.txt in the game's private folder." : "The character record could not be saved.";
                changeMode(Notice);
            } else if (id >= Stat && id < Row) {
                detail = id;
                scrolls[1].offset = 0;
                if (id >= Skill && id < Skill + SKILL_COUNT) skill = id - Skill;
            }
        }
        void render()
        {
            controls.clear();
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            SDL_SetRenderDrawColor(gSdlRenderer, 0, 0, 0, 255);
            SDL_RenderClear(gSdlRenderer);
            mainView();
            if (mode != Main) modal();
            SDL_RenderPresent(gSdlRenderer);
        }
        void motion(float x, float y)
        {
            if (!active) return;
            if (std::hypot(x - startX, y - startY) > touch_slop(W, H)) moved = true;
            if (moved) {
                pressed = None;
                if (scrollOwner >= 0) {
                    auto& s = scrolls[scrollOwner];
                    s.offset = std::clamp(startOffset + (s.horizontal ? startX - x : startY - y), 0.f, s.maximum);
                }
            } else if (pressed != None) {
                auto c = std::find_if(controls.begin(), controls.end(), [&](const Control& v) { return v.id == pressed; });
                if (c == controls.end() || !inside(c->r, x, y)) {
                    pressed = None;
                    moved = true;
                }
            }
        }
        int run()
        {
            if (!loadedMessages || ui.advances[0] <= 0 || ui.headingWidths[0] <= 0) return -1;
            for (auto n : { "m03/record-chassis", "font", "m02/heading", "m02/paper", "m02/panel-frame", "m02/metal-tile", "m02/plate-off", "m02/plate-on", "m02/plate-off-tile", "m02/plate-on-tile" })
                if (!ui.tex(n)) return -1;
            for (int i = 0; i < PERK_COUNT; ++i)
                if (!ui.tex("m03/perk-" + std::to_string(i)) || !ui.tex("m03/perk-detail-" + std::to_string(i))) return -1;
            editorGrantLevelAwards();
            stat_recalc_derived(obj_dude);
            for (int i = 0; i < SKILL_COUNT; ++i)
                baseline[i] = skill_level(obj_dude, i);
            editing = points() > 0 || editorHasPendingPerk();
            if (editing) detail = Skill;
            SDL_Log("M03 enter level=%d points=%d pendingPerk=%d", stat_pc_get(PC_STAT_LEVEL), points(), editorHasPendingPerk());
            render();
            while (result < 0) {
                auto sync = [&]() {auto n=touch_platform_cancel_generation();if(n!=cancelGeneration){cancelGeneration=n;cancelGesture();fingers.clear();} };
                sync();
                SDL_Event e;
                while (SDL_PollEvent(&e)) {
                touch_process_platform_event(&e);
                    sync();
                    if (e.type == SDL_QUIT) {
                        result = 1;
                        break;
                    }
                    if (e.type == SDL_APP_WILLENTERBACKGROUND || (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST)) {
                        cancelGesture();
                        fingers.clear();
                        focused = false;
                        audioEnginePause();
                    }
                    if (e.type == SDL_APP_DIDENTERFOREGROUND || (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)) {
                        cancelGesture();
                        focused = true;
                        audioEngineResume();
                    }
                    if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                        cancelGesture();
                        SDL_RenderSetLogicalSize(gSdlRenderer, int(W), int(H));
                    }
                    if (!focused) continue;
                    if (e.type == SDL_KEYDOWN && !e.key.repeat) {
                        if (e.key.keysym.sym == SDLK_ESCAPE || e.key.keysym.sym == SDLK_AC_BACK) {
                            cancelGesture();
                            activate(mode == Main ? Cancel : Back);
                        } else if (e.key.keysym.sym == SDLK_RETURN && mode == Main) {
                            cancelGesture();
                            activate(Done);
                        }
                        controls.clear();
                        continue;
                    }
                    bool down = e.type == SDL_FINGERDOWN, up = e.type == SDL_FINGERUP, move = e.type == SDL_FINGERMOTION;
                    if (!down && !up && !move) continue;
                    float x = e.tfinger.x * W, y = e.tfinger.y * H;
                    if (down) {
                        fingers.insert(touch_identity(e.tfinger));
                        if (fingers.size() != 1) {
                            cancelGesture();
                            continue;
                        }
                        owner = touch_identity(e.tfinger);
                        active = true;
                        moved = false;
                        repeated = false;
                        pressed = None;
                        startX = x;
                        startY = y;
                        downAt = SDL_GetTicks();
                        nextRepeat = downAt + 450;
                        scrollOwner = -1;
                        for (int i = 0; i < 4; ++i)
                            if ((mode == Main ? i < 2 : i >= 2) && inside(scrolls[i].r, x, y)) {
                                scrollOwner = i;
                                startOffset = scrolls[i].offset;
                                break;
                            }
                        for (auto& c : controls)
                            if (c.enabled && inside(c.r, x, y)) {
                                pressed = c.id;
                                break;
                            }
                        if (pressed != None && pressed != Plus && pressed != Minus) gsound_play_sfx_file("ib1p1xx1");
                    } else if (move) {
                        if (touch_identity(e.tfinger) == owner) motion(x, y);
                    } else {
                        if (active && touch_identity(e.tfinger) == owner) {
                            motion(x, y);
                            int id = pressed;
                            bool tap = !moved && id != None;
                            if (tap) {
                                if (id == Plus || id == Minus) {
                                    if (!repeated) adjust(id);
                                } else {
                                    gsound_play_sfx_file("ib1lu1x1");
                                    activate(id);
                                    controls.clear();
                                }
                            }
                            cancelGesture();
                        }
                        fingers.erase(touch_identity(e.tfinger));
                    }
                }
                Uint32 now = SDL_GetTicks();
                if (focused && active && !moved && (pressed == Plus || pressed == Minus) && now >= nextRepeat) {
                    repeated = true;
                    if (!adjust(pressed)) pressed = None;
                    float hz = std::min(12.f, 3.f + (now - downAt - 450) * .002f);
                    nextRepeat = now + Uint32(1000 / hz);
                }
                if (focused && result < 0) render();
                soundUpdate();
                SDL_Delay(focused ? 16 : 40);
            }
            cancelGesture();
            return result;
        }
    };
}
int mobileCharacterRecord()
{
    Record r;
    return r.run();
}
}
