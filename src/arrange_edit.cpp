// Arrange -- editing: block tools (MOVE, DUP, DEL), the header and key callbacks, the loop region,
// merging tracks and the EDIT menu.

#include "arrange_internal.hpp"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/components/nav_group.h"

namespace arrange_ui {

// ── editing ────────────────────────────────────────────────────────────────

/// Run @p edit on the selected block under the song lock, commit, and keep
/// the selection on the block the edit returned -- the moved one, or the copy
/// a duplicate appended -- wherever it now sorts. Moved into place by hand
/// rather than found again afterwards: two blocks of one clip on one bar
/// look alike, and a search can land on the other one.
template <typename F>
void edit_selected(F edit)
{
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& song = se->song();
        auto& cs = song.tracks[s_selTrack].clips;
        if (s_selIndex < 0 || s_selIndex >= (int)cs.size()) return;
        const size_t before = cs.size();
        const crosspad::SongClip keep = edit(song, cs[s_selIndex]);
        const size_t at = cs.size() > before ? cs.size() - 1 : (size_t)s_selIndex;
        cs.erase(cs.begin() + at);
        auto pos = std::upper_bound(cs.begin(), cs.end(), keep,
            [](const crosspad::SongClip& a, const crosspad::SongClip& b) { return a.bar < b.bar; });
        s_selIndex = (int)(pos - cs.begin());
        cs.insert(pos, keep);
    }
    se->commit();
    rebuild_timeline();
}

static void move_arrow_cb(lv_event_t* e);

/// The arrows around the selected block while MOVE is on: the axis being
/// turned lit, the other dim, and none where the block cannot go.
void place_move_arrows()
{
    for (auto& a : s_moveArrows) {
        if (a) lv_obj_delete(a);
        a = nullptr;
    }
    if (s_moveAxis == MoveAxis::None || !s_timeline) return;
    lv_obj_t* blk = nullptr;
    for (int i = 0; i < s_blockCount; ++i) {
        if (s_blocks[i].track == s_selTrack && s_blocks[i].index == s_selIndex) { blk = s_blocks[i].obj; break; }
    }
    if (!blk) return;
    lv_obj_update_layout(blk);
    const int32_t x = cp_unscale(lv_obj_get_x(blk)), y = cp_unscale(lv_obj_get_y(blk));
    const int32_t w = cp_unscale(lv_obj_get_width(blk)), h = cp_unscale(lv_obj_get_height(blk));
    constexpr int32_t kA = 16;
    uint32_t bar = 0;
    bool up = false, down = false;
    if (auto* se = engine()) {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& cs = se->song().tracks[s_selTrack].clips;
        if (s_selIndex >= 0 && s_selIndex < (int)cs.size()) bar = cs[s_selIndex].bar;
        up   = move_target(se->song(), s_selTrack, -1) >= 0;
        down = move_target(se->song(), s_selTrack, +1) >= 0;
    }
    struct Spot { int32_t x, y; const char* sym; bool can; bool bars; };
    const Spot spots[4] = {
        {x - kA - 1,         y + (h - kA) / 2, LV_SYMBOL_LEFT,  bar > 0, true},
        {x + w + 1,          y + (h - kA) / 2, LV_SYMBOL_RIGHT, true,    true},
        {x + (w - kA) / 2,   y - kA / 2 - 2,   LV_SYMBOL_UP,    up,      false},
        {x + (w - kA) / 2,   y + h - kA / 2 + 2, LV_SYMBOL_DOWN, down,   false},
    };
    for (int d = 0; d < 4; ++d) {
        if (!spots[d].can) continue;
        const bool lit = spots[d].bars == (s_moveAxis == MoveAxis::Bars);
        lv_obj_t* a = lv_button_create(s_timeline);
        lv_obj_remove_style_all(a);
        lv_obj_set_size(a, CP_S(kA), CP_S(kA));
        lv_obj_set_pos(a, CP_S(std::max<int32_t>(0, spots[d].x)), CP_S(std::max<int32_t>(0, spots[d].y)));
        lv_obj_set_style_radius(a, CP_S(kA / 2), 0);
        lv_obj_set_style_bg_opa(a, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(a, lit ? kAccent : kPanel, 0);
        lv_obj_set_style_border_width(a, CP_S(1), 0);
        lv_obj_set_style_border_color(a, lit ? kInk : kDim, 0);
        lv_obj_add_event_cb(a, move_arrow_cb, LV_EVENT_CLICKED, (void*)(intptr_t)d);
        lv_obj_t* l = lv_label_create(a);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_10, 0);
        lv_obj_set_style_text_color(l, lit ? kInk : kDim, 0);
        lv_label_set_text(l, spots[d].sym);
        lv_obj_center(l);
        s_moveArrows[d] = a;
    }
}

/// MOVE/DUP/DEL lit, the encoder on them: what a click on a block opens.
void paint_tools()
{
    for (int t = 0; t < kBlockTools; ++t) {
        if (!s_tools[t]) continue;
        /* MOVE's label takes its colour from the button, so it turns dark on
         * the accent while MOVE is turned; DUP and DEL carry their own. */
        lv_obj_set_style_text_color(t == 0 ? s_tools[t] : lv_obj_get_child(s_tools[t], 0),
                                    s_toolMode ? kText : kDim, 0);
        lv_obj_set_style_border_width(s_tools[t], CP_S(s_toolMode ? 1 : 0), 0);
        lv_obj_set_style_border_color(s_tools[t], kAccent, 0);
    }
    seqs_paint_keys();
}

void enter_tools()
{
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& cs = se->song().tracks[s_selTrack].clips;
        if (s_selIndex < 0 || s_selIndex >= (int)cs.size()) return;
    }
    s_toolMode = true;
    paint_tools();
    if (!s_toolGroup) {
        s_toolGroup = crosspad_gui::nav_group_open();
        for (int t = 0; t < kBlockTools; ++t) lv_group_add_obj(s_toolGroup, s_tools[t]);
    }
    lv_group_focus_obj(s_tools[0]);
}

/// Back up to the blocks, on the one selected.
static void set_move_axis(MoveAxis a);

