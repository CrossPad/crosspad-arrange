// Arrange -- the overlays: the project picker and the clip library, the song windows
// and the open song's settings (tempo, name, length).

#include "arrange_internal.hpp"
#include "crosspad-gui/design/cp_scale.h"
#include "crosspad-gui/components/nav_group.h"

namespace arrange_ui {

// ── overlays: project picker, clip library ─────────────────────────────────

bool s_songsEntry = false;
static lv_obj_t* s_projList = nullptr;   // the songs window's list while it is up (fill_projects)

void close_overlay()
{
    s_pending = Pending::None;
    s_loading = nullptr;
    s_songsEntry = false;
    s_win = Win::None;
    elements_overlay_closed();
    if (!s_overlay) return;
    crosspad_gui::nav_group_close(s_overlayGroup);
    lv_obj_delete_async(s_overlay);
    s_overlay = nullptr;
    s_songList = nullptr;
    s_projList = nullptr;
    s_tempoItem = nullptr;
    s_trackNameArea = nullptr;
    mix_forget();
    seqs_overlay_closed();
}

/// A window over the timeline: full size, a column, the encoder its own.
lv_obj_t* overlay_open()
{
    s_overlay = lv_obj_create(s_root);
    lv_obj_remove_style_all(s_overlay);
    lv_obj_set_size(s_overlay, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(s_overlay, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_style_bg_color(s_overlay, kBg, 0);
    lv_obj_set_style_bg_opa(s_overlay, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_overlay, CP_S(6), 0);
    lv_obj_set_style_pad_row(s_overlay, CP_S(3), 0);
    lv_obj_set_flex_flow(s_overlay, LV_FLEX_FLOW_COLUMN);
    s_overlayGroup = crosspad_gui::nav_group_open();
    return s_overlay;
}

lv_obj_t* overlay_list(const char* title)
{
    overlay_open();
    lv_obj_t* t = lv_label_create(s_overlay);
    lv_obj_set_style_text_color(t, kText, 0);
    lv_label_set_text(t, title);
    return s_overlay;
}

lv_obj_t* overlay_item(const char* text, lv_event_cb_t cb, void* ud, bool accent)
{
    lv_obj_t* b = lv_button_create(s_overlay);
    lv_obj_set_size(b, LV_PCT(100), CP_S(24));
    lv_obj_set_style_radius(b, CP_S(6), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, accent ? kAccent : kPanel, 0);
    crosspad_gui::nav_focus_ring(b, kHead);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    lv_obj_t* l = lv_label_create(b);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(l, accent ? kInk : kText, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_text(l, text);
    lv_obj_center(l);
    if (s_overlayGroup) lv_group_add_obj(s_overlayGroup, b);
    return b;
}

/// A menu of keys rather than rows: two a row, as tall as a dialog's keys
/// (BOUNCE, CANCEL) -- a menu that is touched more than it is turned.
lv_obj_t* overlay_keys(const char* title)
{
    overlay_list(title);
    lv_obj_set_flex_flow(s_overlay, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(s_overlay, CP_S(4), 0);
    lv_obj_set_style_pad_row(s_overlay, CP_S(4), 0);
    lv_obj_set_width(lv_obj_get_child(s_overlay, 0), LV_PCT(100));
    return s_overlay;
}

constexpr int32_t kMenuKeyW = (320 - 2 * 6 - 4) / 2;   ///< half the overlay, less its gap
constexpr int32_t kMenuKeyH = 36;

lv_obj_t* overlay_key(const char* text, lv_event_cb_t cb, void* ud)
{
    lv_obj_t* b = overlay_item(text, cb, ud);
    lv_obj_set_size(b, CP_S(kMenuKeyW), CP_S(kMenuKeyH));
    return b;
}

// ── the song windows: a header with the way back, a list under it ────────

constexpr int32_t kHeadH = 28;
constexpr int32_t kRowH = 30;

/// A header button: "< SONGS" on the left, an action like "+ NEW" on the right.
static lv_obj_t* head_button(lv_obj_t* head, const char* text, bool accent, lv_event_cb_t cb)
{
    lv_obj_t* b = lv_button_create(head);
    lv_obj_set_size(b, LV_SIZE_CONTENT, CP_S(kHeadH - 6));
    lv_obj_set_style_pad_hor(b, CP_S(8), 0);
    lv_obj_set_style_pad_ver(b, 0, 0);
    lv_obj_set_style_radius(b, CP_S(6), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, accent ? kAccent : kBg, 0);
    lv_obj_set_style_text_color(b, accent ? kInk : kText, 0);
    crosspad_gui::nav_focus_ring(b, kHead);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, nullptr);
    /* One line of fixed height: "..." only cuts a label that cannot grow. */
    lv_obj_t* l = lv_label_create(b);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_letter_space(l, CP_S(1), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_width(l, CP_S(200), 0);
    lv_obj_set_height(l, CP_S(cp_unscale(lv_font_get_line_height(&lv_font_montserrat_14))));
    lv_label_set_text(l, text);
    lv_obj_center(l);
    if (s_overlayGroup) lv_group_add_obj(s_overlayGroup, b);
    return b;
}

/// A song window: a header whose left end is the way back (@p back names
/// where it goes) and whose right end is one action, and a list under it
/// that scrolls. Rows go into s_songList.
static void song_window(const char* back, lv_event_cb_t backCb, const char* action = nullptr,
                 lv_event_cb_t actionCb = nullptr)
{
    overlay_open();
    lv_obj_set_style_pad_all(s_overlay, 0, 0);
    lv_obj_set_style_pad_row(s_overlay, 0, 0);
    lv_obj_remove_flag(s_overlay, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* head = lv_obj_create(s_overlay);
    lv_obj_remove_style_all(head);
    lv_obj_set_size(head, LV_PCT(100), CP_S(kHeadH));
    lv_obj_set_style_pad_hor(head, CP_S(4), 0);
    lv_obj_set_style_border_side(head, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(head, kPanel, 0);
    lv_obj_set_style_border_width(head, CP_S(1), 0);
    lv_obj_set_flex_flow(head, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(head, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_remove_flag(head, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(head, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    std::string label = std::string(LV_SYMBOL_LEFT "  ") + back;
    for (char& c : label) c = (char)std::toupper((unsigned char)c);
    head_button(head, label.c_str(), false, backCb);
    if (action) head_button(head, action, true, actionCb);

    s_songList = lv_obj_create(s_overlay);
    lv_obj_remove_style_all(s_songList);
    lv_obj_set_width(s_songList, LV_PCT(100));
    lv_obj_set_flex_grow(s_songList, 1);
    lv_obj_set_style_pad_all(s_songList, CP_S(6), 0);
    lv_obj_set_style_pad_row(s_songList, CP_S(4), 0);
    lv_obj_set_flex_flow(s_songList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(s_songList, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_songList, LV_SCROLLBAR_MODE_ACTIVE);
}

/// A row's look, on @p r: dark panel, the text colour on the row so both
/// labels take it -- dark on the accent while the row is being turned.
static void style_row(lv_obj_t* r)
{
    lv_obj_set_size(r, LV_PCT(100), CP_S(kRowH));
    lv_obj_set_style_radius(r, CP_S(6), 0);
    lv_obj_set_style_shadow_width(r, 0, 0);
    lv_obj_set_style_pad_hor(r, CP_S(10), 0);
    lv_obj_set_style_pad_ver(r, 0, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(r, kPanel, 0);
    lv_obj_set_style_bg_color(r, kTrack, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(r, kAccent, LV_STATE_EDITED);
    lv_obj_set_style_text_color(r, kText, 0);
    lv_obj_set_style_text_color(r, kInk, LV_STATE_EDITED);
    crosspad_gui::nav_focus_ring(r, kHead);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, CP_S(8), 0);
    lv_obj_remove_flag(r, LV_OBJ_FLAG_SCROLLABLE);
}

/// A row of the song window's list: @p name on the left, @p value dimmer on
/// the right. Rows are 30 px and one line each: a long name ends in "...".
/// @p row is one already made in the list (an editable button), else a new one.
static lv_obj_t* list_row(const char* name, const char* value, lv_event_cb_t cb, void* ud = nullptr,
                   lv_obj_t* row = nullptr)
{
    lv_obj_t* r = row ? row : lv_obj_create(s_songList);
    lv_obj_remove_style_all(r);
    /* A plain object does not scroll itself into view when focused: without
     * the flag the encoder walked the focus off the bottom of the list. */
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(r, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    style_row(r);
    if (cb) lv_obj_add_event_cb(r, cb, LV_EVENT_CLICKED, ud);
    /* One line of fixed height each: "..." only cuts a label that cannot grow. */
    const int32_t line = cp_unscale(lv_font_get_line_height(&lv_font_montserrat_14));
    lv_obj_t* n = lv_label_create(r);
    lv_obj_set_style_text_font(n, &lv_font_montserrat_14, 0);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_flex_grow(n, 1);
    lv_obj_set_height(n, CP_S(line));
    lv_label_set_text(n, name);
    lv_obj_t* v = lv_label_create(r);
    lv_obj_set_style_text_font(v, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_opa(v, LV_OPA_60, 0);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_width(v, LV_PCT(60), 0);
    lv_obj_set_height(v, CP_S(line));
    lv_label_set_text(v, value ? value : "");
    if (s_overlayGroup) lv_group_add_obj(s_overlayGroup, r);
    return r;
}

/// Small dim text in the song window's list: a hint, a report line.
static lv_obj_t* list_note(const char* text, const lv_font_t* font = &lv_font_montserrat_10, lv_color_t c = kDim)
{
    lv_obj_t* l = lv_label_create(s_songList);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_text(l, text);
    return l;
}

static std::vector<std::string> s_projects;
static std::vector<crosspad::ClipInfo> s_library;

void cancel_cb(lv_event_t*) { close_overlay(); }

// ── the open song's settings: tempo and name ───────────────────────────────

void show_tempo()
{
    if (!s_tempoItem) return;
    set_text_fmt(lv_obj_get_child(s_tempoItem, 1), "%03d BPM", (int)s_editBpm);
}

static void song_edit_cb(lv_event_t*);

/// Turned to dial, clicked to set: a tempo change resizes every block (see
/// ISongEngine::requestTempo), so it is made once, not per detent.
static void tempo_cb(lv_event_t* e)
{
    lv_obj_t* b = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    lv_group_t* g = lv_obj_get_group(b);
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        if (g && lv_group_get_editing(g)) {
            lv_group_set_editing(g, false);
            /* One tempo: the sequencer, the click and the bar's BPM go with
             * the song. */
            if (auto* sq = crosspad::getPlatformServices().sequencer) sq->setBpm((float)s_editBpm);
            auto* se = engine();
            if (se && se->requestTempo((float)s_editBpm)) {
                s_editing = true;
                s_editKind = EditKind::Tempo;
                lv_label_set_text(lv_obj_get_child(b, 1), "setting ...");
            }
        } else if (g) {
            lv_group_focus_obj(b);
            lv_group_set_editing(g, true);
        }
        return;
    }
    const uint32_t key = lv_event_get_key(e);
    const int step = key == LV_KEY_RIGHT || key == LV_KEY_UP ? 1 : (key == LV_KEY_LEFT || key == LV_KEY_DOWN ? -1 : 0);
    if (!step) return;
    s_editBpm = std::max<int32_t>(40, std::min<int32_t>(300, s_editBpm + step));
    show_tempo();
}

/// A row that says what the window is for: the accent, or red for going.
static void emphasise_row(lv_obj_t* r, lv_color_t bg)
{
    lv_obj_set_style_bg_color(r, bg, 0);
    lv_obj_set_style_text_color(r, kInk, 0);
}

static std::string open_song_name()
{
    auto* se = engine();
    if (!se) return {};
    std::lock_guard<std::recursive_mutex> l(se->songMutex());
    return se->song().name;
}

void rename_failed()
{
    if (s_overlay) return;
    song_window("Rename", song_edit_cb);
    s_win = Win::RenameFailed;
    list_note("That name is taken, or not one a folder can have.", &lv_font_montserrat_14, kText);
    emphasise_row(list_row(LV_SYMBOL_OK "  OK", nullptr, song_edit_cb), kAccent);
}

static void rename_done_cb(lv_event_t* e)
{
    const bool ok = lv_event_get_code(e) == LV_EVENT_READY;
    std::string name = s_nameArea ? lv_textarea_get_text(s_nameArea) : "";
    close_overlay();
    s_nameArea = nullptr;
    auto* se = engine();
    if (!ok || !se || name.empty()) return;
    if (!se->requestRename(name)) { rename_failed(); return; }
    s_editing = true;
    s_editKind = EditKind::Rename;
    note_fmt("Renaming to %s ...", name.c_str());
}

static void rename_cb(lv_event_t*)
{
    const std::string name = open_song_name();
    close_overlay();
    song_window("Rename", song_edit_cb);
    s_win = Win::Rename;
    lv_obj_remove_flag(s_songList, LV_OBJ_FLAG_SCROLLABLE);
    s_nameArea = lv_textarea_create(s_songList);
    lv_textarea_set_one_line(s_nameArea, true);
    lv_textarea_set_max_length(s_nameArea, 40);
    lv_textarea_set_text(s_nameArea, name.c_str());
    lv_obj_set_width(s_nameArea, LV_PCT(100));
    lv_obj_set_style_bg_color(s_nameArea, kPanel, 0);
    lv_obj_set_style_border_width(s_nameArea, 0, 0);
    lv_obj_set_style_radius(s_nameArea, CP_S(6), 0);
    lv_obj_set_style_text_color(s_nameArea, kText, 0);
    lv_obj_set_style_text_font(s_nameArea, &lv_font_montserrat_14, 0);
    lv_obj_set_style_bg_color(s_nameArea, kAccent, LV_PART_CURSOR);
    lv_obj_t* kb = lv_keyboard_create(s_songList);
    lv_obj_set_width(kb, LV_PCT(100));
    lv_obj_set_flex_grow(kb, 1);
    lv_keyboard_set_textarea(kb, s_nameArea);
    lv_obj_add_event_cb(kb, rename_done_cb, LV_EVENT_READY, nullptr);
    lv_obj_add_event_cb(kb, rename_done_cb, LV_EVENT_CANCEL, nullptr);
    if (s_overlayGroup) {
        lv_group_add_obj(s_overlayGroup, kb);
        lv_group_focus_obj(kb);
        lv_group_set_editing(s_overlayGroup, true);
    }
}

static void delete_confirmed_cb(lv_event_t*)
{
    close_overlay();
    auto* se = engine();
    if (!se || !se->requestDelete()) return;
    s_selTrack = 0;
    s_selIndex = -1;
    s_editing = true;
    s_editKind = EditKind::Delete;
    note("Deleting ...");
}

/// Asked once more, "Keep it" first: the song and its clips leave the card.
static void delete_cb(lv_event_t*)
{
    const std::string title = "Delete \"" + open_song_name() + "\"?";
    close_overlay();
    song_window("Delete song", song_edit_cb);
    s_win = Win::DeleteSong;
    list_note(title.c_str(), &lv_font_montserrat_14, kText);
    list_note("The song and every clip in it go from the card; this cannot be undone. "
              "The first song left opens instead, or a new one.");
    lv_obj_t* keep = list_row("Keep it", nullptr, song_edit_cb);
    emphasise_row(list_row(LV_SYMBOL_TRASH "  Delete", nullptr, delete_confirmed_cb), kMute);
    if (s_overlayGroup) lv_group_focus_obj(keep);
}

/// What the export wrote, where, and what it left out -- or why it did not.
void export_done(bool ok)
{
    auto* se = engine();
    if (!se) return;
    const std::vector<std::string> report = se->editReport();
    if (s_overlay) {
        if (!report.empty()) note(report[0].c_str());
        return;
    }
    const bool wav = s_editKind == EditKind::ExportWav;
    song_window(wav ? "Mixdown" : "Ableton Live", song_edit_cb);
    list_note(ok ? (wav ? LV_SYMBOL_OK "  Mix written" : LV_SYMBOL_OK "  Live Set written")
                 : (wav ? LV_SYMBOL_WARNING "  No mix written" : LV_SYMBOL_WARNING "  No Live Set written"),
              &lv_font_montserrat_14, ok ? kAccent : kMute);
    for (size_t i = 0; i < report.size() && i < 6; ++i) {
        list_note(report[i].c_str(), i ? &lv_font_montserrat_10 : &lv_font_montserrat_14, i ? kDim : kText);
    }
    if (report.size() > 6) {
        list_note(("... and " + std::to_string(report.size() - 6) + " more").c_str());
    }
    if (ok && wav)  list_note("Beside the song on the card: copy it off, or over USB (Settings -> USB -> SD card as USB drive).");
    else if (ok)    list_note("Open the .als on the card in Live 12, or copy the song's folder off it first.");
    lv_obj_t* done = list_row(LV_SYMBOL_OK "  OK", nullptr, [](lv_event_t*) { close_overlay(); });
    emphasise_row(done, kAccent);
    if (s_overlayGroup) lv_group_focus_obj(done);
}

static void export_cb(lv_event_t*)
{
    close_overlay();
    auto* se = engine();
    if (!se || !se->requestExportLiveSet()) return;
    s_editing = true;
    s_editKind = EditKind::Export;
    note("Writing the Ableton Live Set ...");
}

/// The song mixed down to a WAV beside it: what is not frozen is frozen
/// first, in the background (auto_freeze()), then the mix is written.
static void export_wav_cb(lv_event_t*)
{
    close_overlay();
    auto* se = engine();
    if (!se) return;
    if (se->playing()) crosspad::songTransport().stop();
    s_exportWav = true;
    s_exportAskedMs = lv_tick_get();
    note("Mixing the song down -- frozen first where it is not ...");
}

/// The open song's settings, a row each: tempo (click, turn, click), name,
/// the export and the delete. Back is the songs list.
static void song_edit_cb(lv_event_t*)
{
    auto* se = engine();
    if (!se) return;
    std::string name, summary;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& song = se->song();
        s_editBpm = song.bpm > 0.0f ? (int32_t)lroundf(song.bpm) : 120;
        name = song.name;
        size_t clips = 0;
        for (const auto& t : song.tracks) clips += t.clips.size();
        summary = std::to_string(song.playEnd()) + " bars, " + std::to_string(clips) +
                  (clips == 1 ? " clip" : " clips") + ", " + std::to_string((int)song.beatsPerBar) + "/4";
    }
    close_overlay();
    song_window(name.c_str(), cancel_cb);
    s_win = Win::SongSettings;
    list_note(summary.c_str());
    /* Turned like MOVE: click, turn, click. */
    s_tempoItem = list_row("Tempo", "", nullptr, nullptr, lv_CreateEditableButton(s_songList));
    lv_obj_add_event_cb(s_tempoItem, tempo_cb, LV_EVENT_KEY, nullptr);
    lv_obj_add_event_cb(s_tempoItem, tempo_cb, LV_EVENT_CLICKED, nullptr);
    show_tempo();
    list_row("Name", (name + "  " LV_SYMBOL_RIGHT).c_str(), rename_cb);
    list_row("Export mix to WAV", ".wav  " LV_SYMBOL_RIGHT, export_wav_cb);
    list_row("Export to Ableton Live", ".als  " LV_SYMBOL_RIGHT, export_cb);
    lv_obj_t* del = list_row("Delete song", LV_SYMBOL_RIGHT, delete_cb);
    lv_obj_set_style_text_color(del, kMute, 0);
    list_note("Tempo: click, turn, click. Clips keep their speed -- each block is resized to what its "
              "file lasts at the new tempo. SYNC plays the sequencer at it.");
    if (s_overlayGroup) lv_group_focus_obj(s_tempoItem);
}

/// Open project @p i of the list, or a new "Song N" with -1.
static void pick_project(int i)
{
    auto* se = engine();
    std::string name;
    if (i < 0) {
        /* "Song N", the first N not taken. */
        for (int n = 1; n < 1000; ++n) {
            name = "Song " + std::to_string(n);
            bool taken = false;
            for (const auto& p : s_projects) if (p == name) { taken = true; break; }
            if (!taken) break;
        }
    } else if (i < (int)s_projects.size()) {
        name = s_projects[i];
    }
    close_overlay();
    if (!se || name.empty()) return;
    s_selTrack = 0;
    s_selIndex = -1;
    s_seq = -1;
    s_viewStart = s_viewBars = 0;
    crosspad::elementNav().reset();     // another song: the breadcrumb starts over
    s_opening = se->requestOpen(name);
    if (s_opening) note_fmt("Opening %s ...", name.c_str());
}

static void project_pick_cb(lv_event_t* e) { pick_project((int)(intptr_t)lv_event_get_user_data(e)); }

/// The open song picked again: its sequences, as they are. When the card holds
/// another song under the name, that one is what the list shows: it opens.
static void project_enter_cb(lv_event_t* e)
{
    auto* se = engine();
    if (se && se->saveState() == crosspad::SongSaveState::OtherSong) project_pick_cb(e);
    else close_overlay();
}

static void songs_back_cb(lv_event_t*) { leave_app(); }

/// "+ NEW" is in the header from the start, but a new name is only known
/// once the list is: until then it does nothing.
static void new_song_cb(lv_event_t*)
{
    if (s_pending != Pending::Projects) pick_project(-1);
}

void request_list(Pending what, const char* title)
{
    auto* se = engine();
    if (!se || s_overlay) return;
    s_pendingGen = se->listGeneration();
    /* One generation counts every list the engine reads: an elements read still
     * running would move it and fill this list from the old one. */
    const bool asked = !elements_list_pending() && (what == Pending::Projects ? se->requestProjects()
                     : what == Pending::Clips  ? se->requestClips()
                                               : se->requestElements());
    const char* wait = asked ? "Reading the card ..." : "The card is busy, try again.";
    if (what == Pending::Projects) {
        song_window(title, songs_back_cb, LV_SYMBOL_PLUS " NEW", new_song_cb);
        s_loading = list_note(wait, &lv_font_montserrat_14);
        s_win = Win::Songs;
        s_projFrom = 0;
    } else {
        overlay_list(title);
        s_win = what == Pending::Clips ? Win::Clips : Win::Elements;
        s_pickFrom = 0;
        s_loading = lv_label_create(s_overlay);
        lv_obj_set_style_text_color(s_loading, kDim, 0);
        lv_label_set_text(s_loading, wait);
        if (!asked) overlay_item(LV_SYMBOL_CLOSE " Cancel", cancel_cb, nullptr);
    }
    s_pending = asked ? what : Pending::None;
}

/// Songs the list holds at once: a row is a few kB of objects, and a card
/// with fifty songs built none past the 24th. The list is a window onto them
/// that moves on by kSongStep whenever its edge is reached -- the encoder
/// turned onto the row past the last song, or a finger scrolling to the
/// list's end -- with the song at that edge kept where it was on the screen,
/// so the list scrolls on to the last song (and back to the first) as one.
static constexpr size_t kSongRows = 24;
static constexpr size_t kSongStep = 12;
static bool   s_projBuilding = false;   // rows coming and going: their focus and scroll are not the player's
static constexpr size_t kNoSong = (size_t)-1;
static size_t s_lastSong = kNoSong;     // the song row the focus was last on

static size_t window_to() { return std::min(s_projects.size(), (size_t)s_projFrom + kSongRows); }
static size_t last_from() { return s_projects.size() > kSongRows ? s_projects.size() - kSongRows : 0; }

/// The row of song @p i, or null when it is not in the window.
static lv_obj_t* project_row(size_t i)
{
    if (!s_songList || i == kNoSong || i < s_projFrom || i >= window_to()) return nullptr;
    return lv_obj_get_child(s_songList, (int32_t)(i - s_projFrom + (s_projFrom > 0 ? 1 : 0)));
}

static lv_obj_t* fill_project_rows(size_t from);

/// The window from song @p from, after the event that asked (the rows it
/// deletes may be the one the event is on): song @p anchor stays where it was
/// on the screen, the focus goes to song @p focus (kNoSong: neither).
struct WindowMove { size_t from, anchor, focus; };
static WindowMove s_move;
static bool s_moveQueued = false;

static void move_window(size_t from, size_t anchor, size_t focus)
{
    if (s_moveQueued) return;
    s_move = {from, anchor, focus};
    s_moveQueued = true;
    lv_async_call([](void*) {
        s_moveQueued = false;
        if (!s_projList || s_songList != s_projList) return;
        const WindowMove m = s_move;
        lv_obj_t* a = project_row(m.anchor);
        const int32_t onScreen = a ? cp_unscale(lv_obj_get_y(a)) - cp_unscale(lv_obj_get_scroll_y(s_songList)) : 0;
        s_projBuilding = true;
        lv_obj_clean(s_songList);
        fill_project_rows(m.from);
        lv_obj_update_layout(s_songList);
        if (lv_obj_t* b = a ? project_row(m.anchor) : nullptr)
            lv_obj_scroll_to_y(s_songList, CP_S(cp_unscale(lv_obj_get_y(b)) - onScreen), LV_ANIM_OFF);
        if (lv_obj_t* f = project_row(m.focus); f && s_overlayGroup) {
            lv_group_focus_obj(f);
            lv_obj_scroll_to_view(f, LV_ANIM_OFF);
            s_lastSong = m.focus;
        }
        s_projBuilding = false;
    }, nullptr);
}

/// The window moved on by kSongStep from the edge that was reached, down or
/// up; with @p focusNext the focus goes on to the next song the way it went.
static void slide_projects(bool down, bool focusNext)
{
    const size_t to = window_to();
    if (down ? to >= s_projects.size() : s_projFrom == 0) return;
    const size_t anchor = down ? to - 1 : s_projFrom;
    const size_t from = down ? std::min((size_t)s_projFrom + kSongStep, last_from())
                             : (s_projFrom > kSongStep ? s_projFrom - kSongStep : (size_t)0);
    move_window(from, anchor, focusNext ? (down ? anchor + 1 : anchor - 1) : kNoSong);
}

static void song_focus_cb(lv_event_t* e)
{
    s_lastSong = (size_t)(intptr_t)lv_event_get_user_data(e);
}

/// The rows past either end of the window. The encoder turned onto one from
/// the song beside it moves the window on; come round to it from the far
/// end of the ring (the list wraps, as every encoder list does), it is the
/// list's own other end. A finger on one moves the window on.
static void edge_focus_cb(lv_event_t* e)
{
    if (s_projBuilding) return;
    const bool down = lv_event_get_user_data(e) != nullptr;
    lv_indev_t* in = lv_indev_active();
    const bool encoder = in && lv_indev_get_type(in) != LV_INDEV_TYPE_POINTER;   // the knob, or a keyboard's arrows
    const size_t beside = down ? window_to() - 1 : s_projFrom;
    if (!encoder || s_lastSong == beside) slide_projects(down, encoder);
    else move_window(down ? last_from() : 0, kNoSong, down ? s_projects.size() - 1 : 0);
}

static void list_scroll_end_cb(lv_event_t*)
{
    if (s_projBuilding || !s_songList) return;
    if (cp_unscale(lv_obj_get_scroll_bottom(s_songList)) <= 0) slide_projects(true, false);
    else if (cp_unscale(lv_obj_get_scroll_top(s_songList)) <= 0) slide_projects(false, false);
}

static lv_obj_t* edge_row(const char* text, bool down)
{
    lv_obj_t* r = list_row(text, nullptr, nullptr);
    lv_obj_add_event_cb(r, edge_focus_cb, LV_EVENT_FOCUSED, down ? (void*)1 : nullptr);
    return r;
}

/// The window's rows, songs @p from on; the open one is marked. Returns its
/// row, null when it is not in the window.
static lv_obj_t* fill_project_rows(size_t from)
{
    s_projFrom = (uint32_t)from;
    const std::string current = open_song_name();
    lv_obj_t* open = nullptr;
    if (from > 0) edge_row(LV_SYMBOL_UP "  ...", false);
    const size_t to = std::min(s_projects.size(), from + kSongRows);
    for (size_t i = from; i < to; ++i) {
        const bool isOpen = s_projects[i] == current;
        lv_obj_t* r = list_row(s_projects[i].c_str(), isOpen ? "OPEN  " LV_SYMBOL_RIGHT : nullptr,
                               isOpen ? project_enter_cb : project_pick_cb, (void*)(intptr_t)i);
        lv_obj_add_event_cb(r, song_focus_cb, LV_EVENT_FOCUSED, (void*)(intptr_t)i);
        if (!isOpen) continue;
        lv_obj_set_style_border_side(r, LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_color(r, kAccent, 0);
        lv_obj_set_style_border_width(r, CP_S(3), 0);
        lv_obj_t* v = lv_obj_get_child(r, 1);
        lv_obj_set_style_text_color(v, kAccent, 0);
        lv_obj_set_style_text_opa(v, LV_OPA_COVER, 0);
        lv_obj_set_style_text_font(v, &lv_font_montserrat_10, 0);
        open = r;
    }
    if (to < s_projects.size()) edge_row(LV_SYMBOL_DOWN "  ...", true);
    return open;
}

/// The songs on the card, the window round the open one: it is marked and
/// first to the encoder; a click on it goes on to its sequences, on any other
/// opens that one.
void fill_projects()
{
    s_projects = engine()->projects();
    const auto it = std::find(s_projects.begin(), s_projects.end(), open_song_name());
    const size_t at = it == s_projects.end() ? 0 : (size_t)(it - s_projects.begin());
    s_projBuilding = true;
    s_projList = s_songList;
    s_lastSong = at;
    lv_obj_add_event_cb(s_songList, list_scroll_end_cb, LV_EVENT_SCROLL_END, nullptr);
    lv_obj_t* focus = fill_project_rows(std::min(at > kSongRows / 2 ? at - kSongRows / 2 : 0, last_from()));
    if (s_projects.empty()) list_note("No songs on the card yet: + NEW starts one.", &lv_font_montserrat_14);
    if (focus) {
        /* Laid out first: the rows were made this tick and all still sit at
         * the top, so scrolling to one would not move the list. */
        lv_obj_update_layout(s_overlay);
        lv_obj_scroll_to_view(focus, LV_ANIM_OFF);
        if (s_overlayGroup) lv_group_focus_obj(focus);
    }
    s_projBuilding = false;
}

/// The songs window as a CrossPad has it: from song @p from on.
void songs_scroll_to(uint32_t from)
{
    if (!s_projList || from == s_projFrom || from > last_from()) return;
    s_projBuilding = true;
    lv_obj_clean(s_songList);
    fill_project_rows(from);
    s_projBuilding = false;
}

/// The list read again without this side having asked (a computer's copy of a
/// CrossPad that made or renamed a song), or another song open.
void songs_refresh()
{
    static std::string open;
    const std::string now = open_song_name();
    if (!s_projList || s_songList != s_projList || s_pending != Pending::None) { open = now; return; }
    std::vector<std::string> list = engine()->projects();
    if (list == s_projects && now == open) return;
    open = now;
    s_projects = std::move(list);
    s_projBuilding = true;
    lv_obj_clean(s_songList);
    fill_project_rows(std::min<size_t>(s_projFrom, last_from()));
    s_projBuilding = false;
}

void window_open(Win w)
{
    switch (w) {
    case Win::Songs:        songs_show(); s_songsEntry = s_overlay != nullptr; break;
    case Win::SongSettings: song_edit_cb(nullptr); break;
    case Win::Rename:       rename_cb(nullptr); break;
    case Win::RenameFailed: rename_failed(); break;
    case Win::DeleteSong:   delete_cb(nullptr); break;
    case Win::Clips:        add_cb(nullptr); break;
    case Win::Length:       length_cb(nullptr); break;
    case Win::Mix:          mix_cb(nullptr); break;
    default: break;
    }
}

void project_cb(lv_event_t*)
{
    if (!s_overlay) song_edit_cb(nullptr);
}

void songs_show()
{
    if (!engine() || s_overlay) return;
    request_list(Pending::Projects, "Songs");
    s_songsEntry = s_overlay != nullptr;
}

/// A library clip onto the selected track, after its last block.
static void library_pick_cb(lv_event_t* e)
{
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    auto* se = engine();
    close_overlay();
    if (!se || i < 0 || i >= (int)s_library.size()) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& song = se->song();
        if (song.tracks[s_selTrack].kind == crosspad::TrackKind::Seq) {
            note("That track plays a seq. Bounce it to audio first (its header's menu).");
            return;
        }
        if (!song.tracks[s_selTrack].inUse) song.addAudioTrack(s_selTrack);
        crosspad::SongClip c;
        c.file = s_library[i].file;
        c.bars = s_library[i].bars;
        c.bar  = song.trackEnd(s_selTrack);
        s_selIndex = song.addClip(s_selTrack, c);
    }
    se->commit();
    rebuild_timeline();
}

void add_cb(lv_event_t*)
{
    char title[48];
    lv_snprintf(title, sizeof(title), "Add to track %d", s_selTrack + 1);
    request_list(Pending::Clips, title);
}

void fill_clips()
{
    auto* se = engine();
    s_library = se->clips();
    for (size_t i = 0; i < s_library.size() && i < 32; ++i) {
        char row[64];
        lv_snprintf(row, sizeof(row), "%s  (%u bars)", short_name(s_library[i].file).c_str(),
                    (unsigned)s_library[i].bars);
        overlay_item(row, library_pick_cb, (void*)(intptr_t)i);
    }
    if (s_library.empty()) {
        lv_obj_t* l = lv_label_create(s_overlay);
        lv_obj_set_style_text_color(l, kDim, 0);
        lv_label_set_text(l, "No clips yet -- BOUNCE a scene in the Sequencer.");
    }
    overlay_item(LV_SYMBOL_CLOSE " Cancel", cancel_cb, nullptr);
}

/// The LEN window: the song's length in bars, by one or by a phrase of four,
/// or back to following the last block. The timeline behind it is rebuilt
/// when the window closes.
static void show_length()
{
    auto* se = engine();
    if (!se || !s_lenLabel) return;
    std::lock_guard<std::recursive_mutex> l(se->songMutex());
    const auto& song = se->song();
    if (song.length) {
        set_text_fmt(s_lenLabel, "%u bars", (unsigned)song.length);
    } else {
        set_text_fmt(s_lenLabel, "%u bars  (auto: to the last block)", (unsigned)song.songEnd());
    }
}

static void length_step_cb(lv_event_t* e)
{
    const int step = (int)(intptr_t)lv_event_get_user_data(e);
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& song = se->song();
        if (step == 0) {
            song.length = 0;
        } else {
            const int64_t from = song.playEnd() ? song.playEnd() : 0;
            const int64_t to = std::max<int64_t>(1, std::min<int64_t>(kMaxLength, from + step));
            song.length = (uint32_t)to;
        }
    }
    se->commit();
    show_length();
}

static void length_done_cb(lv_event_t*)
{
    close_overlay();
    s_lenLabel = nullptr;
    rebuild_timeline();
}

void length_cb(lv_event_t*)
{
    if (!engine() || s_overlay) return;
    overlay_list("Song length");
    s_win = Win::Length;
    s_lenLabel = lv_label_create(s_overlay);
    lv_obj_set_style_text_font(s_lenLabel, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(s_lenLabel, kAccent, 0);
    show_length();
    overlay_item(LV_SYMBOL_PLUS " 1 bar", length_step_cb, (void*)(intptr_t)1);
    overlay_item(LV_SYMBOL_MINUS " 1 bar", length_step_cb, (void*)(intptr_t)-1);
    overlay_item(LV_SYMBOL_PLUS " 4 bars", length_step_cb, (void*)(intptr_t)4);
    overlay_item(LV_SYMBOL_MINUS " 4 bars", length_step_cb, (void*)(intptr_t)-4);
    overlay_item("Auto: to the last block", length_step_cb, (void*)(intptr_t)0);
    overlay_item(LV_SYMBOL_OK " Done", length_done_cb, nullptr, true);
}

} // namespace arrange_ui
