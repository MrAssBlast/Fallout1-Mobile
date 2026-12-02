static int nativeStackCount(const InventoryItem& entry) { return item_get_type(entry.item) == ITEM_TYPE_AMMO ? (entry.quantity - 1) * item_w_max_ammo(entry.item) + item_w_curr_ammo(entry.item) : entry.quantity; }
// Private presentation adapter; included beside the existing inventory state.
// All equip/drop/consume decisions remain in inventry.cc.
static int nativeQuantity(int type, Object* item, int maximum)
{
    NativePanel p;
    bool timer = type == INVENTORY_WINDOW_TYPE_SET_TIMER;
    int lo = timer ? 10 : 1, hi = timer ? maximum : std::min(maximum, 999), step = timer ? 10 : 1, value = timer ? 60 : 1, pressed = -1;
    Uint32 next = 0;
    int result = -1;
    SDL_FRect minus { 1010, 490, 165, 150 }, plus { 1565, 490, 165, 150 }, all { 1010, 710, 720, 120 }, ok { 1450, 945, 470, 130 }, cancel { 660, 945, 470, 130 };
    auto hit = [&](float x, float y) { return inside(minus, x, y) ? 0 : inside(plus, x, y) ? 1
                                           : inside(all, x, y)                             ? 2
                                           : inside(ok, x, y)                              ? 3
                                           : inside(cancel, x, y)                          ? 4
                                                                                           : -1; };
    auto change = [&]() {int n=std::clamp(value+(pressed==1?step:-step),lo,hi);if(n!=value){value=n;gsound_play_sfx_file("ib1p1xx1");} };
    while (!p.done) {
        p.poll([&](int e) {
            if (e == 0) {
                pressed = hit(p.x, p.y);
                if (pressed >= 2) gsound_red_butt_press(0, 0);
                if (pressed < 2 && pressed >= 0) {
                    change();
                    next = p.downAt + 350;
                }
            }
            if (e == 1 && (p.moved || hit(p.x, p.y) != pressed)) pressed = -1;
            if (e == 2) {
                if (!p.moved && hit(p.x, p.y) == pressed) {
                    if (pressed >= 2) gsound_red_butt_release(0, 0);
                    if (pressed == 2) value = hi;
                    if (pressed == 3) {
                        result = value;
                        p.done = true;
                    }
                    if (pressed == 4) p.done = true;
                }
                pressed = -1;
            }
            if (e >= 3) {
                pressed = -1;
                if (e == 4) p.done = true;
            }
        });
        if (p.active && pressed >= 0 && pressed < 2 && SDL_GetTicks() >= next) {
            change();
            float rate = std::min(20.f, 4.f + (SDL_GetTicks() - p.downAt) * .008f);
            next = SDL_GetTicks() + Uint32(1000 / rate);
        }
        if (!p.focused) {
            p.present();
            continue;
        }
        p.background(timer ? "SET TIMER" : "MOVE ITEMS");
        p.screen({ 430, 210, 1690, 670 });
        p.item(item, { 530, 365, 340, 360 });
        for (int n = 0; n < 2; ++n) {
            auto r = n ? plus : minus;
            fill(r, pressed == n ? green : SDL_Color { 10, 23, 7, 255 });
            outline(r, green, 3);
            p.ui.fit(n ? "+" : "-", r, 82, pressed == n ? SDL_Color { 10, 23, 7, 255 } : green, true);
        }
        p.ui.number({ 1210, 490, 320, 150 }, timer ? two(value / 60) + ":" + two(value % 60) : std::to_string(value));
        p.ui.plate(all, timer ? "MAX" : "ALL", pressed == 2, false, 52);
        p.ui.plate(ok, "DONE", pressed == 3);
        p.ui.plate(cancel, "CANCEL", pressed == 4);
        p.present();
    }
    return result;
}
static void nativeInventoryLoop()
{
    NativePanel p;
    SDL_FRect pack { 80, 185, 1380, 845 }, portrait { 1490, 165, 275, 490 }, armor { 1490, 675, 275, 180 }, info { 1785, 165, 695, 690 };
    SDL_FRect hands[2] = { { 1490, 878, 477, 160 }, { 1987, 878, 493, 160 } }, done { 2160, 1060, 320, 70 }, actions { 1490, 1060, 310, 70 }, stats { 1815, 1060, 320, 70 };
    float scroll = 0, startScroll = 0, detailScroll = 0, startDetail = 0, maxDetail = 0;
    int pressed = -1, selected = -1;
    bool grabbed = false, inspect = false;
    auto cell = [&](int i) { return SDL_FRect { pack.x + 12 + (i % 4) * 342, pack.y + 12 + (i / 4) * 176 - scroll, 330, 164 }; };
    auto hit = [&](float x, float y) {
        if (inside(pack, x, y)) {
            for (int i = 0; i < pud->length; ++i)
                if (inside(cell(i), x, y)) return i;
            return -2;
        }
        if (inside(hands[0], x, y)) return 10001;
        if (inside(hands[1], x, y)) return 10002;
        if (inside(armor, x, y)) return 10003;
        if (inside(done, x, y)) return 20000;
        if (inside(actions, x, y)) return 20001;
        if (inside(stats, x, y)) return 20002;
        if (inside(portrait, x, y)) return 20003;
        return -1;
    };
    auto object = [&](int id) -> Object* {if(id>=0&&id<pud->length)return pud->items[id].item;return id==10001?i_lhand:id==10002?i_rhand:id==10003?i_worn:nullptr; };
    auto key = [&](int id) {if(id<10000){stack_offset[curr_stack]=id;return 1000;}return id==10001?1007:id==10002?1006:1008; };
    auto inspectItem = [&](int id) {if(Object* o=object(id)){selected=id;inspect=true;detailScroll=0;inven_obj_examine_func(stack[0],o);gsound_play_sfx_file("ipickup1");} };
    auto renderInventory = [&] {
        scroll = std::clamp(scroll, 0.f, std::max(0.f, ((pud->length + 3) / 4) * 176.f - pack.h + 24));
        p.background("INVENTORY");
        p.ui.heading("PACK", { 90, 135, 800, 44 }, 33, gold, false);
        p.ui.fit(std::to_string(pud->length) + " ITEMS", { 1180, 135, 260, 44 }, 28, muted, true);
        p.screen(pack);
        SDL_Rect clip { int(pack.x + 8), int(pack.y + 8), int(pack.w - 16), int(pack.h - 16) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        for (int i = 0; i < pud->length; ++i) {
            auto r = cell(i);
            if (r.y + r.h < pack.y || r.y > pack.y + pack.h) continue;
            fill(r, i == selected ? SDL_Color { 52, 53, 35, 255 } : SDL_Color { 32, 39, 26, 255 });
            outline(r, i == selected || grabbed && pressed == i ? gold : SDL_Color { 104, 113, 80, 255 }, 3);
            p.item(pud->items[i].item, { r.x + 15, r.y + 12, r.w - 30, 112 });
            p.ui.fit(item_name(pud->items[i].item), { r.x + 10, r.y + 128, r.w - 20, 25 }, 23, muted, true);
            if (pud->items[i].quantity > 1) p.ui.fit("x" + std::to_string(nativeStackCount(pud->items[i])), { r.x + r.w - 100, r.y + 5, 95, 30 }, 25, muted, true);
        }
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        p.screen(portrait);
        p.art(i_fid, { portrait.x + 20, portrait.y + 20, portrait.w - 40, portrait.h - 40 }, (SDL_GetTicks() / 500) % 6);
        for (int i = 0; i < 3; ++i) {
            auto r = i == 2 ? armor : hands[i];
            p.ui.tile("metal-tile", r, 246, 180);
            outline(r, gold, 4);
            p.ui.heading(i == 2 ? "ARMOR" : i == 0 ? "ITEM 1"
                                                   : "ITEM 2",
                { r.x + 8, r.y + 6, r.w - 16, 38 }, 35);
            p.item(object(10001 + i), { r.x + 12, r.y + 47, r.w - 24, r.h - 59 });
            if (grabbed && (i != 2 || item_get_type(object(pressed)) == ITEM_TYPE_ARMOR)) outline(r, inside(r, p.x, p.y) ? green : gold, 7);
        }
        p.screen(info);
        clip = { int(info.x + 14), int(info.y + 14), int(info.w - 28), int(info.h - 28) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        // Original inventory content, including exact weapon damage/range/resistance rules.
        if (inspect) {
            float y = info.y + 30 - detailScroll;
            for (auto& line : nativeExamineText) {
                for (auto& word : p.ui.wrap(line, info.w - 70, 31)) {
                    p.ui.text(word, info.x + 35, y, 31, green);
                    y += 43;
                }
                y += 20;
            }
            maxDetail = std::max(0.f, y + detailScroll - info.y - info.h + 35);
        } else
            p.indexed(win_get_buf(i_wid) + 499 * 44 + 297, 152, 200, 499, { info.x + 100, info.y + 20, 494, 650 }, true);
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        p.ui.plate(done, "DONE", p.active && pressed == 20000, false, 44);
        p.ui.plate(actions, "ACTIONS", p.active && pressed == 20001, !object(selected), 38);
        p.ui.plate(stats, "STATS", p.active && pressed == 20002, false, 38);
        p.ui.fit("TAP TO INSPECT / HOLD TO EQUIP", { 85, 1065, 1340, 55 }, 26, muted);
        if (grabbed && object(pressed)) {
            SDL_FRect r { p.x - 150, p.y - 225, 300, 200 };
            fill(r, { 66, 61, 33, 255 });
            outline(r, gold, 4);
            p.item(object(pressed), { r.x + 10, r.y + 10, r.w - 20, r.h - 20 });
        }
    };
    while (!p.done && !game_user_wants_to_quit && game_state() != GAME_STATE_5) {
        p.poll([&](int e) {
            if (e == 0) {
                pressed = hit(p.x, p.y);
                if (pressed >= 20000) gsound_red_butt_press(0, 0);
                startScroll = scroll;
                startDetail = detailScroll;
                grabbed = false;
            }
            if (e == 1 && p.moved && !grabbed) {
                if (inside(pack, p.sx, p.sy)) scroll = std::clamp(startScroll - (p.y - p.sy), 0.f, std::max(0.f, ((pud->length + 3) / 4) * 176.f - pack.h + 24));
                if (inside(info, p.sx, p.sy)) detailScroll = std::clamp(startDetail - (p.y - p.sy), 0.f, maxDetail);
            }
            if (e == 2) {
                if (grabbed) {
                    int dest = hit(p.x, p.y);
                    Object* o = object(pressed);
                    if (o && dest != pressed && (dest == -2 || (dest >= 0 && dest < pud->length) || dest >= 10001 && dest <= 10003)) {
                        int k = key(pressed);
                        Object* item = nullptr;
                        Object** slot = nullptr;
                        int count = inven_from_button(k, &item, &slot, nullptr);
                        int dx = -1, dy = -1, dropFirst = stack_offset[curr_stack];
                        if (dest == 10001) {
                            dx = 190;
                            dy = 315;
                        } else if (dest == 10002) {
                            dx = 280;
                            dy = 315;
                        } else if (dest == 10003) {
                            dx = 195;
                            dy = 213;
                        } else {
                            dx = 65;
                            dy = 39;
                            dropFirst = dest < 0 ? pud->length : dest;
                        }
                        if (count > 0) p.engine([&] {inventoryDropAt(k,dropFirst,item,slot,count,k>=1006?-1:0,dx,dy);adjust_fid();display_stats();display_inventory(stack_offset[curr_stack],-1,INVENTORY_WINDOW_TYPE_NORMAL); });
                        inspect = false;
                        selected = -1;
                        gsound_play_sfx_file("iputdown");
                    }
                } else if (!p.moved && hit(p.x, p.y) == pressed) {
                    if (pressed >= 20000) gsound_red_butt_release(0, 0);
                    if (pressed == 20000)
                        p.done = true;
                    else if (pressed == 20002) {
                        inspect = false;
                        display_stats();
                    } else if (pressed == 20003 && curr_stack > 0) {
                        container_exit(2500, INVENTORY_WINDOW_TYPE_NORMAL);
                        scroll = 0;
                        selected = -1;
                    } else if (pressed == 20001 && object(selected)) {
                        int k = key(selected);
                        inventoryActionBackdrop = renderInventory;
                        p.engine([&] {touchExplicitActions=true;inven_action_cursor(k,INVENTORY_WINDOW_TYPE_NORMAL);touchExplicitActions=false; });
                        inventoryActionBackdrop = {};
                        selected = -1;
                        inspect = false;
                        display_stats();
                    } else
                        inspectItem(pressed);
                }
                grabbed = false;
                pressed = -1;
            }
            if (e >= 3) {
                grabbed = false;
                pressed = -1;
                if (e == 4) p.done = true;
            }
        });
        if (p.active && !p.moved && !grabbed && object(pressed) && SDL_GetTicks() - p.downAt >= touch_hold_millis()) {
            grabbed = true;
            gsound_play_sfx_file("ipickup1");
        }
        if (!p.focused) {
            p.present();
            continue;
        }
        renderInventory();
        p.present();
    }
}
static std::vector<std::string> nativeItemDescription;
static void nativeCollectDescription(char* text)
{
    if (text) nativeItemDescription.emplace_back(text);
}
static void nativeUseItemOnLoop(Object* target)
{
    NativePanel p;
    SDL_FRect pack { 80, 195, 1430, 825 }, targetBox { 1540, 195, 940, 355 }, details { 1540, 575, 940, 435 };
    SDL_FRect back { 90, 1050, 300, 80 }, cancel { 1550, 1045, 425, 90 }, use { 1990, 1045, 490, 90 };
    SDL_FRect open { 1160, 1050, 335, 80 };
    float scroll = 0, startScroll = 0, detailScroll = 0, detailStart = 0, detailMax = 0;
    int pressed = -1, selected = -1;
    auto cell = [&](int i) { return SDL_FRect { pack.x + 15 + (i % 4) * 350, pack.y + 15 + (i / 4) * 174 - scroll, 335, 160 }; };
    auto selectedItem = [&]() -> Object* { return selected >= 0 && selected < pud->length ? pud->items[selected].item : nullptr; };
    auto hit = [&](float x, float y) {
        if (inside(pack, x, y)) {
            for (int i = 0; i < pud->length; ++i) if (inside(cell(i), x, y)) return i;
            return -2;
        }
        if (inside(back, x, y) && curr_stack > 0) return 10001;
        if (inside(open, x, y) && selectedItem() && item_get_type(selectedItem()) == ITEM_TYPE_CONTAINER) return 10002;
        if (inside(cancel, x, y)) return 10003;
        if (inside(use, x, y) && selectedItem()) return 10004;
        return -1;
    };
    while (!p.done && !game_user_wants_to_quit) {
        p.poll([&](int e) {
            if (e == 0) {
                pressed = hit(p.x, p.y);
                startScroll = scroll;
                detailStart = detailScroll;
                if (pressed >= 10001) gsound_red_butt_press(0, 0);
            }
            if (e == 1 && p.moved) {
                if (inside(pack, p.sx, p.sy)) scroll = std::clamp(startScroll - (p.y - p.sy), 0.f, std::max(0.f, ((pud->length + 3) / 4) * 174.f - pack.h + 30));
                if (inside(details, p.sx, p.sy)) detailScroll = std::clamp(detailStart - (p.y - p.sy), 0.f, detailMax);
            }
            if (e == 2) {
                if (!p.moved && pressed == hit(p.x, p.y)) {
                    if (pressed >= 10001) gsound_red_butt_release(0, 0);
                    if (pressed == 10003) p.done = true;
                    else if (pressed == 10004) {
                        Object* item = selectedItem();
                        if (item) p.engine([&] { action_use_an_item_on_object(stack[0], target, item); });
                        p.done = true;
                    } else if (pressed == 10001) {
                        p.engine([&] { container_exit(2500, INVENTORY_WINDOW_TYPE_USE_ITEM_ON); });
                        selected = -1;
                        scroll = 0;
                    } else if (pressed == 10002) {
                        p.engine([&] { stack_offset[curr_stack] = selected; container_enter(1000, INVENTORY_WINDOW_TYPE_USE_ITEM_ON); });
                        selected = -1;
                        scroll = 0;
                    } else if (pressed >= 0 && pressed < pud->length) {
                        selected = pressed;
                        detailScroll = 0;
                        nativeItemDescription.clear();
                        obj_examine_func(stack[0], selectedItem(), nativeCollectDescription);
                        gsound_play_sfx_file("ipickup1");
                    }
                }
                pressed = -1;
            }
            if (e >= 3) {
                pressed = -1;
                if (e == 4) p.done = true;
            }
        });
        if (!p.focused) { p.present(); continue; }
        p.background("USE ITEM ON OBJECT");
        p.ui.heading("PACK", { 95, 139, 500, 45 }, 32, gold, false);
        p.ui.fit(std::to_string(pud->length) + " ITEMS", { 1190, 139, 300, 45 }, 28, muted, true);
        p.screen(pack);
        SDL_Rect clip { int(pack.x + 10), int(pack.y + 10), int(pack.w - 20), int(pack.h - 20) };
        SDL_RenderSetClipRect(gSdlRenderer, &clip);
        for (int i = 0; i < pud->length; ++i) {
            auto r = cell(i);
            if (r.y + r.h < pack.y || r.y > pack.y + pack.h) continue;
            auto entry = pud->items[i];
            fill(r, i == selected ? SDL_Color { 52, 53, 35, 255 } : SDL_Color { 32, 39, 26, 255 });
            outline(r, i == selected ? gold : muted, 3);
            p.item(entry.item, { r.x + 14, r.y + 7, r.w - 28, 109 });
            p.ui.fit(item_name(entry.item), { r.x + 9, r.y + 123, r.w - 18, 28 }, 24, muted, true);
            if (entry.quantity > 1) p.ui.fit("x" + std::to_string(nativeStackCount(entry)), { r.x + r.w - 100, r.y + 5, 95, 29 }, 24, muted, true);
        }
        SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        p.screen(targetBox);
        p.ui.heading("TARGET", { 1580, 212, 820, 52 }, 41, gold, false);
        p.art(target->fid, { 1590, 270, 335, 245 }, target->rotation);
        p.ui.fit(object_name(target), { 1930, 325, 520, 95 }, 37, green, true);
        p.screen(details);
        Object* item = selectedItem();
        if (item) {
            p.ui.fit(item_name(item), { 1570, 594, 880, 58 }, 38, green, true);
            float y = 670 - detailScroll;
            clip = { int(details.x + 22), int(details.y + 88), int(details.w - 44), int(details.h - 112) };
            SDL_RenderSetClipRect(gSdlRenderer, &clip);
            for (auto& line : nativeItemDescription) {
                for (auto& row : p.ui.wrap(line, details.w - 90, 29)) {
                    p.ui.text(row, details.x + 45, y, 29, green);
                    y += 39;
                }
                y += 16;
            }
            detailMax = std::max(0.f, y + detailScroll - details.y - details.h + 25);
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        } else p.ui.fit("SELECT AN ITEM", { 1590, 710, 840, 90 }, 38, muted, true);
        if (curr_stack > 0) p.ui.plate(back, "BACK", p.active && pressed == 10001, false, 37);
        if (item && item_get_type(item) == ITEM_TYPE_CONTAINER) p.ui.plate(open, "OPEN", p.active && pressed == 10002, false, 37);
        p.ui.plate(cancel, "CANCEL", p.active && pressed == 10003, false, 40);
        p.ui.plate(use, "USE ON TARGET", p.active && pressed == 10004, !item, 40);
        p.present();
    }
}
static void nativeLootLoop(const std::function<int(int, int)>& move, const std::function<void(int)>& command, int corpseCount, const std::function<int()>& corpseIndex)
{
    NativePanel p;
    SDL_FRect packs[2] = { { 80, 200, 885, 820 }, { 1590, 200, 885, 820 } }, open { 1020, 770, 515, 70 }, back[2] = { { 80, 1060, 300, 70 }, { 1590, 1060, 300, 70 } }, done { 2150, 1060, 325, 70 }, take { 1020, 850, 515, 90 }, previous { 1020, 960, 245, 70 }, next { 1290, 960, 245, 70 };
    float scroll[2] = { 0, 0 }, startScroll = 0, detailScroll = 0, detailStart = 0, detailMax = 0;
    SDL_FRect details { 1020, 585, 515, 165 };
    int side = -1, index = -1, selectedSide = -1, selectedIndex = -1, button = -1;
    bool grabbed = false;
    auto inv = [&](int side) { return side == 0 ? pud : target_pud; };
    auto cell = [&](int side, int i) {auto r=packs[side];return SDL_FRect{r.x+15+(i%2)*430,r.y+16+(i/2)*182-scroll[side],415,168}; };
    auto at = [&](float x, float y, int& side, int& index) {side=-1;index=-1;for(int n=0;n<2;++n)if(inside(packs[n],x,y)){side=n;for(int i=0;i<inv(n)->length;++i)if(inside(cell(n,i),x,y)){index=i;break;}break;} };
    auto object = [&](int side, int index) -> Object* { return side >= 0 && index >= 0 && index < inv(side)->length ? inv(side)->items[index].item : nullptr; };
    while (!p.done && !game_user_wants_to_quit) {
        p.poll([&](int e) {
            if (e == 0) {
                at(p.x, p.y, side, index);
                detailStart = detailScroll;
                startScroll = side >= 0 ? scroll[side] : 0;
                grabbed = false;
                button = inside(done, p.x, p.y) ? 0 : inside(take, p.x, p.y) ? 1
                    : corpseCount > 1 && inside(next, p.x, p.y)              ? 2
                    : inside(open, p.x, p.y)                                 ? 3
                    : inside(back[0], p.x, p.y)                              ? 4
                    : inside(back[1], p.x, p.y)                              ? 5
                    : corpseCount > 1 && inside(previous, p.x, p.y)          ? 6
                                                                             : -1;
                if (button >= 0) gsound_red_butt_press(0, 0);
            }
            if (e == 1 && p.moved && !grabbed && side >= 0) scroll[side] = std::clamp(startScroll - (p.y - p.sy), 0.f, std::max(0.f, ((inv(side)->length + 1) / 2) * 182.f - packs[side].h + 32));
            if (e == 1 && p.moved && inside(details, p.sx, p.sy)) detailScroll = std::clamp(detailStart - (p.y - p.sy), 0.f, detailMax);
            if (e == 2) {
                int to, idx;
                at(p.x, p.y, to, idx);
                if (grabbed && to >= 0 && to != side && object(side, index)) {
                    int rc = 0;
                    p.engine([&] { rc = move(side, index); });
                    if (rc == 1) p.done = true;
                    selectedIndex = -1;
                    nativeItemDescription.clear();
                    gsound_play_sfx_file("iputdown");
                } else if (!p.moved) {
                    if (button >= 0) gsound_red_butt_release(0, 0);
                    if (button == 0 && inside(done, p.x, p.y))
                        p.done = true;
                    else if (button == 1 && inside(take, p.x, p.y) && !gIsSteal) {
                        p.engine([&] { command(0); });
                        selectedIndex = -1;
                    } else if ((button == 2 && inside(next, p.x, p.y)) || (button == 6 && inside(previous, p.x, p.y))) {
                        p.engine([&] { command(button == 2 ? 1 : -1); });
                        selectedIndex = -1;
                        selectedSide = -1;
                        nativeItemDescription.clear();
                        scroll[1] = 0;
                    } else if (button == 3 && inside(open, p.x, p.y) && object(selectedSide, selectedIndex) && item_get_type(object(selectedSide, selectedIndex)) == ITEM_TYPE_CONTAINER) {
                        p.engine([&] {if(selectedSide)target_stack_offset[target_curr_stack]=selectedIndex;else stack_offset[curr_stack]=selectedIndex;container_enter(selectedSide?2000:1000,INVENTORY_WINDOW_TYPE_LOOT); });
                        scroll[selectedSide] = 0;
                        selectedIndex = -1;
                    } else if (button >= 4 && button <= 5 && inside(back[button - 4], p.x, p.y)) {
                        p.engine([&] { container_exit(button == 4 ? 2500 : 2501, INVENTORY_WINDOW_TYPE_LOOT); });
                        scroll[button - 4] = 0;
                        selectedIndex = -1;
                    } else if (Object* item = object(side, index)) {
                        selectedSide = side;
                        selectedIndex = index;
                        detailScroll = 0;
                        nativeItemDescription.clear();
                        obj_examine_func(stack[0], item, nativeCollectDescription);
                        gsound_play_sfx_file("ipickup1");
                    }
                }
                grabbed = false;
                side = -1;
                index = -1;
                button = -1;
            }
            if (e >= 3) {
                grabbed = false;
                side = -1;
                index = -1;
                button = -1;
                if (e == 4) p.done = true;
            }
        });
        if (p.active && !p.moved && !grabbed && object(side, index) && SDL_GetTicks() - p.downAt >= touch_hold_millis()) {
            grabbed = true;
            gsound_play_sfx_file("ipickup1");
        }
        if (!p.focused) {
            p.present();
            continue;
        }
        p.background(gIsSteal ? "STEAL" : "LOOT");
        for (int n = 0; n < 2; ++n) {
            auto r = packs[n];
            p.ui.fit(object_name(n ? target_stack[target_curr_stack] : stack[curr_stack]), { r.x, 143, r.w, 42 }, 34, gold, true);
            p.screen(r);
            SDL_Rect clip { int(r.x + 12), int(r.y + 12), int(r.w - 24), int(r.h - 24) };
            SDL_RenderSetClipRect(gSdlRenderer, &clip);
            for (int i = 0; i < inv(n)->length; ++i) {
                auto c = cell(n, i);
                if (c.y + c.h < r.y || c.y > r.y + r.h) continue;
                auto entry = inv(n)->items[i];
                fill(c, { 32, 39, 26, 255 });
                outline(c, n == selectedSide && i == selectedIndex ? gold : muted, 2);
                p.item(entry.item, { c.x + 15, c.y + 7, c.w - 30, 110 });
                p.ui.fit(item_name(entry.item), { c.x + 10, c.y + 123, c.w - 20, 35 }, 26, muted, true);
                p.ui.fit("x" + std::to_string(nativeStackCount(entry)), { c.x + c.w - 100, c.y + 6, 90, 30 }, 24, muted, true);
            }
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            if (grabbed && n != side) outline(r, inside(r, p.x, p.y) ? green : gold, 5);
        }
        Object* selected = object(selectedSide, selectedIndex);
        p.screen({ 1020, 200, 515, 300 });
        if (selected)
            p.item(selected, { 1040, 215, 475, 270 });
        else
            p.art(i_fid, { 1140, 210, 260, 280 }, ROTATION_SW);
        if (selected) {
            p.ui.fit(item_name(selected), { 1020, 515, 515, 65 }, 28, green, true);
            float y = 595 - detailScroll;
            SDL_Rect clip { int(details.x), int(details.y), int(details.w), int(details.h) };
            SDL_RenderSetClipRect(gSdlRenderer, &clip);
            for (auto& line : nativeItemDescription)
                for (auto& row : p.ui.wrap(line, 495, 25)) {
                    p.ui.text(row, 1030, y, 25, green);
                    y += 34;
                }
            detailMax = std::max(0.f, y + detailScroll - details.y - details.h);
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
        }
        if (selected && item_get_type(selected) == ITEM_TYPE_CONTAINER) p.ui.plate(open, "OPEN", button == 3, false, 38);
        if (curr_stack) p.ui.plate(back[0], "BACK", button == 4, false, 40);
        if (target_curr_stack) p.ui.plate(back[1], "BACK", button == 5, false, 40);
        p.ui.plate(take, "TAKE ALL", button == 1, gIsSteal, 45);
        if (corpseCount > 1) {
            p.ui.fit("BODY " + std::to_string(corpseIndex() + 1) + " / " + std::to_string(corpseCount), { 1020, 914, 515, 39 }, 29, green, true);
            p.ui.plate(previous, "< PREV", button == 6, false, 33);
            p.ui.plate(next, "NEXT >", button == 2, false, 33);
        }
        p.ui.plate(done, "DONE", button == 0, false, 43);
        p.ui.fit("HOLD TO TRANSFER", { 400, 1060, 1100, 65 }, 28, muted);
        if (grabbed && object(side, index)) {
            SDL_FRect r { p.x - 150, p.y - 225, 300, 200 };
            fill(r, { 66, 61, 33, 255 });
            outline(r, gold, 4);
            p.item(object(side, index), { r.x + 10, r.y + 10, r.w - 20, r.h - 20 });
        }
        p.present();
    }
}

static void nativeBarterLoop(Object* npc, Object* playerTable, Object* npcTable)
{
    NativePanel p;
    Object* owners[] = { inven_dude, playerTable, npcTable, npc };
    SDL_FRect boxes[4];
    for (int i = 0; i < 4; ++i)
        boxes[i] = { 30.f + i * 635, 670, 610, 330 };
    SDL_FRect offer { 40, 1030, 490, 115 }, talk { 2020, 1030, 490, 115 };
    float scroll[4] = { 0 }, start = 0;
    int side = -1, index = -1, button = -1;
    bool grabbed = false;
    std::string notice;
    auto cell = [&](int n, int i) { return SDL_FRect { boxes[n].x + 15, boxes[n].y + 15 + i * 150 - scroll[n], 580, 140 }; };
    auto at = [&](float x, float y, int& n, int& i) {n=i=-1;for(int a=0;a<4;++a)if(inside(boxes[a],x,y)){n=a;for(int b=0;b<owners[a]->data.inventory.length;++b)if(inside(cell(a,b),x,y)){i=b;break;}break;} };
    auto valid = [&]() { return side >= 0 && index >= 0 && index < owners[side]->data.inventory.length; };
    while (!p.done && !game_user_wants_to_quit) {
        p.poll([&](int e) {
            if (e == 0) {
                at(p.x, p.y, side, index);
                button = inside(talk, p.x, p.y) ? 0 : inside(offer, p.x, p.y) ? 1
                                                                              : -1;
                if (button >= 0) gsound_red_butt_press(0, 0);
                start = side >= 0 ? scroll[side] : 0;
                grabbed = false;
            }
            if (e == 1 && p.moved && !grabbed && side >= 0) scroll[side] = std::clamp(start - (p.y - p.sy), 0.f, std::max(0.f, owners[side]->data.inventory.length * 150.f - boxes[side].h + 30));
            if (e == 2) {
                int dest, j;
                at(p.x, p.y, dest, j);
                if (grabbed && valid() && dest == (side ^ 1)) {
                    auto entry = owners[side]->data.inventory.items[index];
                    int count = 1;
                    p.engine([&] {if(entry.quantity>1)count=do_move_timer(INVENTORY_WINDOW_TYPE_MOVE_ITEMS,entry.item,entry.quantity);if(count>0){int rc=item_move_force(owners[side],owners[dest],entry.item,count);if(rc!=0){MessageListItem m;m.num=side<2?26:25;if(message_search(&inventry_message_file,&m)){notice=m.text;display_print(m.text);}}else gsound_play_sfx_file("iputdown");} });
                } else if (!p.moved) {
                    if (button >= 0) gsound_red_butt_release(0, 0);
                    if (button == 0 && inside(talk, p.x, p.y))
                        p.done = true;
                    else if (button == 1 && inside(offer, p.x, p.y)) {
                        if (playerTable->data.inventory.length || npcTable->data.inventory.length) {
                            int rc = barter_attempt_transaction(inven_dude, playerTable, npc, npcTable);
                            MessageListItem m;
                            m.num = rc == 0 ? 27 : 28;
                            if (message_search(&inventry_message_file, &m)) {
                                notice = m.text;
                                p.engine([&] { gdialog_display_msg(m.text); });
                            }
                        }
                    } else if (valid()) {
                        nativeItemDescription.clear();
                        obj_examine_func(obj_dude, owners[side]->data.inventory.items[index].item, nativeCollectDescription);
                        notice = nativeItemDescription.empty() ? "" : nativeItemDescription.front();
                        gsound_play_sfx_file("ipickup1");
                    }
                }
                grabbed = false;
                side = index = -1;
            }
            if (e >= 3) {
                grabbed = false;
                side = index = -1;
                if (e == 4) p.done = true;
            }
        });
        if (p.active && !p.moved && !grabbed && valid() && SDL_GetTicks() - p.downAt >= touch_hold_millis()) {
            grabbed = true;
            gsound_play_sfx_file("ipickup1");
        }
        get_input();
        p.dialogueTop();
        p.ui.tile("metal-tile", { 0, 615, W, 564 }, 246, 180);
        const char* labels[] = { "YOUR INVENTORY", "YOUR OFFER", "THEIR OFFER", "THEIR INVENTORY" };
        for (int n = 0; n < 4; ++n) {
            scroll[n] = std::clamp(scroll[n], 0.f, std::max(0.f, owners[n]->data.inventory.length * 150.f - boxes[n].h + 30));
            auto r = boxes[n];
            p.ui.heading(labels[n], { r.x, 620, r.w, 45 }, 35);
            p.screen(r);
            SDL_Rect clip { int(r.x + 12), int(r.y + 12), int(r.w - 24), int(r.h - 24) };
            SDL_RenderSetClipRect(gSdlRenderer, &clip);
            auto& inv = owners[n]->data.inventory;
            for (int i = 0; i < inv.length; ++i) {
                auto c = cell(n, i);
                if (c.y + c.h < r.y || c.y > r.y + r.h) continue;
                auto entry = inv.items[i];
                fill(c, { 29, 39, 22, 255 });
                outline(c, grabbed && side == n && index == i ? gold : muted, 2);
                p.item(entry.item, { c.x + 10, c.y + 10, 150, 110 });
                p.ui.fit(item_name(entry.item), { c.x + 175, c.y + 37, 395, 85 }, 27, muted);
                p.ui.fit("x" + std::to_string(nativeStackCount(entry)), { c.x + 425, c.y + 4, 145, 30 }, 25, muted, true);
            }
            SDL_RenderSetClipRect(gSdlRenderer, nullptr);
            if (grabbed && n == (side ^ 1)) outline(r, inside(r, p.x, p.y) ? green : gold, 6);
        }
        p.ui.plate(offer, "OFFER", p.active && inside(offer, p.x, p.y), false, 55);
        p.ui.plate(talk, "TALK", p.active && inside(talk, p.x, p.y), false, 55);
        p.ui.fit("$" + std::to_string(item_total_cost(playerTable)), { 650, 1000, 600, 50 }, 32, green, true);
        p.ui.fit("$" + std::to_string(barter_compute_value(obj_dude, npc)), { 1290, 1000, 600, 50 }, 32, green, true);
        auto rows = p.ui.wrap(notice, 1420, 26);
        for (size_t i = 0; i < std::min<size_t>(rows.size(), 3); ++i)
            p.ui.text(rows[i], 570, 1050 + i * 30, 26, muted);
        if (grabbed && valid()) {
            SDL_FRect r { p.x - 150, p.y - 225, 300, 200 };
            fill(r, { 66, 61, 33, 255 });
            outline(r, gold, 4);
            p.item(owners[side]->data.inventory.items[index].item, { r.x + 10, r.y + 10, r.w - 20, r.h - 20 });
        }
        p.present();
    }
    item_move_all(npcTable, npc);
    item_move_all(playerTable, obj_dude);
    barter_end_to_talk_to();
}