static void leave_tools()
{
    if (!s_toolMode) return;
    s_toolMode = false;
    set_move_axis(MoveAxis::None);
    paint_tools();
    crosspad_gui::nav_group_close(s_toolGroup);
    for (int i = 0; i < s_blockCount; ++i) {
        if (s_blocks[i].track == s_selTrack && s_blocks[i].index == s_selIndex) {
            lv_group_focus_obj(s_blocks[i].obj);
            break;
        }
    }
}

static void scroll_to_selected()
{
    for (int i = 0; i < s_blockCount; ++i) {
        if (s_blocks[i].track == s_selTrack && s_blocks[i].index == s_selIndex) {
            lv_obj_scroll_to_view(s_blocks[i].obj, LV_ANIM_OFF);
            break;
        }
    }
}

/// The track a block moving up (-1) or down (+1) from @p from lands on, or
/// -1. Only tracks in use and only of its own kind: an unused track is not on
/// the screen, an audio block on a seq track would be a file the sequencer
/// cannot play, and a seq block is its track's scene (UX 2000 section 7.1).
int move_target(const crosspad::AudioSong& song, int from, int dir)
{
    const auto& src = song.tracks[from];
    if (src.kind != crosspad::TrackKind::Audio) {
        /* A seq block goes to the other kit track and plays its notes through
         * that track's kit. One that plays its track's scene has no notes of
         * its own to take along, so it stays. */
        const bool own = s_selIndex >= 0 && s_selIndex < (int)src.clips.size() && src.clips[(size_t)s_selIndex].notes;
        if (src.source != crosspad::SeqSource::Kit || !own) return -1;
        for (int t = from + dir; t >= 0 && t < kTracks; t += dir) {
            if (song.seqRoute(t) >= 0 && song.tracks[t].source == crosspad::SeqSource::Kit) return t;
        }
        return -1;
    }
    for (int t = from + dir; t >= 0 && t < kTracks; t += dir) {
        const auto& tr = song.tracks[t];
        if (tr.inUse && tr.kind == crosspad::TrackKind::Audio) return t;
    }
    return -1;
}

/// The selected block to the track above (-1) or below (+1), on its bar.
static void move_track(int dir)
{
    auto* se = engine();
    if (!se) return;
    int to = -1;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        to = move_target(se->song(), s_selTrack, dir);
    }
    if (to < 0) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& from = se->song().tracks[s_selTrack].clips;
        if (s_selIndex < 0 || s_selIndex >= (int)from.size()) return;
        const crosspad::SongClip c = from[s_selIndex];
        from.erase(from.begin() + s_selIndex);
        auto& dst = se->song().tracks[to].clips;
        auto pos = std::upper_bound(dst.begin(), dst.end(), c,
            [](const crosspad::SongClip& a, const crosspad::SongClip& b) { return a.bar < b.bar; });
        s_selIndex = (int)(pos - dst.begin());
        dst.insert(pos, c);
        s_selTrack = to;
    }
    se->commit();
    rebuild_timeline();
    select(s_selTrack, s_selIndex);
}

static void move_bars(int step)
{
    edit_selected([step](crosspad::AudioSong&, crosspad::SongClip& c) {
        if (step < 0 && c.bar) --c.bar;
        else if (step > 0)     ++c.bar;
        return c;
    });
}

static void set_move_axis(MoveAxis a)
{
    s_moveAxis = a;
    if (s_tools[0]) {
        lv_label_set_text(lv_obj_get_child(s_tools[0], 0),
                          a == MoveAxis::Bars   ? LV_SYMBOL_LEFT "  " LV_SYMBOL_RIGHT :
                          a == MoveAxis::Tracks ? LV_SYMBOL_UP "  " LV_SYMBOL_DOWN : "MOVE");
    }
    place_move_arrows();
}

/// MOVE is turned: the first click along the bars (a bar per detent), the
/// next across the tracks (a track per detent), the third ends it and goes
/// back to the blocks. A tap starts it for the encoder too.
void move_cb(lv_event_t* e)
{
    lv_obj_t* b = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    lv_group_t* g = lv_obj_get_group(b);
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_FOCUSED) {
        /* The encoder's first click puts MOVE in edit mode; LVGL tells it with
         * FOCUSED, not CLICKED. */
        const bool editing = g && lv_group_get_editing(g);
        if (editing && s_moveAxis == MoveAxis::None) set_move_axis(MoveAxis::Bars);
        else if (!editing && s_moveAxis != MoveAxis::None) set_move_axis(MoveAxis::None);
        return;
    }
    if (code == LV_EVENT_CLICKED) {
        if (g && lv_group_get_editing(g)) {
            if (s_moveAxis == MoveAxis::Bars) set_move_axis(MoveAxis::Tracks);
            else                              leave_tools();
            return;
        }
        enter_tools();
        if (s_toolGroup && s_toolMode) lv_group_set_editing(s_toolGroup, true);
        if (s_moveAxis == MoveAxis::None) set_move_axis(MoveAxis::Bars);
        return;
    }
    const uint32_t key = lv_event_get_key(e);
    const int step = key == LV_KEY_RIGHT || key == LV_KEY_UP ? 1 : (key == LV_KEY_LEFT || key == LV_KEY_DOWN ? -1 : 0);
    if (!step) return;
    /* Turning right goes down the lanes, the way a list scrolls. */
    if (s_moveAxis == MoveAxis::Tracks) move_track(step);
    else                                move_bars(step);
    scroll_to_selected();
}

/// A tapped arrow: moved on the next turn of the LVGL loop, since the move
/// rebuilds the timeline and with it the arrow being clicked.
static void move_arrow_cb(lv_event_t* e)
{
    const int d = (int)(intptr_t)lv_event_get_user_data(e);
    lv_async_call([](void* p) {
        const int dir = (int)(intptr_t)p;
        s_moveAxis = dir < 2 ? MoveAxis::Bars : MoveAxis::Tracks;
        if (dir == 0) move_bars(-1);
        else if (dir == 1) move_bars(+1);
        else move_track(dir == 2 ? -1 : +1);
        set_move_axis(s_moveAxis);
        scroll_to_selected();
    }, (void*)(intptr_t)d);
}

