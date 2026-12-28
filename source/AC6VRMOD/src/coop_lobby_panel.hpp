#pragma once
// The list of the lobby as a picture: beside the rows of the garage menu, its lines at the same heights, so that the
// game's own bar and the line here read as one. Names as they are, READY lamps, volumes, mutes (AC6仕様.txt 325-331).
// Pure: a Look goes in, pixels come out. coop_lobby_draw.hpp puts them on the screen.
#include "coop_lobby_screen.hpp"
#include <Windows.h>
#include <map>
#include <tuple>

namespace ac6::coopnative {
struct Look {
    View view;
    std::optional<Row> cursor;                                 // the row under the cursor, while the COOP list has it
    LobbyEar ear;                                              // of LobbyVoice's order: the host first, without the own one
    bool japanese{true};
};
class LobbyPanel {
public:
    // In the 1920x1080 of the menu. The rows of the game's list are at 157 + 63.3 k, their bar is 48 high and ends at 835.
    // The first kSide columns lie over the end of those rows: nothing is there but the lamp of READY.
    static constexpr int kSide = 64, kLeft = 852 - kSide, kTop = 82, kList = 544, kWidth = kSide + kList, kHeight = 429, kShort = 366;
    struct Rgba { uint8_t r{}, g{}, b{}, a{}; bool operator==(const Rgba&) const = default; };  // straight alpha, sRGB
    [[nodiscard]] static bool shown(const View& v) { return v.in() || v.page == Page::Join; }
    [[nodiscard]] static constexpr int rowMid(size_t row) { return 157 - kTop + int(row * 633 + 5) / 10; }
    [[nodiscard]] const std::vector<Rgba>& pixels() const noexcept { return art; }
    [[nodiscard]] unsigned drawn() const noexcept { return times; }
    // The three choices of DIFFICULTY SCALING at the height of its row: their left edges and widths.
    [[nodiscard]] static constexpr std::pair<int, int> scaleAt(lobby::Scale s, bool ja) {
        constexpr std::pair<int, int> japanese[]{{116, 80}, {204, 190}, {402, 126}}, english[]{{24, 72}, {104, 236}, {348, 180}};
        return (ja ? japanese : english)[size_t(s)];
    }
    [[nodiscard]] static bool scales(const View& v) { return v.in() && v.page == Page::Main; }
    // MUTE ALL has the same row on the page of the voices.
    [[nodiscard]] static bool hushes(const View& v) { return v.in() && v.page == Page::Voices && v.hushed; }
    [[nodiscard]] static bool tall(const View& v) { return scales(v) || hushes(v); }
    // True: pixels() is what `l` looks like. Only draws when something that can be seen has changed.
    bool render(const Look& l) {
        const auto k = key(l);
        if (last && *last == k) return !art.empty();
        last = k;
        ++times;
        ok = true;
        art.assign(size_t(kWidth) * kHeight, Rgba{});
        const auto& v = l.view;
        const int high = tall(v) ? kHeight : kShort;
        fill(0, 0, kList, high, kBack);
        for (const int x : {0, kList - 3}) for (const int y : {0, high - 3}) fill(x, y, 3, 3, kPlain);  // the menu's corner marks
        fill(16, 48, kList - 32, 1, kEdge);
        if (v.page == Page::Join || v.page == Page::Invite) choices(l);
        else pilots(l);
        if (scales(v)) difficulty(l);
        if (hushes(v)) everybody(l);
        foot(l);
        // READY at the row itself: lit like the lamp of the own line, an empty frame while it can be pressed.
        if (l.cursor && v.page == Page::Main && v.in() && (v.ready || v.canReady)) {
            const int x = 22 - kSide, mid = rowMid(indexOf(Row::Ready) - 1);
            frame(x - 3, mid - 12, 24, 24, v.ready ? kLit : kPlain);
            if (v.ready) fill(x, mid - 9, 18, 18, kLit);
        }
        if (inks.size() > 200) inks.clear();
        if (!ok) art.clear();
        return ok;
    }
private:
    static constexpr Rgba kBack{12, 20, 26, 196}, kLine{36, 51, 59, 150}, kHere{96, 118, 124, 225}, kText{226, 243, 247, 255}, kPlain{170, 192, 200, 255},
        kDim{112, 134, 142, 255}, kEdge{70, 92, 100, 200}, kLit{126, 222, 206, 255}, kDark{10, 24, 28, 255}, kWarn{240, 128, 84, 255}, kCount{250, 226, 92, 255},
        kGroove{70, 90, 98, 220}, kNone{};
    struct Ink { int w{}, h{}; std::vector<uint8_t> cover; };
    using Key = std::tuple<View, std::optional<Row>, bool, LobbyEar::Mic, std::array<int, 4>, int>;
    std::optional<Key> last;
    std::map<std::tuple<std::wstring, int, int, int, bool>, Ink> inks;
    std::vector<Rgba> art;
    unsigned times{};
    bool ok{true};

