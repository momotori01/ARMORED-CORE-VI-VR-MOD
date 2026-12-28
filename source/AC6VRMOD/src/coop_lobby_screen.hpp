#pragma once
// What the COOP rows of the garage menu say and do, and what the lobby's list beside them shows (AC6仕様.txt 325-331).
// Pure: the lobby (coop_lobby_room.hpp) goes in, texts and a snapshot come out. coop_squad_rows.hpp puts the texts into
// the game's own menu, coop_lobby_panel.hpp draws the list.
//
// The game's list always has the same seven rows; what they are follows the page:
//   Main     HOST LOBBY / JOIN LOBBY           in a lobby: MEMBERS / INVITE FRIEND
//            MISSION, REPLAY MISSION, READY    the first two are the host's: the story's next ones, and the cleared ones
//            DIFFICULTY SCALING, LEAVE LOBBY   one of three, the host's
//   Voices   the pilots, MUTE ALL, BACK        up and down: who, left and right: how loud, press: mute
//   Join     three lobbies of friends, NEXT, BACK
//   Invite   three friends, NEXT, BACK
// The captions of the game are Latin capitals only. A name with anything else is PILOT n there; the list beside it, in
// line with the rows, has the names as they are.
#include "coop_lobby_room.hpp"
#include <atomic>
#include <functional>
#include <string_view>

