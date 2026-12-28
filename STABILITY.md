# StruckKit stability

Which parts of StruckKit can run away (output growing without limit, or turning into NaN), under what
conditions, and what is planned about it. Reviewed 2026-12-27 at `3498e63`. The open work is in
[MILESTONES.md](MILESTONES.md), section "Stability".

## Summary

- **Can become unstable: not found.** No drum reaches the frequencies where its resonators would fail.
- Measured: 24 notes (36 to 59) with 6 knob settings each, both extremes included, at 48 and 192 kHz. All 288 hits stayed
  finite and died away.
- The shared weakness in `ModalBank` was fixed on 2026-12-27, along with the output stage keeping a NaN. The cymbals'
  `ResonatorBank` still runs in `float`, which is safe while no cymbal has a mode below 10 Hz; a test checks that.

"Unstable" here means a pole outside the unit circle, a feedback loop with gain above 1, or state that
grows although every fixed setting is stable. "Measured" means the project's own source was compiled and run;
"by reading" means it was not.

## The modal bank at very low frequencies (fixed)

**Fixed 2026-12-27.** The coefficients and the state are now `double`. The design radius is capped at 0.9999995,
which keeps `1 - a1 - a2` at 2.5e-13 or more at any frequency, hundreds of times what rounding a `double` can move
it, so no setting, note or preset can put a pole on or outside the circle. `test/pm_stability_test.cpp` sweeps
0.1 to 40 Hz, and the same seven octaves lower, at the four rates below. The cost is about 30% more in the bank:
0.14% of a core instead of 0.11% for 64 modes at 48 kHz (Apple silicon). Ordinary notes keep their level. Rounding
had also put low modes very slightly out of tune, so a long render drifts apart from the old one in phase.

What follows describes the `float` bank, up to 0.9.5.

`src/Module/ModalBank.cpp` runs each mode as `y = g*x + a1*y1 + a2*y2`, with `a1 = 2 r cos(w)` and
`a2 = -r*r`. The design radius `r` is below 1, but the coefficients are stored as `float`. At a very low `w` the
two poles are so close to each other, and to 1, that rounding can split them into two real poles, one of
them outside the circle. The condition is `a1 + a2 > 1`; at exactly 1 a pole sits on the circle and the mode
doesn't decay.

A sweep of the real `ModalBank` (one mode, 0.1 to 40 Hz, T60 0.05 to 60 s) found unstable modes:

| Sample rate | Up to about | Fastest growth |
|---|---|---|
| 44.1 kHz | 1.2 Hz | 92 dB/s |
| 48 kHz | 1.3 Hz | 100 dB/s |
| 96 kHz | 2.5 Hz | 200 dB/s |
| 192 kHz | 5 Hz | 400 dB/s |

Below those limits the failure is patchy: it depends on how one frequency and T60 happen to round. Short
decays are safe (at 192 kHz it starts at a T60 of about 0.3 s, at 48 kHz at about 1 s).

**Reach in StruckKit.** The snare's membrane is tuned from 150 Hz, the hand drums from 95 Hz, and the toms and percussion
sit far above 5 Hz too. The cymbals use `src/Module/ResonatorBank.cpp`, which has the same `float` recursion, with a
T60 of at most 6 s. The render sweep found no growth in either. `ModalBank` here keeps a ringing mode's amplitude over a
retune (`retuneState()`); vibrato up to audio rate made no mode grow.

## NaN stays in the output stage (fixed)

**Fixed 2026-12-27.** The output stage turns a non-finite sample into silence and empties its DC blocker, and it has
a reset procedure that does the same. `ModalBank` clears a NaN from its state at the end of each block, so one bad sample
costs a block rather than the instrument. What follows describes 0.9.5.

`src/Module/FinalModule.cpp` has a DC blocker (stable, pole about 10 Hz) and a limiter. The limiter bounds
large values, but NaN passes through it. The DC blocker comes first and keeps what it is given: an infinity turns
into NaN there one sample later, and a NaN never leaves. The module has
no reset procedure. One bad voice therefore silences or corrupts the whole instrument until the host
deactivates and reactivates the plugin, which rebuilds the voices. No setting was found that produces a NaN here, so this is protection rather than a present fault (by reading).

## Every recursive part

| Part | Verdict | Why |
|---|---|---|
| Modal bank (snare, toms, hand drums, percussion) | Stable | `double` since 2026-12-27; see above |
| Cymbal resonators (`ResonatorBank`) | Stable as used | Still `float`. The lowest mode the knobs can reach is at 105 Hz (crash 1), and the float poles are inside from 10 Hz up at 48, 96 and 192 kHz |
| Cymbal cascade and hat contact | Bounded in the sweep | Written to move or remove energy, not add it |
| Snare wires | Stable | `double`, strands far below the integrator's limit; grains decay |
| Kicks | No feedback | Decaying sines |
| Final DC blocker and limiter | Stable; clears NaN since 2026-12-27 | See above |
| Slew limiters | Stable | Bounded steps toward the target. They recover after a NaN input |
| Low-pass (`LPFilterModule`) | Not in the signal path | `buildDefaultPatch()` never connects it |

Fixes, tests and what is still open: the "Stability" section of [MILESTONES.md](MILESTONES.md).

## Limits of this review

- Sweeps sample the settings; they don't prove every combination safe.
- The builds were Apple clang on arm64. Rounding, and so the exact notes that fail, can differ with another
  compiler, with fused multiply-add, or on x86.