    static int level(float f) { return f < .02f ? 0 : f < .15f ? 1 : f < .4f ? 2 : 3; }
    static Key key(const Look& l) {
        auto v = l.view;
        const int left = v.left;
        v.left = (v.left + 9) / 10 * 10;                       // the text only changes once per second, the bar has steps
        return {v, l.cursor, l.japanese, l.ear.mic, {level(l.ear.own), level(l.ear.others[0]), level(l.ear.others[1]), level(l.ear.others[2])}, left / 2};
    }
    void dot(int x, int y, Rgba c, unsigned cover = 255) {     // x from the edge of the list
        if (x < -kSide || y < 0 || x >= kList || y >= kHeight) return;
        auto& to = art[size_t(y) * kWidth + size_t(x + kSide)];
        const unsigned a = c.a * cover / 255, rest = to.a * (255 - a) / 255, all = a + rest;
        if (!a) return;
        const auto mix = [&](unsigned n, unsigned o) { return uint8_t((n * a + o * rest) / all); };
        to = {mix(c.r, to.r), mix(c.g, to.g), mix(c.b, to.b), uint8_t(all)};
    }
    void fill(int x, int y, int w, int h, Rgba c) { for (int j = y; j < y + h; ++j) for (int i = x; i < x + w; ++i) dot(i, j, c); }
    void frame(int x, int y, int w, int h, Rgba c) { fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c); fill(x, y + 1, 1, h - 2, c); fill(x + w - 1, y + 1, 1, h - 2, c); }