namespace ac6::coopnative {
// Ids that are empty in both the caption table and the help-line table of the stock game. The same id is used for a
// row's caption and for its help line.
enum class Row : uint32_t { Coop = 100003, First = 104005, Second = 104006, Mission = 104007, Replay = 104009, Ready = 104004, Scale = 104008, Leave = 104002 };
inline constexpr std::array<Row, 8> kRows{Row::Coop, Row::First, Row::Second, Row::Mission, Row::Replay, Row::Ready, Row::Scale, Row::Leave};
[[nodiscard]] constexpr size_t indexOf(Row r) noexcept {
    size_t i = 0;
    while (i < kRows.size() && kRows[i] != r) ++i;
    return i;
}
enum class Page : uint8_t { Main, Voices, Join, Invite };
struct View {
    struct Line {
        std::wstring name;
        bool ready{}, linked{}, silent{};
        lobby::Place place{};
        lobby::Sound sound;
        lobby::Stand stand{};
        bool operator==(const Line&) const = default;
    };
    struct Choice {                                            // a friend's lobby (Join) or a friend (Invite)
        std::wstring name, mission;
        unsigned pilots{};
        bool out{}, invited{}, gone{};
        lobby::Mark mark{lobby::Mark::Ours};
        bool operator==(const Choice&) const = default;
    };
    lobby::Role role{};
    std::vector<Line> lines;                                   // the host first; empty = in no lobby
    size_t self{};
    std::wstring mission;                                      // name of the chosen one, empty = none
    bool replay{};                                             // the host chose it with REPLAY MISSION
    bool ready{}, canReady{}, canChoose{}, canInvite{};
    lobby::Scale scale{lobby::Scale::Add};                     // what the enemies are made for
    bool canScale{};                                           // the host may change it
    bool apart{};                                              // somebody without a garage cannot come along on the chosen mission
    [[nodiscard]] bool early() const noexcept { return in() && lines[self].stand == lobby::Stand::Locked; }   // only told
    bool hostSilent{};
    bool behind{};                                             // this PC cannot follow the others through a scene (57): told before READY
    lobby::Phase phase{};
    int left{};                                                // tenths of a second until the sortie
    lobby::Note note{};
    std::wstring about;                                        // whom the note is about
    std::wstring invitedBy;                                    // an invitation waits
    Page page{};
    size_t sheet{};                                            // of the choices, three on each
    std::vector<Choice> choices;
    std::optional<bool> hushed;                                // the MUTE of the cockpit: nobody else is heard. Empty: there is none
    bool operator==(const View&) const = default;
    [[nodiscard]] bool in() const noexcept { return !lines.empty(); }
    [[nodiscard]] bool busy() const noexcept { return role == lobby::Role::Opening || role == lobby::Role::Entering || (role == lobby::Role::Guest && !in()); }
};
inline constexpr size_t kChoices = 3;
[[nodiscard]] constexpr size_t sheetsOf(size_t n) noexcept { return n ? (n + kChoices - 1) / kChoices : 1; }
// Which pilot a row stands for on the page of the voices, and which choice on the other two.
[[nodiscard]] inline std::optional<size_t> lineAt(Row r, const View& v) noexcept {
    const size_t i = indexOf(r) - 1;
    return v.page == Page::Voices && r != Row::Coop && r != Row::Leave && i < v.lines.size() ? std::optional(i) : std::nullopt;
}
[[nodiscard]] inline std::optional<size_t> choiceAt(Row r, const View& v) noexcept {
    const size_t k = indexOf(r) - 1, i = v.sheet * kChoices + k;
    return (v.page == Page::Join || v.page == Page::Invite) && r != Row::Coop && k < kChoices && i < v.choices.size() ? std::optional(i) : std::nullopt;
}
struct Text {
    std::wstring caption, help;
    bool operator==(const Text&) const = default;
};

// What pressing a row means right now. None: nothing, and the row is grey unless it only tells something.
enum class Act : uint8_t { None, Open, Look, Voices, Invite, Mission, Ready, Scale, Leave, Mute, Hush, Pick, Next, Back };
[[nodiscard]] inline Act act(Row r, const View& v) noexcept {
    if (r == Row::Coop) return Act::None;
    if (v.page != Page::Main) {
        if (r == Row::Leave) return Act::Back;
        if (v.page == Page::Voices) return lineAt(r, v) ? Act::Mute : r == Row::Scale && v.hushed ? Act::Hush : Act::None;
        if (r == Row::Ready) return sheetsOf(v.choices.size()) > 1 ? Act::Next : Act::None;
        const auto i = choiceAt(r, v);
        return i && !v.choices[*i].gone ? Act::Pick : Act::None;
    }
    const bool out = v.role == lobby::Role::None;
    switch (r) {
    case Row::First: return v.in() ? Act::Voices : out ? Act::Open : Act::None;
    case Row::Second: return v.in() ? (v.canInvite ? Act::Invite : Act::None) : out ? Act::Look : Act::None;
    case Row::Mission: case Row::Replay: return v.canChoose ? Act::Mission : Act::None;
    case Row::Ready: return v.canReady || v.ready ? Act::Ready : Act::None;
    case Row::Scale: return v.canScale ? Act::Scale : Act::None;
    case Row::Leave: return out ? Act::None : Act::Leave;
    case Row::Coop: break;
    }
    return Act::None;
}
[[nodiscard]] inline bool grey(Row r, const View& v) noexcept { return r != Row::Coop && act(r, v) == Act::None; }

namespace detail {
// A name of another person: no control characters and no markup of the game's text renderer, at most 16 characters.
[[nodiscard]] inline std::wstring plain(std::wstring_view name) {
    std::wstring out;
    for (const wchar_t c : name) {
        if (c < 0x20 || c == 0x7F || c == L'<' || c == L'>') continue;
        if (out.size() == 16) {
            if (out.back() >= 0xD800 && out.back() < 0xDC00) out.pop_back(); // never half a character
            out += L'…';
            break;
        }
        out += c;
    }
    return out;
}
[[nodiscard]] inline std::wstring caption(std::wstring_view name, const wchar_t* instead, size_t index) {
    std::wstring out;
    for (wchar_t c : name.substr(0, 14)) {
        if (c >= L'a' && c <= L'z') c = wchar_t(c - 32);
        else if (c == L'_') c = L' ';
        if (!((c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L' ' || c == L'-')) { out.clear(); break; }
        out += c;
    }
    if (out.find_first_not_of(L' ') == std::wstring::npos) return instead + std::to_wstring(index + 1);
    return out;
}
}
[[nodiscard]] inline std::wstring percent(const lobby::Sound& s) { return std::to_wstring(s.steps * 10) + L"%"; }

// The last thing that happened, or why something did not. Empty = nothing to say.
[[nodiscard]] inline std::wstring noteText(const View& v, bool ja) {
    using N = lobby::Note;
    const auto who = v.about.empty() ? std::wstring(ja ? L"相手" : L"The other PC") : detail::plain(v.about);
    switch (v.note) {
    case N::None: break;
    case N::Opening: return ja ? L"ロビーを開いています" : L"Opening the lobby";
    case N::OpenFailed: return ja ? L"ロビーを開けませんでした" : L"Could not open a lobby";
    case N::Entering: return ja ? L"ロビーに入っています" : L"Entering the lobby";
    case N::EnterFailed: return ja ? L"ロビーに入れませんでした（応答がありません）" : L"Could not enter the lobby: no answer";
    case N::Full: return ja ? L"ロビーは満員です" : L"The lobby is full";
    case N::Gone: return ja ? L"そのロビーは、もうありません" : L"That lobby no longer exists";
    case N::OutNow: return ja ? L"出撃中です。帰還すると入れます" : L"They are on a mission. Try again when they are back";
    case N::OtherVersion: return ja ? L"MOD のバージョンが違うため参加できません。同じ物にそろえてください" : L"Different mod version. Install the same one on both PCs";
    case N::GuestVersion: return who + (ja ? L" は MOD のバージョンが違うため参加できません" : L" has a different mod version");
    case N::HostLeft: return ja ? L"ホストが退出したため、ロビーは解散しました" : L"The host has left. The lobby was disbanded";
    case N::HostLost: return ja ? L"ホストの回線が切れたため、ロビーは解散しました" : L"Lost the host's connection. The lobby was disbanded";
    case N::CutOff: return ja ? L"ロビーとの接続が切れました" : L"The connection to the lobby was lost";
    case N::Sortie: return ja ? L"出撃を開始します" : L"Starting the sortie";
    case N::SortieFailed: return ja ? L"出撃できませんでした。もう一度 READY を押してください" : L"Could not start the sortie. Press READY again";
    case N::Invited: return ja ? who + L" を招待しました" : L"Invited " + who;
    case N::InviteFailed: return ja ? who + L" を招待できませんでした" : L"Could not invite " + who;
    case N::Scaled: return ja ? L"難易度調整が変わりました。もう一度 READY を押してください" : L"Difficulty scaling has changed. Press READY again";
    case N::Barred: return ja ? L"ロビーにいる間は、ロビーのミッションにだけ出撃できます" : L"While in the lobby you can only sortie on its mission";
    }
    return {};
}
// What a pilot is doing, for the second line under the name.
[[nodiscard]] inline std::wstring doing(const View::Line& l, bool host, bool ja) {
    std::wstring s = host ? (ja ? L"ホスト" : L"HOST") : L"";
    const wchar_t* what = !l.linked ? (l.silent ? (ja ? L"応答なし" : L"NO ANSWER") : (ja ? L"接続中" : L"CONNECTING")) :
                          l.silent ? (ja ? L"応答なし" : L"NO ANSWER") :
                          l.place == lobby::Place::Mission ? (ja ? L"出撃中" : L"IN MISSION") :
                          l.place == lobby::Place::Test ? L"AC TEST" :
                          l.place == lobby::Place::Title ? (ja ? L"タイトル" : L"AT THE TITLE") :
                          lobby::early(l.place) ? (ja ? L"最初のミッション" : L"IN THE FIRST MISSION") :
                          l.place == lobby::Place::Garage ? (ja ? L"機体の準備中" : L"IN THE GARAGE") : nullptr;
    if (what) s += (s.empty() ? L"" : ja ? L"・" : L", ") + std::wstring(what);
    return s;
}
// What winning the chosen mission writes into everybody's save. Empty: nothing to say, it is a replay for somebody.
[[nodiscard]] inline std::wstring storyText(const View& v, bool ja) {
    size_t next = 0, locked = 0;
    for (const auto& l : v.lines) { next += l.stand == lobby::Stand::Next; locked += l.stand == lobby::Stand::Locked; }
    if (locked) return ja ? L"　" + std::to_wstring(locked) + L" 人は進行が記録されません" : L"   Progress not saved for " + std::to_wstring(locked);
    if (v.lines.size() > 1 && next == v.lines.size()) return ja ? L"　全員の次のミッションです" : L"   Next mission for everybody";
    return {};
}
// The three choices of the difficulty and what each of them does: one sentence, no numbers (the user, 12-23 17:08).
// Off: only the number, the AP and the attack are as for one. The stagger is that of a squad with each of the three (the user, 12-26).
[[nodiscard]] inline const wchar_t* scaleName(lobby::Scale s, bool ja) {
    using S = lobby::Scale;
    return s == S::Off ? (ja ? L"なし" : L"OFF") : s == S::Add ? (ja ? L"敵の強化と追加" : L"ADD AND STRENGTHEN") : (ja ? L"強化のみ" : L"STRENGTHEN ONLY");
}
[[nodiscard]] inline std::wstring scaleText(lobby::Scale s, bool ja) {
    using S = lobby::Scale;
    return s == S::Off ? (ja ? L"敵の数と強さは変わりません。" : L"The number and strength of enemies do not change.") :
           s == S::Add ? (ja ? L"人数に応じて、敵の追加、強化が入ります。" : L"Adds and strengthens enemies based on squad size.") :
                         (ja ? L"人数に応じて、全ての敵が強化されます。" : L"Strengthens all enemies based on squad size.");
}
// The line below the list: the countdown, the note, or what is waited for.
[[nodiscard]] inline std::wstring statusText(const View& v, bool ja) {
    using P = lobby::Phase;
    if (v.phase == P::Count) return (ja ? L"全員 READY　出撃まで " : L"ALL READY   SORTIE IN ") + std::to_wstring((v.left + 9) / 10);
    if (auto n = noteText(v, ja); !n.empty()) return n;
    if (v.page == Page::Voices) return ja ? L"左右：音量　　決定：ミュート" : L"Left/Right: volume   Confirm: mute";
    if (v.page == Page::Join) return v.choices.empty() ? (ja ? L"ロビーを開いているフレンドを探しています" : L"Looking for lobbies of friends") : (ja ? L"入るロビーを選んでください" : L"Choose a lobby");
    if (v.page == Page::Invite) return v.choices.empty() ? (ja ? L"今、招待できるフレンドがいません" : L"No friend can be invited now") : (ja ? L"招待するフレンドを選んでください" : L"Choose a friend");
    if (!v.in()) return {};
    if (v.hostSilent) return ja ? L"ホストからの応答を待っています" : L"Waiting for the host's PC";
    if (v.phase == P::Out) return ja ? L"ロビーは出撃中です。ホストの帰還を待っています" : L"The lobby is on a mission. Waiting for the host";
    const bool host = v.role == lobby::Role::Host;
    if (v.lines.size() < 2)
        return v.ready ? (ja ? L"1 人では出撃できません。フレンドの参加を待っています" : L"A sortie needs two pilots. Waiting for friends") :
                         (ja ? L"フレンドの参加を待っています（出撃は 2 人から）" : L"Waiting for friends (a sortie needs two pilots)");
    if (v.mission.empty()) return host ? (ja ? L"MISSION でミッションを選んでください" : L"Choose a mission with MISSION") : (ja ? L"ホストがミッションを選んでいます" : L"The host is choosing a mission");
    if (!v.ready && v.behind) return ja ? L"追いつき用のデータがありません。ゲームを再起動してください" :
                                          L"Catch-up data is missing. Restart the game to rebuild it";
    if (host && v.apart) return ja ? L"ガレージに入っていない人がいます。その人と出撃できるのは最初のミッションだけです" :
                                     L"A pilot is not in the garage. Only the first mission can be flown with that pilot";
    const auto own = v.lines[v.self].place;
    if (!v.ready && !v.canReady && lobby::early(own)) return ja ? L"このミッションの READY は、ガレージに入ると押せます" : L"READY for this mission can be pressed in the garage";
    if (!v.ready) return ja ? L"READY を押すと準備完了になります" : L"Press READY when you are ready";
    // Those with a new save are waited for until they are in the mission: from there it begins again for them.
    if (own == lobby::Place::Title) return ja ? L"最初のミッションに入ってください。全員がそろうと、最初から同時に始まります" :
                                                L"Enter the first mission. When everybody is there it begins from the start for all";
    std::wstring wait, on;
    for (size_t i = 0; i < v.lines.size(); ++i) {
        const auto& l = v.lines[i];
        if (i == v.self || (l.ready && (!lobby::early(l.place) || l.place == lobby::Place::Own))) continue;
        auto& to = l.ready ? on : wait;
        to += (to.empty() ? L"" : ja ? L"、" : L", ") + detail::plain(l.name);
    }
    return !wait.empty() ? (ja ? L"READY 待ち：" : L"Waiting for: ") + wait :
           !on.empty() ? (ja ? L"ミッションに入るのを待っています：" : L"Not in the mission yet: ") + on : std::wstring{};
}

[[nodiscard]] inline Text rowText(Row r, const View& v, bool ja) {
    const auto count = std::to_wstring(v.lines.size()) + L"/4";
    const auto status = statusText(v, ja);
    const auto or_ = [&](std::wstring text) { return status.empty() ? text : status; };
    if (r == Row::Coop) {
        if (v.in()) return {L"COOP", (ja ? L"ロビー " : L"Lobby ") + count + (status.empty() ? L"" : (ja ? L"　" : L"   ") + status)};
        if (!v.invitedBy.empty()) return {L"COOP", ja ? detail::plain(v.invitedBy) + L" のロビーに招待されています" : detail::plain(v.invitedBy) + L" invites you to a lobby"};
        return {L"COOP", ja ? L"フレンドとロビーに集まって、同じミッションに出撃します" : L"Meet friends in a lobby and sortie together"};
    }
    if (v.page == Page::Voices) {
        if (r == Row::Leave) return {L"BACK", ja ? L"ロビーの画面に戻ります" : L"Back to the lobby"};
        if (act(r, v) == Act::Hush)
            return {L"MUTE ALL", *v.hushed ? (ja ? L"味方全員の声：ミュート中　　決定：解除　（コクピットの MUTE と同じ）" : L"All allies: muted    Confirm: hear them   (the same as MUTE in the cockpit)") :
                                             (ja ? L"味方全員の声：聞こえる　　決定：ミュート" : L"All allies: heard    Confirm: mute")};
        const auto i = lineAt(r, v);
        if (!i) return {L"-", ja ? L"空いています" : L"Free"};
        const auto& l = v.lines[*i];
        const bool me = *i == v.self;
        const auto name = me ? std::wstring(ja ? L"自分のマイク" : L"Your microphone") : detail::plain(l.name);
        return {me ? L"YOU" : detail::caption(l.name, L"PILOT ", *i),
                name + (ja ? L"　" : L"   ") + (l.sound.muted ? (me ? (ja ? L"切" : L"off") : ja ? L"ミュート中" : L"muted") : (me ? (ja ? L"入　送る音量 " : L"on, sent at ") : L"") + percent(l.sound)) +
                (me ? (ja ? L"　　左右：送る音量　決定：入／切" : L"    Left/Right: send volume   Confirm: on/off") :
                      (ja ? L"　　左右：音量　決定：ミュート" : L"    Left/Right: volume   Confirm: mute"))};
    }
    if (v.page != Page::Main) {
        const bool join = v.page == Page::Join;
        const auto sheets = sheetsOf(v.choices.size());
        if (r == Row::Leave) return {L"BACK", ja ? L"COOP の画面に戻ります" : L"Back to COOP"};
        if (r == Row::Ready) return {L"NEXT", sheets < 2 ? (ja ? L"これで全部です" : L"There are no more") :
                                              (ja ? L"続きを表示します　" : L"Show more   ") + std::to_wstring(v.sheet + 1) + L"/" + std::to_wstring(sheets)};
        const auto i = choiceAt(r, v);
        if (!i) return v.choices.empty() && r == Row::First ? Text{join ? L"NO LOBBY" : L"NO FRIENDS", status} : Text{L"-", ja ? L"これで全部です" : L"There are no more"};
        const auto& c = v.choices[*i];
        const auto name = detail::plain(c.name);
        const auto cap = detail::caption(c.name, L"FRIEND ", *i);
        if (!join) return {cap, c.invited ? (ja ? name + L" は招待中です。押すと、もう一度招待します" : L"Invited: " + name + L". Press to invite again")
                                          : (ja ? name + L" をロビーに招待します" : L"Invite " + name + L" to the lobby")};
        if (c.gone) return {cap, ja ? L"そのロビーは、もうありません" : L"That lobby no longer exists"};
        if (c.mark == lobby::Mark::Other) return {cap, ja ? name + L" のロビーは、MOD のバージョンが違います" : name + L": different mod version"};
        const auto what = c.mission.empty() ? std::wstring{} : (ja ? L"　ミッション：" : L"   Mission: ") + c.mission;
        return {cap, (ja ? name + L" のロビーに入ります" : L"Enter the lobby of " + name) + what};
    }
    switch (r) {
    case Row::First:
        if (v.in() && v.hushed.value_or(false)) return {L"MEMBERS " + count, ja ? L"味方全員の声をミュート中です。この中の MUTE ALL で解除できます" : L"All allies are muted. MUTE ALL in here lets you hear them"};
        if (v.in()) return {L"MEMBERS " + count, ja ? L"一覧から、人ごとの音量とミュートを変えます" : L"Change the volume and mute of each pilot"};
        return {L"HOST LOBBY", or_(ja ? L"ロビーを開きます。Steam のフレンドが参加できます" : L"Open a lobby that your Steam friends can join")};
    case Row::Second:
        if (!v.in()) return {L"JOIN LOBBY", !v.invitedBy.empty() ? (ja ? detail::plain(v.invitedBy) + L" のロビーに招待されています" : detail::plain(v.invitedBy) + L" invites you to a lobby")
                                                                : (ja ? L"フレンドが開いているロビーを探して参加します" : L"Find a lobby of a friend and join it")};
        if (v.role != lobby::Role::Host) return {L"INVITE FRIEND", ja ? L"招待できるのはホストだけです" : L"Only the host can invite"};
        return {L"INVITE FRIEND", v.lines.size() >= lobby::kMost ? (ja ? L"ロビーは満員です" : L"The lobby is full") : (ja ? L"Steam のフレンドをロビーに招待します" : L"Invite a Steam friend to the lobby")};
    case Row::Replay:
        if (!v.in()) return {L"REPLAY MISSION", ja ? L"ロビーを開くと、クリア済みのミッションを選べます" : L"Open a lobby to choose a cleared mission"};
        if (!v.mission.empty() && v.replay) return {L"REPLAY MISSION", (ja ? L"選択中：" : L"Selected: ") + v.mission + storyText(v, ja)};
        return {L"REPLAY MISSION", v.role == lobby::Role::Host ? (ja ? L"クリア済みのミッションから選びます" : L"Choose from the cleared missions") : (ja ? L"ミッションはホストが選びます" : L"The host chooses the mission")};
    case Row::Mission:
        if (!v.in()) return {L"MISSION", ja ? L"ロビーを開くと選べます" : L"Open a lobby to choose its mission"};
        if (!v.mission.empty() && !v.replay) return {L"MISSION", (ja ? L"選択中：" : L"Selected: ") + v.mission + (v.role == lobby::Role::Host ? storyText(v, ja) : !storyText(v, ja).empty() ? storyText(v, ja) : ja ? L"　（ホストが選びます）" : L"   (the host chooses)")};
        return {L"MISSION", v.role == lobby::Role::Host ? (ja ? L"ロビーで出撃するミッションを選びます" : L"Choose the lobby's mission") : (ja ? L"ホストがミッションを選んでいます" : L"The host is choosing a mission")};
    case Row::Ready: {
        const std::wstring box = v.ready ? L"READY OK" : L"READY";    // no cross and no box: a cross says "no" in Japan
        if (!v.in()) return {box, ja ? L"ロビーに入ると押せます" : L"For pilots in a lobby"};
        if (v.early() && !v.ready && v.phase == lobby::Phase::Gather) return {box, v.mission + (ja ? L"　自分のセーブでは未解放。参加できますが、進行は記録されません" : L"   Not unlocked in your own save. You can join, but your progress is not saved")};
        return {box, or_(ja ? L"押すと準備完了になります" : L"Press when you are ready")};
    }
    case Row::Scale: return {L"DIFFICULTY SCALING", scaleText(v.scale, ja)};
    case Row::Leave:
        if (v.role == lobby::Role::None) return {L"LEAVE LOBBY", ja ? L"ロビーにいません" : L"Not in a lobby"};
        return {L"LEAVE LOBBY", v.role == lobby::Role::Host ? (ja ? L"ロビーを解散します" : L"Disband the lobby") : (ja ? L"ロビーから退出します" : L"Leave the lobby")};
    case Row::Coop: break;
    }
    return {};
}

// The pages over one lobby: what the rows do, and the snapshot of it all. On the thread that draws them.
class Desk {
public:
    using MissionName = std::function<std::wstring(int32_t)>;
    Desk(lobby::Room& r, lobby::Link& l, MissionName names) : room(r), link(l), missionName(std::move(names)) { build(); }
    [[nodiscard]] const View& view() const noexcept { return now; }
    [[nodiscard]] lobby::Room& lobby() noexcept { return room; }
    // Once per frame, after the lobby's own tick. True: view() is new.
    bool tick() {
        if ((page == Page::Voices || page == Page::Invite) && !room.in()) page = Page::Main;
        if (page == Page::Invite && room.is() != lobby::Role::Host) page = Page::Main;
        if (page == Page::Join && room.is() != lobby::Role::None) page = Page::Main;
        const auto before = now;
        build();
        return now != before;
    }
    // A row was pressed in the garage. True when something changed.
    bool press(Row r) {
        const auto a = act(r, now);
        const auto choice = choiceAt(r, now);
        const auto line = lineAt(r, now);
        if (a != Act::None && a != Act::Ready && a != Act::Mission) room.quiet();
        bool done = true;
        switch (a) {
        case Act::Open: done = room.open(); break;
        case Act::Look: page = Page::Join; sheet = 0; offers.clear(); break;
        case Act::Voices: page = Page::Voices; break;
        case Act::Invite:
            page = Page::Invite;
            sheet = 0;
            friends = link.friends();
            std::erase_if(friends, [&](const lobby::Friend& f) {
                const auto all = room.members();
                return std::find(all.begin(), all.end(), f.id) != all.end();
            });
            break;
        case Act::Ready: done = room.ready(); break;
        case Act::Scale: done = room.scale(lobby::Scale((int(now.scale) + 1) % 3)); break;
        case Act::Leave: done = room.leave(); break;
        case Act::Mute: room.mute(pilots[*line]); break;
        case Act::Hush: hush->store(!*now.hushed); break;
        case Act::Pick:
            if (page == Page::Join) done = room.join(offers[*choice].first);
            else {
                done = room.invite(friends[*choice]);
                if (done) sent.push_back(friends[*choice].id);
                page = Page::Main;
            }
            break;
        case Act::Next: sheet = (sheet + 1) % sheetsOf(now.choices.size()); break;
        case Act::Back: page = Page::Main; break;
        case Act::Mission: case Act::None: done = false; break;  // the game opens its mission list, mission() gets the choice
        }
        build();
        return done;
    }
    // `from`: MISSION or REPLAY MISSION, the row that will say what is chosen.
    bool mission(int32_t id, Row from = Row::Mission) {
        const bool done = !missionName(id).empty() && room.mission(id);
        if (done) again = from == Row::Replay;
        build();
        return done;
    }
    // Left and right mean something on this row: a volume, or the host's choice of the difficulty.
    [[nodiscard]] bool turns(Row r) const { return lineAt(r, now) || act(r, now) == Act::Scale; }
    // Left (-1) or right (1) while the cursor is on `r`.
    bool side(int step, Row r) {
        if (step && act(r, now) == Act::Scale) {
            const auto to = lobby::Scale(std::clamp(int(now.scale) + step, 0, 2));
            if (to == now.scale) return false;                 // the end of the three
            room.quiet();
            const bool done = room.scale(to);
            build();
            return done;
        }
        const auto i = lineAt(r, now);
        if (!i || !step) return false;
        room.quiet();
        room.louder(pilots[*i], step);
        build();
        return true;
    }
    void away() { page = Page::Main; build(); }                // the COOP list was closed
    void behind(bool on) { if (on != lags) { lags = on; build(); } }
    // The one state behind the MUTE of the cockpit, of the settings and of this page (lobbyMute()). Without it the row is free.
    void mutes(std::atomic<bool>& one) { hush = &one; }
private:
    lobby::Room& room;
    lobby::Link& link;
    const MissionName missionName;
    Page page{};
    bool lags{}, again{};
    std::atomic<bool>* hush{};
    size_t sheet{};
    std::vector<std::pair<lobby::Offer, bool>> offers;         // with: is gone. A row never moves while the page is open
    std::vector<lobby::Friend> friends;
    std::vector<uint64_t> pilots, sent;
    View now;