/* A block held, then dragged: it follows the finger, snapped to bars and to
 * lanes, and lands where it is let go -- the move a finger expects, where
 * MOVE's arrows took a tap a bar. */
static struct {
    lv_obj_t*  obj = nullptr;
    lv_point_t start{};
    int32_t    x0 = 0, y0 = 0;
    int        bar0 = 0, track0 = 0;
    int        dBars = 0;
    int        land = 0;                  ///< the lane it would land on
    std::vector<int> lanes;               ///< the lanes it can land on (move_target()), its own first
} s_drag;

void drag_forget()
{
    s_drag.obj = nullptr;
    s_drag.dBars = 0;
    s_drag.lanes.clear();
}

void block_drag_cb(lv_event_t* e)
{
    lv_obj_t* o = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    const lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t* in = lv_indev_active();
    if (code == LV_EVENT_LONG_PRESSED) {
        const int k = (int)(intptr_t)lv_event_get_user_data(e);
        auto* se = engine();
        if (!se || !in || k < 0 || k >= s_blockCount || se->seqTake() != crosspad::SyncTake::None) return;
        select(s_blocks[k].track, s_blocks[k].index);
        s_drag = {};
        s_drag.obj = o;
        s_drag.start = cp_touch_in(nullptr);
        s_drag.x0 = cp_unscale(lv_obj_get_x(o));
        s_drag.y0 = cp_unscale(lv_obj_get_y(o));
        s_drag.track0 = s_drag.land = s_blocks[k].track;
        {
            std::lock_guard<std::recursive_mutex> l(se->songMutex());
            const auto& song = se->song();
            const auto& cs = song.tracks[s_selTrack].clips;
            s_drag.bar0 = s_selIndex >= 0 && s_selIndex < (int)cs.size() ? (int)cs[(size_t)s_selIndex].bar : 0;
            /* Only the lanes MOVE would take it to: a lane of another kind
             * is passed over, and the preview must not promise one. */
            s_drag.lanes.push_back(s_drag.track0);
            for (int dir : {-1, +1})
                for (int t = move_target(song, s_drag.track0, dir); t >= 0; t = move_target(song, t, dir))
                    s_drag.lanes.push_back(t);
        }
        /* The lanes must not scroll under the finger that carries the block. */
        lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLL_CHAIN);
        lv_obj_add_flag(o, LV_OBJ_FLAG_PRESS_LOCK);    // still its press when the finger runs ahead of it
        lv_obj_set_style_outline_color(o, kHead, 0);
        lv_obj_set_style_outline_width(o, CP_S(2), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_70, 0);
        lv_obj_move_foreground(o);
        return;
    }
    if (!s_drag.obj || o != s_drag.obj || !in) return;
    if (code == LV_EVENT_PRESSING) {
        const lv_point_t p = cp_touch_in(nullptr);
        const int32_t pitch = kLaneH + kLaneGap;
        const int32_t dx = p.x - s_drag.start.x, dy = p.y - s_drag.start.y;
        int db = (int)((dx + (dx >= 0 ? s_pxPerBar / 2 : -s_pxPerBar / 2)) / std::max<int32_t>(1, s_pxPerBar));
        db = std::max(db, -s_drag.bar0);
        /* A sequence's blocks stay in its bars: past them is another's. */
        if (s_viewBars) {
            db = std::max(db, (int)s_viewStart - s_drag.bar0);
            db = std::min(db, (int)(s_viewStart + s_viewBars) - 1 - s_drag.bar0);
        }
        /* The lane it can land on nearest the finger. */
        const int want = s_drag.track0 + (int)((dy + (dy >= 0 ? pitch / 2 : -pitch / 2)) / pitch);
        int land = s_drag.track0;
        for (int t : s_drag.lanes)
            if (std::abs(t - want) < std::abs(land - want)) land = t;
        if (db == s_drag.dBars && land == s_drag.land) return;
        s_drag.dBars = db;
        s_drag.land = land;
        lv_obj_set_pos(o, CP_S(s_drag.x0 + db * s_pxPerBar), CP_S(s_drag.y0 + (land - s_drag.track0) * pitch));
        return;
    }
    if (code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST) return;
    /* Landed on the next turn of the LVGL loop: the move rebuilds the
     * timeline, and with it the block whose event this is. */
    static int s_landBars = 0, s_landTrack = -1;
    s_landBars = code == LV_EVENT_RELEASED ? s_drag.dBars : 0;
    s_landTrack = code == LV_EVENT_RELEASED ? s_drag.land : s_drag.track0;
    const int from = s_drag.track0;
    drag_forget();
    lv_async_call([](void* p) {
        const int start = (int)(intptr_t)p;
        if (s_landBars) {
            const int d = s_landBars;
            edit_selected([d](crosspad::AudioSong&, crosspad::SongClip& c) {
                c.bar = (uint32_t)std::max<int64_t>(0, (int64_t)c.bar + d);
                return c;
            });
        }
        /* Step by step through the lanes MOVE takes it to, as many as the drop asked. */
        for (int i = 0; i < kTracks && s_selTrack != s_landTrack; ++i) {
            const int was = s_selTrack;
            move_track(s_landTrack > s_selTrack ? 1 : -1);
            if (s_selTrack == was) break;
        }
        if (!s_landBars && s_landTrack == start) rebuild_timeline();
        else leave_tools();
    }, (void*)(intptr_t)from);
}

/// A copy straight after the block, which is how a part is repeated.
void dup_cb(lv_event_t*)
{
    edit_selected([](crosspad::AudioSong& song, crosspad::SongClip& c) {
        crosspad::SongClip copy = c;
        copy.bar = c.bar + c.bars;
        song.tracks[s_selTrack].clips.push_back(copy);
        return copy;
    });
    leave_tools();
    scroll_to_selected();
}

