// Arrange -- where the screen is, for a computer that shows this CrossPad
// (crosspad-gui twin/place.h): the sequences' screens or the lanes, what is
// picked there, and the window over them. The song itself comes on its own.

#include "arrange_internal.hpp"

namespace arrange_ui {
namespace {

constexpr int32_t kMaxAt = 0xFFFF;                  ///< a block, a row: nobody has as many
constexpr int32_t kMaxMask = (int32_t)((1u << kTracks) - 1);
constexpr size_t  kTypedMax = 96;                   ///< 40 letters, two bytes each and some

lv_obj_t* typing_area()
{
    return s_win == Win::Rename ? s_nameArea : s_win == Win::TrackName ? s_trackNameArea : nullptr;
}

/// The keyboard that types into @p area: beside it, or under the row it is in.
lv_obj_t* keyboard_of(lv_obj_t* area)
{
    if (!area) return nullptr;
    lv_obj_t* box = lv_obj_get_parent(area);
    for (int up = 0; up < 2 && box; ++up, box = lv_obj_get_parent(box))
        for (uint32_t i = 0; i < lv_obj_get_child_count(box); ++i)
            if (lv_obj_t* k = lv_obj_get_child(box, (int32_t)i); lv_obj_check_type(k, &lv_keyboard_class)) return k;
    return nullptr;
}

bool is_track_window(Win w) { return w >= Win::NewTrack && w <= Win::Colour; }

/// A window still waiting for the card, or told it was busy.
bool waiting() { return s_loading != nullptr; }

void open(Win w, int undo, int redo, int paste)
{
    if (w == Win::Elements || w == Win::ElementDelete) elements_window_open(w);
    else if (w == Win::Edit || w == Win::Merge)        edit_window_open(w, undo, redo, paste);
    else if (is_track_window(w))                       track_window_open(w);
    else                                               window_open(w);
}

/// What of the song a window or SEQS names; not what is turned in them.
uint32_t named_shape(const crosspad::AudioSong& s)
{
    uint32_t h = 2166136261u;
    auto mix = [&](uint32_t v) { h = (h ^ v) * 16777619u; };
    auto text = [&](const std::string& t) { for (char c : t) mix((uint8_t)c); mix(0); };
    text(s.dir);
    for (const auto& t : s.tracks) {
        mix(t.inUse);
        mix((uint32_t)t.kind);
        mix((uint32_t)t.source);
        text(t.name);
        text(t.kit);
    }
    for (const auto& q : s.seqs) {
        mix(q.used() ? q.bars : 0);
        mix(q.colour);
        text(q.name);
    }
    for (const auto& o : s.order) { mix(o.seq); mix(o.repeat); }
    return h;
}

} // namespace

void place(crosspad_gui::Place& p)
{
    SeqsAt at = seqs_at();
    int win = (int)s_win, seq = s_seq, zoom = s_zoom, track = s_selTrack, index = s_selIndex;
    int axis = (int)s_moveAxis, region = (int)s_regionEdit, arg = 0;
    int undo = (int)s_editUndo, redo = (int)s_editRedo, paste = (int)s_editPaste;
    bool follow = s_follow, offBlock = s_encOffBlock, tools = s_toolMode, turning = false;
    std::string typed = at.typed;
    if (lv_obj_t* area = typing_area()) typed = lv_textarea_get_text(area);
    lv_obj_t* kb = keyboard_of(at.field ? at.field : typing_area());
    int keys = kb ? (int)lv_keyboard_get_mode(kb) : 0;          // letters, capitals, figures
    int key = kb ? (int)lv_buttonmatrix_get_selected_button(kb) : 0;   // the one lit, which is no object's focus
    if (s_win == Win::Songs)         arg = (int)s_projFrom;
    if (s_win == Win::Input)         arg = (int)s_inputsOff;
    if (s_win == Win::Elements)      arg = (int)s_pickFrom;
    if (s_win == Win::ElementDelete) arg = (int)s_deleteAt;
    if (s_win == Win::Merge)         arg = (int)s_mergeMask;
    if (s_win == Win::SongSettings) {
        arg = (int)s_editBpm;
        turning = s_overlayGroup && lv_group_get_editing(s_overlayGroup);
    }

    p.num(at.view, 0, 3);
    p.num(win, 0, (int)Win::Last);
    p.num(at.sel, -1, crosspad::AudioSong::kSeqSlots - 1);
    p.num(at.ef, 0, 5);
    p.num(at.rsel, 0, kMaxAt);
    p.num(at.rtop, 0, kMaxAt);
    p.flag(at.naming);
    p.num(seq, -1, crosspad::AudioSong::kSeqSlots - 1);
    p.num(zoom, 0, kZoomLevels - 1);
    p.flag(follow);
    p.num(track, 0, kTracks - 1);
    p.num(index, -1, kMaxAt);
    p.flag(offBlock);
    p.flag(tools);
    p.num(axis, 0, (int)MoveAxis::Tracks);
    p.num(region, 0, (int)RegionEdit::End);
    p.num(arg, 0, win == (int)Win::Merge ? kMaxMask : kMaxAt);
    if (win == (int)Win::SongSettings) p.flag(turning);
    if (win == (int)Win::Edit) {
        p.num(undo, 0, kMaxAt);
        p.num(redo, 0, kMaxAt);
        p.num(paste, 0, kMaxAt);
    }
    p.text(typed, kTypedMax);
    p.num(keys, 0, (int)LV_KEYBOARD_MODE_NUMBER);
    p.num(key, 0, 0xFFFF);                                     // LV_BUTTONMATRIX_BUTTON_NONE is the last
    if (!p.arrived()) return;

    const Win w = (Win)win;
    auto* se = engine();
    if (!se) return;
    /* A job of the engine's, or a freeze, has the screen: after it. */
    if (s_opening || crosspad::elementNav().busy() || arm_gate_on()) return p.later();
    if (w != Win::Songs) {
        /* The song, and in it what is picked there. */
        if (se->openState() != crosspad::SongOpState::Ready) return p.later();
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& song = se->song();
        const auto& t = song.tracks[track];
        if ((track > 0 && !t.inUse) || index >= (int)t.clips.size()) return p.later();
        if (seq >= 0 && !song.seqs[seq].used()) return p.later();
        if (at.view == 2 && (at.sel < 0 || !song.seqs[at.sel].used())) return p.later();
        if (at.view == 3 && at.rsel > 0 && at.rsel >= (int)song.order.size()) return p.later();
        if (region && !song.hasRegion()) return p.later();
    }

    const bool moved = at.view != (int)seqs_at().view || track != s_selTrack || index != s_selIndex || seq != s_seq;
    /* Another window, or the same one about something else. */
    bool stale = s_win != w || moved;
    if (w == Win::ElementDelete) stale |= (uint32_t)arg != s_deleteAt;
    if (w == Win::Input) stale |= (uint32_t)arg != s_inputsOff;   // the CrossPad's inputs, not this computer's
    if (w == Win::Edit) stale |= (uint32_t)undo != s_editUndo || (uint32_t)redo != s_editRedo || (uint32_t)paste != s_editPaste;
    if ((w == Win::Clips || w == Win::Elements) && waiting() && s_pending == Pending::None) stale = true;
    if (s_overlay && stale && (s_win != Win::None || w != Win::None)) {
        for (auto& b : s_mergeToggles) b = nullptr;
        close_overlay();
    }
    if (at.view != 0 || moved || !tools) tools_show(false, MoveAxis::None);
    if (at.view != 0 || moved || !region) region_show(RegionEdit::None);

    /* The lanes under SEQS keep their sequence too. */
    const bool lanes = seq != s_seq || zoom != s_zoom || track != s_selTrack || index != s_selIndex;
    if (seq != s_seq) {
        s_seq = seq;
        s_viewStart = s_viewBars = 0;
        seqs_sync_view();
        lv_obj_scroll_to_x(s_timeline, 0, LV_ANIM_OFF);
    }
    s_zoom = zoom;
    s_pxPerBar = kZoomPx[zoom];
    s_selTrack = track;
    s_selIndex = index;
    at.typed = typed;
    seqs_go(at);
    s_encOffBlock = offBlock;
    s_follow = follow;
    if (lanes) {
        s_selQuiet = true;             // where PLAY starts comes with the transport
        rebuild_timeline();
    }
    sync_transport();
    seqs_paint_keys();
    if (at.view == 0) {
        if (tools) tools_show(true, (MoveAxis)axis);
        if (region) region_show((RegionEdit)region);
    }

    const auto set_keys = [keys, key](lv_obj_t* area) {
        lv_obj_t* k = keyboard_of(area);
        if (!k) return;
        if ((int)lv_keyboard_get_mode(k) != keys) lv_keyboard_set_mode(k, (lv_keyboard_mode_t)keys);
        const auto* m = lv_buttonmatrix_get_map(k);
        uint32_t n = 0;
        for (uint32_t i = 0; m && m[i][0]; ++i) n += std::strcmp(m[i], "\n") != 0;
        if ((uint32_t)key < n || key == (int)LV_BUTTONMATRIX_BUTTON_NONE)
            lv_buttonmatrix_set_selected_button(k, (uint32_t)key);
    };
    set_keys(seqs_at().field);
    if (w == Win::None) return;
    s_shownInputsOff = w == Win::Input ? arg : -1;
    if (w == Win::Merge) s_mergeMask = (uint32_t)arg;
    if (w == Win::ElementDelete) s_deleteAt = (uint32_t)arg;
    if (s_win != w) {
        if (s_overlay) close_overlay();
        open(w, undo, redo, paste);
        /* An element to ask about that the library has not listed yet. */
        if (s_win != w) {
            s_shownInputsOff = -1;
            return p.later();
        }
    } else if (w == Win::Merge) {
        close_overlay();
        open(w, undo, redo, paste);
    }
    if (w == Win::Songs) {
        if (waiting()) return p.later();
        songs_scroll_to((uint32_t)arg);
        if (s_projFrom != (uint32_t)arg) return p.later();
    }
    if (w == Win::Elements) {
        if (waiting()) return p.later();
        if (s_pickFrom != (uint32_t)arg) picker_show((uint32_t)arg);
    }
    if (w == Win::SongSettings && s_tempoItem && s_overlayGroup) {
        s_editBpm = arg < 40 ? 40 : arg > 300 ? 300 : arg;
        show_tempo();
        if (turning != lv_group_get_editing(s_overlayGroup)) {
            lv_group_focus_obj(s_tempoItem);
            lv_group_set_editing(s_overlayGroup, turning);
        }
    }
    s_shownInputsOff = -1;
    if (lv_obj_t* area = typing_area(); area && typed != lv_textarea_get_text(area))
        lv_textarea_set_text(area, typed.c_str());
    set_keys(typing_area());
}

void place_tick(crosspad::ISongEngine* se)
{
    if (se->openState() != crosspad::SongOpState::Ready) return;
    static uint32_t seen = 0;
    uint32_t shape = 0;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        shape = named_shape(se->song());
    }
    songs_refresh();
    if (shape == seen) return;
    seen = shape;
    seqs_reload();
    const Win w = s_win;
    if (w == Win::None || w == Win::Songs || w == Win::Clips || w == Win::Elements || w == Win::ElementDelete) return;
    std::string typed;
    lv_obj_t* area = typing_area();
    if (area) typed = lv_textarea_get_text(area);
    const bool had = area != nullptr;
    const int undo = (int)s_editUndo, redo = (int)s_editRedo, paste = (int)s_editPaste;
    for (auto& b : s_mergeToggles) b = nullptr;
    if (w == Win::Input) s_shownInputsOff = (int)s_inputsOff;
    close_overlay();
    open(w, undo, redo, paste);
    s_shownInputsOff = -1;
    if (lv_obj_t* now = typing_area(); now && had) lv_textarea_set_text(now, typed.c_str());
}

} // namespace arrange_ui
