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
- A sample at the input that is no finite number counts as 0, and none is louder than +40 dBFS. A module that gives something that is no number is silenced and the
  board starts again. In the original it would stay silent.
- Dialogs with "Yes" and "No" don't block.
- Presets of the user are kept by the module, in one folder. "Go to Preset Folder" and "Choose Preset Folder" make no sense in a page, there is "Save Current Preset
  To File" instead. "Paste Preset" gets what was pasted with the keyboard, or what the editor itself has copied.
- OpenGL, the preset server (the original's release has none either) and a model or impulse response folder in the menus are left out.
- `CubicBezier.h` and the two magnifying glasses are made anew, see below.

## Faults of the original that are mended here

- King Of Tone ("Tone King"): loading any session or preset put the value of C3 into R4. The module became 15 to 27 dB quieter, and silent at 192 kHz, also when
  that is 48 kHz with 4x oversampling. **So its preset and old sessions are louder here than in the original.** They sound as the module does when it is new on the board.
- Tube Screamer Tone: loading put the value of C7 into R12.
- Values of circuit elements that were changed after loading a session weren't saved.
- A damaged session that switches off Input or Output, which have no switch, made the original read a buffer that isn't there.
- A connection to a port that has one already, or to none, in a damaged session made the original process without end.
- Gate, Smooth Reverb, Spring Reverb, Laser Trem, Solo-Vibe, Octaver and Muff Drive allocated memory while playing.
- A model or WAV file that can't be used is refused before anything is changed, and what was loaded before plays on.
- Long names ran under the cog, and long values were cut.

## What can't play in time

Measured on an Apple M-series core with the default 2x oversampling: at 48 kHz most modules need 1 to 10 %, the heaviest presets 20 to 35 %, "Superdrag" 64 %.
At 192 kHz "Superdrag", "Boston" and "Modern Hi Gain" can't play in time, nor can these, the neural amplifiers and most big presets at 16x oversampling.
An impulse response of 10 s takes 25 % at 48 kHz and more than there is at 96 kHz. It is as slow in the original.

Not tested: the page in a native host, long sessions. Nobody has listened to it.

## Licences in the source tree

- BYOD is under GPL-3.0, JUCE under AGPL-3.0, so the bundle as a whole is under AGPL-3.0. chowdsp_utils has a licence for each module.
- `CubicBezier.h` said it was borrowed from a plugin under "GPLv2". The new one doesn't use that code.
- The two magnifying glasses were from Font Awesome Pro. They are drawn anew. The other icons are in Font Awesome Free.
