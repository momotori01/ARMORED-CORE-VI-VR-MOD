#pragma once
// The picture of the pages in the pause menu (pause_menu.hpp) and of the report's line during play (pause_button.hpp), in the look of
// the game's own pause menu. Composed only when something has changed; until its texts are there, what was shown before stays.
#include "coop_page.hpp"
#include "pause_button.hpp"
#include "pause_canvas.hpp"
#include "pause_menu.hpp"
#include "log.h"
#include <optional>

namespace ac6::pausemenu {
class Layer {
    using Rgba = canvas::Rgba;
    using Kind = canvas::Kind;
    static constexpr Rgba kText{226, 243, 247}, kDim{128, 146, 154}, kNote{186, 204, 210}, kMark{121, 203, 194}, kDark{15, 24, 31}, kLine{70, 86, 94, 110};
    static constexpr float kFirst = 157, kRow = 159, kStep = 63,  // kRow: the first row of the game itself, as measured on 12-23
                            kLeft = 690, kRight = 1830;
    // All texts of the pages are made when the pause menu opens: 10 MB at 1440 lines and 13 MB on the largest panel, in one language. With 8 MB there was no room for what
    // came after them, first of all the name of the guide (184). tests/pause_menu.cpp, room(): both languages and both views leave half of it free.
    static constexpr uint32_t kLetters = 64u << 20;
    canvas::Canvas board{kLetters};
    std::vector<canvas::Quad> quads, next, bar, both;
    std::optional<Face> drawn;
    std::optional<report::Face> told;
    std::wstring folder;  // for a test: where the pictures are files
    float high{1080};
    bool whole{}, japanese{};
    std::optional<Face> made;  // what prepare() was asked for last
    uint32_t lost{};           // texts without room, as the log has it