/// DEL: the selected clip -- or, with only a track picked by its header, the
/// track itself, after asking (UX 2000 section 7.3).
void del_cb(lv_event_t*)
{
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& cs = se->song().tracks[s_selTrack].clips;
        if (s_selIndex < 0 || s_selIndex >= (int)cs.size()) {
            if (se->song().tracks[s_selTrack].inUse) delete_track_sheet();
            return;
        }
        cs.erase(cs.begin() + s_selIndex);
        if (s_selIndex >= (int)cs.size()) s_selIndex = (int)cs.size() - 1;
    }
    se->commit();
    rebuild_timeline();
    leave_tools();
}

static void leave_region_edit();

/// The power button's click goes back one step, and only one: a window, the
/// loop region being turned, MOVE being turned, the keys a block opened --
/// and out of the app with none of them left. A block that is only picked is
/// not a step: the encoder picks one by walking over it, the pick outlives
/// the screen, and a click spent unpicking it showed nothing but a 2 px
/// outline going, so getting out would take two clicks or more. (The
/// encoder's edit mode and the top bar's focus are stepped out of before this
/// is asked: powerBack().) Inside an element, what is left goes up one level
/// (elements_back()); while that is being baked, a click is spent on waiting.
bool back_handler(lv_obj_t*)
{
    if (arm_gate_on()) return true;               // ARM's tracks still freezing
    /* Songs -> SEQS -> the lanes: back goes up that way, and out from the songs. */
    if (s_songsEntry) { leave_app(); return true; }
    if (seqs_shown()) {
        if (seqs_back()) return true;
        if (s_overlay) { close_overlay(); return true; }
        songs_show();
        return true;
    }
    if (elements_ask_back()) return true;
    if (crosspad::elementNav().busy()) return true;
    if (s_overlay) {
        for (auto& t : s_mergeToggles) t = nullptr;
        close_overlay();
        return true;
    }
    if (s_regionEdit != RegionEdit::None) { leave_region_edit(); return true; }
    if (s_toolMode) {
        /* Turned by a finger on its arrows, MOVE has no edit mode for the
         * step before this to have left: it stops here, the keys stay. */
        if (s_moveAxis != MoveAxis::None) { set_move_axis(MoveAxis::None); place_move_arrows(); return true; }
        leave_tools();
        return true;
    }
    /* A block picked holds the foot (seqs_paint_keys): a step back gives it
     * to the sequence's keys again. */
    if (s_seq >= 0 && s_selIndex >= 0) { select(s_selTrack, -1); return true; }
    if (elements_back()) return true;
    /* The lanes are one level under SEQS: back up. */
    seqs_show(1);
    return true;
}

/// A track header held: its mute, at once -- the one move a player makes
/// mid-song with no time for a menu. Levels are MIX's (the key beside the
/// song's name), an audio track's input its menu's.
void head_hold_cb(lv_event_t* e)
{
    auto* se = engine();
    if (!se) return;
    const int t = (int)(intptr_t)lv_event_get_user_data(e);
    if (lv_indev_t* in = lv_indev_active()) lv_indev_wait_release(in);   // no CLICKED: no menu after it
    toggle_mute(t);
    bool muted = false;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        muted = se->song().tracks[t].muted;
    }
    rebuild_timeline();
    note_fmt("Track %d %s.", t + 1, muted ? "muted" : "on again");
}

/// A track header picks the track and opens its menu -- BOUNCE and DELETE,
/// what acts on a track rather than on a block. EDIT acts on the one picked,
/// and a seq track that loops over the whole song has no block to click, so
/// this is the only way to reach it -- which is why the click does not mute;
/// holding it does (head_hold_cb()).
void head_cb(lv_event_t* e)
{
    auto* se = engine();
    if (!se) return;
    const int t = (int)(intptr_t)lv_event_get_user_data(e);
    int index = -1;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& tr = se->song().tracks[t];
        if (!tr.inUse) return;
        index = s_selTrack == t ? s_selIndex : (tr.clips.empty() ? -1 : 0);
    }
    /* A header picks its track, for ARM, mute or its menu: PLAY and REC
     * still start where the player put the song, not at its first block. */
    s_selQuiet = true;
    select(t, index);
    /* The release of a hold that opened MIX is a click too; MIX is up then. */
    track_menu();
}

void loop_cb(lv_event_t*)
{
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        se->song().loop = !se->song().loop;
    }
    se->commit();
    sync_transport();
}

/// FOLLOW: the lanes scroll with the playhead while the song plays, or stay
/// put so a block can be edited while it does. Turned back on, they go to
/// the playhead at once.
void follow_cb(lv_event_t*)
{
    s_follow = !s_follow;
    sync_transport();
    auto* se = engine();
    if (!s_follow || !se || !s_timeline) return;
    const double at = se->playing() ? se->positionBars() : (double)crosspad::songTransport().startBar();
    const int32_t x = bar_x(at);
    const int32_t view = cp_unscale(lv_obj_get_content_width(s_timeline));
    lv_obj_scroll_to_x(s_timeline, CP_S(x > view / 3 ? x - view / 3 : 0), LV_ANIM_ON);
}

/// The sequencer along with the song, from the next Play on: started with
/// it on the same sample, at its tempo, the scene laid on its bars.
void sync_cb(lv_event_t*)
{
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        se->song().syncSeq = !se->song().syncSeq;
    }
    se->commit();
    sync_transport();
}

/// Q: the next grid a take snaps to, round the Sequencer's own list, free
/// (no snapping) last.
void quant_cb(lv_event_t*)
{
    auto* sq = crosspad::getPlatformServices().sequencer;
    if (!sq) return;
    using Q = crosspad::Quantization;
    static const Q kRound[] = {Q::Quarter, Q::Eighth, Q::EighthTriplet, Q::Sixteenth,
                               Q::SixteenthTriplet, Q::ThirtySecond, Q::Off};
    constexpr size_t kCount = sizeof(kRound) / sizeof(kRound[0]);
    const Q now = sq->getQuantization();
    size_t i = 0;
    while (i < kCount && kRound[i] != now) ++i;
    sq->setQuantization(kRound[i + 1 < kCount ? i + 1 : 0]);
    sync_transport();
}