    void look() {
        const auto all = link.offers(true);
        for (auto& [o, gone] : offers) {
            const auto it = std::find_if(all.begin(), all.end(), [&](const auto& x) { return x.room == o.room; });
            gone = it == all.end();
            if (!gone) o = *it;
        }
        for (const auto& o : all)
            if (std::none_of(offers.begin(), offers.end(), [&](const auto& x) { return x.first.room == o.room; })) offers.push_back({o, false});
    }
    void build() {
        View v;
        v.role = room.is();
        v.behind = lags;
        const auto& t = room.table_();
        v.scale = room.in() ? t.scale : room.wantsScale();
        v.canScale = v.role == lobby::Role::Host && t.phase != lobby::Phase::Out;
        pilots.clear();
        for (const auto& s : room.seats()) {
            if (s.id == room.pilot()) v.self = v.lines.size();
            pilots.push_back(s.id);
            v.lines.push_back({link.name(s.id), s.ready, s.linked, s.silent, s.place, room.sound(s.id), s.stand});
        }
        if (v.in()) {
            if (t.mission) v.mission = missionName(t.mission);
            // At the title the names may not be there yet, and it is the one mission that is chosen without its name.
            if (t.mission == coopsortie::kFirstMission && v.mission.empty()) v.mission = L"MISSION 1";
            v.replay = again && t.mission && v.role == lobby::Role::Host;
            v.phase = t.phase;
            v.left = t.left;
            v.ready = room.isReady();
            v.canReady = room.canReady();
            v.canChoose = v.role == lobby::Role::Host && t.phase != lobby::Phase::Out;
            v.canInvite = v.role == lobby::Role::Host && t.phase != lobby::Phase::Out && v.lines.size() < lobby::kMost;
            v.hostSilent = room.hostSilent();
            v.apart = t.mission && t.mission != coopsortie::kFirstMission && std::any_of(v.lines.begin(), v.lines.end(), [](const auto& l) { return lobby::early(l.place); });
        }
        if (hush && v.in()) v.hushed = hush->load();
        v.note = room.note();
        if (room.about()) v.about = link.name(room.about());
        if (v.role == lobby::Role::None) for (const auto& o : link.offers(false)) if (o.invited && !o.out && o.mark == lobby::Mark::Ours) { v.invitedBy = link.name(o.host); break; }
        v.page = page;
        v.sheet = sheet;
        if (page == Page::Join) {
            look();
            for (const auto& [o, gone] : offers) v.choices.push_back({link.name(o.host), o.mission ? missionName(o.mission) : std::wstring{}, o.pilots, o.out, o.invited, gone, o.mark});
        }
        if (page == Page::Invite) for (const auto& f : friends)
            v.choices.push_back({f.name, {}, 0, false, std::find(sent.begin(), sent.end(), f.id) != sent.end(), false, lobby::Mark::Ours});
        now = std::move(v);
    }
};
// Left or right held down: one step at once, after 0.4 s ten a second.
class Nudge {
public:
    [[nodiscard]] int step(bool wanted, bool left, bool right, uint64_t ms) noexcept {
        const int way = !wanted || left == right ? 0 : left ? -1 : 1;
        // What is held when the list opens or the cursor comes has not been meant for it.
        if (!wanted) { held = left || right ? 2 : 0; return 0; }
        if (!way) { held = left && right ? held : 0; return 0; }
        if (held == way) { if (ms < next) return 0; next = ms + 100; return way; }
        if (held == 2) return 0;
        held = way;
        next = ms + 400;
        return way;
    }
private:
    int held{2};
    uint64_t next{};
};
// What the add-on has behind the rows: the lobby over Steam (coop_squad_steam.hpp) or one without (coop_lobby_mock.hpp).
struct LobbySource {
    virtual ~LobbySource() = default;
    // Once per frame. menu: the menu of the garage is open; list: one of the game's own lists over it (Room::tick).
    virtual void tick(uint64_t ms, bool menu, bool list = false) = 0;
    [[nodiscard]] virtual Desk& desk() = 0;
};
}  // namespace ac6::coopnative
