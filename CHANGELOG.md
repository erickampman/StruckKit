# Changelog

All notable changes to StruckKit. Versions follow the git tags; the format is
[Keep a Changelog](https://keepachangelog.com/).

## [Unreleased]

## [0.9.6] - 2027-01-01

### Changed

- The editor's knobs are flat: a solid cap with a pointer, and a ring in the panel's colour that
  shows the value.
- The output is 6.0 dB quieter, so the synths play at about the same level: about −20 dBFS RMS for
  its kick and snare at velocity 100. Presets and saved projects come out 6.0 dB quieter too.

### Fixed

- All Sound Off (CC 120) silences the channel's drums, however long they would have rung. It and a
  host reset fade the sound out instead of clicking.
- Very low, long-ringing drum modes could run away and break the sound. They are now stable at every
  pitch and decay.
- A numerical fault (a NaN) in the modes or the output stage now gives silence for a moment, and the
  sound starts again. It used to silence the plugin until it was reloaded.

## [0.9.5] - 2026-12-24

### Fixed

- Linux: the VST3 could crash its host when its editor was opened a second time (in REAPER,
  clicking the plugin's name in the FX window does this). The CLAP and the macOS builds were not
  affected.

## [0.9.4] - 2026-12-24

### Added

- The editor's header shows the version; a build off a release's tag adds its commit.

## [0.9.3] - 2026-12-19

### Fixed

- macOS: after the editor was dragged to a display with a different scale (a Retina and a
  non-Retina screen), it kept its old look until clicked. It now redraws once the move settles.

## [0.9.2] - 2026-12-08

No changes; released with the other products at 0.9.2.

## [0.9.1] - 2026-11-26

### Added

- VST® 3 and, on the Mac, AUv2 in the download, beside the CLAP.

### Changed

- Help opens the help page in a window of the plugin's own, not in the web browser. Nothing is
  written to the temp folder, and on Linux no web server runs in the host any more.

## [0.9.0] - 2026-11-14

First public preview.

### Added

- Physically modelled drum kit in one instance: snare with wires, two-headed toms, crashes, ride and
  hi-hats, plus an octave of hand drums and percussion.
- Controls in physical quantities: cymbal size and thickness, snare wire tension, tom tuning.
- Its own key map, a whole kit on one track.
- CLAP plugin for Linux (x86-64) and macOS 26 or later (Apple Silicon).

### Known gaps

- See the README's Known gaps section.

VST is a registered trademark of Steinberg Media Technologies GmbH.