/// From the selected block, or from the top: the place you are looking at is
/// the place you want to hear.
/// Zoom about the middle of what is on screen: the bar there stays there.
static void zoom(int dir)
{
    const int z = std::max(0, std::min(kZoomLevels - 1, s_zoom + dir));
    if (z == s_zoom || !s_timeline) return;
    const int32_t view = cp_unscale(lv_obj_get_content_width(s_timeline));
    const int32_t mid = cp_unscale(lv_obj_get_scroll_x(s_timeline)) + view / 2;
    const int32_t oldPx = s_pxPerBar;
    s_zoom = z;
    s_pxPerBar = kZoomPx[z];
    rebuild_timeline();
    lv_obj_update_layout(s_timeline);
    const int32_t x = mid * s_pxPerBar / oldPx - view / 2;
    lv_obj_scroll_to_x(s_timeline, CP_S(x > 0 ? x : 0), LV_ANIM_OFF);
}

/* One key where the export puts it, instead of the two it has no room for:
 * in, and round to the widest when there is no further in to go. */
void zoom_cycle_cb(lv_event_t*)
{
    if (s_zoom >= kZoomLevels - 1) { s_zoom = 0; s_pxPerBar = kZoomPx[0]; rebuild_timeline(); }
    else                             zoom(+1);
}

// ── the loop region ────────────────────────────────────────────────────────

static void region_changed()
{
    if (auto* se = engine()) se->commit();
    rebuild_timeline();
    update_info();
}

/// The handle's turns move L, then R, a bar per detent; its click goes from
/// L to R and from R back to the blocks.
void region_cb(lv_event_t* e)
{
    auto* se = engine();
    if (!se) return;
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_FOCUSED) {
        lv_group_t* g = lv_obj_get_group(lv_event_get_target_obj(e));
        if (s_regionArmed && !(g && lv_group_get_editing(g))) leave_region_edit();
        return;
    }
    if (code == LV_EVENT_CLICKED) {
        if (s_regionEdit == RegionEdit::Start) { s_regionEdit = RegionEdit::End; rebuild_timeline(); update_info(); }
        else leave_region_edit();
        return;
    }
    if (code != LV_EVENT_KEY) return;
    const uint32_t key = lv_event_get_key(e);
    const int d = key == LV_KEY_RIGHT || key == LV_KEY_UP ? 1 : (key == LV_KEY_LEFT || key == LV_KEY_DOWN ? -1 : 0);
    if (!d) return;
    uint32_t at = 0;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& song = se->song();
        /* An end turned into the other pushes it along, a bar apart, so each
         * end reaches any bar in one pass whatever the region was before. */
        if (s_regionEdit == RegionEdit::Start) {
            const int64_t v = std::max<int64_t>(0, std::min<int64_t>(kMaxLength - 1, (int64_t)song.loopStart + d));
            song.loopStart = (uint32_t)v;
            if (song.loopEnd <= song.loopStart) song.loopEnd = song.loopStart + 1;
            at = song.loopStart;
        } else {
            const int64_t v = std::max<int64_t>(1, std::min<int64_t>(kMaxLength, (int64_t)song.loopEnd + d));
            song.loopEnd = (uint32_t)v;
            if (song.loopStart >= song.loopEnd) song.loopStart = song.loopEnd - 1;
            at = song.loopEnd;
        }
    }
    region_changed();
    /* The end being moved stays on screen. */
    const int32_t x = bar_x(at);
    const int32_t view = cp_unscale(lv_obj_get_content_width(s_timeline));
    const int32_t left = cp_unscale(lv_obj_get_scroll_x(s_timeline));
    if (x < left + 10 || x > left + view - 10) lv_obj_scroll_to_x(s_timeline, CP_S(x > view / 2 ? x - view / 2 : 0), LV_ANIM_OFF);
}

/// Into turning the region, from where it is -- or, with none yet, four
/// bars from the selected block (or the top). Every way of setting a region
/// ends here, so it is looped and its ends are turned the same way however
/// it was made.
void enter_region_edit()
{
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& song = se->song();
        if (!song.hasRegion()) {
            const auto& cs = song.tracks[s_selTrack].clips;
            song.loopStart = s_selIndex >= 0 && s_selIndex < (int)cs.size() ? cs[s_selIndex].bar : 0;
            song.loopEnd = song.loopStart + 4;
        }
        song.loop = true;
    }
    s_regionEdit = RegionEdit::Start;
    region_changed();
    sync_transport();
    /* Not armed while the handle is focused: lv_group_focus_obj() first
     * drops edit mode, and the FOCUSED that sends would read as the knob
     * leaving a region already being turned. */
    s_regionArmed = false;
    if (!s_regionGroup) {
        s_regionGroup = crosspad_gui::nav_group_open();
        lv_group_add_obj(s_regionGroup, s_regionHandle);
    }
    lv_group_focus_obj(s_regionHandle);
    lv_group_set_editing(s_regionGroup, true);
    s_regionArmed = true;
}

static void leave_region_edit()
{
    if (s_regionEdit == RegionEdit::None) return;
    s_regionEdit = RegionEdit::None;
    s_regionArmed = false;
    crosspad_gui::nav_group_close(s_regionGroup);
    rebuild_timeline();
    update_info();
    /* The status line still says "turn ... click for done": it says the result. */
    if (auto* se = engine()) {
        uint32_t a = 0, b = 0;
        {
            std::lock_guard<std::recursive_mutex> l(se->songMutex());
            a = se->song().loopStart;
            b = se->song().loopEnd;
        }
        if (b > a) note_fmt("Looping bars %u - %u.", (unsigned)a + 1, (unsigned)b);
    }
}

/// Before an edit by bars: a seq track still looping over the whole song
/// becomes one block of it, so the edit moves its notes with the audio, and
/// the samples a bar that cuts an audio block where a bar says. Caller holds
/// songMutex().
static uint32_t prepare_bar_edit(crosspad::AudioSong& song)
{
    auto* se = engine();
    song.seqBlocksExplicit(se->playEndBars());
    return se->framesPerBar();
}

template <typename F>
void region_edit(F fn)
{
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        fn(se->song());
    }
    s_selIndex = -1;
    close_overlay();
    region_changed();
}

