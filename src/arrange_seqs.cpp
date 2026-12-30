// Arrange -- the sequences: sixteen parts of the song on the pads (SEQS), a
// part's settings (EDIT), the song's order (SONG), and the keys under a part
// opened in the lanes. The design is Steve's "Sequences and Song planner"
// (UX 2000 after v1.1, 3 Dec 2026): his screens and his behaviour, on the
// song's own sequences (core AudioSong::seqs) and the song engine's live and
// song mode (ISongEngine::seqLaunch, seqPlaySong).
//
// The pads are a pad logic of ours while one of the three screens is up. Its
// callbacks run on the pad task: they only queue the press, and the screen's
// timer acts on it.
#include "arrange_internal.hpp"
#include "crosspad-gui/theme/crosspad_theme.h"
#include "crosspad-gui/platform/psram_placement.h"
#include "crosspad-gui/design/cp_scale.h"

#include "crosspad-gui/components/power_gesture.h"
#include "crosspad-gui/components/ui_text_prompt.h"

#include <atomic>

namespace arrange_ui {

namespace {

using crosspad::AudioSong;
using crosspad::ISongEngine;
using crosspad::SeqLaunch;
using crosspad::SeqThen;
using crosspad::SongEntry;
using crosspad::SongSeq;

/* Steve's palette and the screen's colours. */
const uint32_t kPal[SongSeq::kColours] = {0x4FE0B0, 0x4EA6D3, 0xFFC857, 0xFF5C5C, 0xA77BF0, 0xC6FF47};
constexpr uint32_t BG = 0x16181B, PANEL = 0x20242A, WELL = 0x1B1E22, PRESS = 0x2C3138, TXT = 0xE8EAED,
                   DIM = 0x7B828B, LIME = 0xC6FF47, MINT = 0x00FF88, AMB = 0xFFC857, RED = 0xFF5C5C,
                   INK = 0x06120C, EMPTY = 0x3A4048;
const char* const kLaunchName[4] = {"NOW", "BEAT", "1 BAR", "END"};
const char* const kThenName[3] = {"LOOP", "NEXT", "STOP"};
/* Tiles top left to bottom right; pad 0 is bottom left. */
constexpr int kGrid[16] = {12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3};
constexpr int kSlots = AudioSong::kSeqSlots;
constexpr const char* kPadLogic = "ArrangeSeqs";
constexpr int32_t kKeysY = 154, kKeysH = 42;   // root y: the screen's 194 under the 40 px bar
constexpr int kRows = 3;             ///< the song's rows on the export's 320 x 200
constexpr int kMaxRows = 8;
/* On a larger area (arrange_internal.hpp): more rows, taller tiles. */
int song_rows() { return std::min(kMaxRows, kRows + (int)(g_areaDH / 38)); }
int32_t tile_w() { return aw(4, 75); }
constexpr uint32_t kTickMs = 40;
/* LENGTH's taps: the lengths a part usually has. */
constexpr uint16_t kTapBars[] = {1, 2, 4, 8, 16, 32, 64};

lv_color_t C(uint32_t h) { return lv_color_hex(h); }
uint32_t blend(uint32_t c, uint32_t b, float a)
{
    const int r = (int)(((c >> 16) & 255) * a + ((b >> 16) & 255) * (1 - a));
    const int g = (int)(((c >> 8) & 255) * a + ((b >> 8) & 255) * (1 - a));
    const int bl = (int)((c & 255) * a + (b & 255) * (1 - a));
    return (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)bl;
}

enum class View : uint8_t { None, Grid, Edit, Song };

/* What the screens draw: the song's sequences and order, copied under its
 * lock at every change, and where the engine is. */
struct Model {
    SongSeq seqs[kSlots];
    std::vector<SongEntry> order;
    uint32_t mask[kSlots] = {};
    int hidden[kSlots] = {};
};

struct Ui {
    lv_obj_t* root = nullptr;
    lv_obj_t* grid = nullptr;
    lv_obj_t* tile[kSlots] = {};
    lv_obj_t* tNum[kSlots] = {};
    lv_obj_t* tBars[kSlots] = {};
    lv_obj_t* tName[kSlots] = {};
    lv_obj_t* tNext[kSlots] = {};
    lv_obj_t* tDot[kSlots][6] = {};
    lv_obj_t* tProg[kSlots] = {};
    lv_obj_t* tPlus[kSlots] = {};
    lv_obj_t* edit = nullptr;
    lv_obj_t* ef[6] = {};
    lv_obj_t* efVal[6] = {};
    lv_obj_t* efTurn[6] = {};
    lv_obj_t* efSw = nullptr;
    lv_obj_t* efBadge = nullptr;
    lv_obj_t* song = nullptr;
    lv_obj_t* strip = nullptr;
    lv_obj_t* row[kMaxRows] = {};
    lv_obj_t* rPad[kMaxRows] = {};
    lv_obj_t* rName[kMaxRows] = {};
    lv_obj_t* rPlay[kMaxRows] = {};
    lv_obj_t* rRep[kMaxRows] = {};
    lv_obj_t* rProg[kMaxRows] = {};
    lv_obj_t* sbThumb = nullptr;
    lv_obj_t* keys = nullptr;
    lv_obj_t* pop = nullptr;
    lv_obj_t* popTitle = nullptr;
    lv_obj_t* popText = nullptr;
    lv_timer_t* popTimer = nullptr;
    lv_obj_t* knob = nullptr;
    lv_group_t* group = nullptr;
    lv_timer_t* timer = nullptr;
    /* Under a sequence opened in the lanes. */
    lv_obj_t* laneKey[4] = {};
};

CROSSPAD_GUI_PSRAM_BSS Ui U;   // widget handles: internal RAM is the WiFi radio's
Model M;
View s_view = View::None;
int  s_sel = -1;                  // the selected slot
int  s_ef = 1;                    // EDIT's selected tile
int  s_rsel = 0, s_rtop = 0;      // the planner's selected and first shown row
int  s_held = -1;                 // a pad held (hold A + press B copies)
bool s_copied = false;
int  s_confirm = -1;              // a slot whose CLEAR / REPLACE waits for a second press
uint32_t s_confirmAt = 0;
uint32_t s_backTok = 0;           // our power click while a screen of ours is up
bool s_padsOn = false;            // our pad logic is pushed
ISongEngine::SeqState s_st;
uint32_t s_ledShown[kSlots] = {};
bool s_ledValid = false;

/* Pad presses from the pad task, for the timer. */
std::mutex s_padMx;
std::vector<uint16_t> s_padEvents;   // pad | 0x100 when down

class SeqPads final : public crosspad::IPadLogicHandler {
public:
    void onActivate(crosspad::PadManager&) override { s_ledValid = false; }
    void onDeactivate(crosspad::PadManager&) override {}
    void onPadPress(crosspad::PadManager&, uint8_t pad, uint8_t) override { put(pad, true); }
    void onPadRelease(crosspad::PadManager&, uint8_t pad) override { put(pad, false); }
    void onPadPressure(crosspad::PadManager&, uint8_t, uint8_t) override {}
    /* The pads launch sequences: only a finger does. The notes the song plays
     * go to the kit under us -- taken as presses, a sequence's own notes
     * launched the sequences of those numbers. */
    bool buttonsOnly() const override { return true; }
private:
    static void put(uint8_t pad, bool down)
    {
        if (pad >= kSlots) return;
        std::lock_guard<std::mutex> l(s_padMx);
        if (s_padEvents.size() < 64) s_padEvents.push_back((uint16_t)(pad | (down ? 0x100 : 0)));
    }
};

bool used(int k) { return k >= 0 && k < kSlots && M.seqs[k].used(); }
uint32_t colour_of(int k) { return kPal[M.seqs[k].colour % SongSeq::kColours]; }

void load_model()
{
    auto* se = engine();
    if (!se) return;
    std::lock_guard<std::recursive_mutex> l(se->songMutex());
    const AudioSong& s = se->song();
    for (int k = 0; k < kSlots; ++k) {
        M.seqs[k] = s.seqs[k];
        M.mask[k] = s.seqTrackMask(k);
        M.hidden[k] = s.seqHiddenClips(k);
    }
    M.order = s.order;
    if (!used(s_sel)) {
        s_sel = -1;
        for (int k = 0; k < kSlots && s_sel < 0; ++k) if (used(k)) s_sel = k;
        if (s_sel < 0) s_sel = 0;   // an empty song: the encoder's cursor still stands somewhere
    }
    if (s_rsel >= (int)M.order.size()) s_rsel = M.order.empty() ? 0 : (int)M.order.size() - 1;
}

/// An edit of the song's sequences or order, saved and drawn again.
template <class F>
void change(F&& f)
{
    auto* se = engine();
    if (!se) return;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        f(se->song(), se->framesPerBar());
    }
    se->commit();
    load_model();
}

void show(lv_obj_t* o, bool on)
{
    if (!o) return;
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

/* LVGL redraws an object for every style or text set on it, the same value or
 * not. render() says what everything looks like at every change of the
 * engine's state, so it goes through these, which leave alone what already
 * looks so: a launch then redraws the tiles it changed, not all sixteen. */
template <typename Same>
void set_prop(lv_obj_t* o, lv_style_prop_t prop, lv_style_value_t v, lv_style_selector_t sel, Same same)
{
    lv_style_value_t now;
    if (lv_obj_get_local_style_prop(o, prop, &now, sel) == LV_STYLE_RES_FOUND && same(now)) return;
    lv_obj_set_local_style_prop(o, prop, v, sel);
}

void set_colour(lv_obj_t* o, lv_color_t c, lv_style_prop_t prop, lv_style_selector_t sel = 0)
{
    lv_style_value_t v;
    v.color = c;
    set_prop(o, prop, v, sel, [c](const lv_style_value_t& now) { return lv_color_eq(now.color, c); });
}

void set_num(lv_obj_t* o, int32_t n, lv_style_prop_t prop)
{
    lv_style_value_t v;
    v.num = n;
    set_prop(o, prop, v, 0, [n](const lv_style_value_t& now) { return now.num == n; });
}

void set_font(lv_obj_t* o, const lv_font_t* f)
{
    lv_style_value_t v;
    v.ptr = f;
    set_prop(o, LV_STYLE_TEXT_FONT, v, 0, [f](const lv_style_value_t& now) { return now.ptr == f; });
}

void set_text(lv_obj_t* l, const char* t)
{
    if (std::strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
}

lv_obj_t* box(lv_obj_t* p, int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t bg)
{
    lv_obj_t* o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, CP_S(x), CP_S(y));
    lv_obj_set_size(o, CP_S(w), CP_S(h));
    lv_obj_set_style_radius(o, CP_S(r), 0);
    lv_obj_set_style_bg_color(o, C(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t* label(lv_obj_t* p, const lv_font_t* f, uint32_t c, const char* t)
{
    lv_obj_t* l = lv_label_create(p);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, C(c), 0);
    lv_label_set_text(l, t ? t : "");
    return l;
}

void tap(lv_obj_t* o, lv_event_cb_t cb, intptr_t ud)
{
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, (void*)ud);
}

void ring(lv_obj_t* o, uint32_t c, int w)
{
    set_num(o, CP_S(w), LV_STYLE_BORDER_WIDTH);
    set_colour(o, C(c), LV_STYLE_BORDER_COLOR);
}

bool s_turning = false;   // the encoder turns the view's cursor (the knob object has the focus)
bool s_shownTurning = false;

/// The frame of the slot, field or row picked: the focus, or what the keys act on while the encoder is on them.
void cursor_ring(lv_obj_t* o)
{
    set_num(o, CP_S(2), LV_STYLE_BORDER_WIDTH);
    set_colour(o, s_turning ? lv_color_white() : crosspad_gui::kNavPicked, LV_STYLE_BORDER_COLOR);
}

void bars_text(char* b, size_t n, uint32_t bars) { std::snprintf(b, n, bars == 1 ? "%u bar" : "%u bars", (unsigned)bars); }

void render();
void render_song(bool keys);

// ── the popup ──────────────────────────────────────────────────────────────

void popup(const char* title, const char* text)
{
    if (!U.pop) return;
    set_text(U.popTitle, title);
    set_text(U.popText, text);
    show(U.pop, true);
    lv_obj_move_foreground(U.pop);
    if (U.popTimer) lv_timer_reset(U.popTimer);
    else {
        U.popTimer = lv_timer_create([](lv_timer_t*) { show(U.pop, false); U.popTimer = nullptr; }, 1100, nullptr);
        lv_timer_set_repeat_count(U.popTimer, 1);
    }
}

// ── soft keys ──────────────────────────────────────────────────────────────

void key_cb(lv_event_t* e);

/// The encoder's walk: the view's cursor (the knob object), then the soft keys.
void fill_group()
{
    if (!U.group) return;
    lv_group_remove_all_objs(U.group);
    lv_group_add_obj(U.group, U.knob);
    for (uint32_t i = 0; i < lv_obj_get_child_count(U.keys); ++i) lv_group_add_obj(U.group, lv_obj_get_child(U.keys, i));
}

void soft_keys(const char* const* text, const uint32_t* fg, int n, int primary)
{
    if ((int)lv_obj_get_child_count(U.keys) != n) {
        lv_obj_clean(U.keys);
        const int32_t w = (g_areaW - 8 - (n - 1) * 4) / n;
        for (int i = 0; i < n; ++i) {
            lv_obj_t* b = box(U.keys, i * (w + 4), 0, w, kKeysH, 6, PANEL);
            tap(b, key_cb, i);
            crosspad_gui::nav_focus_ring(b);
            lv_obj_center(label(b, &lv_font_montserrat_14, TXT, ""));
        }
        fill_group();
    }
    for (int i = 0; i < n; ++i) {
        lv_obj_t* b = lv_obj_get_child(U.keys, i);
        lv_obj_t* l = lv_obj_get_child(b, 0);
        set_colour(b, C(i == primary ? LIME : PANEL), LV_STYLE_BG_COLOR);
        set_colour(b, C(i == primary ? 0xB2E63F : PRESS), LV_STYLE_BG_COLOR, LV_STATE_PRESSED);
        const bool small = n > 3 && std::strlen(text[i]) > 7;
        set_font(l, small ? &lv_font_montserrat_10 : &lv_font_montserrat_14);
        set_colour(l, C(i == primary ? INK : (fg ? fg[i] : TXT)), LV_STYLE_TEXT_COLOR);
        set_text(l, text[i]);
    }
}

// ── the song's order ───────────────────────────────────────────────────────

uint32_t entry_bars(const SongEntry& e)
{
    const SongSeq& q = M.seqs[e.seq % kSlots];
    return (uint32_t)(q.used() ? q.bars : q.cleared) * std::max<uint32_t>(e.repeat, 1);
}

uint32_t order_bars()
{
    uint32_t n = 0;
    for (const auto& e : M.order) n += entry_bars(e);
    return n;
}

void keep_row_visible()
{
    const int n = (int)M.order.size();
    if (s_rsel < s_rtop) s_rtop = s_rsel;
    const int rows = song_rows();
    if (s_rsel > s_rtop + rows - 1) s_rtop = s_rsel - (rows - 1);
    s_rtop = std::max(0, std::min(s_rtop, n > rows ? n - rows : 0));
}

/// A pad in the planner: the sequence below the selected row, or one more
/// time round when it is the selected row's own.
void song_insert(int k)
{
    if (!used(k)) return;
    if (!M.order.empty() && M.order[s_rsel].seq == k) {
        change([&](AudioSong& s, uint32_t) {
            SongEntry& e = s.order[s_rsel];
            e.repeat = (uint8_t)std::min<int>(e.repeat + 1, SongEntry::kMaxRepeat);
        });
        return;
    }
    if ((int)M.order.size() >= AudioSong::kMaxEntries) { popup("SONG FULL", "64 parts"); return; }
    const int at = M.order.empty() ? 0 : s_rsel + 1;
    change([&](AudioSong& s, uint32_t) { s.orderInsert(at, (uint8_t)k); });
    s_rsel = at;
    keep_row_visible();
}

// ── actions ────────────────────────────────────────────────────────────────

void set_pads(bool on);
void set_play_hook(bool on);

void launch(int k)
{
    if (auto* se = engine()) se->seqLaunch((uint8_t)k);
}

/// OPEN: sequence @p k in the lanes. While the sequences play live or as the
/// song, @p k takes over on its own launch line, so what plays is what is
/// shown -- left alone, the one launched on SEQS played on under another's
/// lanes, and on after Arrange was left.
void open_follow(int k)
{
    if (!used(k)) return;
    auto* se = engine();
    ISongEngine::SeqState st;
    if (se && se->seqState(st) && st.playing && st.mode != 0 && st.slot != k && st.queued != k) launch(k);
    seqs_open_arrange(k);
}

void play_song_from(int entry)
{
    if (auto* se = engine()) se->seqPlaySong(entry, s_sel);
}

void open_edit()
{
    if (!used(s_sel)) return;
    s_view = View::Edit;
    s_ef = 1;
    s_confirm = -1;
    render();
}

void name_done(bool ok, const char* text, void* user)
{
    const int k = (int)(intptr_t)user;
    if (!ok) { render(); return; }
    std::string name = text ? text : "";
    if (name.empty()) name = "SEQ " + std::to_string(k + 1);
    if (name.size() > SongSeq::kNameMax) name.resize(SongSeq::kNameMax);
    change([&](AudioSong& s, uint32_t) { if (s.seqs[k].used()) s.seqs[k].name = name; });
    render();
}

lv_obj_t* s_naming = nullptr;   // NAME's prompt while it is up, the gui's own full screen

/// Its field: the prompt's second child is the row that begins with it.
lv_obj_t* naming_field() { return s_naming ? lv_obj_get_child(lv_obj_get_child(s_naming, 1), 0) : nullptr; }

void type_name()
{
    crosspad_gui::ui_text_prompt("NAME", M.seqs[s_sel].name.c_str(), 0, SongSeq::kNameMax, name_done,
                                 (void*)(intptr_t)s_sel);
    s_naming = lv_obj_get_child(crosspad_gui::getOverlayParent(), -1);
    lv_obj_add_event_cb(s_naming, [](lv_event_t* e) {
        if (lv_event_get_target_obj(e) == s_naming) s_naming = nullptr;
    }, LV_EVENT_DELETE, nullptr);
}

/// EDIT's tile @p i turned by @p d.
void edit_turn(int d)
{
    if (!used(s_sel)) return;
    const int k = s_sel;
    char b[32];
    switch (s_ef) {
        case 0: type_name(); return;
        case 1: {
            const int bars = std::max(1, std::min<int>(SongSeq::kMaxBars, M.seqs[k].bars + d));
            change([&](AudioSong& s, uint32_t spb) { s.seqSetBars(k, (uint32_t)bars, spb); });
            std::snprintf(b, sizeof b, "%d", bars);
            popup("LENGTH", b);
            break;
        }
        case 2:
            change([&](AudioSong& s, uint32_t) {
                s.seqs[k].colour = (uint8_t)((s.seqs[k].colour + d + SongSeq::kColours) % SongSeq::kColours);
            });
            break;
        case 3: {
            const int to = std::max(0, std::min(kSlots - 1, k + d));
            if (to == k) break;
            change([&](AudioSong& s, uint32_t) { s.seqSwap(k, to); });
            s_sel = to;
            break;
        }
        case 4:
            change([&](AudioSong& s, uint32_t) {
                s.seqs[k].launch = (SeqLaunch)(((int)s.seqs[k].launch + d + 4) % 4);
            });
            break;
        case 5:
            change([&](AudioSong& s, uint32_t) { s.seqs[k].then = (SeqThen)(((int)s.seqs[k].then + d + 3) % 3); });
            break;
        default: return;
    }
    render();
}

void slot_clicked(int k)
{
    if (!used(k)) {
        /* An empty slot tapped: as its pad, a new sequence that does not play. */
        change([&](AudioSong& s, uint32_t) { s.seqCreate(k); });
        s_sel = k;
        render();
        return;
    }
    if (s_sel == k) { open_follow(k); return; }   // a second tap: OPEN
    s_sel = k;
    render();
}

void tile_cb(lv_event_t* e) { slot_clicked((int)(intptr_t)lv_event_get_user_data(e)); }

void ef_cb(lv_event_t* e)
{
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (!used(s_sel)) return;
    if (i == s_ef) {
        /* Tapped again: NAME types, COLOR takes the swatch under the finger,
         * the others step on -- the encoder is not the only way in. */
        switch (i) {
            case 0:
                type_name();
                return;
            case 1: {
                const uint16_t now = M.seqs[s_sel].bars;
                uint16_t next = kTapBars[0];
                for (uint16_t v : kTapBars) if (v > now) { next = v; break; }
                edit_turn((int)next - (int)now);
                return;
            }
            case 2: {
                if (!lv_indev_active()) return;
                const int c = cp_touch_in(U.efSw).x / 18;
                if (c >= 0 && c < SongSeq::kColours) {
                    const int k = s_sel;
                    change([&](AudioSong& s, uint32_t) { s.seqs[k].colour = (uint8_t)c; });
                }
                render();
                return;
            }
            default: edit_turn(1); return;
        }
    }
    s_ef = i;
    render();
}

void row_cb(lv_event_t* e)
{
    s_rsel = s_rtop + (int)(intptr_t)lv_event_get_user_data(e);
    render();
}

void rep_cb(lv_event_t* e)
{
    const int i = s_rtop + (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= (int)M.order.size()) return;
    s_rsel = i;
    change([&](AudioSong& s, uint32_t) {
        SongEntry& en = s.order[i];
        en.repeat = en.repeat >= SongEntry::kMaxRepeat ? 1 : (uint8_t)(en.repeat + 1);
    });
    lv_event_stop_bubbling(e);
    render();
}

/// A tap on the strip: that entry selected, and played from while playing.
void strip_cb(lv_event_t*)
{
    lv_indev_t* in = lv_indev_active();
    const uint32_t total = order_bars();
    if (!in || !total) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    lv_area_t a;
    lv_obj_get_coords(U.strip, &a);
    const float bar = (float)(p.x - a.x1) * (float)total / (float)lv_area_get_width(&a);
    uint32_t acc = 0;
    for (int i = 0; i < (int)M.order.size(); ++i) {
        acc += entry_bars(M.order[i]);
        if (bar < (float)acc) { s_rsel = i; break; }
    }
    keep_row_visible();
    if (s_st.playing && s_st.mode == 2) play_song_from(s_rsel);
    render();
}

void key_cb(lv_event_t* e)
{
    const int k = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_view == View::Grid) {
        switch (k) {
            case 0: open_follow(s_sel); return;
            case 1: open_edit(); return;
            case 2:
                if (used(s_sel)) {
                    const int sel = s_sel;
                    change([&](AudioSong& s, uint32_t) { s.seqs[sel].launch = (SeqLaunch)(((int)s.seqs[sel].launch + 1) % 4); });
                    popup("LAUNCH", kLaunchName[(int)M.seqs[sel].launch % 4]);
                }
                break;
            case 3: s_view = View::Song; keep_row_visible(); break;
        }
    } else if (s_view == View::Edit) {
        switch (k) {
            case 0: {
                const int from = s_sel;
                int to = -1;
                for (int i = 1; i <= kSlots && to < 0; ++i) if (!used((from + i) % kSlots)) to = (from + i) % kSlots;
                if (to < 0) { popup("NO FREE SLOT", "16 / 16"); break; }
                change([&](AudioSong& s, uint32_t spb) { s.seqCopy(from, to, spb); });
                char b[32];
                std::snprintf(b, sizeof b, "%d -> %d", from + 1, to + 1);
                popup("DUPLICATED", b);
                s_sel = to;
                break;
            }
            case 1:
                if (s_confirm == s_sel && lv_tick_elaps(s_confirmAt) < 2000) {
                    const int sel = s_sel;
                    change([&](AudioSong& s, uint32_t spb) { s.seqClear(sel, spb); });
                    s_confirm = -1;
                    s_view = View::Grid;
                    popup("CLEARED", "");
                } else {
                    s_confirm = s_sel;
                    s_confirmAt = lv_tick_get();
                    popup("CLEAR?", "press again");
                }
                break;
            case 2: s_view = View::Grid; break;
        }
    } else if (s_view == View::Song) {
        switch (k) {
            case 0:
            case 1: {
                const int by = k ? 1 : -1, i = s_rsel;
                if (i + by < 0 || i + by >= (int)M.order.size()) break;
                change([&](AudioSong& s, uint32_t) { s.orderMove(i, by); });
                s_rsel = i + by;
                keep_row_visible();
                break;
            }
            case 2:
                if (!M.order.empty()) {
                    const int i = s_rsel;
                    change([&](AudioSong& s, uint32_t) { s.orderRemove(i); });
                    s_rsel = std::max(0, std::min(s_rsel, (int)M.order.size() - 1));
                    keep_row_visible();
                }
                break;
            case 3: s_view = View::Grid; break;
        }
    }
    render();
}

// ── the pads ───────────────────────────────────────────────────────────────

void pad(int k, bool down)
{
    if (!down) {
        if (s_held != k) return;
        s_held = -1;
        if (s_copied) { render(); return; }
        if (s_view == View::Song) {
            song_insert(k);
        } else if (!used(k)) {
            change([&](AudioSong& s, uint32_t) { s.seqCreate(k); });
            s_sel = k;
        } else {
            s_sel = k;
            if (s_st.queued == k) {
                if (auto* se = engine()) se->seqCancel();
            } else if (!(s_st.playing && s_st.mode == 1 && s_st.slot == k)) {
                launch(k);
            }
        }
        render();
        return;
    }
    if (s_held >= 0 && s_held != k && used(s_held) && s_view != View::Song) {
        /* Hold A + press B: A copied to B, a sequence in B after a second press. */
        if (used(k) && !(s_confirm == k && lv_tick_elaps(s_confirmAt) < 2000)) {
            s_confirm = k;
            s_confirmAt = lv_tick_get();
            popup("REPLACE?", "press again");
            s_copied = true;
            return;
        }
        const int from = s_held;
        change([&](AudioSong& s, uint32_t spb) { s.seqCopy(from, k, spb); });
        char b[32];
        std::snprintf(b, sizeof b, "%d -> %d", from + 1, k + 1);
        popup("COPIED", b);
        s_copied = true;
        s_confirm = -1;
        s_sel = k;
        render();
        return;
    }
    s_held = k;
    s_copied = false;
}

uint32_t pad_colour(int k)
{
    if (s_view == View::Song) {
        if (!M.order.empty() && M.order[s_rsel].seq == k) return 0xFFFFFF;
    }
    if (!used(k)) return 0;
    if (k == s_st.queued) return (lv_tick_get() / 125) & 1 ? AMB : 0;
    if (s_st.playing && k == s_st.slot) return colour_of(k);
    return blend(colour_of(k), 0, 0.2f);
}

void paint_leds()
{
    if (!s_padsOn) return;
    auto& pm = crosspad::getPadManager();
    if (pm.getActivePadLogic() != kPadLogic) return;
    for (int k = 0; k < kSlots; ++k) {
        const uint32_t c = pad_colour(k);
        if (s_ledValid && s_ledShown[k] == c) continue;
        s_ledShown[k] = c;
        pm.setPadColor((uint8_t)k, (uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c);
    }
    s_ledValid = true;
}

// ── drawing ────────────────────────────────────────────────────────────────

void render_grid()
{
    const bool live = s_st.playing && s_st.mode == 1;
    for (int k = 0; k < kSlots; ++k) {
        lv_obj_t* t = U.tile[k];
        const SongSeq& q = M.seqs[k];
        const bool u = q.used(), pl = live && k == s_st.slot, nx = k == s_st.queued, sel = k == s_sel;
        show(U.tPlus[k], !u);
        show(U.tName[k], u);
        show(U.tBars[k], u && !nx);
        show(U.tNext[k], u && nx);
        show(U.tProg[k], u && pl);
        if (!u) {
            set_num(t, LV_OPA_TRANSP, LV_STYLE_BG_OPA);
            if (sel) cursor_ring(t);
            else     ring(t, EMPTY, 1);
            set_text_fmt(U.tNum[k], "%d", k + 1);
            set_colour(U.tNum[k], C(DIM), LV_STYLE_TEXT_COLOR);
            for (auto* d : U.tDot[k]) show(d, false);
            continue;
        }
        const uint32_t c = colour_of(k), ink = pl ? INK : DIM;
        set_num(t, LV_OPA_COVER, LV_STYLE_BG_OPA);
        set_colour(t, C(pl ? c : blend(c, BG, 0.22f)), LV_STYLE_BG_COLOR);
        if (sel) cursor_ring(t);
        else     ring(t, AMB, nx ? 2 : 0);
        if (pl) set_text_fmt(U.tNum[k], LV_SYMBOL_PLAY " %d", k + 1);
        else    set_text_fmt(U.tNum[k], M.hidden[k] ? "%d  +%d" : "%d", k + 1, M.hidden[k]);
        set_colour(U.tNum[k], C(ink), LV_STYLE_TEXT_COLOR);
        char b[32];
        bars_text(b, sizeof b, q.bars);
        set_text(U.tBars[k], b);
        set_colour(U.tBars[k], C(ink), LV_STYLE_TEXT_COLOR);
        set_text(U.tName[k], q.name.c_str());
        set_colour(U.tName[k], C(pl ? INK : TXT), LV_STYLE_TEXT_COLOR);
        int dots = 0;
        for (int t2 = 0; t2 < kTracks; ++t2) dots += (M.mask[k] >> t2) & 1;
        for (int d = 0; d < 6; ++d) {
            show(U.tDot[k][d], d < dots);
            set_colour(U.tDot[k][d], C(pl ? INK : c), LV_STYLE_BG_COLOR);
        }
        if (pl) lv_obj_set_width(U.tProg[k], CP_S((int32_t)(tile_w() * s_st.frac)));
    }
    char q[16];
    std::snprintf(q, sizeof q, "Q · %s", used(s_sel) ? kLaunchName[(int)M.seqs[s_sel].launch % 4] : "1 BAR");
    /* The way in, in the order it is taken: OPEN, EDIT, Q, SONG. */
    const char* t[4] = {"OPEN " LV_SYMBOL_RIGHT, "EDIT", q, "SONG " LV_SYMBOL_RIGHT};
    static const uint32_t fg[4] = {TXT, TXT, TXT, LIME};
    soft_keys(t, fg, 4, 0);
}

void render_edit()
{
    if (!used(s_sel)) { s_view = View::Grid; render_grid(); return; }
    const SongSeq& q = M.seqs[s_sel];
    char v[24];
    for (int i = 0; i < 6; ++i) {
        const bool on = i == s_ef;
        set_colour(U.ef[i], C(on ? PRESS : PANEL), LV_STYLE_BG_COLOR);
        if (on) cursor_ring(U.ef[i]);
        else    ring(U.ef[i], 0, 0);
        show(U.efTurn[i], on);
        show(U.efVal[i], i != 2);
        set_colour(U.efVal[i], C(TXT), LV_STYLE_TEXT_COLOR);
        switch (i) {
            case 0:
                set_text(U.efVal[0], q.name.c_str());
                set_colour(U.efVal[0], C(colour_of(s_sel)), LV_STYLE_TEXT_COLOR);
                break;
            case 1: bars_text(v, sizeof v, q.bars); set_text(U.efVal[1], v); break;
            case 3: set_text_fmt(U.efVal[3], "%d", s_sel + 1); break;
            case 4: set_text(U.efVal[4], kLaunchName[(int)q.launch % 4]); break;
            case 5: set_text(U.efVal[5], kThenName[(int)q.then % 3]); break;
            default: break;
        }
    }
    /* Clips past a shortened end: hidden, not gone. */
    show(U.efBadge, M.hidden[s_sel] > 0);
    if (M.hidden[s_sel]) set_text_fmt(U.efBadge, "%d hidden", M.hidden[s_sel]);
    for (int c = 0; c < SongSeq::kColours; ++c) ring(lv_obj_get_child(U.efSw, c), 0xFFFFFF, c == q.colour ? 2 : 0);
    const char* t[3] = {"DUP", "CLEAR", "DONE"};
    static const uint32_t fg[3] = {TXT, RED, TXT};
    soft_keys(t, fg, 3, 2);
}

void strip_draw_cb(lv_event_t* e)
{
    lv_layer_t* layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(U.strip, &a);
    const uint32_t total = order_bars();
    if (!total) return;
    const float px = (float)lv_area_get_width(&a) / (float)total;
    float x = (float)a.x1;
    for (int i = 0; i < (int)M.order.size(); ++i) {
        const SongEntry& en = M.order[i];
        const SongSeq& q = M.seqs[en.seq % kSlots];
        const float w = (float)entry_bars(en) * px - 2;
        const bool sel = i == s_rsel;
        const uint32_t c = q.used() ? colour_of(en.seq) : EMPTY;   // a cleared one: grey, silent
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = 4;
        d.bg_color = C(sel ? c : blend(c, BG, 0.33f));
        d.bg_opa = LV_OPA_COVER;
        if (sel) {
            d.border_color = C(0xFFFFFF);
            d.border_width = 2;
            d.border_opa = LV_OPA_COVER;
        }
        lv_area_t r = {(int32_t)x, a.y1, (int32_t)(x + w), a.y2};
        lv_draw_rect(layer, &d, &r);
        if (en.repeat > 1) {
            for (int j = 1; j < en.repeat; ++j) {
                lv_draw_rect_dsc_t s;
                lv_draw_rect_dsc_init(&s);
                s.bg_color = C(BG);
                s.bg_opa = 150;
                const int32_t sx = (int32_t)(x + w * j / en.repeat);
                lv_area_t sr = {sx, a.y1, sx + 1, a.y2};
                lv_draw_rect(layer, &s, &sr);
            }
            if (w > 30) {
                char t[6];
                std::snprintf(t, sizeof t, "x%d", en.repeat);
                lv_draw_label_dsc_t ld;
                lv_draw_label_dsc_init(&ld);
                ld.font = &lv_font_montserrat_10;
                ld.color = C(sel ? INK : TXT);
                ld.text = t;
                ld.text_local = 1;
                lv_area_t tr = {(int32_t)x + 4, a.y1 + 7, (int32_t)(x + w), a.y2};
                lv_draw_label(layer, &ld, &tr);
            }
        }
        x += w + 2;
    }
    if (s_st.playing && s_st.mode == 2 && s_st.entry >= 0) {
        /* The playhead, mint, where the song is. */
        const float at = (float)s_st.songBars;
        const int32_t hx = (int32_t)((float)a.x1 + at * px);
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = C(MINT);
        d.bg_opa = LV_OPA_COVER;
        d.radius = 1;
        lv_area_t r = {hx, a.y1 - 4, hx + 2, a.y2 + 4};
        lv_draw_rect(layer, &d, &r);
    }
}

void render_song(bool keys = true)
{
    lv_obj_invalidate(U.strip);
    const int n = (int)M.order.size();
    const bool songPlays = s_st.playing && s_st.mode == 2;
    for (int v = 0; v < song_rows(); ++v) {
        const int i = s_rtop + v;
        lv_obj_t* r = U.row[v];
        if (i >= n) {
            show(r, i == n);
            if (i == n) {
                set_num(r, LV_OPA_TRANSP, LV_STYLE_BG_OPA);
                set_num(r, LV_BORDER_SIDE_FULL, LV_STYLE_BORDER_SIDE);
                ring(r, EMPTY, 1);
                for (auto* o : {U.rPad[v], U.rRep[v], U.rPlay[v], U.rProg[v]}) show(o, false);
                set_text(U.rName[v], "+ press a pad");
                set_colour(U.rName[v], C(DIM), LV_STYLE_TEXT_COLOR);
                set_font(U.rName[v], &lv_font_montserrat_14);
            }
            continue;
        }
        show(r, true);
        const SongEntry& en = M.order[i];
        const int k = en.seq % kSlots;
        const bool sel = i == s_rsel, pl = songPlays && i == s_st.entry;
        set_num(r, LV_OPA_COVER, LV_STYLE_BG_OPA);
        set_colour(r, C(sel ? PRESS : PANEL), LV_STYLE_BG_COLOR);
        set_num(r, pl && !sel ? LV_BORDER_SIDE_LEFT : LV_BORDER_SIDE_FULL, LV_STYLE_BORDER_SIDE);
        if (pl && !sel) ring(r, MINT, 3);
        else if (sel) cursor_ring(r);
        else ring(r, 0, 0);
        show(U.rPad[v], true);
        show(U.rRep[v], true);
        set_colour(U.rPad[v], C(used(k) ? colour_of(k) : EMPTY), LV_STYLE_BG_COLOR);
        set_text_fmt(lv_obj_get_child(U.rPad[v], 0), "%d", k + 1);
        set_text(U.rName[v], M.seqs[k].name.c_str());
        set_colour(U.rName[v], C(used(k) ? TXT : DIM), LV_STYLE_TEXT_COLOR);
        set_font(U.rName[v], &lv_font_montserrat_16);
        show(U.rPlay[v], pl);
        if (pl) set_text_fmt(U.rPlay[v], LV_SYMBOL_PLAY " %d / %d", s_st.pass + 1, en.repeat);
        show(U.rProg[v], pl);
        if (pl) lv_obj_set_width(U.rProg[v], CP_S((int32_t)((g_areaW - 16) * ((float)s_st.pass + s_st.frac) / std::max<int>(en.repeat, 1))));
        set_colour(U.rRep[v], C(en.repeat > 1 ? LIME : WELL), LV_STYLE_BG_COLOR);
        lv_obj_t* rl = lv_obj_get_child(U.rRep[v], 0);
        set_text_fmt(rl, "x%d", en.repeat);
        set_colour(rl, C(en.repeat > 1 ? INK : DIM), LV_STYLE_TEXT_COLOR);
    }
    const int rows = song_rows(), shown = std::max(n, rows);
    const int32_t sbH = rows * 38 - 2;   // 112 on the export
    lv_obj_set_height(U.sbThumb, CP_S(sbH * rows / shown));
    lv_obj_set_y(U.sbThumb, CP_S(sbH * s_rtop / shown));
    if (!keys) return;
    const char* t[4] = {LV_SYMBOL_UP, LV_SYMBOL_DOWN, "DEL", "SEQS"};
    static const uint32_t fg[4] = {TXT, TXT, RED, LIME};
    soft_keys(t, fg, 4, -1);
}

void render()
{
    if (!U.root) return;
    s_shownTurning = s_turning;
    show(U.root, s_view != View::None);
    show(U.grid, s_view == View::Grid);
    show(U.edit, s_view == View::Edit);
    show(U.song, s_view == View::Song);
    if (s_view == View::Grid) render_grid();
    else if (s_view == View::Edit) render_edit();
    else if (s_view == View::Song) render_song();
}

// ── the encoder ────────────────────────────────────────────────────────────

/// The view's cursor by @p d; false at its end, where the walk goes on to the
/// soft keys and the top bar.
bool encoder(int d)
{
    if (s_view == View::Edit) {
        edit_turn(d);
        return true;
    }
    if (s_view == View::Grid) {
        int g = 0;
        while (g < kSlots && kGrid[g] != s_sel) ++g;
        g = g >= kSlots ? 0 : g + d;
        if (g < 0 || g >= kSlots) return false;
        s_sel = kGrid[g];
    } else {
        const int r = s_rsel + d;
        if (r < 0 || r >= (int)M.order.size()) return false;
        s_rsel = r;
        keep_row_visible();
    }
    render();
    return true;
}

void encoder_leaves(int d)
{
    if (d > 0) lv_group_focus_next(U.group);
    else       lv_group_focus_prev(U.group);
    if (lv_group_get_focused(U.group) != U.knob) lv_group_set_editing(U.group, false);
}

void encoder_click()
{
    if (s_view == View::Grid) {
        if (used(s_sel)) open_follow(s_sel);
        else             slot_clicked(s_sel);
    } else if (s_view == View::Edit) {
        /* LENGTH to THEN, NAME (a turn types it), then on to the keys. */
        if (s_ef == 0) encoder_leaves(1);
        s_ef = (s_ef + 1) % 6;
        render();
    } else if (s_view == View::Song) {
        if (!M.order.empty()) play_song_from(s_rsel);
    }
}

/// Held, the encoder goes to the keys with the slot or the row still picked:
/// turned there it would have walked past it.
void knob_let_go(void*)
{
    if (!U.group || lv_group_get_focused(U.group) != U.knob || lv_group_get_editing(U.group)) return;
    lv_indev_wait_release(crosspad_gui::nav_encoder());   // or letting go would click the key
    lv_group_focus_next(U.group);
}

/// The knob object is only ever turned: come to, it is turned at once; its
/// turning ended while it kept the focus, it was held.
void knob_focus_cb(lv_event_t* e)
{
    if (lv_event_get_code(e) == LV_EVENT_DEFOCUSED) { s_turning = false; return; }
    if (!U.group) return;
    if (lv_group_get_editing(U.group)) { s_turning = true; return; }
    if (!s_turning) { lv_group_set_editing(U.group, true); return; }
    s_turning = false;
    lv_async_call(knob_let_go, nullptr);
}

void knob_cb(lv_event_t* e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED) { encoder_click(); return; }
    if (code != LV_EVENT_KEY) return;
    const uint32_t key = lv_event_get_key(e);
    const int d = key == LV_KEY_RIGHT || key == LV_KEY_UP ? 1 : (key == LV_KEY_LEFT || key == LV_KEY_DOWN ? -1 : 0);
    if (d && !encoder(d)) encoder_leaves(d);
}

void take_encoder(bool on)
{
    if (!on) {
        crosspad_gui::nav_group_close(U.group);
        return;
    }
    if (!U.group) {
        U.group = crosspad_gui::nav_group_open();
        fill_group();
    }
    lv_group_focus_obj(U.knob);
    lv_group_set_editing(U.group, true);
}

// ── the timer ──────────────────────────────────────────────────────────────

void tick(lv_timer_t*)
{
    if (s_view == View::None) return;
    std::vector<uint16_t> evs;
    {
        std::lock_guard<std::mutex> l(s_padMx);
        evs.swap(s_padEvents);
    }
    for (uint16_t ev : evs) pad(ev & 0xFF, (ev & 0x100) != 0);
    ISongEngine::SeqState st;
    if (auto* se = engine()) se->seqState(st);
    const bool big = st.playing != s_st.playing || st.mode != s_st.mode || st.slot != s_st.slot ||
                     st.queued != s_st.queued || st.entry != s_st.entry || st.pass != s_st.pass;
    s_st = st;
    if (big || s_shownTurning != s_turning) render();
    else if (s_view == View::Grid && s_st.playing && used(s_st.slot) && U.tProg[s_st.slot])
        lv_obj_set_width(U.tProg[s_st.slot], CP_S((int32_t)(tile_w() * s_st.frac)));
    else if (s_view == View::Song) render_song(false);
    paint_leds();
}

void build()
{
    if (U.root || !s_root) return;
    U.root = box(s_root, 0, 0, g_areaW, 200 + g_areaDH, 0, BG);
    lv_obj_add_flag(U.root, LV_OBJ_FLAG_CLICKABLE);   // the lanes under it take no touch

    /* SEQS: 4 x 4 tiles in pad order. */
    const int32_t bodyH = 150 + g_areaDH;
    U.grid = box(U.root, 0, 0, g_areaW, bodyH, 0, BG);
    const int32_t tH = 34 + g_areaDH / 4, tStep = tH + 3;
    for (int g = 0; g < kSlots; ++g) {
        const int k = kGrid[g];
        const int32_t tx = 4 + (g % 4) * 79;
        lv_obj_t* t = box(U.grid, ax(tx), 4 + (g / 4) * tStep, aw(tx, 75), tH, 6, BG);
        U.tile[k] = t;
        tap(t, tile_cb, k);
        lv_obj_set_style_clip_corner(t, true, 0);
        U.tNum[k] = label(t, &lv_font_montserrat_10, DIM, "");
        lv_obj_set_pos(U.tNum[k], CP_S(6), CP_S(3));
        U.tBars[k] = label(t, &lv_font_montserrat_10, DIM, "");
        lv_obj_align(U.tBars[k], LV_ALIGN_TOP_RIGHT, CP_S(-6), CP_S(3));
        U.tNext[k] = box(t, aw(tx, 75) - 32, 3, 29, 12, 3, AMB);
        lv_obj_center(label(U.tNext[k], &lv_font_montserrat_10, INK, "NEXT"));
        U.tName[k] = label(t, &lv_font_montserrat_14, TXT, "");
        lv_obj_set_pos(U.tName[k], CP_S(6), CP_S(14));
        lv_obj_set_width(U.tName[k], CP_S(aw(tx, 75) - 11));
        lv_label_set_long_mode(U.tName[k], LV_LABEL_LONG_DOT);
        for (int d = 0; d < 6; ++d) U.tDot[k][d] = box(t, 6 + d * 5, tH - 4, 3, 2, 0, TXT);
        U.tProg[k] = box(t, 0, tH - 2, 0, 2, 0, INK);
        U.tPlus[k] = label(t, &lv_font_montserrat_14, DIM, "+");
        lv_obj_center(U.tPlus[k]);
    }

    /* EDIT: six tiles. */
    static const char* const kTiles[6] = {"NAME", "LENGTH", "COLOR", "PAD", "LAUNCH", "THEN"};
    U.edit = box(U.root, 0, 0, g_areaW, bodyH, 0, BG);
    const int32_t fH = 46 + g_areaDH / 3;
    for (int i = 0; i < 6; ++i) {
        const int32_t fx = 4 + (i % 2) * 158;
        lv_obj_t* f = box(U.edit, ax(fx), 4 + (i / 2) * (fH + 4), aw(fx, 154), fH, 6, PANEL);
        U.ef[i] = f;
        tap(f, ef_cb, i);
        lv_obj_set_pos(label(f, &lv_font_montserrat_10, DIM, kTiles[i]), CP_S(9), CP_S(6));
        U.efTurn[i] = label(f, &lv_font_montserrat_10, LIME, LV_SYMBOL_REFRESH);
        lv_obj_align(U.efTurn[i], LV_ALIGN_TOP_RIGHT, CP_S(-9), CP_S(6));
        U.efVal[i] = label(f, &lv_font_montserrat_16, TXT, "");
        lv_obj_set_pos(U.efVal[i], CP_S(9), CP_S(21));
        if (i == 1) {
            U.efBadge = label(f, &lv_font_montserrat_10, AMB, "");
            lv_obj_align(U.efBadge, LV_ALIGN_BOTTOM_RIGHT, CP_S(-9), CP_S(-6));
        }
        if (i == 2) {
            U.efSw = lv_obj_create(f);
            lv_obj_remove_style_all(U.efSw);
            lv_obj_set_pos(U.efSw, CP_S(9), CP_S(22));
            lv_obj_set_size(U.efSw, CP_S(120), CP_S(18));
            lv_obj_remove_flag(U.efSw, LV_OBJ_FLAG_CLICKABLE);
            for (int c = 0; c < SongSeq::kColours; ++c) box(U.efSw, c * 18, 1, 14, 14, 3, kPal[c]);
        }
    }

    /* SONG: the strip, three rows, a scroll bar. */
    U.song = box(U.root, 0, 0, g_areaW, bodyH, 0, BG);
    U.strip = lv_obj_create(U.song);
    lv_obj_remove_style_all(U.strip);
    lv_obj_set_pos(U.strip, CP_S(4), CP_S(4));
    lv_obj_set_size(U.strip, CP_S(g_areaW - 8), CP_S(26));
    lv_obj_add_event_cb(U.strip, strip_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    tap(U.strip, strip_cb, 0);
    const int32_t rowW = g_areaW - 16;   // 304 on the export
    for (int v = 0; v < song_rows(); ++v) {
        lv_obj_t* r = box(U.song, 4, 38 + v * 38, rowW, 36, 6, PANEL);
        U.row[v] = r;
        tap(r, row_cb, v);
        lv_obj_set_style_clip_corner(r, true, 0);
        U.rPad[v] = box(r, 8, 4, 28, 28, 5, PANEL);
        lv_obj_center(label(U.rPad[v], &lv_font_montserrat_14, INK, ""));
        U.rName[v] = label(r, &lv_font_montserrat_16, TXT, "");
        lv_obj_set_pos(U.rName[v], CP_S(46), CP_S(8));
        lv_obj_set_width(U.rName[v], CP_S(100 + (rowW - 304) / 2));
        lv_label_set_long_mode(U.rName[v], LV_LABEL_LONG_DOT);
        U.rPlay[v] = label(r, &lv_font_montserrat_10, MINT, "");
        lv_obj_set_pos(U.rPlay[v], CP_S(150 + (rowW - 304) / 2), CP_S(12));
        U.rRep[v] = box(r, rowW - 60, 4, 56, 28, 5, WELL);
        lv_obj_center(label(U.rRep[v], &lv_font_montserrat_16, DIM, ""));
        tap(U.rRep[v], rep_cb, v);
        U.rProg[v] = box(r, 0, 34, 0, 2, 0, MINT);
    }
    lv_obj_t* sb = box(U.song, g_areaW - 8, 38, 3, song_rows() * 38 - 2, 2, WELL);
    U.sbThumb = box(sb, 0, 0, 3, 40, 2, DIM);

    U.keys = lv_obj_create(U.root);
    lv_obj_remove_style_all(U.keys);
    lv_obj_set_pos(U.keys, CP_S(4), CP_S(kKeysY + g_areaDH));
    lv_obj_set_size(U.keys, CP_S(g_areaW - 8), CP_S(kKeysH));
    lv_obj_remove_flag(U.keys, LV_OBJ_FLAG_SCROLLABLE);

    U.pop = box(U.root, (g_areaW - 180) / 2, 50 + g_areaDH / 2, 180, 50, 8, 0x0E0F11);
    ring(U.pop, 0x3A3F46, 1);
    U.popTitle = label(U.pop, &lv_font_montserrat_10, DIM, "");
    lv_obj_set_pos(U.popTitle, CP_S(12), CP_S(7));
    U.popText = label(U.pop, &lv_font_montserrat_16, TXT, "");
    lv_obj_set_pos(U.popText, CP_S(12), CP_S(22));
    show(U.pop, false);

    U.knob = lv_CreateEditableButton(U.root);
    lv_obj_add_flag(U.knob, LV_OBJ_FLAG_FLOATING);
    lv_obj_set_size(U.knob, CP_S(1), CP_S(1));
    lv_obj_set_style_bg_opa(U.knob, LV_OPA_TRANSP, 0);
    lv_obj_set_style_outline_width(U.knob, 0, LV_STATE_FOCUS_KEY);
    lv_obj_add_event_cb(U.knob, knob_cb, LV_EVENT_KEY, nullptr);
    lv_obj_add_event_cb(U.knob, knob_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(U.knob, knob_focus_cb, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(U.knob, knob_focus_cb, LV_EVENT_DEFOCUSED, nullptr);
    U.timer = lv_timer_create(tick, kTickMs, nullptr);
    show(U.root, false);
}

void set_pads(bool on)
{
    auto& pm = crosspad::getPadManager();
    static bool registered = false;
    if (on && !registered) {
        pm.registerPadLogic(kPadLogic, std::make_shared<SeqPads>());
        registered = true;
    }
    if (on && !s_padsOn) {
        pm.pushPadLogic(kPadLogic);
        s_padsOn = true;
        s_ledValid = false;
    } else if (!on && s_padsOn) {
        if (pm.getActivePadLogic() == kPadLogic) pm.popPadLogic();
        s_padsOn = false;
        std::lock_guard<std::mutex> l(s_padMx);
        s_padEvents.clear();
    }
    s_held = -1;
}

/// PLAY on the top bar while a screen of ours is up: the planner plays the
/// song from its selected row, SEQS the selected sequence live.
bool play_hook()
{
    auto* se = engine();
    if (!se) return false;
    if (s_view == View::Song) {
        if (M.order.empty() && !used(s_sel)) return false;
        se->seqPlaySong(s_rsel, s_sel);
        return true;
    }
    if (used(s_sel)) { se->seqLaunch((uint8_t)s_sel); return true; }
    return false;
}

void set_play_hook(bool on) { crosspad::songTransport().setPlayHook(on ? play_hook : nullptr); }

/// The power click, asked before the encoder's edit mode is left
/// (powerBack()): the knob is kept in edit mode, so the click never got past
/// it and SEQS could not be left. EDIT and SONG go back to SEQS here; on SEQS
/// the knob lets go and the click goes on to Arrange (seqs_back()).
bool back_slot(void*)
{
    if (seqs_back()) return true;
    if (U.group) lv_group_set_editing(U.group, false);
    return false;
}

void set_back_slot(bool on)
{
    if (on && !s_backTok) s_backTok = crosspad_gui::ui_back_push(back_slot, nullptr);
    else if (!on && s_backTok) {
        crosspad_gui::ui_back_remove(s_backTok);
        s_backTok = 0;
    }
}

// ── under a sequence in the lanes ──────────────────────────────────────────

/// The used slot before or after @p k, wrapping.
int neighbour(const crosspad::AudioSong& s, int k, int dir)
{
    for (int i = 1; i <= kSlots; ++i) {
        const int j = ((k + dir * i) % kSlots + kSlots) % kSlots;
        if (s.seqs[j].used()) return j;
    }
    return k;
}

void lane_key_cb(lv_event_t* e)
{
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    auto* se = engine();
    if (!se || s_seq < 0) return;
    if (i == 0 || i == 2) {
        int to = s_seq;
        {
            std::lock_guard<std::recursive_mutex> l(se->songMutex());
            to = neighbour(se->song(), s_seq, i == 0 ? -1 : 1);
        }
        if (to != s_seq) open_follow(to);
        return;
    }
    s_sel = s_seq;
    seqs_show(i == 1 ? 2 : 1);
    if (i == 1) open_edit();
}

} // namespace

bool seqs_shown() { return s_view != View::None; }

void seqs_overlay_closed()
{
    if (s_view != View::None) take_encoder(true);
}

void seqs_show(int view)
{
    build();
    if (!U.root) return;
    /* Come up from the lanes: the sequence they showed is the one picked. */
    if (s_view == View::None && s_seq >= 0) s_sel = s_seq;
    s_view = view == 2 ? View::Edit : view == 3 ? View::Song : View::Grid;
    load_model();
    s_st = ISongEngine::SeqState{};
    if (auto* se = engine()) se->seqState(s_st);
    lv_obj_move_foreground(U.root);
    render();
    set_pads(true);
    set_play_hook(true);
    set_back_slot(true);
    take_encoder(true);
    if (U.timer) lv_timer_resume(U.timer);
}

void seqs_hide()
{
    if (s_view == View::None) return;
    s_view = View::None;
    render();
    set_pads(false);
    set_play_hook(false);
    set_back_slot(false);
    take_encoder(false);
    if (U.timer) lv_timer_pause(U.timer);
}

void seqs_open_arrange(int slot)
{
    auto* se = engine();
    if (!se) return;
    uint32_t start = 0, bars = 0;
    bool changed = false;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        auto& song = se->song();
        if (slot < 0 || slot >= kSlots || !song.seqs[slot].used()) return;
        start = song.seqs[slot].start;
        bars = song.seqs[slot].bars;
        const uint32_t end = start + bars;
        /* The loop is the whole sequence: a take goes round it, as Arrange's
         * loop. A region the player drew inside it stays. A sequence that is
         * all of the song is looped by a region too: without one the first
         * REC of a new song -- no length yet -- ran on past the sequence. */
        const bool inside = song.hasRegion() && song.loopStart >= start && song.loopEnd <= end;
        if (!inside) {
            song.loopStart = start;
            song.loopEnd = end;
            song.loop = true;
            changed = true;
        }
    }
    if (changed) se->commit();
    s_seq = slot;
    s_viewStart = start;
    s_viewBars = bars;
    seqs_hide();
    crosspad::songTransport().setStartBar(start);
    if (s_timeline) lv_obj_scroll_to_x(s_timeline, 0, LV_ANIM_OFF);
    rebuild_timeline();
    seqs_paint_keys();
}

bool seqs_back()
{
    if (s_view == View::Edit || s_view == View::Song) {
        s_view = View::Grid;
        render();
        return true;
    }
    return false;
}

void seqs_leave()
{
    /* Out of Arrange by back (from the songs over SEQS): what was launched
     * here stops with it. Gone to another app (CLIP EDIT, MODE) the song
     * plays on. */
    if (s_view == View::Grid) crosspad::songTransport().stop();
}

bool seqs_sync_view()
{
    if (s_seq < 0) return false;
    auto* se = engine();
    if (!se) return false;
    std::lock_guard<std::recursive_mutex> l(se->songMutex());
    const auto& q = se->song().seqs[s_seq];
    if (!q.used()) {
        s_seq = -1;
        s_viewStart = s_viewBars = 0;
        return true;
    }
    const bool moved = q.start != s_viewStart || q.bars != s_viewBars;
    s_viewStart = q.start;
    s_viewBars = q.bars;
    return moved;
}

void seqs_build_keys(lv_obj_t* parent)
{
    constexpr int32_t kToolW = 74, kToolPitch = 78, kToolH = 28;
    static const char* const kText[4] = {LV_SYMBOL_LEFT, "", LV_SYMBOL_RIGHT, "SEQS"};
    for (int i = 0; i < 4; ++i) {
        const int32_t x = 6 + i * kToolPitch;
        lv_obj_t* b = make_button(parent, aw(x, kToolW), kText[i], lane_key_cb, (void*)(intptr_t)i);
        lv_obj_set_height(b, CP_S(kToolH));
        lv_obj_set_pos(b, CP_S(ax(x)), CP_S(ARR_Y(204) + g_areaDH));
        if (i == 3) lv_obj_set_style_text_color(lv_obj_get_child(b, 0), kAccent, 0);
        lv_obj_t* l = lv_obj_get_child(b, 0);
        if (i == 1) {
            lv_obj_set_style_text_font(l, &lv_font_montserrat_10, 0);
            lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
            lv_obj_set_width(l, CP_S(aw(6 + i * kToolPitch, kToolW) - 6));
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        }
        U.laneKey[i] = b;
    }
    seqs_paint_keys();
}

void seqs_paint_keys()
{
    /* A sequence in the lanes: its keys while no block is picked. A block
     * picked gives the foot to its MOVE / DUP / DEL / CLIP EDIT, and BACK
     * puts the sequence's keys back (back_handler) -- as does the encoder
     * turned off the block, or its walk could never reach them. */
    const bool keys = s_seq >= 0 && !s_toolMode && (s_selIndex < 0 || s_encOffBlock);
    for (auto* k : U.laneKey) show(k, keys);
    for (int t = 0; t < 4; ++t) show(s_tools[t], !keys);
    if (!keys || !U.laneKey[1]) return;
    auto* se = engine();
    if (!se) return;
    std::string name;
    uint32_t bars = 0, colour = 0;
    {
        std::lock_guard<std::recursive_mutex> l(se->songMutex());
        const auto& q = se->song().seqs[s_seq];
        name = q.name;
        bars = q.bars;
        colour = kPal[q.colour % SongSeq::kColours];
    }
    lv_obj_set_style_bg_color(U.laneKey[1], C(colour), 0);
    lv_obj_t* l = lv_obj_get_child(U.laneKey[1], 0);
    lv_obj_set_style_text_color(l, C(INK), 0);
    set_text_fmt(l, "%u · %s · %u", (unsigned)(s_seq + 1), name.c_str(), (unsigned)bars);
}

void seqs_group_add(lv_group_t* g)
{
    if (s_seq < 0 || s_toolMode) return;
    for (auto* k : U.laneKey) if (k) lv_group_add_obj(g, k);
}

bool seqs_pads_active() { return s_padsOn; }

SeqsAt seqs_at()
{
    SeqsAt at;
    at.view = (int)s_view;
    at.sel = s_sel;
    at.ef = s_ef;
    at.rsel = s_rsel;
    at.rtop = s_rtop;
    at.naming = s_naming != nullptr;
    at.field = naming_field();
    if (at.field) at.typed = lv_textarea_get_text(at.field);
    return at;
}

void seqs_go(const SeqsAt& at)
{
    if (s_naming && (!at.naming || at.sel != s_sel)) lv_obj_delete(s_naming);   // answered as cancelled
    if (at.view == 0) seqs_hide();
    else if ((int)s_view != at.view) seqs_show(at.view);
    else load_model();
    s_sel = at.sel;          // after the model: it moves an empty cursor
    s_ef = at.ef;
    s_rsel = at.rsel;
    s_rtop = at.rtop;
    render();
    if (at.naming && !s_naming && used(s_sel)) type_name();
    if (lv_obj_t* f = naming_field(); f && at.typed != lv_textarea_get_text(f))
        lv_textarea_set_text(f, at.typed.c_str());
}

void seqs_reload()
{
    if (s_view == View::None) return;
    load_model();
    render();
}

void seqs_destroy()
{
    set_pads(false);
    set_play_hook(false);
    set_back_slot(false);
    if (U.popTimer) lv_timer_delete(U.popTimer);
    if (U.timer) lv_timer_delete(U.timer);
    take_encoder(false);
    crosspad_gui::nav_group_close(U.group);
    U = Ui{};
    s_view = View::None;
    s_held = -1;
    s_confirm = -1;
}

} // namespace arrange_ui
