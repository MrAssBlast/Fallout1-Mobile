// Native creation presentation. All character arithmetic remains in CE stat/skill/trait.
#include "game/mobile_creation.h"
#include "audio_engine.h"
#include "game/critter.h"
#include "game/editor.h"
#include "game/gsound.h"
#include "game/mobile_canvas.h"
#include "game/object.h"
#include "game/proto.h"
#include "game/skill.h"
#include "game/stat.h"
#include "game/trait.h"
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>

namespace fallout {
namespace {
    using mobile::H;
    using mobile::W;
    using namespace mobile;
    struct CharacterFile {
        CritterProtoData data {};
        char name[DUDE_NAME_MAX_LENGTH + 1] {};
        int tags[NUM_TAGGED_SKILLS] {}, traits[2] {}, points = 0;
    };
    bool readCharacter(const std::string& path, CharacterFile& out)
    {
        // Private character files live outside the configured patch directory.
        // Register the basename in the original negative-lookup filter on every
        // read, including a cold launch and files renamed from a temporary GCD.
        // This only permits a disk lookup; fopen and full validation still apply.
        db_add_hash_entry(std::filesystem::path(path).filename().string().c_str(), '/');
        DB_FILE* f = db_fopen(("@" + path).c_str(), "rb");
        if (!f) return false;
        bool ok = critter_read_data(f, &out.data) == 0
            && db_fread(out.name, DUDE_NAME_MAX_LENGTH, 1, f) == 1
            && db_freadIntCount(f, out.tags, NUM_TAGGED_SKILLS) == 0
            && db_freadIntCount(f, out.traits, 2) == 0 && db_freadInt(f, &out.points) == 0;
        db_fclose(f);
        if (!ok || !std::memchr(out.name, 0, DUDE_NAME_MAX_LENGTH) || out.points < 0 || out.points > 33) return false;
        int total = out.points;
        for (int i = 0; i < 7; i++) {
            if (out.data.baseStats[i] < 1 || out.data.baseStats[i] > 10) return false;
            total += out.data.baseStats[i];
        }
        if (total != 40 || out.data.baseStats[STAT_AGE] < 16 || out.data.baseStats[STAT_AGE] > 35
            || out.data.baseStats[STAT_GENDER] < 0 || out.data.baseStats[STAT_GENDER] > 1) return false;
        for (int n : out.data.bonusStats)
            if (n < -10000 || n > 10000) return false;
        std::set<int> unique;
        for (int t : out.tags) {
            if (t < -1 || t >= SKILL_COUNT || (t >= 0 && !unique.insert(t).second)) return false;
        }
        if (unique.size() > 3) return false;
        unique.clear();
        for (int t : out.traits) {
            if (t < -1 || t >= TRAIT_COUNT || (t >= 0 && !unique.insert(t).second)) return false;
        }
        return true;
    }
    std::string safeStem(const std::string& input)
    {
        std::string s;
        for (unsigned char c : input) {
            if (s.size() == 8) break;
            if (c >= 'a' && c <= 'z') c -= 32;
            if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-') s += char(c);
        }
        return s;
    }
    int tagCount()
    {
        int tags[NUM_TAGGED_SKILLS];
        skill_get_tags(tags, NUM_TAGGED_SKILLS);
        return int(std::count_if(tags, tags + NUM_TAGGED_SKILLS, [](int t) { return t >= 0; }));
    }
    int traitCount()
    {
        int a, b;
        trait_get(&a, &b);
        return (a >= 0) + (b >= 0);
    }
    void changed(const char* action)
    {
        stat_recalc_derived(obj_dude);
        // Creation has no damage state; its preview and committed HP match Classic.
        critter_adjust_hits(obj_dude, 1000);
        SDL_Log("M02 %s ST=%d PE=%d HP=%d skill0=%d tags=%d traits=%d points=%d", action,
            stat_level(obj_dude, 0), stat_level(obj_dude, 1), critter_get_hits(obj_dude), skill_level(obj_dude, 0), tagCount(), traitCount(), character_points);
    }
    enum Mode { Main,
        Name,
        Age,
        Sex,
        Options,
        Save,
        Load,
        Erase,
        Replace,
        LoadConfirm,
        CancelConfirm,
        Notice };
    enum Action { NameButton = 1,
        AgeButton,
        SexButton,
        OptionsButton,
        DoneButton,
        CancelButton,
        ModalBack,
        ModalDone,
        AgeMinus,
        AgePlus,
        Male,
        Female,
        SaveButton,
        LoadButton,
        PrintButton,
        EraseButton,
        ConfirmYes,
        InputField };
    constexpr int StatPlus = 100, StatMinus = 110, StatInfo = 120, Tag = 200, Trait = 300, File = 400;
    struct Control {
        int id;
        SDL_FRect r;
        std::string label;
        bool disabled = false;
        bool repeat = false;
    };
    struct Creation {
        Canvas ui;
        Mode mode = Main, noticeBack = Main;
        std::vector<Control> controls;
        int inspectedKind = 0, inspected = 0, age = 25, sex = 0, pressed = -1, result = -1, selectedFile = -1;
        std::vector<std::string> files;
        CharacterFile preview {};
        bool previewValid = false, focused = true, active = false, moved = false, selectText = false, held = false, editingText = false;
        float startX = 0, startY = 0, scroll = 0, descriptionScroll = 0, startScroll = 0, startDescriptionScroll = 0;
        TouchIdentity owner {};
        std::set<TouchIdentity> fingers;
        Uint32 downAt = 0, nextRepeat = 0;
        unsigned int cancelGeneration = touch_platform_cancel_generation();
        std::string input, notice, fileToLoad;
        SDL_FRect panel { 630, 180, 1296, 810 }, listRect { 684, 365, 600, 330 }, textRect { 700, 450, 1156, 110 };
        void cancelGesture()
        {
            active = false;
            pressed = -1;
            held = false;
            moved = false;
        }
        void enter(Mode m)
        {
            SDL_StopTextInput();
            editingText = false;
            mode = m;
            cancelGesture();
            descriptionScroll = 0;
            if (m == Name) textRect = { 700, 450, 1156, 110 };
            SDL_Log("M02 modal=%d", int(m));
        }
        void beginText()
        {
            int x, y, right, bottom;
            SDL_RenderLogicalToWindow(gSdlRenderer, textRect.x, textRect.y, &x, &y);
            SDL_RenderLogicalToWindow(gSdlRenderer, textRect.x + textRect.w, textRect.y + textRect.h, &right, &bottom);
            SDL_Rect r { x, y, right - x, bottom - y };
            SDL_SetTextInputRect(&r);
            SDL_StartTextInput();
            selectText = true;
            editingText = true;
        }
        void fail(const std::string& text, Mode back = Main)
        {
            notice = text;
            noticeBack = back;
            enter(Notice);
            gsound_play_sfx_file("iisxxxx1");
        }
        void refreshFiles()
        {
            files.clear();
            selectedFile = -1;
            scroll = 0;
            previewValid = false;
            std::error_code ec;
            std::filesystem::create_directories("characters", ec);
            if (ec) {
                fail("Unable to open character files.", Options);
                return;
            }
            for (const auto& e : std::filesystem::directory_iterator("characters", ec)) {
                auto ext = e.path().extension().string();
                if ((ext == ".GCD" || ext == ".gcd") && e.is_regular_file()) files.push_back(e.path().filename().string());
            }
            std::sort(files.begin(), files.end());
        }
        void showFiles(Mode m)
        {
            enter(m);
            input = safeStem(critter_name(obj_dude));
            refreshFiles();
        }
        bool adjust(int id)
        {
            if (id == AgePlus || id == AgeMinus) {
                int v = std::clamp(age + (id == AgePlus ? 1 : -1), 16, 35);
                if (v == age) return false;
                age = v;
                int rc = gsound_play_sfx_file("ib2p1xx1");
                SDL_Log("M02 age-step value=%d resource=ib2p1xx1 result=%d", age, rc);
                return true;
            }
            int s = id >= StatMinus ? id - StatMinus : id - StatPlus;
            bool plus = id < StatMinus;
            if (s < 0 || s >= 7) return false;
            if (plus && (character_points <= 0 || stat_get_base(obj_dude, s) + stat_get_bonus(obj_dude, s) >= 10)) return false;
            if ((plus ? inc_stat(obj_dude, s) : dec_stat(obj_dude, s)) != 0) return false;
            character_points += plus ? -1 : 1;
            inspectedKind = 0;
            inspected = s;
            gsound_play_sfx_file("ib1p1xx1");
            changed(plus ? "stat-plus" : "stat-minus");
            return true;
        }
        void save()
        {
            std::string stem = safeStem(input), path = "characters/" + stem + ".GCD", tmp = "characters/" + stem + ".tmp";
            if (stem.empty()) {
                fail("Enter a file name.", Save);
                return;
            }
            CharacterFile check;
            int rc = pc_save_data(("@" + tmp).c_str());
            if (rc != 0 || !readCharacter(tmp, check) || std::rename(tmp.c_str(), path.c_str()) != 0) {
                fail("The character could not be saved. The previous file is unchanged.", Save);
                return;
            }
            SDL_Log("M02 character file saved");
            notice = "Character saved: " + stem;
            noticeBack = Options;
            enter(Notice);
        }
        void load()
        {
            CharacterFile check;
            if (!readCharacter(fileToLoad, check)) {
                fail("This character file is incomplete or invalid.", Load);
                return;
            }
            // Validate the complete GCD before the original loader touches the draft.
            Proto* p = nullptr;
            proto_ptr(obj_dude->pid, &p);
            auto old = p->critter.data;
            int oldTags[NUM_TAGGED_SKILLS], a, b, points = character_points;
            skill_get_tags(oldTags, NUM_TAGGED_SKILLS);
            trait_get(&a, &b);
            std::string name = critter_name(obj_dude);
            if (pc_load_data(("@" + fileToLoad).c_str()) != 0) {
                p->critter.data = old;
                skill_set_tags(oldTags, NUM_TAGGED_SKILLS);
                trait_set(a, b);
                character_points = points;
                critter_pc_set_name(name.c_str());
                fail("The character could not be loaded.", Load);
                return;
            }
            inspectedKind = 0;
            inspected = 0;
            changed("loaded");
            enter(Main);
        }
        void print()
        {
            std::string stem = safeStem(critter_name(obj_dude));
            if (stem.empty()) stem = "PLAYER";
            std::error_code ec;
            std::filesystem::create_directories("characters", ec);
            std::string base = "characters/" + stem;
            int suffix = 1;
            while (std::filesystem::exists(base + ".TXT"))
                base = "characters/" + stem + "-" + std::to_string(suffix++);
            std::ofstream f(base + ".tmp", std::ios::binary);
            f << "FALLOUT CHARACTER\n"
              << critter_name(obj_dude) << "\nAge " << stat_level(obj_dude, STAT_AGE) << "   " << (stat_level(obj_dude, STAT_GENDER) ? "Female" : "Male") << "\n\n";
            for (int i = 0; i < 7; ++i)
                f << stat_name(i) << ": " << stat_level(obj_dude, i) << "\n";
            f << "Character points: " << character_points << "\nHit Points: " << critter_get_hits(obj_dude) << "\n\nSKILLS\n";
            for (int i = 0; i < SKILL_COUNT; ++i)
                f << skill_name(i) << ": " << skill_level(obj_dude, i) << "%\n";
            f << "\nTRAITS\n";
            int a, b;
            trait_get(&a, &b);
            for (int t : { a, b })
                if (t >= 0) f << trait_name(t) << "\n";
            f.close();
            if (!f || std::rename((base + ".tmp").c_str(), (base + ".TXT").c_str()) != 0) {
                fail("Unable to print character.", Options);
                return;
            }
            notice = "Character sheet saved: " + base.substr(11) + ".TXT";
            noticeBack = Options;
            enter(Notice);
        }
        void activate(int id)
        {
            if (id >= File) {
                selectedFile = id - File;
                if (selectedFile >= int(files.size())) return;
                fileToLoad = "characters/" + files[selectedFile];
                previewValid = readCharacter(fileToLoad, preview);
                if (mode == Save) input = files[selectedFile].substr(0, files[selectedFile].size() - 4);
                return;
            }
            if (id >= Trait) {
                int t = id - Trait, a, b;
                trait_get(&a, &b);
                inspectedKind = 2;
                inspected = t;
                descriptionScroll = 0;
                if (a == t) {
                    a = b;
                    b = -1;
                } else if (b == t)
                    b = -1;
                else if (a < 0)
                    a = t;
                else if (b < 0)
                    b = t;
                else {
                    fail("Select up to two optional traits. Deselect one to choose another.");
                    return;
                }
                trait_set(a, b);
                changed("trait");
                return;
            }
            if (id >= Tag) {
                int t = id - Tag, tags[NUM_TAGGED_SKILLS];
                skill_get_tags(tags, NUM_TAGGED_SKILLS);
                inspectedKind = 1;
                inspected = t;
                descriptionScroll = 0;
                auto end = tags + NUM_TAGGED_SKILLS, found = std::find(tags, end, t);
                if (found != end) {
                    std::move(found + 1, end, found);
                    tags[NUM_TAGGED_SKILLS - 1] = -1;
                } else if (tagCount() < 3)
                    *std::find(tags, end, -1) = t;
                else {
                    fail("Select three tag skills. Deselect one to choose another.");
                    return;
                }
                skill_set_tags(tags, NUM_TAGGED_SKILLS);
                changed("tag");
                return;
            }
            if (id >= StatInfo) {
                inspectedKind = 0;
                inspected = id - StatInfo;
                descriptionScroll = 0;
                return;
            }
            switch (id) {
            case NameButton:
                input = critter_name(obj_dude);
                enter(Name);
                beginText();
                break;
            case AgeButton:
                age = stat_level(obj_dude, STAT_AGE);
                enter(Age);
                break;
            case SexButton:
                sex = stat_level(obj_dude, STAT_GENDER);
                enter(Sex);
                break;
            case OptionsButton:
                enter(Options);
                break;
            case DoneButton:
                if (character_points != 0) {
                    fail("Use all character points before starting the game.");
                    break;
                }
                if (tagCount() != 3) {
                    fail("Select three tag skills before starting the game.");
                    break;
                }
                for (int i = 0; i < 7; ++i)
                    if (stat_get_base(obj_dude, i) + stat_get_bonus(obj_dude, i) > 10) {
                        fail("All SPECIAL attributes must be between 1 and 10.");
                        return;
                    }
                changed("accepted");
                result = 0;
                break;
            case CancelButton:
                enter(CancelConfirm);
                break;
            case ModalBack:
                if (mode == Notice)
                    enter(noticeBack);
                else if (mode == Save || mode == Load || mode == Erase)
                    enter(Options);
                else if (mode == Replace)
                    enter(Save);
                else if (mode == LoadConfirm)
                    enter(Load);
                else
                    enter(Main);
                break;
            case ModalDone:
                if (mode == Name) {
                    auto first = input.find_first_not_of(' '), last = input.find_last_not_of(' ');
                    if (first == std::string::npos) {
                        fail("Enter a character name.", Name);
                        break;
                    }
                    critter_pc_set_name(input.substr(first, last - first + 1).c_str());
                    enter(Main);
                } else if (mode == Age) {
                    stat_set_base(obj_dude, STAT_AGE, age);
                    enter(Main);
                } else if (mode == Sex) {
                    stat_set_base(obj_dude, STAT_GENDER, sex);
                    enter(Main);
                } else if (mode == Save) {
                    std::string stem = safeStem(input);
                    if (stem.empty()) break;
                    input = stem;
                    if (std::filesystem::exists("characters/" + stem + ".GCD"))
                        enter(Replace);
                    else
                        save();
                } else if (mode == Load && selectedFile >= 0 && previewValid)
                    enter(LoadConfirm);
                else if (mode == Notice)
                    enter(noticeBack);
                else
                    enter(Main);
                break;
            case Male:
                sex = 0;
                break;
            case Female:
                sex = 1;
                break;
            case SaveButton:
                showFiles(Save);
                break;
            case LoadButton:
                showFiles(Load);
                break;
            case PrintButton:
                print();
                break;
            case EraseButton:
                enter(Erase);
                break;
            case ConfirmYes:
                if (mode == CancelConfirm)
                    result = 1;
                else if (mode == Erase) {
                    ResetPlayer();
                    changed("erased");
                    inspectedKind = 0;
                    inspected = 0;
                    enter(Main);
                } else if (mode == Replace)
                    save();
                else if (mode == LoadConfirm)
                    load();
                break;
            case InputField:
                beginText();
                break;
            }
        }
        void add(int id, SDL_FRect r, const std::string& label, bool disabled = false, bool repeat = false) { controls.push_back({ id, r, label, disabled, repeat }); }
        void button(int id, SDL_FRect r, const std::string& label, bool disabled = false, float size = 48)
        {
            add(id, r, label, disabled);
            ui.plate(r, label, pressed == id, disabled, size);
        }
        void mainView()
        {
            ui.draw("m02/create-chassis", { 0, 0, W, H });
            button(NameButton, { 16, 8, 404, 76 }, critter_name(obj_dude), false, 48);
            button(AgeButton, { 432, 8, 220, 76 }, "AGE " + std::to_string(stat_level(obj_dude, STAT_AGE)), false, 46);
            button(SexButton, { 664, 8, 240, 76 }, stat_level(obj_dude, STAT_GENDER) ? "FEMALE" : "MALE", false, 44);
            for (int i = 0; i < 7; ++i) {
                float y = 104 + i * 90.16f;
                int v = stat_get_base(obj_dude, i) + stat_get_bonus(obj_dude, i);
                ui.number({ 155, y + 4, 77, 61 }, two(v));
                fill({ 253, y + 16, 109, 48 }, { 3, 12, 0, 255 });
                const char* rank = stat_level_description(std::clamp(v, 1, 10));
                ui.fit(rank ? rank : "", { 259, y + 16, 99, 42 }, 22, inspectedKind == 0 && inspected == i ? gold : green);
                add(StatInfo + i, { 34, y, 328, 77 }, "");
                bool canPlus = character_points > 0 && v < 10 && stat_get_base_direct(obj_dude, i) < 10;
                bool canMinus = stat_get_base_direct(obj_dude, i) > 1;
                for (int dir = 0; dir < 2; ++dir) {
                    int id = (dir ? StatMinus : StatPlus) + i;
                    bool disabled = dir ? !canMinus : !canPlus;
                    SDL_FRect r { dir ? 475.0f : 378.0f, y - 7, dir ? 69.0f : 78.0f, 85 };
                    std::string stem = dir ? "create-minus-0" : "create-plus-0";
                    ui.draw("m02/" + stem + (disabled ? "-disabled" : pressed == id ? "-pressed"
                                                                                    : "-normal"),
                        r);
                    add(id, r, dir ? "-" : "+", disabled, true);
                }
            }
            ui.number({ 822, 176, 65, 84 }, two(character_points));
            ui.number({ 2418, 24, 88, 66 }, two(3 - tagCount()));
            ui.fit(std::to_string(traitCount()) + " / 2", { 1438, 752, 120, 44 }, 26, muted, true);
            const int derived[] = { STAT_ARMOR_CLASS, STAT_MAXIMUM_ACTION_POINTS, STAT_CARRY_WEIGHT, STAT_MELEE_DAMAGE, STAT_DAMAGE_RESISTANCE, STAT_POISON_RESISTANCE, STAT_RADIATION_RESISTANCE, STAT_SEQUENCE, STAT_HEALING_RATE, STAT_CRITICAL_CHANCE };
            const char* labels[] = { "Armor Class", "Action Points", "Carry Weight", "Melee Damage", "Damage Res.", "Poison Res.", "Radiation Res.", "Sequence", "Healing Rate", "Critical Chance" };
            for (int i = 0; i < 10; ++i) {
                float y = 369 + i * 32.4f;
                ui.fit(labels[i], { 585, y, 240, 28 }, 21);
                auto val = std::to_string(stat_level(obj_dude, derived[i])) + ((i >= 4 && i <= 6) || i == 9 ? "%" : "");
                ui.fit(val, { 832, y, 52, 28 }, 21, muted, true);
            }
            ui.fit("HIT POINTS " + std::to_string(critter_get_hits(obj_dude)) + " / " + std::to_string(stat_level(obj_dude, STAT_MAXIMUM_HIT_POINTS)), { 970, 492, 604, 40 }, 28);
            fill({ 970, 548, 600, 2 }, { 45, 58, 34, 255 });
            const char* conditions[] = { "Poisoned", "Radiated", "Eye Damage", "Crippled R. Arm", "Crippled L. Arm", "Crippled R. Leg", "Crippled L. Leg" };
            for (int i = 0; i < 7; ++i)
                ui.fit(conditions[i], { 970 + (i % 2) * 310.0f, 555 + (i / 2) * 30.0f, 295, 27 }, 20, { 73, 100, 59, 255 });
            ui.draw("m02/paper", { 954, 24, 640, 404 });
            std::string title = inspectedKind == 0 ? stat_name(inspected) : inspectedKind == 1 ? skill_name(inspected)
                                                                                               : trait_name(inspected);
            std::string description = inspectedKind == 0 ? stat_description(inspected) : inspectedKind == 1 ? skill_description(inspected)
                                                                                                            : trait_description(inspected);
            ui.heading(title, { 971, 35, 600, 61 }, 47, ink, false);
            fill({ 969, 105, 610, 2 }, { 88, 71, 33, 255 });
            auto lines = ui.wrap(description, 383, 24);
            descriptionScroll = std::clamp(descriptionScroll, 0.0f, std::max(0.0f, lines.size() * 29.0f - 284));
            SDL_Rect clip { 970, 123, 390, 284 };
            SDL_RenderSetClipRect(gSdlRenderer, &clip);
            float y = 123 - descriptionScroll;
            for (const auto& line : lines) {
                ui.text(line, 970, y, 24, ink);
                y += 29;
            }
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            ui.imageFit("detail-" + std::string(inspectedKind == 0 ? "stats" : inspectedKind == 1 ? "skills"
                                                                                                  : "traits")
                    + "-" + std::to_string(inspected),
                { 1374, 184, 204, 230 });
            int tags[NUM_TAGGED_SKILLS], ta, tb;
            skill_get_tags(tags, NUM_TAGGED_SKILLS);
            trait_get(&ta, &tb);
            for (int i = 0; i < SKILL_COUNT; ++i) {
                SDL_FRect r = i < 16 ? SDL_FRect { 1708 + (i % 4) * 183.0f, 108 + (i / 4) * 178.0f, 177, 172 } : SDL_FRect { 1708 + (i - 16) * 366.0f, 820, 360, 181 };
                bool on = std::find(tags, tags + NUM_TAGGED_SKILLS, i) != tags + NUM_TAGGED_SKILLS;
                ui.draw("m02/tags-" + std::to_string(i) + (on ? "-on" : "-off"), r);
                fill({ r.x + 10, r.y + r.h - 34, r.w - 20, 29 }, { 4, 11, 0, 255 });
                ui.fit(std::to_string(skill_level(obj_dude, i)) + "%", { r.x + 10, r.y + r.h - 36, r.w - 20, 30 }, 27, green, true);
                if (pressed == Tag + i) outline(r, gold, 4);
                add(Tag + i, r, "");
            }
            for (int i = 0; i < TRAIT_COUNT; ++i) {
                SDL_FRect r { 88 + (i % 8) * 182.0f, 808 + (i / 8) * 178.0f, 176, 172 };
                ui.draw("m02/traits-" + std::to_string(i) + ((ta == i || tb == i) ? "-on" : "-off"), r);
                if (pressed == Trait + i) outline(r, gold, 4);
                add(Trait + i, r, "");
            }
            for (const auto& c : std::vector<Control> { { OptionsButton, { 1634, 1047, 293, 123 }, "options" }, { DoneButton, { 1939, 1047, 298, 123 }, "done" }, { CancelButton, { 2249, 1047, 298, 123 }, "cancel" } }) {
                ui.draw("m02/create-" + c.label + (pressed == c.id ? "-pressed" : "-normal"), c.r);
                add(c.id, c.r, c.label);
            }
        }
        void modal()
        {
            SDL_SetRenderDrawBlendMode(gSdlRenderer, SDL_BLENDMODE_BLEND);
            fill({ 0, 0, W, H }, { 0, 0, 0, 180 });
            SDL_SetRenderDrawBlendMode(gSdlRenderer, SDL_BLENDMODE_NONE);
            controls.clear();
            ui.tile("metal-tile", panel, 256, 336);
            ui.frame("panel-frame", panel, 14, 26);
            const char* title = mode == Name ? "CHARACTER NAME" : mode == Age ? "CHARACTER AGE"
                : mode == Sex                                                 ? "CHARACTER SEX"
                : mode == Options                                             ? "CHARACTER OPTIONS"
                : mode == Save                                                ? "SAVE CHARACTER"
                : mode == Load                                                ? "LOAD CHARACTER"
                : mode == Erase                                               ? "ERASE CHARACTER"
                : mode == Replace                                             ? "REPLACE CHARACTER"
                : mode == LoadConfirm                                         ? "LOAD CHARACTER"
                : mode == CancelConfirm                                       ? "CANCEL CHANGES"
                                                                              : "CHARACTER";
            ui.heading(title, { 682, 223, 1192, 83 }, 70, gold, false);
            fill({ 682, 321, 1192, 3 }, { 112, 99, 60, 255 });
            SDL_FRect cancel { 1290, 847, 270, 102 }, done { 1582, 847, 288, 102 };
            if (mode == Options) {
                button(SaveButton, { 700, 382, 553, 150 }, "SAVE", false, 64);
                button(LoadButton, { 1297, 382, 553, 150 }, "LOAD", false, 64);
                button(PrintButton, { 700, 567, 553, 150 }, "PRINT TO FILE", false, 58);
                button(EraseButton, { 1297, 567, 553, 150 }, "ERASE", false, 64);
                button(ModalDone, done, "DONE", false, 64);
                return;
            }
            if (mode == Name) {
                ui.fit("NAME", { 704, 370, 1100, 60 }, 30, muted);
                fill(textRect, { 4, 11, 0, 255 });
                outline(textRect, { 107, 114, 81, 255 }, 4);
                ui.fit(input + (SDL_IsTextInputActive() && SDL_GetTicks() % 900 < 500 ? "_" : ""), { 718, 468, 1120, 72 }, 40);
                add(InputField, textRect, "");
                ui.fit(std::to_string(input.size()) + " / 31", { 1630, 591, 218, 45 }, 26, muted, true);
            } else if (mode == Age) {
                button(AgeMinus, { 825, 415, 210, 198 }, "-", age <= 16, 108);
                controls.back().repeat = true;
                ui.number({ 1079, 415, 398, 198 }, two(age));
                button(AgePlus, { 1521, 415, 210, 198 }, "+", age >= 35, 108);
                controls.back().repeat = true;
                ui.fit("16 - 35 YEARS", { 825, 662, 906, 62 }, 32, muted, true);
            } else if (mode == Sex) {
                for (int i = 0; i < 2; ++i) {
                    SDL_FRect r { 790 + i * 510.0f, 365, 468, 378 };
                    button(i ? Female : Male, r, "");
                    ui.imageFit(std::string(i ? "fem" : "male") + (i == sex ? "on" : "off"), { r.x + 72, r.y + 35, 324, 244 });
                    ui.heading(i ? "FEMALE" : "MALE", { r.x + 20, r.y + 290, r.w - 40, 65 }, 62);
                    if (i == sex) outline({ r.x + 10, r.y + 10, r.w - 20, r.h - 20 }, gold, 3);
                }
            } else if (mode == Save || mode == Load) {
                fill(listRect, { 4, 11, 0, 255 });
                outline(listRect, { 86, 105, 64, 255 }, 3);
                scroll = std::clamp(scroll, 0.0f, std::max(0.0f, files.size() * 85.0f - listRect.h));
                SDL_Rect clip { int(listRect.x), int(listRect.y), int(listRect.w), int(listRect.h) };
                SDL_RenderSetClipRect(gSdlRenderer, &clip);
                if (files.empty()) ui.fit("NO SAVED CHARACTERS", { listRect.x + 18, listRect.y + 40, listRect.w - 36, 72 }, 24, muted, true);
                for (int i = 0; i < int(files.size()); ++i) {
                    SDL_FRect r { listRect.x + 6, listRect.y + 6 + i * 85 - scroll, listRect.w - 12, 77 };
                    if (r.y + r.h <= listRect.y || r.y >= listRect.y + listRect.h) continue;
                    fill(r, i == selectedFile ? SDL_Color { 37, 64, 21, 255 } : SDL_Color { 11, 25, 4, 255 });
                    outline(r, i == selectedFile ? gold : SDL_Color { 49, 89, 29, 255 });
                    ui.fit(files[i], { r.x + 16, r.y + 13, r.w - 32, 45 }, 30);
                    add(File + i, { r.x, std::max(r.y, listRect.y), r.w, std::min(r.y + r.h, listRect.y + listRect.h) - std::max(r.y, listRect.y) }, "");
                }
                SDL_RenderSetClipRect(gSdlRenderer, nullptr);
                SDL_FRect detail { 1320, 365, 550, 330 };
                fill(detail, { 4, 11, 0, 255 });
                outline(detail, { 86, 105, 64, 255 }, 3);
                bool current = mode == Save && selectedFile < 0;
                if (current || (selectedFile >= 0 && previewValid)) {
                    ui.fit(current ? critter_name(obj_dude) : preview.name, { 1340, 390, 510, 58 }, 32, muted);
                    ui.fit("AGE " + std::to_string(current ? stat_level(obj_dude, STAT_AGE) : preview.data.baseStats[STAT_AGE]), { 1340, 468, 510, 45 }, 26);
                    ui.fit((current ? stat_level(obj_dude, STAT_GENDER) : preview.data.baseStats[STAT_GENDER]) ? "FEMALE" : "MALE", { 1340, 527, 510, 45 }, 26);
                    ui.fit("POINTS " + std::to_string(current ? character_points : preview.points), { 1340, 588, 510, 45 }, 26);
                } else {
                    ui.fit(selectedFile >= 0 ? "INVALID CHARACTER FILE" : "SELECT A CHARACTER", { 1340, 470, 510, 60 }, 23, muted, true);
                }
                if (mode == Save) {
                    ui.fit("FILE NAME", { 690, 734, 245, 68 }, 26, muted);
                    textRect = { 950, 722, 914, 98 };
                    fill(textRect, { 4, 11, 0, 255 });
                    outline(textRect, { 107, 114, 81, 255 }, 3);
                    ui.fit(input + (SDL_IsTextInputActive() && SDL_GetTicks() % 900 < 500 ? "_" : ""), { 978, 739, 858, 59 }, 34);
                    add(InputField, textRect, "");
                }
            } else {
                std::string copy = mode == Notice ? notice : mode == Erase ? "Erase this character and start again? Saved characters will remain available."
                    : mode == Replace                                      ? "Replace " + input + ".GCD with this character?"
                    : mode == LoadConfirm                                  ? "Load this character and replace the current unsaved changes?"
                                                                           : "Discard the changes to this character?";
                SDL_FRect r { 704, 394, 1146, 332 };
                fill(r, { 4, 11, 0, 255 });
                outline(r, { 86, 105, 64, 255 }, 4);
                float y = 437;
                for (const auto& line : ui.wrap(copy, 1060, 34)) {
                    ui.text(line, 744, y, 34);
                    y += 53;
                }
            }
            bool confirmation = mode == Erase || mode == Replace || mode == LoadConfirm || mode == CancelConfirm;
            if (mode != Notice) button(ModalBack, cancel, confirmation ? "NO" : "CANCEL", false, 60);
            bool disabled = (mode == Name && input.find_first_not_of(' ') == std::string::npos) || (mode == Save && safeStem(input).empty()) || (mode == Load && (!previewValid || selectedFile < 0));
            button(confirmation ? ConfirmYes : ModalDone, done, confirmation ? "YES" : mode == Save ? "SAVE"
                    : mode == Load                                                                  ? "LOAD"
                                                                                                    : "DONE",
                disabled, 64);
        }
        void render()
        {
            controls.clear();
            SDL_SetRenderDrawColor(gSdlRenderer, 0, 0, 0, 255);
            SDL_RenderClear(gSdlRenderer);
            mainView();
            if (mode != Main) modal();
            SDL_RenderPresent(gSdlRenderer);
        }
        void sound(int id, bool up)
        {
            if (id >= StatInfo && id < StatInfo + 7) return;
            const char* resource = nullptr;
            if (id >= Tag && id < File) {
                if (!up) resource = "ib1p1xx1";
            } else if (id == NameButton || id == AgeButton || id == SexButton || id == SaveButton || id == LoadButton || id == PrintButton || id == EraseButton) {
                if (!up) resource = "ib3p1xx1";
            } else if (id == Male || id == Female) {
                if (!up) resource = "ib1p1xx1";
            } else if (id != InputField)
                resource = up ? "ib1lu1x1" : "ib1p1xx1";
            if (resource) {
                int rc = gsound_play_sfx_file(resource);
                SDL_Log("M02 sound action=%d %s resource=%s result=%d", id, up ? "up" : "down", resource, rc);
            }
        }
        void motion(float x, float y)
        {
            if (!active) return;
            if (std::hypot(x - startX, y - startY) > touch_slop(W, H)) moved = true;
            if (moved) {
                pressed = -1;
                held = false;
                if ((mode == Load || mode == Save) && inside(listRect, startX, startY)) scroll = std::max(0.0f, startScroll + startY - y);
                if (mode == Main && inside({ 970, 123, 390, 284 }, startX, startY)) descriptionScroll = std::max(0.0f, startDescriptionScroll + startY - y);
            } else if (pressed >= 0) {
                auto it = std::find_if(controls.begin(), controls.end(), [&](const Control& c) { return c.id == pressed; });
                if (it == controls.end() || !inside(it->r, x, y)) {
                    pressed = -1;
                    held = false;
                    moved = true;
                }
            }
        }
        void textEvent(const char* str)
        {
            if (mode != Name && mode != Save) return;
            if (selectText) {
                input.clear();
                selectText = false;
            }
            for (unsigned char c : std::string(str)) {
                if (c >= 32 && c < 127 && input.size() < (mode == Name ? 31u : 8u)) {
                    if (mode == Name)
                        input += char(c);
                    else
                        input = safeStem(input + char(c));
                }
            }
        }
        int run()
        {
            // Assets must be usable before any editing is possible; partial packages
            // return to the original editor rather than expose an incomplete screen.
            if (ui.headingWidths[0] <= 0 || ui.advances[0] <= 0) return -1;
            for (const auto& name : { "font", "m02/heading", "m02/create-chassis", "m02/paper", "m02/panel-frame", "m02/metal-tile", "m02/plate-off", "m02/plate-on", "m02/plate-off-tile", "m02/plate-on-tile", "m02/maleoff", "m02/maleon", "m02/femoff", "m02/femon" })
                if (!ui.tex(name)) return -1;
            for (const auto& group : { "tags", "traits" })
                for (int i = 0; i < (std::string(group) == "tags" ? SKILL_COUNT : TRAIT_COUNT); ++i)
                    for (const auto& state : { "on", "off" })
                        if (!ui.tex("m02/" + std::string(group) + "-" + std::to_string(i) + "-" + state)) return -1;
            for (const auto& group : { "stats", "skills", "traits" })
                for (int i = 0; i < (std::string(group) == "stats" ? 7 : std::string(group) == "skills" ? SKILL_COUNT
                                                                                                        : TRAIT_COUNT);
                    ++i)
                    if (!ui.tex("m02/detail-" + std::string(group) + "-" + std::to_string(i))) return -1;
            for (const auto& name : { "plus-0", "minus-0", "options", "done", "cancel" })
                for (const auto& state : { "normal", "pressed", "disabled" })
                    if (!ui.tex("m02/create-" + std::string(name) + "-" + state)) return -1;
            SDL_Log("M02 creation enter");
            render();
            while (result < 0) {
                auto syncCancel = [&]() {
                    auto generation = touch_platform_cancel_generation();
                    if (generation != cancelGeneration) {
                        cancelGeneration = generation;
                        cancelGesture();
                        fingers.clear();
                        SDL_Log("M02 platform gesture cancelled");
                    }
                };
                syncCancel();
                SDL_Event e;
                while (SDL_PollEvent(&e)) {
                touch_process_platform_event(&e);
                    syncCancel();
                    if (e.type == SDL_QUIT) {
                        result = 1;
                        break;
                    }
                    if (e.type == SDL_WINDOWEVENT) {
                        if (e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {
                            cancelGesture();
                            fingers.clear();
                            focused = false;
                            audioEnginePause();
                        }
                        if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                            cancelGesture();
                            focused = true;
                            audioEngineResume();
                        }
                        if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
                            cancelGesture();
                            SDL_RenderSetLogicalSize(gSdlRenderer, int(W), int(H));
                        }
                    }
                    if (e.type == SDL_APP_WILLENTERBACKGROUND) {
                        cancelGesture();
                        fingers.clear();
                        focused = false;
                        SDL_StopTextInput();
                        audioEnginePause();
                    }
                    if (e.type == SDL_APP_DIDENTERFOREGROUND) {
                        cancelGesture();
                        focused = true;
                        audioEngineResume();
                    }
                    if (!focused) continue;
                    if (e.type == SDL_TEXTINPUT) {
                        textEvent(e.text.text);
                        continue;
                    }
                    if (e.type == SDL_KEYDOWN) {
                        if (e.key.keysym.sym == SDLK_ESCAPE || e.key.keysym.sym == SDLK_AC_BACK) {
                            if (editingText) {
                                SDL_StopTextInput();
                                editingText = false;
                                cancelGesture();
                            } else
                                activate(mode == Main ? CancelButton : ModalBack);
                        } else if (e.key.keysym.sym == SDLK_BACKSPACE && (mode == Name || mode == Save)) {
                            if (selectText) {
                                input.clear();
                                selectText = false;
                            } else if (!input.empty())
                                input.pop_back();
                        } else if (e.key.keysym.sym == SDLK_RETURN) {
                            activate(mode == Main ? DoneButton : ModalDone);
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
                        pressed = -1;
                        startX = x;
                        startY = y;
                        startScroll = scroll;
                        startDescriptionScroll = descriptionScroll;
                        downAt = SDL_GetTicks();
                        nextRepeat = downAt + 450;
                        for (const auto& c : controls)
                            if (inside(c.r, x, y) && !c.disabled) {
                                pressed = c.id;
                                held = c.repeat;
                                if (c.repeat) {
                                    if (!adjust(c.id)) held = false;
                                } else
                                    sound(c.id, false);
                                break;
                            }
                    } else if (move) {
                        if (touch_identity(e.tfinger) == owner) motion(x, y);
                    } else {
                        if (touch_identity(e.tfinger) == owner && active) {
                            motion(x, y);
                            if (!moved && pressed >= 0) {
                                int id = pressed;
                                bool repeating = (id >= StatPlus && id < StatMinus + 7) || id == AgeMinus || id == AgePlus;
                                if (!repeating) {
                                    sound(id, true);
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
                if (focused && active && held && pressed >= 0 && now >= nextRepeat) {
                    if (!adjust(pressed)) held = false;
                    float hz = std::min(20.0f, 4.0f + (now - downAt - 450) * .008f);
                    nextRepeat = now + Uint32(1000 / hz); // No queued catch-up after stalls or backgrounding.
                }
                if (focused && result < 0) render();
                soundUpdate();
                SDL_Delay(focused ? 16 : 40);
            }
            SDL_StopTextInput();
            cancelGesture();
            return result;
        }
    };
} // namespace
int mobileCharacterCreate()
{
    Creation editor;
    return editor.run();
}
} // namespace fallout