static void region_copy_cb(lv_event_t*)
{
    region_edit([](crosspad::AudioSong& song) {
        const uint32_t spb = prepare_bar_edit(song);
        s_clipboard = song.copyRange(song.loopStart, song.loopEnd, spb);
        s_clipboardBars = song.loopEnd - song.loopStart;
        s_clipboardDir = song.dir;
    });
}

/// The copied bars in at the region's start; what was there moves on, cut
/// where the region starts if it crossed it.
static void region_paste_cb(lv_event_t*)
{
    region_edit([](crosspad::AudioSong& song) {
        if (s_clipboard.empty() || !s_clipboardBars || s_clipboardDir != song.dir) return;
        const uint32_t spb = prepare_bar_edit(song);
        song.insertBars(song.loopStart, s_clipboardBars, spb);
        song.pasteRange(s_clipboard, song.loopStart);
        song.loopEnd = song.loopStart + s_clipboardBars;
    });
}

/// The region's bars again right after it, and the region twice as long:
/// 4 bars, 8, 16 -- as the Sequencer's x2. The seq goes by bars too: its
/// notes in the region are what repeats, not its whole pattern.
static void region_dup_cb(lv_event_t*)
{
    region_edit([](crosspad::AudioSong& song) {
        const uint32_t w = song.loopEnd - song.loopStart;
        const uint32_t spb = prepare_bar_edit(song);
        const auto part = song.copyRange(song.loopStart, song.loopEnd, spb);
        song.insertBars(song.loopEnd, w, spb);
        song.pasteRange(part, song.loopEnd);
        song.loopEnd += w;
    });
}

/// The selected seq block taken again: the loop region round it, its track
/// armed, REC from its first bar (counted in as the pattern's PRE says).
static void rerecord_cb(lv_event_t*)
{
    auto* se = engine();
    close_overlay();
    if (!se) return;
    if (take_running(se)) { note("STOP the take first, then take this block again."); return; }
    const int t = s_selTrack;
    uint32_t bar = 0, bars = 0;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& song = se->song();
        const auto& cs = song.tracks[t].clips;
        if (s_selIndex < 0 || s_selIndex >= (int)cs.size()) return;
        bar = cs[(size_t)s_selIndex].bar;
        bars = cs[(size_t)s_selIndex].bars;
        song.loopStart = bar;
        song.loopEnd = bar + bars;
        song.loop = true;
    }
    se->commit();
    if (se->playing()) crosspad::songTransport().stop();
    arm_track(t);
    crosspad::songTransport().setStartBar(bar);
    crosspad::songTransport().record();
    sync_transport();
    note_fmt("Take again: bars %u - %u go round until STOP; then hold EDIT to undo a pass.",
             (unsigned)bar + 1, (unsigned)(bar + bars));
}

/// Room the length of the region before it: everything from its start on
/// moves later, the region with it.
static void region_insert_cb(lv_event_t*)
{
    region_edit([](crosspad::AudioSong& song) {
        const uint32_t w = song.loopEnd - song.loopStart;
        song.insertBars(song.loopStart, w, prepare_bar_edit(song));
        song.loopStart += w;
        song.loopEnd += w;
    });
    note("Empty bars in; the region moved on with the song.");
}

/// The region out of the song, and what came after it closed up.
static void region_delete_cb(lv_event_t*)
{
    region_edit([](crosspad::AudioSong& song) {
        song.deleteBars(song.loopStart, song.loopEnd, prepare_bar_edit(song));
    });
    note("Bars deleted -- hold EDIT to undo.");
}

/// Four empty bars at the playhead (no region to size them).
static void insert_bars_cb(lv_event_t*)
{
    const uint32_t at = playhead_bar();
    region_edit([at](crosspad::AudioSong& song) { song.insertBars(at, 4, prepare_bar_edit(song)); });
    note_fmt("4 empty bars at bar %u.", (unsigned)at + 1);
}

/// The bar the playhead is on: where the song is while it plays, where PLAY
/// starts while it is stopped (the top bar's position turns it).
uint32_t playhead_bar()
{
    auto* se = engine();
    if (se && se->playing()) {
        const double b = se->positionBars();
        return b > 0.0 ? (uint32_t)b : 0;
    }
    return crosspad::songTransport().startBar();
}

/// The block of the picked track under the playhead, in two there.
static void cut_cb(lv_event_t*)
{
    auto* se = engine();
    close_overlay();
    if (!se) return;
    const uint32_t bar = playhead_bar();
    int second = -1;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& song = se->song();
        const uint32_t spb = prepare_bar_edit(song);
        second = song.cutClip(s_selTrack, bar, spb);
    }
    if (second < 0) {
        note_fmt("Nothing on track %d runs across bar %u to cut.", s_selTrack + 1, (unsigned)bar + 1);
        return;
    }
    se->commit();
    /* On the second half: the playhead stays on the cut. */
    s_selIndex = second;
    rebuild_timeline();
    note_fmt("Cut at bar %u.", (unsigned)bar + 1);
}

static void region_clear_cb(lv_event_t*)
{
    region_edit([](crosspad::AudioSong& song) { song.loopStart = song.loopEnd = 0; });
}

static void region_block_cb(lv_event_t*)
{
    region_edit([](crosspad::AudioSong& song) {
        const auto& cs = song.tracks[s_selTrack].clips;
        if (s_selIndex < 0 || s_selIndex >= (int)cs.size()) return;
        song.loopStart = cs[s_selIndex].bar;
        song.loopEnd = cs[s_selIndex].bar + cs[s_selIndex].bars;
    });
    enter_region_edit();
}

static void region_set_cb(lv_event_t*)
{
    close_overlay();
    enter_region_edit();
}

// ── merging tracks ─────────────────────────────────────────────────────────

/// The tracks in @p mask, over the region or the whole song, into one clip.
static void run_merge(uint32_t mask)
{
    auto* se = engine();
    close_overlay();
    if (!se) return;
    uint32_t from = 0, to = 0;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& song = se->song();
        if (song.hasRegion()) { from = song.loopStart; to = song.loopEnd; }
        else                  { from = 0; to = song.songEnd(); }
    }
    if (se->playing()) se->stop();
    if (to > from && se->requestMerge(mask, from, to)) {
        s_merging = true;
        s_selIndex = -1;
        note( "Merging ...");
    } else {
        note( "Nothing to merge there.");
    }
}

