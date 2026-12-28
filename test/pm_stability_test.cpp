// pm_stability_test — nothing that rings may grow, and nothing non-finite may stay (STABILITY.md).
//   - Every ModalBank mode has its poles inside the unit circle, down to thousandths of a hertz.
//   - A non-finite excitation sample costs the bank a block, not the mode.
//   - The output stage turns NaN and infinity into silence and then recovers; reset empties it.
//   - The cymbals' ResonatorBank, still in float, has its poles inside over the range they use.
//   - Every drum, with every knob at either end, stays finite and dies away.

#include "FinalModule.hpp"
#include "ModalBank.hpp"
#include "Cymbal.hpp"
#include "ResonatorBank.hpp"
#include "VoiceManager.hpp"
#include "pm_addresses.h"
#include "pm_midi.h"
#include "pm_param_data.h"
#include "pm_params.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>

static int g_fails = 0;
#define CHECK(cond, ...)                                                                           \
   do {                                                                                            \
      if (!(cond)) {                                                                               \
         std::printf("FAIL: " __VA_ARGS__);                                                        \
         std::printf("\n");                                                                        \
         ++g_fails;                                                                                \
      }                                                                                            \
   } while (0)

static constexpr double kRates[] = { 44100.0, 48000.0, 96000.0, 192000.0 };

// --- ModalBank ------------------------------------------------------------------------------------

static void testPoles() {
   // The second mode sits seven octaves below the fundamental, under the bank's own 0.1 Hz floor.
   static const ModalMode     modes[] = { { 1.0f, 1.0f, 1.0f }, { 1.0f / 128.0f, 1.0f, 1.0f } };
   static const ModalMaterial two     = { modes, 2, "two" };
   for (const double sr : kRates) {
      ModalBank b;
      b.setSampleRate(sr);
      b.setMaterial(two);
      b.setModeCount(2);
      b.setDampTilt(0.0f);
      long   bad = 0;
      double worst = 0.0, highest = 0.0;
      for (double oct = std::log2(0.1); oct < std::log2(40.0); oct += 0.01)
         for (double t60 = 0.05; t60 < 65.0; t60 *= 1.12) {
            b.setFundamental((float)std::exp2(oct));
            b.setDecayT60((float)t60);
            b.prepare();
            for (int i = 0; i < 2; ++i) {
               const double r = b.modePoleRadius(i);
               worst = std::max(worst, r);
               if (r >= 1.0) {
                  ++bad;
                  highest = std::max(highest, (double)b.modeFrequency(i));
               }
            }
         }
      CHECK(bad == 0, "%.0f Hz: %ld modes on or outside the circle, up to %.2f Hz (worst radius %.7f)",
            sr, bad, highest, worst);
   }
}

static void testBankRecovers() {
   static const ModalMode     modes[] = { { 1.0f, 1.0f, 1.0f } };
   static const ModalMaterial one     = { modes, 1, "one" };
   for (const float bad : { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() }) {
      ModalBank b;
      b.setSampleRate(48000.0);
      b.setMaterial(one);
      b.setModeCount(1);
      b.setFundamental(220.0f);
      float in[64] = {}, L[64], R[64];
      in[5] = bad;
      b.processBlock(in, L, R, 64);
      in[5] = 1.0f;
      float peak = 0.0f;
      bool  finite = true;
      for (int k = 0; k < 20; ++k) {
         b.processBlock(k ? nullptr : in, L, R, 64);
         for (const float v : L) {
            finite = finite && std::isfinite(v);
            peak = std::fmax(peak, std::fabs(v));
         }
      }
      CHECK(finite && peak > 0.1f, "the bank rings again after a non-finite sample (peak %g)", peak);
   }
}

// --- FinalModule ----------------------------------------------------------------------------------

static const KPBuffPair* passThrough(uint64_t, uint32_t, Module* m) { return &m->output; }

