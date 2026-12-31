// test/pm_cut_test.cpp: cutting the sound off must not click. A host's reset (StageHand's Panic, pressed
// twice, sends one) stops every drum mid-ring, and All Sound Off (CC 120) every drum on its channel:
//   1. each drum's output fades to silence in 5 ms, with no jump
//   2. a drum struck right after the cut still sounds
//   3. nothing comes back afterwards: not at pedal up, not from a drum that was waiting for a stolen voice
//   4. All Sound Off leaves the other channels' drums alone
// Prints "ALL PASS" on success.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "VoiceManager.hpp"
#include "pm_midi.h"
#include "pm_params.h"

static int g_fails = 0;
#define CHECK(cond, ...)                                                                           \
   do {                                                                                            \
      if (!(cond)) {                                                                               \
         std::printf("FAIL: " __VA_ARGS__);                                                        \
         std::printf("\n");                                                                        \
         ++g_fails;                                                                                \
      }                                                                                            \
   } while (0)

static constexpr int kBlock = 64;

struct Kit {
   std::unique_ptr<VoiceManager> vm;
   pm::Midi1Decoder midi1;
   std::vector<float> left, right;   // everything played so far
   explicit Kit(double sampleRate) : vm(std::make_unique<VoiceManager>(sampleRate, kBlock)) {
      set(MIDIParamItemChannelFilterValue, 0);
      set(MIDIParamItemGroupFilterValue, 0);
      set(MIDIParamItemVoiceCount, 8);
   }
   void set(MIDIParamItem item, float v) {
      vm->setVoiceManagerParameter(MODULE_PARAM_ADDRESS(ModuleParamKindMIDI, ModuleInstance1, item), v);
   }
   void strike(int note, int channel = 0) { vm->handleMIDIMessage(pm::makeNoteOn(uint8_t(note), 0xD000, uint8_t(channel))); }
   void release(int note, int channel = 0) { vm->handleMIDIMessage(pm::makeNoteOff(uint8_t(note), uint8_t(channel))); }
   void control(int index, int value, int channel = 0) {   // as MIDI 1.0 bytes, the way a host sends it
      const uint8_t bytes[3] = { uint8_t(0xB0 | channel), uint8_t(index), uint8_t(value) };
      midi1.feed(bytes, 3, [this](const pm::UmpMessage& m) { vm->handleMIDIMessage(m); });
   }
   void play(int blocks) {
      for (int k = 0; k < blocks; ++k) {
         float L[kBlock] = {}, R[kBlock] = {};
         vm->process(kBlock, L, R);
         left.insert(left.end(), L, L + kBlock);
         right.insert(right.end(), R, R + kBlock);
      }
   }
   size_t now() const { return left.size(); }
   float level(size_t from, size_t to) const {
      float p = 0.0f;
      for (size_t i = from; i < to; ++i) p = std::fmax(p, std::fmax(std::fabs(left[i]), std::fabs(right[i])));
      return p;
   }
   float step(size_t from, size_t to) const {   // the largest jump from one sample to the next
      float p = 0.0f;
      for (size_t i = std::max<size_t>(from, 1); i < to; ++i)
         p = std::fmax(p, std::fmax(std::fabs(left[i] - left[i - 1]), std::fabs(right[i] - right[i - 1])));
      return p;
   }
};

enum class Cut { Reset, AllSoundOff };
static const char* name(Cut c) { return c == Cut::Reset ? "reset" : "All Sound Off"; }
static void cutOff(Kit& kit, Cut c) { if (c == Cut::Reset) kit.vm->reset(); else kit.control(120, 0); }

