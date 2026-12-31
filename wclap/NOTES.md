# BYOD

A WCLAP port of [BYOD](https://github.com/Chowdhury-DSP/BYOD) by Chowdhury DSP (GPL-3.0, release v1.3.0). It is not an official build.

Build: `scripts/build-port.sh ../byod` in `circuit-forge`. It needs all submodules, with those inside `modules/RTNeural` and `modules/chowdsp_utils`.

## How it is built

`module.wasm` plays and has no editor (`BYOD_HEADLESS`), `ui.wasm` holds the original editor and a second board that plays nothing (`BYOD_PAGE`).
`sync.h` keeps both boards alike: the page sends its board, the module applies what is new to it, and the display values (levels, tuner, scope) go the
other way. A session has the original's format, and models and impulse responses from files are part of it, as in the original.

## What was changed

- There are no threads. The convolutions are prepared on the main thread (`Convolver.h`), and so is everything that needs memory: new oversampling, other
  impulse responses, RONN's random weights. The original does part of this on the audio thread.
- Neural modules run at their own sample rate behind a resampler. The original's dropped samples whenever it was one short. `RNNResampler.h` keeps a short queue
  instead, so these modules have a constant small delay. As in the original, it isn't reported to the host, only that of the oversampling is.
- A sample at the input that is no finite number counts as 0, and none is louder than +40 dBFS. The output stays just below that, too. A module that gives something that is no number is silenced and the
  board starts again. In the original it would stay silent.
- The undo history is empty after the editor was closed and opened again.
- Dialogs with "Yes" and "No" don't block.
- Presets of the user are kept by the module, in one folder. "Go to Preset Folder" and "Choose Preset Folder" make no sense in a page, there is "Save Current Preset
  To File" instead. "Paste Preset" gets what was pasted with the keyboard, or what the editor itself has copied.
- OpenGL, the preset server (the original's release has none either) and a model or impulse response folder in the menus are left out.
- **All impulse responses are other ones.** The original has 4 recordings of guitar cabinets and 10 of toys and keyboards, but nobody says who recorded them. They are
  replaced by 14 calculated from plain filters (`irs/make_irs.py`), which weren't made from the recordings or fitted to them. So "Amp IRs" and "LoFi IRs", and the 11 presets with
  "Amp IRs", sound different from the original. Numbers and order are the same and old sessions load. Your own impulse responses still work.

  | "Amp IRs" | instead of | "LoFi IRs" | instead of |
  | --- | --- | --- | --- |
  | Open Back | Fender | Mini Keys 1, 2 | Casio 1, 2 |
  | Closed Back | Marshall | Keyboard 1 to 4 | Yamaha 1 to 4 |
  | Dark Closed Back | Bogner | Cassette Speaker, Toy Circuits, Toy Mic, Toy Speaker | the same names |
  | Bass | Bass | | |
- `CubicBezier.h` and the two magnifying glasses are made anew, see below.

## Faults of the original that are mended here

- King Of Tone ("Tone King"): loading any session or preset put the value of C3 into R4. The module became 15 to 27 dB quieter, and silent at 192 kHz, also when
  that is 48 kHz with 4x oversampling. **So its preset and old sessions are louder here than in the original.** They sound as the module does when it is new on the board.
- King Of Tone, Bass Cleaner, Graphic EQ, Phaser4 and Phaser8 computed their filters in single precision. At very high rates that is not enough: Phaser4 was up to 14 dB too
  loud from 384 kHz on (96 kHz with 4x oversampling), and at 176.4 and 192 kHz with 16x the others became unstable, 35 to 50 dB too loud or silent. They use double
  precision now and are equally loud at every rate. At usual rates they differ from the original by its rounding errors: in Phaser4 by -14 to -25 dB, in the others by -60 dB or less.
- Tube Screamer Tone: loading put the value of C7 into R12.
- Values of circuit elements that were changed after loading a session weren't saved.
- A damaged session that switches off Input or Output, which have no switch, made the original read a buffer that isn't there.
- A connection to a port that has one already, or to none, in a damaged session made the original process without end.
- Laser Trem: with 95 to 100 % feedback and a slow shift (0.2 Hz at 48 kHz with 2x, more at higher rates) the loop gains more than it loses. In the original it runs away to
  about +20 dBFS and in the end can fall silent for good. Here what is fed back is limited: nothing changes up to +12 dBFS in the loop, and above that it stays below +18.
- A restart (deactivate, activate) left some of the old sound in many modules, Rotary most, up to -6 dBFS. All of them start empty now, for which the filters of
  `chowdsp_filters` and the circuits of `chowdsp_wdf` are changed in copies (`CMakeLists.txt`).
- The host's reset does nothing, as in the original: old sound stays in the modules until a restart clears it. Many modules can only be cleared by preparing them. That allocates
  memory, so it would have to wait for the main thread, and the first notes after each start of the playback would be lost.
- Cry Baby ("Crying Child") wrote past the end of a buffer at 44.1 and 48 kHz without oversampling, which could crash the plugin.
- Gate, Smooth Reverb, Spring Reverb, Laser Trem, Solo-Vibe, Octaver and Muff Drive allocated memory while playing.
- A model or WAV file that can't be used is refused before anything is changed, and what was loaded before plays on.
- Long names ran under the cog, and long values were cut.

## What can't play in time

Share of one core of an Apple M-series, the best of many short runs, as the Mac was busy. For comparison: Neural Pi needs 3.5 % at 48 kHz.

| | Superdrag | Modern Hi Gain | Boston | GuitarML module |
| --- | --- | --- | --- | --- |
| 48 kHz, 2x (default) | 15 % | 13 % | 10 % | 7 % |
| 96 kHz, 2x | 31 % | 26 % | 21 % | 16 % |
| 192 kHz, 2x | 66 % | 56 % | 42 % | 40 % |
| 48 kHz, 16x | **116 %** | **105 %** | 77 % | 63 % |

- All other presets need 9 % or less at 48 kHz. With the default 2x everything plays up to 192 kHz, but Superdrag and Modern Hi Gain have little room there on a slower machine.
- **At 48 kHz with 16x oversampling, "Superdrag" and "Modern Hi Gain" can't play in time.**
- **At 192 kHz with 16x, 25 presets can't, nor can GuitarML (333 %) and other neural and circuit modules on their own.**
- An impulse response of 10 s takes 25 % at 48 kHz with 2x and 125 % at 96 kHz, one of 5 s 245 % at 192 kHz. Usual cabinets (up to 0.5 s) take 2 to 20 %. It is as slow in the original.

## What is wrong at extreme rates, as in the original

- Poly Octave: "+1 Oct" and "+2 Oct" become unstable at 176.4 and 192 kHz with 16x, although they compute in double precision. It is very loud, or the output falls silent. This concerns the preset "OctaVerb".
- Junior B becomes quieter as the internal rate rises, by 2 dB from 48 to 192 kHz and by 11 dB up to 3 MHz.
- Delay holds 2^20 samples, so at most 1.4 s at 48 kHz with 16x and 0.34 s at 192 kHz with 16x.

Not tested: the page in a native host, long sessions. Nobody has listened to it.

## Licences in the source tree

- BYOD is under GPL-3.0, JUCE under AGPL-3.0, so the bundle as a whole is under AGPL-3.0. chowdsp_utils has a licence for each module.
- `CubicBezier.h` said it was borrowed from a plugin under "GPLv2". The new one doesn't use that code.
- The two magnifying glasses were from Font Awesome Pro. They are drawn anew. The other icons are in Font Awesome Free.
- chowdsp_utils reads the numbers of a version, and changes atomic booleans, with functions from answers on Stack Overflow. They aren't in the bundle: `shim/version_number.h`
  is written anew from a specification, nothing uses the others, and `CMakeLists.txt` leaves all of them out of its copies.