static void paint_merge_toggles()
{
    for (int t = 0; t < kTracks; ++t) {
        lv_obj_t* b = s_mergeToggles[t];
        if (!b) continue;
        const bool on = s_mergeMask & (1u << t);
        lv_obj_set_style_bg_color(b, on ? kAccent : kPanel, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(b, 0), on ? kInk : kText, 0);
    }
}

static void merge_toggle_cb(lv_event_t* e)
{
    s_mergeMask ^= 1u << (int)(intptr_t)lv_event_get_user_data(e);
    paint_merge_toggles();
}

static void merge_tracks_cb(lv_event_t*)
{
    auto* se = engine();
    if (!se) return;
    std::string where;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& song = se->song();
        char buf[64];
        if (song.hasRegion()) std::snprintf(buf, sizeof(buf), "Merge tracks, bars %u - %u", (unsigned)(song.loopStart + 1), (unsigned)song.loopEnd);
        else                  std::snprintf(buf, sizeof(buf), "Merge tracks, the whole song");
        where = buf;
    }
    int shown = shown_tracks();   // the tracks in use, and the empty ones up to four
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        shown = std::max(se->song().usedTracks(), shown_tracks());
    }
    close_overlay();
    overlay_list(where.c_str());
    s_win = Win::Merge;
    /* Four to a line, as many lines as it takes. */
    lv_obj_t* row = lv_obj_create(s_overlay);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(row, CP_S(6), 0);
    lv_obj_set_style_pad_row(row, CP_S(4), 0);
    for (int t = 0; t < shown; ++t) {
        lv_obj_t* b = lv_button_create(row);
        lv_obj_set_size(b, LV_PCT(22), CP_S(32));
        lv_obj_set_flex_grow(b, 1);
        lv_obj_set_style_radius(b, CP_S(6), 0);
        lv_obj_set_style_shadow_width(b, 0, 0);
        crosspad_gui::nav_focus_ring(b, kHead);
        lv_obj_add_event_cb(b, merge_toggle_cb, LV_EVENT_CLICKED, (void*)(intptr_t)t);
        lv_obj_t* l = lv_label_create(b);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_18, 0);
        set_text_fmt(l, "%d", t + 1);
        lv_obj_center(l);
        if (s_overlayGroup) lv_group_add_obj(s_overlayGroup, b);
        s_mergeToggles[t] = b;
    }
    paint_merge_toggles();
    lv_obj_t* hint = lv_label_create(s_overlay);
    lv_obj_set_style_text_font(hint, &lv_font_montserrat_10, 0);
    lv_obj_set_style_text_color(hint, kDim, 0);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(hint, LV_PCT(100));
    lv_label_set_text(hint, "The lit tracks become one clip on the lowest of them, at their volumes; "
                            "muted tracks are left as they are, and a seq track until it is bounced "
                            "(its header's menu).");
    overlay_item(LV_SYMBOL_SHUFFLE " Merge", [](lv_event_t*) {
        for (auto& b : s_mergeToggles) b = nullptr;
        run_merge(s_mergeMask);
    }, nullptr, true);
    overlay_item(LV_SYMBOL_CLOSE " Cancel", [](lv_event_t*) {
        for (auto& b : s_mergeToggles) b = nullptr;
        close_overlay();
    }, nullptr);
}

static void merge_all_cb(lv_event_t*) { run_merge((uint32_t)((1ull << kTracks) - 1)); }

// ── the EDIT menu ──────────────────────────────────────────────────────────

/// UNDO / REDO: the arrangement a step back or forward (ISongEngine::undo).
/// The timeline repaints from the song's shape on the next tick.
static void undo_redo(bool back)
{
    auto* se = engine();
    close_overlay();
    if (!se) return;
    /* The region being turned may be the step undone: its ends go with it. */
    leave_region_edit();
    if (back ? se->undo() : se->redo()) {
        select(s_selTrack, -1);
        note(back ? "Undone." : "Redone.");
    } else if (take_running(se)) {
        note("STOP the take first: then hold EDIT to undo a pass.");
    } else {
        note("Not now: a merge, a bounce or a new tempo is still being written.");
    }
}

/// EDIT held: one step back at once, without the menu -- the move a player
/// makes most after a take that went wrong.
void edit_hold_cb(lv_event_t*)
{
    if (lv_indev_t* in = lv_indev_active()) lv_indev_wait_release(in);   // no CLICKED: the menu stays shut
    auto* se = engine();
    if (se && se->undoSteps()) undo_redo(true);
    else                       note("Nothing to undo.");
}

/* What a CrossPad's EDIT window shows of the history and the clipboard, which
 * a computer's copy of it has not; -1 is this side's own. */
static int s_shownUndo = -1, s_shownRedo = -1, s_shownPaste = -1;