static void testCut(Cut c, double sampleRate) {
   int sounding = 0;
   float worst = 0.0f;   // of the level
   for (int note = 24; note < 96; ++note)
      for (int moment = 0; moment < 4; ++moment) {
         Kit kit(sampleRate);
         kit.strike(note);
         if (moment & 1) kit.release(note);   // drums ring on past their note-off
         kit.play(int(0.06 * sampleRate / kBlock) + 3 * moment);
         const size_t cut = kit.now(), before = cut - size_t(0.02 * sampleRate);
         cutOff(kit, c);
         kit.play(int(0.02 * sampleRate / kBlock));
         const float level = kit.level(before, cut), usual = kit.step(before, cut), jump = kit.step(cut, kit.now());
         if (level < 1e-3f) continue;
         ++sounding;
         worst = std::fmax(worst, jump / level);
         // A 5 ms half cosine's steepest step is pi / 2 / (0.005 * rate) of the level.
         CHECK(jump < 1.1f * usual + float(1.6 / (0.005 * sampleRate)) * level,
               "%.0f Hz, note %d: the %s jumps %.4f; its usual step is %.4f", sampleRate, note, name(c), jump, usual);
         CHECK(kit.level(cut + size_t(0.006 * sampleRate), kit.now()) == 0.0f,
               "%.0f Hz, note %d: silent after the %s", sampleRate, note, name(c));
      }
   std::printf("   %.0f Hz, %s: %d cuts, the largest step after one %.4f of the level\n",
               sampleRate, name(c), sounding, worst);
   CHECK(sounding > 100, "enough drums were sounding (%d)", sounding);
}

static void testNextStrike(Cut c) {
   Kit kit(48000.0);
   kit.strike(36);
   kit.play(100);
   const float first = kit.level(0, kit.now());
   cutOff(kit, c);
   const size_t again = kit.now();
   kit.strike(36);
   kit.play(100);
   CHECK(first > 0.01f && kit.level(again + 300, kit.now()) > 0.3f * first,
         "a drum struck right after the %s sounds", name(c));
}

// Only the drums played on the message's channel stop; the others play on, sample for sample.
static void testOtherChannel() {
   const size_t fade = size_t(0.006 * 48000.0);
   for (const int note : { 36, 38, 42, 46, 49 }) {
      Kit both(48000.0), alone(48000.0);
      for (Kit* kit : { &both, &alone }) kit->strike(note, 1);
      both.strike(41, 0);
      for (Kit* kit : { &both, &alone }) kit->play(20);
      both.control(120, 0, 0);
      const size_t cut = both.now();
      for (Kit* kit : { &both, &alone }) kit->play(40);
      bool same = true;
      for (size_t i = cut + fade; i < both.now(); ++i)
         same = same && both.left[i] == alone.left[i] && both.right[i] == alone.right[i];
      CHECK(alone.level(cut + fade, alone.now()) > 0.0f, "note %d on channel 2 is still sounding", note);
      CHECK(same, "All Sound Off on channel 1 leaves note %d on channel 2 alone", note);
   }
}

static void testPedalAndSteal(Cut c) {
   {  // the pedal is still down after the cut, and letting go of it disturbs nothing
      Kit kit(48000.0);
      kit.control(64, 127);
      kit.strike(49);
      kit.release(49);
      kit.play(20);
      cutOff(kit, c);
      kit.play(20);
      const size_t quiet = kit.now();
      kit.control(64, 0);
      kit.play(20);
      CHECK(kit.level(quiet, kit.now()) == 0.0f, "pedal up after the %s stays silent", name(c));
      CHECK(kit.vm->activeCount() == 0, "the %s leaves no voice busy", name(c));
   }
   {  // a drum waiting for a stolen voice to fade must not sound after the cut
      Kit kit(48000.0);
      kit.set(MIDIParamItemVoiceCount, 1);
      kit.strike(49);
      kit.play(20);
      kit.strike(36);
      kit.play(1);
      cutOff(kit, c);
      const size_t cut = kit.now();
      kit.play(100);
      CHECK(kit.level(cut + 300, kit.now()) == 0.0f, "the %s drops a drum waiting for its voice too", name(c));
   }
}

int main() {
   for (const Cut c : { Cut::Reset, Cut::AllSoundOff }) {
      for (const double rate : { 44100.0, 48000.0, 192000.0 }) testCut(c, rate);
      testNextStrike(c);
      testPedalAndSteal(c);
   }
   testOtherChannel();
   if (g_fails == 0) std::printf("ALL PASS\n");
   else              std::printf("%d FAILED\n", g_fails);
   return g_fails ? 1 : 0;
}