    // One line of text as coverage: GDI into memory, three times as large, no window. Cut with … when it is too long.
    const Ink* ink(const std::wstring& text, int size, int weight, int room, bool ja) {
        auto& i = inks[{text, size, weight, room, ja}];
        if (i.w) return &i;
        constexpr int scale = 3;
        const HDC dc = CreateCompatibleDC(nullptr);
        if (!dc) return nullptr;
        const auto font = CreateFontW(-size * scale, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                      ANTIALIASED_QUALITY, DEFAULT_PITCH, ja ? L"Yu Gothic UI" : L"Segoe UI");
        const auto oldFont = SelectObject(dc, font);
        auto shown = text;
        SIZE dim{};
        const auto measure = [&] { return GetTextExtentPoint32W(dc, shown.data(), int(shown.size()), &dim) && dim.cx > 0; };
        bool good = measure();
        for (auto body = text; good && dim.cx > room * scale && body.size() > 1;) {
            body.pop_back();
            if (body.back() >= 0xD800 && body.back() < 0xDC00) body.pop_back();   // never half a character
            shown = body + L"…";
            good = measure();
        }
        const int w = dim.cx / scale + 2, h = dim.cy / scale + 1;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), w * scale, -h * scale, 1, 32, BI_RGB};
        void* bits = nullptr;
        const auto bmp = good ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        const auto old = bmp ? SelectObject(dc, bmp) : nullptr;
        good = old && bits && PatBlt(dc, 0, 0, w * scale, h * scale, BLACKNESS) && SetTextColor(dc, RGB(255, 255, 255)) != CLR_INVALID &&
               SetBkMode(dc, TRANSPARENT) && TextOutW(dc, 0, 0, shown.data(), int(shown.size())) && GdiFlush();
        if (good) {
            i.w = w;
            i.h = h;
            i.cover.resize(size_t(w) * h);
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                unsigned sum = 0;
                for (int j = 0; j < scale; ++j) for (int k = 0; k < scale; ++k) sum += static_cast<const uint8_t*>(bits)[((y * scale + j) * w * scale + x * scale + k) * 4 + 1];
                i.cover[size_t(y) * w + x] = uint8_t(sum / (scale * scale));
            }
        }
        if (old) SelectObject(dc, old);
        if (bmp) DeleteObject(bmp);
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
        return good ? &i : nullptr;
    }
    enum class Side { Left, Right, Middle };
    // `x`: the left edge, the right one or the middle; `mid`: middle of the line. Returns how wide it is.
    int say(const std::wstring& text, int x, int mid, int size, Rgba c, int room, bool ja, Side side = Side::Left, int weight = FW_SEMIBOLD) {
        if (text.empty()) return 0;
        const auto* i = ink(text, size, weight, room, ja);
        if (!i) { ok = false; return 0; }
        const int left = side == Side::Left ? x : side == Side::Right ? x - i->w : x - i->w / 2, top = mid - i->h / 2;
        for (int y = 0; y < i->h; ++y) for (int k = 0; k < i->w; ++k) if (const auto a = i->cover[size_t(y) * i->w + k]) dot(left + k, top + y, c, a);
        return i->w;
    }
    // `tag`: what must not be missed, in a box of its own right of the title.
    void head(const std::wstring& left, const std::wstring& right, bool ja, const std::wstring& tag = {}) {
        int w = say(left, 20, 26, 22, kText, 220, ja);
        if (!tag.empty()) { warn(20 + w + 14, 26, 124, tag, ja); w += 14 + 124; }
        say(right, kList - 20, 26, 19, kPlain, kList - w - 64, ja, Side::Right, FW_NORMAL);
    }
    void warn(int x, int mid, int w, const std::wstring& text, bool ja) {
        fill(x, mid - 13, w, 26, kWarn);
        say(text, x + w / 2, mid, 15, kDark, w - 8, ja, Side::Middle, FW_BOLD);
    }
    void bar(int mid, bool here) {
        fill(8, mid - 27, kList - 16, 54, here ? kHere : kLine);
        fill(8, mid - 27, 4, 54, here ? kLit : kEdge);
    }
    void lamp(int x, int mid, int w, const std::wstring& text, bool on, bool ja, bool here = false) {
        if (on) fill(x, mid - 14, w, 28, kLit);
        else frame(x, mid - 14, w, 28, here ? kPlain : kEdge);
        say(text, x + w / 2, mid, 16, on ? kDark : here ? kPlain : kDim, w - 6, ja, Side::Middle, on ? FW_BOLD : FW_SEMIBOLD);
    }
    // For everybody, the one that holds lit. Quieter for a guest, who only sees them, and while the lobby is out.
    void difficulty(const Look& l) {
        const auto& v = l.view;
        const bool ja = l.japanese, here = l.cursor == Row::Scale;
        const int mid = rowMid(indexOf(Row::Scale) - 1);
        bar(mid, here);
        if (ja) say(L"難易度調整", 24, mid, 15, here ? kText : kPlain, 86, ja);
        for (const auto s : {lobby::Scale::Off, lobby::Scale::Add, lobby::Scale::Strengthen}) {
            const auto [x, w] = scaleAt(s, ja);
            const bool on = s == v.scale;
            if (on && !v.canScale) {
                fill(x, mid - 14, w, 28, {kLit.r, kLit.g, kLit.b, 70});
                frame(x, mid - 14, w, 28, {kLit.r, kLit.g, kLit.b, 150});
                say(scaleName(s, ja), x + w / 2, mid, 16, kText, w - 6, ja, Side::Middle);
            } else lamp(x, mid, w, scaleName(s, ja), on, ja, here && v.canScale);
        }
    }
    void everybody(const Look& l) {
        const bool ja = l.japanese, here = l.cursor == Row::Scale;
        const int mid = rowMid(indexOf(Row::Scale) - 1);
        bar(mid, here);
        say(ja ? L"味方全員の声" : L"ALL ALLIES", 34, mid, 20, here ? kText : kPlain, 216, ja);
        if (*l.view.hushed) warn(kList - 14 - 124, mid, 124, ja ? L"ミュート中" : L"MUTED", ja);
        else say(ja ? L"聞こえる" : L"HEARD", kList - 14, mid, 17, kLit, 124, ja, Side::Right);
    }
    void pilots(const Look& l) {
        const auto& v = l.view;
        const bool ja = l.japanese, hushed = v.hushed.value_or(false);
        head((ja ? L"ロビー  " : L"LOBBY  ") + std::to_wstring(v.lines.size()) + L"/4",
             v.mission.empty() ? (ja ? L"ミッション：未選択" : L"No mission selected") : v.mission, ja,
             !hushed ? L"" : ja ? L"味方の声 ミュート" : L"ALLIES MUTED");
        size_t other = 0;
        for (size_t i = 0; i < lobby::kMost; ++i) {
            const int mid = rowMid(i);
            if (i >= v.lines.size()) {                         // a free seat
                fill(8, mid - 27, 4, 54, kEdge);
                frame(8, mid - 27, kList - 16, 54, {kEdge.r, kEdge.g, kEdge.b, 90});
                say(ja ? L"空き" : L"FREE", 24, mid, 18, {kDim.r, kDim.g, kDim.b, 170}, 200, ja);
                continue;
            }
            const auto& p = v.lines[i];
            const bool me = i == v.self, here = l.cursor && lineAt(*l.cursor, v) == i;
            bar(mid, here);
            const int loud = level(me ? l.ear.own : p.linked && other < 3 ? l.ear.others[other] : 0);
            if (!me && p.linked) ++other;                      // LobbyVoice only has those who can be heard
            // Who is speaking: three steps left of the name.
            for (int s = 0; s < 3; ++s) fill(18, mid + 10 - s * 11, 6, 8, s < loud ? kLit : Rgba{kGroove.r, kGroove.g, kGroove.b, 110});
            auto under = doing(p, i == 0, ja);
            if (me) {
                under = (ja ? L"自分" : L"You") + (under.empty() ? std::wstring{} : (ja ? L"・" : L", ") + under);
                if (here) under += ja ? L"・送る音量" : L", sent volume";       // what the bar beside it is
                else if (p.sound.steps != lobby::Sound::kPlain) under += (ja ? L"・送る音量 " : L", sent at ") + percent(p.sound);
            }
            const bool faint = !p.linked || p.silent;
            const auto name = p.name.empty() ? std::wstring(ja ? L"自分" : L"You") : detail::plain(p.name);
            if (under.empty()) say(name, 34, mid, 22, faint ? kDim : kText, 216, ja);
            else {
                say(name, 34, mid - 9, 21, faint ? kDim : kText, 216, ja);
                say(under, 34, mid + 14, 14, faint ? kWarn : here ? kText : kPlain, 216, ja, Side::Left, FW_NORMAL);
            }
            lamp(262, mid, 84, L"READY", p.ready, ja, here);
            if (me && !here) microphone(l.ear.mic, p.sound, mid, ja);
            else volume(p.sound, mid, here, ja, me, hushed && !me);
        }
    }
    // The own line has no bar of its own to listen to: is this pilot heard?
    void microphone(LobbyEar::Mic is, const lobby::Sound& s, int mid, bool ja) {
        using M = LobbyEar::Mic;
        const bool off = s.muted || !s.steps || is == M::Muted;
        const auto text = off ? (ja ? L"マイク 切" : L"MIC OFF") : is == M::Open ? (ja ? L"マイク 入" : L"MIC ON") : is == M::Soon ? (ja ? L"まもなくマイク 入" : L"MIC ON SOON") :
                          is == M::Missing ? (ja ? L"マイクなし" : L"NO MICROPHONE") : (ja ? L"マイク 待機" : L"MIC STANDBY");
        say(text, kList - 14, mid, 17, off || is == M::Missing ? kWarn : is == M::Open ? kLit : kPlain, 164, ja, Side::Right);
    }
    // `quiet`: MUTE ALL is on. What is set for this one is kept, and shown faint.
    void volume(const lobby::Sound& s, int mid, bool here, bool ja, bool me, bool quiet) {
        constexpr int x = 364, w = 104;
        const auto c = s.muted || quiet ? kDim : s.steps > lobby::Sound::kPlain ? kCount : here ? kText : kPlain;
        fill(x, mid - 4, w, 8, kGroove);
        fill(x, mid - 4, w * s.steps / lobby::Sound::kTop, 8, c);
        fill(x + w * lobby::Sound::kPlain / lobby::Sound::kTop, mid - 9, 1, 18, kPlain);  // 100 %
        if (s.muted) say(me ? (ja ? L"マイク 切" : L"MIC OFF") : ja ? L"ミュート" : L"MUTED", kList - 14, mid, 14, kWarn, 60, ja, Side::Right);
        else say(percent(s), kList - 14, mid, 17, c, 60, ja, Side::Right);
    }
    void choices(const Look& l) {
        const auto& v = l.view;
        const bool ja = l.japanese, join = v.page == Page::Join;
        const auto sheets = sheetsOf(v.choices.size());
        head(join ? (ja ? L"フレンドのロビー" : L"LOBBIES OF FRIENDS") : (ja ? L"フレンドを招待" : L"INVITE A FRIEND"),
             sheets > 1 ? std::to_wstring(v.sheet + 1) + L"/" + std::to_wstring(sheets) : L"", ja);
        for (size_t k = 0; k < kChoices; ++k) {
            const auto i = choiceAt(kRows[k + 1], v);
            if (!i) continue;
            const auto& c = v.choices[*i];
            const int mid = rowMid(k);
            bar(mid, l.cursor && choiceAt(*l.cursor, v) == i);
            const bool other = c.mark == lobby::Mark::Other, closed = c.gone || other || c.out || c.pilots >= lobby::kMost;
            const auto name = detail::plain(c.name);
            if (!join) {
                say(name, 24, mid, 22, kText, 330, ja);
                if (c.invited) lamp(kList - 118, mid, 100, ja ? L"招待中" : L"INVITED", true, ja);
                continue;
            }
            say(name, 24, mid - 9, 21, closed ? kDim : kText, 300, ja);
            say(c.gone ? L"" : other ? (ja ? L"MOD のバージョンが違います" : L"Different mod version") : c.mission.empty() ? (ja ? L"ミッション：未選択" : L"No mission selected") : c.mission,
                24, mid + 14, 14, other ? kWarn : kPlain, 330, ja, Side::Left, FW_NORMAL);
            const auto state = c.gone ? (ja ? L"終了" : L"CLOSED") : other ? (ja ? L"参加不可" : L"VERSION") : c.out ? (ja ? L"出撃中" : L"IN MISSION") :
                               c.pilots >= lobby::kMost ? (ja ? L"満員" : L"FULL") : c.mark == lobby::Mark::Unknown ? (ja ? L"確認中" : L"CHECKING") : c.invited ? (ja ? L"招待" : L"INVITED") : nullptr;
            if (state) lamp(kList - 186, mid, 108, state, c.invited && !closed && c.mark == lobby::Mark::Ours, ja);
            if (!c.gone && !other && c.pilots) say(std::to_wstring(c.pilots) + L"/4", kList - 18, mid, 22, closed ? kDim : kText, 60, ja, Side::Right);
        }
    }
    void foot(const Look& l) {
        const auto& v = l.view;
        auto text = statusText(v, l.japanese);
        if (v.phase != lobby::Phase::Count && v.note == lobby::Note::None && l.cursor && v.in() && lineAt(*l.cursor, v) == v.self)
            text = l.japanese ? L"左右：送る音量　　決定：マイクの入／切" : L"Left/Right: send volume   Confirm: mic on/off";
        if (v.phase != lobby::Phase::Count && v.note == lobby::Note::None && l.cursor == Row::Scale && v.page == Page::Main && v.in())
            text = scaleText(v.scale, l.japanese);
        if (v.phase != lobby::Phase::Count && v.note == lobby::Note::None && l.cursor == Row::Scale && hushes(v))
            text = *v.hushed ? (l.japanese ? L"決定：ミュート解除" : L"Confirm: hear all allies") : (l.japanese ? L"決定：味方全員をミュート" : L"Confirm: mute all allies");
        const int mid = rowMid(lobby::kMost);                  // below the four pilots, beside READY
        if (v.phase == lobby::Phase::Count && v.in()) {
            fill(8, mid - 24, kList - 16, 48, {60, 58, 30, 200});
            fill(8, mid + 20, (kList - 16) * std::clamp(v.left, 0, 30) / 30, 4, kCount);
            say(text, kList / 2, mid - 3, 25, kCount, kList - 40, l.japanese, Side::Middle, FW_BOLD);
            return;
        }
        using N = lobby::Note;
        const bool bad = v.note != N::None && v.note != N::Opening && v.note != N::Entering && v.note != N::Sortie && v.note != N::Invited;
        say(text, 20, mid, 18, bad ? kWarn : kText, kList - 40, l.japanese, Side::Left, FW_NORMAL);
    }
};
}  // namespace ac6::coopnative