void edit_cb(lv_event_t*)
{
    auto* se = engine();
    if (!se || s_overlay || s_merging) return;
    /* The menu takes the knob: a region being turned is done first. */
    leave_region_edit();
    bool region = false, block = false, tracked = false, stale = false, seqBlock = false, paste = false;
    uint32_t a = 0, b = 0;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& song = se->song();
        /* Copied bars name their files in clips/ of the song they came from:
         * pasted in another (or an element) they would be missing. */
        paste = !s_clipboard.empty() && s_clipboardDir == song.dir;
        tracked = song.tracks[s_selTrack].inUse;
        region = song.hasRegion();
        a = song.loopStart;
        b = song.loopEnd;
        const auto& cs = song.tracks[s_selTrack].clips;
        block = s_selIndex >= 0 && s_selIndex < (int)cs.size();
        seqBlock = block && !cs[(size_t)s_selIndex].isElement() && song.seqRoute(s_selTrack) >= 0;
        stale = block && cs[(size_t)s_selIndex].isElement()
                && se->elementClipState((uint8_t)s_selTrack, (size_t)s_selIndex) == crosspad::ElementClipState::Stale;
    }
    s_editUndo = s_shownUndo >= 0 ? (uint32_t)s_shownUndo : se->undoSteps();
    s_editRedo = s_shownRedo >= 0 ? (uint32_t)s_shownRedo : se->redoSteps();
    s_editPaste = s_shownPaste >= 0 ? (uint32_t)s_shownPaste : paste ? s_clipboardBars : 0;
    char title[64];
    if (region) std::snprintf(title, sizeof(title), "Edit   (loop region: bars %u - %u)", (unsigned)(a + 1), (unsigned)b);
    else        std::snprintf(title, sizeof(title), "Edit   (no loop region)");
    overlay_list(title);
    s_win = Win::Edit;
    /* The tools a player reaches for most come first: the cut, then the loop
     * region, so the encoder lands on them without scrolling. */
    if (tracked) {
        char cut[48];
        std::snprintf(cut, sizeof(cut), LV_SYMBOL_CUT " Cut track %d at bar %u", s_selTrack + 1,
                      (unsigned)playhead_bar() + 1);
        overlay_item(cut, cut_cb, nullptr);
    }
    overlay_item(region ? "Adjust the loop region  (L, click, R)" : "Set a loop region  (L, click, R)", region_set_cb, nullptr);
    if (block) overlay_item("Loop region = the selected block", region_block_cb, nullptr);
    if (region) overlay_item(LV_SYMBOL_TRASH " Clear the loop region", region_clear_cb, nullptr);
    /* What was just done, back or again, before anything new. */
    if (const uint32_t n = s_editUndo) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), LV_SYMBOL_LEFT " Undo   (%u)   or hold EDIT", (unsigned)n);
        overlay_item(buf, [](lv_event_t*) { undo_redo(true); }, nullptr);
    }
    if (const uint32_t n = s_editRedo) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), LV_SYMBOL_RIGHT " Redo   (%u)", (unsigned)n);
        overlay_item(buf, [](lv_event_t*) { undo_redo(false); }, nullptr);
    }
    /* Adding a clip was the "+ ADD" key before the export's row gave that
     * slot to EDIT and BOUNCE. A track is normally filled by recording into
     * it; this is for a clip the project already has. */
    /* Not a note editor -- the screen is too small for one -- but the take
     * again, round the block until it is right: the first pass replaces it,
     * the next ones are dubbed in, and EDIT held undoes a pass gone wrong. */
    if (seqBlock) overlay_item(LV_SYMBOL_REFRESH " Record this block again", rerecord_cb, nullptr);
    overlay_item(LV_SYMBOL_PLUS " Add a clip from the library ...",
                 [](lv_event_t* e) { close_overlay(); add_cb(e); }, nullptr);
    overlay_item(LV_SYMBOL_PLUS " New element here", element_new_cb, nullptr);
    overlay_item(LV_SYMBOL_LIST " Element from library ...", element_library_cb, nullptr);
    if (stale) overlay_item(LV_SYMBOL_REFRESH " Rebake now", element_rebake_cb, nullptr);
    if (region) {
        overlay_item(LV_SYMBOL_COPY " Copy the region", region_copy_cb, nullptr);
        overlay_item(LV_SYMBOL_LIST " Make element from region", element_region_cb, nullptr);
        char buf[64];
        if (s_editPaste) {
            std::snprintf(buf, sizeof(buf), LV_SYMBOL_PASTE " Paste %u bars at the region", (unsigned)s_editPaste);
            overlay_item(buf, region_paste_cb, nullptr);
        }
        overlay_item(LV_SYMBOL_PLUS " Duplicate the region  x2", region_dup_cb, nullptr);
        std::snprintf(buf, sizeof(buf), LV_SYMBOL_PLUS " Insert %u empty bars at the region", (unsigned)(b - a));
        overlay_item(buf, region_insert_cb, nullptr);
        overlay_item(LV_SYMBOL_CUT " Delete the region, close the gap", region_delete_cb, nullptr);
    } else {
        overlay_item(LV_SYMBOL_PLUS " Insert 4 empty bars at the playhead", insert_bars_cb, nullptr);
    }
    overlay_item(LV_SYMBOL_SHUFFLE " Merge tracks ...", merge_tracks_cb, nullptr);
    overlay_item(LV_SYMBOL_SHUFFLE " Merge all tracks into one", merge_all_cb, nullptr);
    overlay_item("Song length ...", [](lv_event_t* e) { close_overlay(); length_cb(e); }, nullptr);
    overlay_item(LV_SYMBOL_CLOSE " Cancel", cancel_cb, nullptr);
}

void edit_window_open(Win w, int undo, int redo, int paste)
{
    if (w == Win::Merge) { merge_tracks_cb(nullptr); return; }
    s_shownUndo = undo;
    s_shownRedo = redo;
    s_shownPaste = paste;
    edit_cb(nullptr);
    s_shownUndo = s_shownRedo = s_shownPaste = -1;
}

/// MOVE, DUP and DEL on the picked block, and MOVE's axis, as a CrossPad has them.
void tools_show(bool tools, MoveAxis axis)
{
    if (!tools) { leave_tools(); return; }
    if (!s_toolMode) enter_tools();
    if (!s_toolMode || axis == s_moveAxis) return;
    set_move_axis(axis);
    place_move_arrows();
}

/// The region's end being turned, without what making one writes.
void region_show(RegionEdit r)
{
    if (r == s_regionEdit) return;
    const bool was = s_regionEdit != RegionEdit::None;
    s_regionEdit = r;
    if (r == RegionEdit::None) {
        s_regionArmed = false;
        crosspad_gui::nav_group_close(s_regionGroup);
    }
    rebuild_timeline();
    update_info();
    if (r == RegionEdit::None || was) return;
    s_regionArmed = false;
    if (!s_regionGroup) {
        s_regionGroup = crosspad_gui::nav_group_open();
        lv_group_add_obj(s_regionGroup, s_regionHandle);
    }
    lv_group_focus_obj(s_regionHandle);
    lv_group_set_editing(s_regionGroup, true);
    s_regionArmed = true;
}

} // namespace arrange_ui
