# Arrange

Four audio tracks of clips on a bar timeline — the audio song mode.

Clips come from the Sequencer's **BOUNCE**: a scene is played once and its pads
are written to a WAV in the open project, placed after the last block of the
chosen track. Here they are arranged: moved along the grid, duplicated,
deleted, muted per track, and played back as one "Song" channel in the Mixer.

A project is a folder on the card, `/sdcard/SONGS/<name>/` with `song.json`
and `clips/*.wav`, so clips bounced from different kits sit in one song. The
song has one tempo (the first bounce sets it); a clip made at another tempo
plays at the speed it was recorded.

| File | What |
|---|---|
| `src/ArrangeApp.cpp` | timeline, transport, clip tools, project picker |

The engine behind it is `crosspad::ISongEngine` (crosspad-core), reached
through `PlatformServices::songEngine`; the ESP-IDF implementation is
`components/crosspad-platform-idf/SongEnginePort.cpp`.

## License

GPL-3.0-or-later — see [LICENSE](LICENSE).

## Changelog

- **0.47.0**: says when a song is not saved, and why one did not open
- **0.46.2**: baking while you are away waits while you play the pads
- **0.46.1**: SEQS follows a launch at once: only the tiles that changed are redrawn
- **0.46.0**: `CrossPad --follow` on the computer shows this app where the CrossPad has it, also when it is opened late
- **0.45.1**: its view state lives in PSRAM, leaving internal RAM to WiFi
- **0.45.0**: sharp at any window size on the PC simulator (`--hires`)
- **0.44.0**: Sequences: sixteen song parts on the pads, plus a song planner
- **0.43.2**: EDIT opens on the most used tools
- **0.43.1**: fix: a Pitch sound that loads slowly is no longer reported early
- **0.43.0**: picking a kit elsewhere no longer changes the song
- **0.42.2**: fix: muting the Pitch track no longer stops the song
- **0.42.1**: fix: kit track hand-over freezes correctly
- **0.42.0**: Q key: the grid REC and DUB snap to
- **0.41.0**: drag blocks, export mix, loop by finger, bar insert and delete
- **0.28.0**: one kit engine for every kit track
- **0.27.0**: eight tracks, four on screen
- **0.26.0**: kit tracks freeze by themselves
- **0.25.0**: song elements: the song around them
- **0.24.0**: song elements: arrangements inside the song
- **0.23.0**: MIX looks like a DAW mixer
- **0.22.0**: MONITOR on an audio track's input
- **0.21.1**: audio take round a loop reports its passes
- **0.21.0**: REC from ADD TRACK > AUDIO
- **0.20.2**: a new kit or Pitch track opens on an empty lane
- **0.20.1**: BOUNCE renders faster, off the clock
- **0.20.0**: freeze progress shown over the lanes
- **0.19.1**: fix: key row fits under the top bar
- **0.19.0**: auto-freeze starts the moment ARM moves on
- **0.18.2**: freeze progress on the track header
- **0.18.1**: auto-freeze waits for the song to stop
- **0.18.0**: auto-freeze of the seq track ARM leaves
- **0.17.3**: fix: Pitch track notes play whichever screen is open
- **0.17.2**: fix: pads play the armed Slice track after the kit picker
- **0.17.1**: fix: a new kit track takes the scene just added
- **0.17.0**: ADD TRACK offers AUDIO or KITS
- **0.16.0**: two kit tracks, each with its own kit
- **0.15.1**: maintenance
- **0.15.0**: FOLLOW: lanes scroll with the playhead
- **0.14.0**: CLIP EDIT on audio blocks opens the Recorder
- **0.13.0**: REC and DUB record pads onto the seq track
- **0.12.0**: EDIT split into two keys; track headers redesigned
- **0.11.0**: TIME STRETCH for audio tracks
- **0.10.0**: Pitch tracks open in Pitch Play
- **0.9.0**: status line in the status bar
- **0.8.0**: block waveforms under their names
- **0.7.0**: export the song to Ableton Live
- **0.6.0**: MIX: a fader strip per track
- **0.5.1**: fix: a value being turned stays readable
- **0.5.0**: delete the open song from the song window
- **0.4.1**: fix: builds on the PC simulator
- **0.4.0**: move across tracks; EDIT menu with loop region and copy/paste
- **0.3.0**: click a block for MOVE, DUP and DEL
- **0.2.1**: fix: builds on the PC simulator
- **0.2.0**: project list, clip list and song opening
- **0.1.0**: first version