    void put(Kind kind, float x, float y, float w, float h, Rgba from, Rgba to, uint32_t at = 0, uint32_t wide = 0, uint32_t tall = 0) {
        next.push_back({{x, y, w, h}, from, to, kind, at, wide, tall});
    }
    void fill(float x0, float y0, float x1, float y1, Rgba c) { put(Kind::fill, x0, y0, x1 - x0, y1 - y0, c, c); }
    // `mid`: the middle of the line. align -1: x is the left edge, 0 the middle, 1 the right edge. Gives the width.
    float say(float x, float mid, std::wstring_view what, int size, bool bold = false, Rgba c = kText, int align = -1) {
        if (what.empty()) return 0;
        const auto* s = board.text(what, {size, bold ? FW_BOLD : FW_NORMAL, japanese}, high);
        if (!s) { whole = false; return 0; }
        if (!s->wide) return 0;
        const float w = s->wide / s->scale, h = s->high / s->scale;
        put(Kind::text, align < 0 ? x : align ? x - w : x - w / 2, mid - h / 2, w, h, c, c, s->at, s->wide, s->high);
        return w;
    }
    void chosen(float mid, float x0 = 116, float x1 = 606, bool dim = false) {
        if (dim) {                                  // under a text in kDim
            put(Kind::fill, x0, mid - 24, x1 - x0, 48, {46, 57, 63, 225}, {34, 43, 48, 200});
            fill(x0, mid - 25, x1, mid - 24, {120, 134, 140, 140});
            fill(x0, mid + 24, x1, mid + 25, {120, 134, 140, 110});
            return;
        }
        put(Kind::fill, x0, mid - 24, x1 - x0, 48, {150, 160, 164, 225}, {92, 104, 109, 200});
        fill(x0, mid - 25, x1, mid - 24, {210, 220, 224, 160});
        fill(x0, mid + 24, x1, mid + 25, {210, 220, 224, 120});
    }
    // Under the game's own list, whose letters stand on nothing: its column, to the end. Before snow they could not be read.
    void ground() {
        constexpr Rgba c{6, 9, 11, 225}, none{6, 9, 11, 0};
        put(Kind::under, -2000, -1000, 2640, 3080, c, c);
        put(Kind::under, 640, -1000, 260, 3080, c, none);
    }
    void head(std::wstring_view title) {
        fill(-2000, -1000, 3920, 2080, {6, 9, 11});     // nothing of the game's list under it shines through
        put(Kind::fill, 62, 38, 558, 47, {98, 118, 130, 235}, {20, 28, 34, 0});
        say(88, 62, title, 31, true);
    }
    void foot(const Texts& t, const Buttons& b, std::wstring_view line, float x, bool select, std::wstring_view sides) {
        say(x, 984, line, 23, false, kNote);
        fill(-2000, 1008, 3920, 2080, {12, 16, 22, 255});
        fill(-2000, 1008, 3920, 1009, {110, 122, 128, 255});
        float at = 96;
        const auto key = [&](std::wstring_view letter, Rgba c, std::wstring_view what) {
            if (letter.size() > 1) at += say(at, 1040, letter, 24, true, c) + 8;
            else {
                put(Kind::ring, at, 1026, 28, 28, c, c);
                say(at + 14, 1040, letter, 18, true, c, 0);
                at += 36;
            }
            at += say(at, 1040, L":", 24, true) + 8;
            at += say(at, 1040, what, 24, true) + 28;
        };
        if (select) key(b.accept, {118, 190, 130}, t.select);
        key(b.back, {206, 96, 88}, t.back);
        if (sides.empty()) return;
        put(Kind::left, at, 1031, 18, 18, kText, kText);
        put(Kind::right, at + 28, 1031, 18, 18, kText, kText);
        at += 58;
        at += say(at, 1040, L":", 24, true) + 8;
        say(at, 1040, sides, 24, true);
    }
    void rows(const Face& f) {
        int shown = 0, i = 0;
        const auto here = [&](int row) { return options::group(row) == f.item && f.set.there[size_t(row)]; };
        for (const auto row : options::kOrder) shown += here(row);
        for (const auto row : options::kOrder) {
            if (!here(row)) continue;
            const float y = 150 + 68.f * i;
            const bool on = f.deep && row == f.row, grey = f.set.grey[size_t(row)];
            const auto w = options::words(row, f.japanese, grey);
            const int value = f.set.on[size_t(row)];
            const Rgba c = grey ? kDim : kText;
            const float mid = kRight - 230;
            if (on) chosen(y, kLeft, kRight, grey);
            say(kLeft + 28, y, w.name, 26, on, c);
            if (row == options::Volume) {
                fill(mid - 150, y - 6, mid + 90, y + 6, {48, 62, 69});
                if (value) fill(mid - 150, y - 6, mid - 150 + 2.4f * value, y + 6, grey ? Rgba{80, 96, 102} : kMark);
                say(mid + 170, y, std::to_wstring(value) + L"%", 24, on, c, 1);
            } else say(mid, y, w.at[std::min<size_t>(size_t(value), w.at.size() - 1)], 25, on, c, 0);
            if (on && !grey) {
                put(Kind::left, mid - 206, y - 9, 18, 18, {20, 28, 32}, {20, 28, 32});
                put(Kind::right, mid + 188, y - 9, 18, 18, {20, 28, 32}, {20, 28, 32});
            }
            if (++i < shown) fill(kLeft, y + 34, kRight, y + 35, kLine);
        }
    }
    void record(const Face& f) {
        const auto w = report::words(f.japanese);
        float y = 158;
        if (f.kept) {
            say(kLeft + 28, y, w.ready[0], 30, true, {150, 232, 222});
            say(kLeft + 28, y + 56, w.ready[1], 26);
            y += 150;
        } else {
            if (f.deep) chosen(y, kLeft, kRight, f.busy);
            say(kLeft + 28, y, w.press, 28, true, f.busy ? kDim : kText);
            y += 84;
            if (f.busy) say(kLeft + 28, y, w.busy, 24, false, {240, 214, 140}), y += 64;
        }
        for (const auto line : w.about) say(kLeft + 28, y, line, 24, false, kNote), y += line.empty() ? 26.f : 44.f;
    }
    void menu(const Face& f) {
        const auto t = texts(f.japanese);
        head(t.title);
        int lines = 0, at = 0;
        for (int i = 0; i < Items; ++i) lines += listed(f, i);
        fill(90, 128, 92, kFirst + kStep * (lines - 1) + 47, {150, 166, 172, 160});
        for (int i = 0; i < Items; ++i) {
            if (!listed(f, i)) continue;
            const float y = kFirst + kStep * at++;
            if (i == f.item && f.deep) {
                fill(116, y - 24, 606, y + 24, {60, 74, 80, 170});
                fill(116, y - 24, 120, y + 24, kMark);
            } else if (i == f.item) chosen(y);
            say(160, y, t.item[size_t(i)], 27, true);
        }
        fill(kLeft - 24, 104, kRight + 24, 960, {18, 25, 31, 190});
        if (settings(f.item)) rows(f);
        else if (f.item == Report) record(f);
        const bool row = f.deep && settings(f.item);
        foot(t, buttons(f.by, f.japanese), row ? options::words(f.row, f.japanese, f.set.grey[size_t(f.row)]).help : t.help[size_t(f.item)], kLeft, true, row ? t.change : std::wstring_view{});
    }
    // The lobby (coop_page.hpp): its rows, and beside them the pilots or what can be chosen.
    void lobby(const Face& f) {
        using namespace coopnative;
        const auto& c = *f.lobby;
        const auto& v = c.view;
        const bool ja = c.japanese;
        constexpr Rgba lit{150, 232, 222};
        constexpr float x = kLeft + 28;
        head(L"COOP");
        if (c.asks) {                                          // LEAVE LOBBY: is it meant?
            const auto q = cooppage::question(v, ja);
            fill(90, 128, 92, kFirst + kStep + 47, {150, 166, 172, 160});
            chosen(kFirst + kStep * float(!c.yes), 116, 606, false);
            say(160, kFirst, q.yes, 27, true);
            say(160, kFirst + kStep, q.no, 27, true);
            fill(kLeft - 24, 104, kRight + 24, 960, {18, 25, 31, 190});
            say(x, 150, q.first, 28, true);
            say(x, 196, q.second, 28, true);
            foot(texts(ja), buttons(f.by, ja), {}, kLeft, true, {});
            return;
        }
        const auto list = cooppage::rowsOf(v);
        fill(90, 128, 92, kFirst + kStep * float(list.size() - 1) + 47, {150, 166, 172, 160});
        for (size_t i = 0; i < list.size(); ++i) {
            const float y = kFirst + kStep * float(i);
            const bool dim = grey(list[i], v);
            if (list[i] == c.at) chosen(y, 116, 606, dim);
            say(160, y, rowText(list[i], v, ja).caption, 27, true, dim ? kDim : kText);
        }
        fill(kLeft - 24, 104, kRight + 24, 960, {18, 25, 31, 190});
        float y = 150;
        if (v.page == coopnative::Page::Join || v.page == coopnative::Page::Invite) {
            for (const auto r : kRows) if (const auto i = choiceAt(r, v)) {
                const auto& o = v.choices[*i];
                if (r == c.at) fill(kLeft, y - 30, kLeft + 4, y + 56, kMark);
                say(x, y, coopnative::detail::plain(o.name), 28, true, o.gone ? kDim : kText);
                std::wstring what = o.mission;
                if (o.pilots) what = std::to_wstring(o.pilots) + L"/4" + (what.empty() ? L"" : L"　") + what;
                if (o.gone || o.mark == ac6::lobby::Mark::Other) what = rowText(r, v, ja).help;
                else if (o.out) what += (what.empty() ? L"" : L"　") + std::wstring(ja ? L"出撃中" : L"IN MISSION");
                else if (o.invited) what += (what.empty() ? L"" : L"　") + std::wstring(ja ? L"招待中" : L"INVITED");
                say(x, y + 38, what, 22, false, kNote);
                y += 110;
            }
        } else if (v.in()) {
            say(x, y, (ja ? L"ミッション：" : L"Mission: ") + (v.mission.empty() ? std::wstring(L"-") : v.mission), 26, true);
            say(kRight - 28, y, (ja ? L"難易度調整：" : L"Difficulty: ") + std::wstring(scaleName(v.scale, ja)), 23, false, kNote, 1);
            fill(kLeft, y + 34, kRight, y + 35, kLine);
            y += 90;
            for (size_t i = 0; i < v.lines.size(); ++i, y += 110) {
                const auto& l = v.lines[i];
                if (const auto at = lineAt(c.at, v); at && *at == i) fill(kLeft, y - 30, kLeft + 4, y + 56, kMark);
                say(x, y, coopnative::detail::plain(l.name), 28, true);
                say(x, y + 38, doing(l, i == 0, ja), 22, false, kNote);
                if (v.page == coopnative::Page::Voices) say(kRight - 28, y + 6, l.sound.muted ? std::wstring(ja ? L"ミュート" : L"MUTED") : percent(l.sound), 26, true, l.sound.muted ? kDim : kText, 1);
                else say(kRight - 28, y + 6, l.ready ? L"READY" : L"-", 26, true, l.ready ? lit : kDim, 1);
            }
        } else say(x, y, rowText(Row::Coop, v, ja).help, 25, false, kNote);
        const auto now = statusText(v, ja);
        if (!now.empty()) say(x, 900, now, 24, true, lit);
        const auto help = rowText(c.at, v, ja).help;
        const bool turns = lineAt(c.at, v) || act(c.at, v) == Act::Scale;
        const auto t = texts(ja);
        foot(t, buttons(f.by, ja), help == now ? std::wstring{} : help, kLeft, true, turns ? t.change : std::wstring_view{});
    }
    // At the title, as one more row of the game's own list: what opens the lobby there (coop_title.hpp). The rows of that list stand in the
    // middle, 42 apart and as large as this one, the last of them at 932; the line of its rights begins at 1010 (seen on 2026-12-27).
    void entry(const Face& f) {
        constexpr float x = 960, y = 974;
        constexpr Rgba yellow{240, 214, 140};
        const float end = x + say(x, y, L"COOP", 17, true, kText, 0) / 2 + 14;
        const auto key = padnames::name(f.opens, f.japanese);
        if (key.size() > 1) { say(end, y, key, 17, true, yellow); return; }
        put(Kind::ring, end, y - 11, 22, 22, yellow, yellow);
        say(end + 11, y, key, 15, true, yellow, 0);
    }
    // The font of the game's rows has no Japanese letters: the name of the guide over its empty row (pause_rows.hpp).
    void name(int row) { say(160, kRow + kStep * row, L"VR操作説明", 28, true); }
    void controls(const Face& f, bool pictures = true) {
        const auto t = texts(f.japanese);
        const size_t ja = f.japanese;
        const auto& page = guide::page(f.normal, f.page);
        constexpr float px = 62, py = 124, pw = 1130, ph = 790;
        head(f.japanese ? L"VR操作説明" : L"VR CONTROLS");
        // One small bar for each page, and the name of this one between the arrows.
        put(Kind::left, 690, 53, 18, 18, kText, kText);
        const float end = 726 + say(726, 62, page.name[ja], 28, true);
        put(Kind::right, end + 18, 53, 18, 18, kText, kText);
        const int pages = guide::pages(f.normal);
        for (int i = 0; i < pages; ++i) fill(1858 - 52.f * (pages - i), 60, 1858 - 52.f * (pages - i) + 44, 65, i == f.page ? kMark : Rgba{60, 74, 80});
        // Without the file of its picture a page is its text alone.
        const auto* const s = page.picture[0] && pictures ? board.picture(page.picture, folder) : nullptr;
        const bool picture = page.picture[0] && !(s && !s->wide);
        const float x0 = picture ? 1222.f : px, x1 = 1858, text = picture ? x0 : 760.f;
        if (picture && pictures) {
            if (!s) whole = false;
            else put(Kind::picture, px, py, pw, ph, {255, 255, 255}, {255, 255, 255}, s->at, s->wide, s->high);
        }
        // The marks in the picture: a dim number for each part, and the chosen one lit in its frame.
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < page.count; ++i) for (const auto& b : page.entry[size_t(i)].box) {
                const bool on = i == f.pick;
                if (!b[2] || !picture || on != (pass == 1)) continue;
                const float x = px + pw * b[0] / 1000, y = py + ph * b[1] / 1000, w = pw * b[2] / 1000, h = ph * b[3] / 1000;
                if (on) {
                    put(Kind::fill, x - 8, y - 8, w + 16, h + 16, {121, 255, 236, 22}, {121, 255, 236, 22});
                    put(Kind::frame, x - 12, y - 12, w + 24, h + 24, {121, 255, 236, 90}, {121, 255, 236, 90}, 0, 8);
                    put(Kind::frame, x - 9, y - 9, w + 18, h + 18, {190, 255, 246}, {190, 255, 246}, 0, 3);
                } else put(Kind::frame, x - 5, y - 5, w + 10, h + 10, {121, 203, 194, 150}, {121, 203, 194, 150}, 0, 2);
                const float r = on ? 21.f : 16.f, cx = std::clamp(b[4] & 1 ? x + w + 9 : x - 9, px + r, px + pw - r), cy = std::clamp(b[4] & 2 ? y + h + 9 : y - 9, py + r, py + ph - r);
                put(Kind::disc, cx - r - 2, cy - r - 2, 2 * r + 4, 2 * r + 4, {6, 9, 11, 220}, {6, 9, 11, 220});
                put(Kind::disc, cx - r, cy - r, 2 * r, 2 * r, on ? Rgba{190, 255, 246} : Rgba{98, 160, 154}, on ? Rgba{190, 255, 246} : Rgba{98, 160, 154});
                say(cx, cy, std::to_wstring(i + 1), on ? 25 : 19, true, kDark, 0);
            }
        const float wide = picture ? x1 : 700.f;
        for (int i = 0; i < page.count; ++i) {
            const float y = py + 24 + 56.f * i;
            const bool on = i == f.pick;
            if (on) chosen(y, x0, wide);
            put(Kind::disc, x0 + 10, y - 16, 32, 32, on ? Rgba{190, 255, 246} : kMark, on ? Rgba{190, 255, 246} : kMark);
            say(x0 + 26, y, std::to_wstring(i + 1), 20, true, kDark, 0);
            say(x0 + 56, y, page.entry[size_t(i)].name[ja], 24, on);
        }
        const auto& e = page.entry[size_t(f.pick)];
        float y = picture ? py + 24 + 56.f * page.count + 24 : py;
        fill(text, y, x1, y + 330, {18, 25, 31, 190});
        fill(text, y, text + 4, y + 330, kMark);
        say(text + 24, y + 34, e.name[ja], 25, true, {150, 232, 222});
        y += 84;
        for (const auto line : e.help[ja]) say(text + 24, y, line, 23, false, kText), y += 41;
        foot(t, buttons(f.by, f.japanese), {}, px, false, t.turn);
    }
public:
    void from(std::wstring where) { folder = std::move(where); }  // without it: canvas::beside()
    // Last of all overlays of this copy. Leaves `bp` alone when there is nothing to show.
    void bind(ervr::BlitParams& bp, ID3D12Device* dev, unsigned w, unsigned h, const Face& face, const report::Face& line) {
        if (compose(dev, bp.dstFormat, w, h, face, line)) board.bind(bp, w, h, both);
    }
    // The same over the game's own finished picture, for a window without a panel. A Layer of its own.
    void window(ID3D12Device* dev, ID3D12CommandQueue* queue, ID3D12Resource* picture, D3D12_RESOURCE_STATES state, const Face& face, const report::Face& line) {
        const auto size = picture->GetDesc();
        if (compose(dev, size.Format, unsigned(size.Width), size.Height, face, line)) (void)board.paint(queue, picture, state, both);
    }
private:
    [[nodiscard]] bool compose(ID3D12Device* dev, DXGI_FORMAT format, unsigned w, unsigned h, const Face& face, const report::Face& line) {
        const bool page = face.screen != Screen::closed || face.name >= 0 || face.list > 0 || face.title || face.update.state, words = line.line != report::Face::Line::none;
        if (!page) drawn.reset(), quads.clear();
        if (!words) told.reset(), bar.clear();
        if ((!page && !words && !face.soon) || !w || !h || !board.ready(dev, format)) return false;
        if (high != float(h)) high = float(h), drawn.reset(), told.reset(), made.reset();
        if (face.soon) prepare(face);
        if (page && drawn != face) {
            next.clear();
            whole = true;
            japanese = face.japanese;
            if (face.screen == Screen::menu) menu(face);
            else if (face.screen == Screen::guide) controls(face);
            else if (face.screen == Screen::coop) { if (face.lobby) lobby(face); }
            else {
                if (face.list > 0) ground();
                if (face.name >= 0) name(face.name);
                if (face.title) entry(face);
                if (face.update.state) {
                    fill(424, 52, 1496, 100, {12, 21, 28, 222});
                    fill(424, 52, 429, 100, kMark);
                    say(960, 76, garageupdate::line(face.update, japanese), 20, true, kText, 0);
                    if(face.update.confirm) {
                        const bool install=face.update.state==garageupdate::Offer || face.update.state==garageupdate::Error;
                        fill(0,0,1920,1080,{2,5,10,114});
                        fill(560,418,1360,662,{12,21,27,247});
                        fill(560,418,1360,420,kMark);
                        say(960,475,install?(japanese?L"アップデートして再起動しますか？":L"Update and restart?"):
                            (japanese?L"アップデートを取り消しますか？":L"Cancel the update?"),28,true,kText,0);
                        if(install) say(960,524,japanese?L"ダウンロード後、ゲームを通常終了すると更新して再起動します。":
                            L"After the download, quit the game normally to install and restart.",19,false,kNote,0);
                        for(int i=0;i<2;i++) {
                            const float x=i?1070.f:850.f;
                            const bool selected=face.update.yes==(i==0);
                            fill(x-92,566,x+92,620,selected?kText:kDark);
                            const wchar_t* label = japanese ? (i ? L"いいえ" : L"はい") : (i ? L"No" : L"Yes");
                            say(x,593,label,26,true,selected?kDark:kText,0);
                        }
                    }
                }
            }
            if (whole) quads.swap(next), drawn = face;
            else if (drawn && (drawn->screen != face.screen || drawn->japanese != face.japanese)) drawn.reset(), quads.clear();
        }
        if (words && told != line) {
            next.clear();
            whole = true;
            japanese = line.japanese;
            const float wide = say(960, 26, report::text(line), 20, true, line.line == report::Face::Line::recording ? Rgba{255, 176, 164} : kText, 0);
            if (whole) {
                bar.assign(1, {{960 - wide / 2 - 20, 6, wide + 40, 40}, {14, 11, 10, 170}, {14, 11, 10, 170}, Kind::fill});
                bar.insert(bar.end(), next.begin(), next.end());
                told = line;
            }
        }
        if (const auto n = board.textLost(); n != std::exchange(lost, n) && n) {
            LOGW("Pause menu: no room for %u texts (%u of %u KB)", n, board.textBytes() / 1024, kLetters / 1024);
        }
        both = quads;
        both.insert(both.end(), bar.begin(), bar.end());
        return !both.empty();
    }
    // The texts of the pages are made while the pause menu stands, before anybody opens one. The pictures wait for the guide.
    void prepare(const Face& like) {
        Face f;
        f.japanese = like.japanese;
        f.normal = like.normal;
        f.set = like.set;
        f.coop = like.coop;
        if (made == f) return;
        made = f;
        japanese = f.japanese;
        const auto touch = [&](auto&& draw) { next.clear(); draw(); };
        if (f.japanese) touch([&] { name(0); });        // it stands there before anybody opens a page: first
        f.screen = Screen::menu;
        f.row = -1;
        for (f.item = 0; f.item < Items; ++f.item) if (listed(f, f.item))
            for (const bool deep : {false, true}) if (!deep || !settings(f.item)) f.deep = deep, touch([&] { menu(f); });
        f.deep = true;
        for (const auto row : options::kOrder) if (f.set.there[size_t(row)]) f.row = row, f.item = options::group(row), touch([&] { menu(f); });
        f.screen = Screen::guide;
        for (f.page = 0; f.page < guide::pages(f.normal); ++f.page)
            for (f.pick = 0; f.pick < guide::entries(f.normal, f.page); ++f.pick) touch([&] { controls(f, false); });
        next.clear();
    }
public:
    [[nodiscard]] size_t count() const noexcept { return both.size(); }
    [[nodiscard]] uint32_t textBytes() const noexcept { return board.textBytes(); }
    [[nodiscard]] uint32_t textLost() const noexcept { return board.textLost(); }
    [[nodiscard]] static constexpr uint32_t textRoom() noexcept { return kLetters; }
    // False: what was asked for last is not in the picture yet.
    [[nodiscard]] bool settled(const Face& face) const { return (face.screen == Screen::closed && face.name < 0 && face.list <= 0 && !face.title && !face.update.state) || drawn == face; }
    [[nodiscard]] bool settled(const report::Face& line) const { return told == line; }
    void release() { board.release(); quads.clear(); bar.clear(); both.clear(); drawn.reset(); told.reset(); made.reset(); }
};
}  // namespace ac6::pausemenu