// The output stage, fed by a buffer the test writes.
struct FinalRig {
   static constexpr uint32_t kN = 512;
   Module src{ level1Address, 48000.0, kN, nullptr, nullptr, nullptr, passThrough };
   Module fin{ finalAddress, 48000.0, kN, &finalConstantsGroup, InitFinalModule, DeinitFinalModule,
               ProcessFinalModule, MIDIFinalModule, nullptr, ResetFinalModule, SampleRateFinalModule };
   uint64_t call = 0;
   FinalRig() {
      fin.addParams(&finalConstantsGroup);
      fin.params[FinalOutputParamItemFilterDC - 1] = 1.0f;
      fin.inputs[FinalOutputParamItemInput].buffer   = &src.output;
      fin.inputs[FinalOutputParamItemInput].upstream = &src;
   }
   float* inL() { return src.output.first->data; }
   float* inR() { return src.output.second->data; }
   float* outL() { return fin.output.first->data; }
   float* outR() { return fin.output.second->data; }
   void fill(float v) { std::fill_n(inL(), kN, v); std::fill_n(inR(), kN, v); }
   void sine(int block) {
      for (uint32_t i = 0; i < kN; ++i)
         inL()[i] = inR()[i] = 0.25f * (float)std::sin(2.0 * M_PI * 440.0 * (block * (int)kN + (int)i) / 48000.0);
   }
   void run() { ProcessFinalModule(++call, kN, &fin); }
   bool finite() {
      for (uint32_t i = 0; i < kN; ++i)
         if (!std::isfinite(outL()[i]) || !std::isfinite(outR()[i])) return false;
      return true;
   }
};

static void testFinal() {
   const float inf = std::numeric_limits<float>::infinity();
   const float big = std::numeric_limits<float>::max();
   struct { const char* name; float a, b; } cases[] = {
      { "NaN", std::numeric_limits<float>::quiet_NaN(), 0.0f },
      { "infinity", inf, 0.0f }, { "minus infinity", -inf, 0.0f }, { "both infinities", inf, -inf },
      { "an overflow in the DC blocker", big, -big },
   };
   for (const auto& c : cases) {
      FinalRig hit, clean;
      bool finite = true;
      double worst = 0.0, peak = 0.0;
      for (int k = 0; k < 100; ++k) {
         hit.sine(k);
         clean.sine(k);
         if (k == 1) { hit.inL()[100] = c.a; hit.inL()[101] = c.b; }   // one channel is enough
         hit.run();
         clean.run();
         finite = finite && hit.finite();
         if (k < 90) continue;                  // the DC blocker's restart has settled by then
         for (uint32_t i = 0; i < FinalRig::kN; ++i) {
            worst = std::max(worst, (double)std::fabs(hit.outL()[i] - clean.outL()[i]));
            peak  = std::max(peak, (double)std::fabs(hit.outR()[i]));
         }
      }
      CHECK(finite, "after %s the output stage stays finite", c.name);
      CHECK(worst < 1e-4 && peak > 0.05, "after %s the sound comes back (off by %g, peak %g)", c.name, worst, peak);
   }

   // Reset empties the DC blocker: silence in, exact silence out.
   FinalRig r;
   r.fill(0.5f);
   r.run();
   r.fin.reset();
   r.fill(0.0f);
   r.run();
   float left = 0.0f;
   for (uint32_t i = 0; i < FinalRig::kN; ++i) left = std::fmax(left, std::fabs(r.outL()[i]));
   CHECK(left == 0.0f, "reset empties the output stage (%g left)", left);
}

// --- the whole instrument -------------------------------------------------------------------------

struct Ring {
   double first = 0.0, last = 0.0, badAt = -1.0;   // the first and last second's peaks
   bool dies() const { return badAt < 0.0 && first > 1e-4 && last < 0.5 * first; }
};

template <class Render> static Ring listen(double sr, double seconds, Render render) {
   constexpr int kN = 256;
   float L[kN], R[kN];
   Ring  g;
   for (long k = 0; k * kN < (long)(sr * seconds); ++k) {
      std::fill_n(L, kN, 0.0f);
      std::fill_n(R, kN, 0.0f);
      render(L, R, kN);
      const double t = k * kN / sr;
      for (int i = 0; i < kN; ++i) {
         if (!std::isfinite(L[i]) || !std::isfinite(R[i])) { g.badAt = t; return g; }
         const double a = std::max(std::fabs(L[i]), std::fabs(R[i]));
         if (t < 1.0) g.first = std::max(g.first, a);
         if (t > seconds - 1.0) g.last = std::max(g.last, a);
      }
   }
   return g;
}

static std::unique_ptr<VoiceManager> makeVoices(double sr) {
   auto vm = std::make_unique<VoiceManager>(sr, 512);
   auto set = [&](MIDIParamItem item, float v) {
      vm->setVoiceManagerParameter(MODULE_PARAM_ADDRESS(ModuleParamKindMIDI, ModuleInstance1, item), v);
   };
   set(MIDIParamItemVoiceCount, 8);
   set(MIDIParamItemChannelFilterValue, 0);
   set(MIDIParamItemGroupFilterValue, 0);
   set(MIDIParamItemVoiceStealAlgorithm, 0);
   set(MIDIParamItemFreeRun, 0);
   set(MIDIParamItemLegato, 0);
   return vm;
}

static Ring play(VoiceManager& vm, int note, double sr, double seconds) {
   vm.handleMIDIMessage(pm::makeNoteOn((uint8_t)note, 0xFFFF));
   return listen(sr, seconds, [&](float* L, float* R, int n) { vm.process((uint32_t)n, L, R); });
}

#define REPORT(g, ...)                                                                             \
   do {                                                                                            \
      char what[160];                                                                              \
      std::snprintf(what, sizeof what, __VA_ARGS__);                                               \
      CHECK((g).dies(), "%s: first second %.3g, last %.3g, non-finite at %.2f s", what,            \
            (g).first, (g).last, (g).badAt);                                                       \
   } while (0)

static void testCymbalModes() {
   // The largest and thinnest of each cymbal the knobs can make (DrumKitModule.cpp's constants).
   static const struct { const char* name; double inch, mm, dome; } kLowest[] = {
      { "crash 1", 22.0, 0.6, 0.07 }, { "crash 2", 22.0, 0.54, 0.11 },
      { "ride", 21.0, 1.02, 0.06 }, { "hi-hat", 15.0, 0.8, 0.08 },
   };
   for (const auto& k : kLowest) {
      Cymbal cymbal;
      cymbal.setSampleRate(48000.0);
      Cymbal::Config c;
      c.diameterInch = k.inch;
      c.thicknessMm  = k.mm;
      c.domeRise     = k.dome;
      cymbal.configure(c);
      std::printf("lowest %s mode: %.1f Hz\n", k.name, cymbal.lowestFrequency());
      CHECK(cymbal.lowestFrequency() > 10.0, "the lowest %s mode is at %.1f Hz", k.name, cymbal.lowestFrequency());
   }

   // ResonatorBank holds its coefficients in float, as computeCoefficients() rounds them.
   for (const double sr : { 48000.0, 96000.0, 192000.0 }) {
      ResonatorBank b;
      b.setSampleRate(sr);
      double worst = 0.0;
      for (double f = 10.0; f < 40.0; f *= 1.001)
         for (const float t60 : { 0.12f, 1.5f, 4.0f, 6.0f }) {
            const ResonatorBank::Mode m{ (float)f, t60, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f };
            b.setModes(&m, 1);
            worst = std::max(worst, b.modePoleRadius(0));
         }
      CHECK(worst < 1.0, "%.0f Hz: a cymbal mode from 10 Hz up has a pole at radius %.7f", sr, worst);
   }
}

static void testEveryDrum() {
   for (const double sr : { 48000.0, 192000.0 })
      for (int note = 36; note < 60; ++note)
         for (const float knob : { 0.0f, 1.0f }) {
            auto vm = makeVoices(sr);
            auto set = [&](int item, float v) {
               vm->setParameter(MODULE_PARAM_ADDRESS(ModuleParamKindDrumKit, ModuleInstance1, item), v);
            };
            for (int i = DrumKitParamItemCrashSize; i <= DrumKitParamItemPercDecay; ++i) set(i, knob);
            set(DrumKitParamItemLevel, 1.0f);
            set(DrumKitParamItemKeyMap, 0.0f);
            const Ring g = play(*vm, note, sr, 4.0);
            REPORT(g, "note %d, every knob at %.0f, %.0f Hz", note, knob, sr);
         }
}

int main() {
   testPoles();
   testBankRecovers();
   testFinal();
   testCymbalModes();
   testEveryDrum();

   if (g_fails) {
      std::printf("%d FAILED\n", g_fails);
      return 1;
   }
   std::printf("ALL PASS\n");
   return 0;
}
