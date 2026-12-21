# Inspiration and external sources

The instruments and firmwares Nemesis learns from, and **what each one teaches that
runs fast on our board**: STM32H723 at 550 MHz, 44.1 kHz, a 70% render budget, RAM_D1
nearly full, a slow parallel LCD bus. This is the canonical list of outside influences.
It names a technique and where it would land in Nemesis; the design itself lives in the
doc it points to. `research/layered-architecture.md` is the layered-architecture plan in
the project's shared research folder, not in this repo. Retrieved 2026-12-18 (the EP-133 and Love Hultén rows 2026-12-19). Anything marked *unverified* is from memory or a
secondary source.

## The philosophy, in one paragraph

Nemesis is **custom firmware in the modular tradition**: small, sharp DSP blocks with
fixed caps, patched into a playable whole, shipped as source anyone can fork. We take
the **contract** discipline of Korg's logue SDK (every unit declares its size, memory
and parameters up front), the **building blocks** of Mutable Instruments as Aodyo's
Anyma Phi reinterprets them (open eurorack DSP recomposed into a semi-modular slot
graph), the **community-firmware** culture of Phazerville and the Deluge, and the
**panel grammar** of Hydrasynth, Elektron, Torso and Teenage Engineering, and the
**audiovisual play** of Love Hultén. The filter on
all of it: a borrowed idea ships only when it fits the budget and carries a DWT number
(`AGENTS.md`, non-negotiable 4).

## What each source teaches

### Korg logue SDK: the unit contract on our own silicon

The NTS-1 mkII runs logue units on an **STM32H725**, the same Cortex-M7 family as our
H723. So its limits are a working reference for ours, not an analogy.

- **Per-tier size and memory caps, declared up front.** osc 48 KB code+RAM; modfx
  16 KB + 256 KB external; delfx and revfx 24 KB + 3 MB external each. External (SDRAM)
  memory is allocated through a runtime hook **in `unit_init` only**, never while
  rendering. Lands in: the `static_assert` budget per tier in
  `research/layered-architecture.md` step 8, and the pre-reserved FX arenas of step 7.
- **One small lifecycle.** `unit_init/teardown/reset/resume/suspend`, then
  `unit_render(in, out, frames)` with float buffers, plus `note_on/off`, `set_tempo`,
  and a 4 PPQN tick. `suspend` comes before a swap and `reset` must not reset params,
  and a delay line is "set to be cleared" rather than cleared in one go. That is the
  shape for our FX-slot swap (fade, then clear over several blocks).
- **Typed parameter descriptors.** Each param carries min/max/default and a display type
  (percent, dB, Hz, cents, enum, dry/wet, pan, MIDI note…). The device formats the value
  itself. This matches our descriptor tables (`PageDef`, the param tables generated into
  `web/www/preset-schema.js`). Borrow the display-type enum when plugins arrive.
- **Cheap math done one way.** `osc_api.h` keeps a 129-entry **half-wave** sine table
  and mirrors it, and keeps band-limited saw tables for 7 note ranges, crossfaded by
  `osc_bl2_sawf`. `utils/float_math.h` adapts Paul Mineiro's FastFloat (`fasterpow2f`,
  `fastertanhf`, `fasterlog2f`…). Our `lean/LeanDsp.h` polynomials are already more
  accurate. Take the **mirrored half-table** (it halves the bytes a DTCM table costs)
  and the per-range band-limited tables for any new wavetable source.
- **Compiler guard rails.** Units build `-Os -fsingle-precision-constant` with
  `-mfpu=fpv4-sp-d16`. That is a single-precision FPU setting on an M7, so a stray
  `double` falls to soft-float instead of passing silently. It is relevant to the
  `double-promotion` disagreement recorded in `docs/HARDWARE_AUDIT.md`.
- **Idea worth a spike (not a decision): a static logue shim.** Many open-source logue
  units are BSD or MIT. A thin adapter that implements the `unit_*` API over our slot
  contract would let them **compile into** Nemesis, with no dynamic loading (that stays
  ruled out). The catch: units assume 48 kHz (`k_samplerate`), and we run at 44.1. We
  already solved the same problem for Plaits with host-rate pitch compensation
  (`MacroOscillator::noteForHz`), but a time-domain unit (delay times, LFO rates) would
  need its constants rescaled per unit.

### Mutable Instruments: the building blocks (in the tree, host only)

Plaits and stmlib are vendored (`tests/ref/dsp/thirdparty/plaits`, MIT, pinned in
`PROVENANCE.md`). They ran as CATHODE's Macro oscillator until #368 and are now part of the
translator's reference only; nothing on the board or the web links them. The techniques worth spreading beyond that seam:

- **Small fixed blocks with interpolated params.** Plaits renders `kBlockSize = 12`
  samples (max 24) at 48 kHz, and `stmlib::ParameterInterpolator` ramps every
  control-rate value across the block. Our lean voice does the same at `kCtl = 16`.
  Keep it the rule for every new tier.
- **One shared scratch arena per voice.** Every Plaits engine allocates its buffers from
  one `BufferAllocator` at init. Only one engine is live per voice, so the voice owns
  `max(engine)` bytes, not `sum(engine)`. This is the pattern for typed FX slots and for
  engine layer B.
- **An engine registry with explicit indices.** Engines register in a fixed order and are
  selected by index. That order is the preset format, and our roster gating at the
  wrapper already depends on it.
- **To mine next (sources in `pichenettes/eurorack`):** Rings' modal resonator (a bank of
  SVF modes run in batches) and Elements' exciter → resonator split, as a candidate cheap
  **layer B body**. Clouds' granular buffer, for the grain source (layered-architecture
  step 6). Each needs a DWT number at 44.1 kHz before adoption.

### Aodyo Anyma Phi: Mutable Instruments, reinterpreted as a semi-modular slot graph

Anyma Phi's manual credits "code adapted from Mutable Instruments' Eurorack modules made
by Emilie Gillet", Matthias Puech's Parasites changes, Paul Mineiro's fast power-of-two,
and the Heatshrink compression library. It shows what to **build from** those blocks:

- **Fixed caps everywhere.** 3 oscillator slots (40+ types, including wind, string and
  modal models), 5 FX slots on 2 serial buses plus a reverb, 16 modulators (40+ types,
  including Euclidean and hexadecimal sequencers, logic, physics, chaos), 32 mapping
  slots, 200 patches per bank. Every cap is a memory budget you can see.
- **Spend CPU on depth, not polyphony.** It is monophonic with up to 3-note paraphony.
  That is the honest trade we make with engine layer B, which the degrade ladder sheds
  first.
- **Macros named by sound stage.** Its matrix groups controls as Excite, Vibrate,
  Diffuse, Global and Animate. That is a semiotic grouping, not a telemetry one, and it
  maps straight onto the Voice Body canvas (`viewport-redesign` skill).
- **Modulators as a slot pool, not fixed LFO/ENV.** The pool includes rhythm generators,
  the same idea as our two rhythm layers per lane.
- **Heatshrink** (LZSS with a very small RAM footprint) is a fit for compressing presets and
  assets on SD if card I/O or flash ever becomes the limit. Its processor and sample
  rate are not published.

### Phazerville (Ornament & Crime): community firmware that fits in a small flash

- **Two rates, split per applet.** `Controller()` runs in the core ISR at **16.666 kHz**
  (`OC_CORE_ISR_FREQ`), and `View()` runs at display rate. That is our audio-tier vs
  view-plane split.
- **A per-applet I/O snapshot.** Applets read `HS::IOFrame`, filled once per tick, rather
  than hardware. That is the same move as our `UiFrameState`.
- **64 bits of state per applet.** `OnDataRequest()` / `OnDataReceive(uint64_t)` pack an
  applet's whole preset into one word. That makes presets tiny and the format stable.
  Our rhythm generator contract (state ≤64 B) is the looser version.
- **Compile-time configuration to fit flash.** `hemisphere_config.h` and `OC_options.h`
  select applets, and prebuilt flavors ship because "they don't all fit in one .hex".
  That is our `DBOY_PLUGIN_*` plan. The registry shape (`AppletRegistry.h`) is already
  analysed in `research/layered-architecture.md`.

### Hydrasynth: panel grammar and cheap oscillator "mutators"

- **Module buttons laid out in signal-flow order**, and routing by holding a source and
  pressing a destination. That is the routing model in `research/layered-architecture.md`
  (top knobs = parameter, bottom = depth).
- **Mutators are cheap stages on a wavetable oscillator:** linear FM with feedback up to
  150%, sync with a fractional ratio, three PWM/warp variants, WaveStack, Harmonic. There
  are two per oscillator, in series before the mixer. WaveScan morphs up to 8 of its 219
  single-cycle waves. Most are phase or shape transforms that cost a few cycles per
  sample, so they fit as **typed stages in the template-fused voice kernel**
  (layered-architecture step 2). They are not new oscillators.

### Other custom-firmware ecosystems

- **Deluge community firmware** (Synthstrom open-sourced it in 2023; release 1.0 shipped
  about six months later): proof that a hardware groovebox can be run by its community.
  It added Grain FX, wavefolding, a master compressor and new views. The per-window
  modulation technique is already cited in the layered doc.
- **Rebel Technology OWL / OpenWare:** patches in C++, Faust, Pure Data (Heavy), Max gen~
  or SOUL, compiled to one binary per platform. On the Cortex-M7 OWL3 it is linked
  against D1 memory with an 80 or 512 KB cap. The useful bit for us is **Faust → C++
  for prototyping DSP in the WASM build**, then porting the winner by hand.
- **Electro-Smith Daisy / DaisySP:** STM32H750, so the same family. DaisySP is an
  MIT-licensed block DSP library, and its forum is a record of SDRAM and DMA pitfalls on
  the H7. Check it before solving an H7 audio-DMA problem from scratch.

### Multi-FX pedals: HX Stomp, Zoom MS-70CDR, Alexander Syntax Error

How a small box runs many effects and stays playable (borrow note: `research/effects-multifx-borrow.md`).
- **HX Stomp** greys out a model the DSP cannot fit, and its snapshots recall block on/off and values. We
  borrow the greying for the SLOTS face; our Grounds already act as snapshots. Its MIDI map (PC preset, CC69
  snapshot, 0-63/64-127 bypass) is the draft for DIN control of the effects (#400).
- **Zoom MS-70CDR** opens an effect's page from its knob. On the FX desk, OK opens the SLOTS row of the knob
  turned last (one level, design 11). We do not borrow its free effect order: one hand needs a fixed chain.
- **Syntax Error** gives every mode the same post stage and a latch (TOGG) beside the hold. That is our
  shared knobs across models and THROW's latch (a lane key pressed twice while FX is held).

### Design language: Elektron, Torso, Teenage Engineering, Korg, Love Hultén

These shape the **UI**, not the DSP. The principles are in the
`viewport-redesign` skill and `docs/UI_CONCEPT.md`.

- **Elektron:** parameter locks and trig conditions (sequencer-first sound design).
  Our P-lock inversion and ghost silhouettes come from here.
- **Torso T-1:** Euclidean pulses/steps per track, with pitch, voicing, phrase and style
  layered on top. Knobs double as buttons, and a Temp button reverts changes when
  released. That is the model for the Radial Euclidean Constellation and a momentary
  "audition then revert" gesture.
- **Teenage Engineering OP-1:** one cheap, legible graphic per engine instead of numbers.
  That is the "semiotic shapes over telemetry" principle.
- **Korg (logue family):** one shared 8-knob grammar that every user unit inherits. That
  is why a plugin owns the canvas plane only.
- **Teenage Engineering EP-133 K.O. II:** twelve **punch-in effects** that are held, not
  switched: hold FX, press a pad, and the effect lasts as long as the hold (several can be
  held at once). **Commit** duplicates the current scene and moves into the copy, so an
  experiment never overwrites what worked. One fader per group takes one assignment. That
  is the model for a momentary "hold, twist, release to revert" gesture, for keeping a
  good accident with one press, and for four groups as the panel's unit of thought.
- **Love Hultén:** one-off audiovisual instruments (Doodlestation, Desert Songs, Sebastian)
  where **the picture is driven by the notes**, a custom MIDI visualizer per piece, and
  where the pieces "still have to work" as instruments and not only as sculpture. His
  Desert Songs turns the electrical signals of cacti into MIDI, "true organic randomness".
  That is the tone for the rhythm worlds: a small living system you can watch, drawn with
  character, that is still a playable source. Take the idea, not the cost: our canvas
  redraws only what moved (`viewport-redesign` skill).

## Rules for borrowing

1. **Licence first.** Nemesis is GPL-3.0+. MIT, BSD and GPL-3 code can come in. Add a
   row to `THIRD_PARTY_NOTICES.md` and a `PROVENANCE.md` with the pinned commit, as for
   Plaits. Ideas and APIs are not code: re-implementing a technique needs no row.
2. **Rate check.** Most of these sources assume 48 kHz. Any constant in samples or Hz
   is rescaled, or the unit gets a per-rate golden test.
3. **Number first.** DWT cycles per sample on the board, or a host bench marked as an
   estimate (`embedded-perf`). An idea with no number stays in this doc.
4. **Static, not dynamic.** Everything is compiled in. A plugin is a build flag, never a
   loaded binary (see `research/layered-architecture.md` for why).

## Sources

- Korg logue SDK: [repo](https://github.com/korginc/logue-sdk) (BSD-3-Clause),
  [docs and unit index](https://korginc.github.io/logue-sdk/),
  [NTS-1 mkII platform README](https://raw.githubusercontent.com/korginc/logue-sdk/master/platform/nts-1_mkii/README.md)
  (CPU, slot table, callbacks, runtime descriptor),
  [`osc_api.h`](https://raw.githubusercontent.com/korginc/logue-sdk/master/platform/nts-1_mkii/common/osc_api.h),
  [`float_math.h`](https://raw.githubusercontent.com/korginc/logue-sdk/master/platform/nts-1_mkii/common/utils/float_math.h).
- Mutable Instruments: [pichenettes/eurorack](https://github.com/pichenettes/eurorack)
  (Plaits, Rings, Elements, Clouds); vendored pin in
  `tests/ref/dsp/thirdparty/plaits/PROVENANCE.md`.
- Aodyo Anyma Phi: [product page](https://aodyo.com/anyma-phi),
  [manual PDF](https://downloads.aodyo.com/anymaphi/anymaphi-manual.pdf) (caps on pp. 15,
  24-31; credits on p. 96).
- Phazerville: [djphazer/O_C-Phazerville](https://github.com/djphazer/O_C-Phazerville)
  (`software/src/HemisphereApplet.h`, `OC_config.h`, README).
- Hydrasynth: [Perfect Circuit in-depth](https://www.perfectcircuit.com/signal/asm-hydrasynth-in-depth),
  [Sound On Sound review](https://www.soundonsound.com/reviews/asm-hydrasynth); manual
  as cited in `research/layered-architecture.md`.
- Deluge: [SynthstromAudible/DelugeFirmware](https://synthstromaudible.github.io/DelugeFirmware),
  [CDM on community firmware 1.0](https://cdm.link/2023/12/deluge-community-firmware-is-here/).
- OWL: [RebelTechnology/OwlProgram](https://github.com/RebelTechnology/OwlProgram).
- Daisy: [Electro-Smith forum, software development](https://forum.electro-smith.com/c/software-development/15).
- Multi-FX pedals: [HX Stomp owner's manual](https://www.fullcompass.com/common/files/59569-HXStompUserGuide.pdf),
  [MS-70CDR+ operation manual](https://zoomcorp.com/manuals/ms-70cdrplus-en/),
  [Syntax Error 2 manual v1.01](https://static1.squarespace.com/static/54a5d748e4b034981b4a71c8/t/61c8ecf741e13560a8ec3e71/1640557815606/Syntax+Error+2+Manual+Web+101.pdf).
- Torso T-1: [Perfect Circuit overview](https://www.perfectcircuit.com/signal/torso-t-1).
- Elektron: [Digitakt II manual](https://www.analoguehaven.com/elektron/digitakt-ii/manual.pdf).
- Teenage Engineering: [OP-1 product page](https://teenage.engineering/products/op-1),
  [EP-133 K.O. II guide](https://teenage.engineering/guides/ep-133),
  [Sound On Sound review](https://www.soundonsound.com/reviews/teenage-engineering-ep-133-ko-ii)
  (punch-in effects, commit, fader, groups).
- Love Hultén: [designboom interview, 2024](https://www.designboom.com/design/love-hulten-woodworking-electronics-audiovisual-synths-interview-04-26-2024/)
  (the quotes, Desert Songs, Sebastian),
  [Engadget on the Doodlestation, 2022](https://www.engadget.com/love-hulten-rainbow-puke-synth-doodlestation-155515977.html).
- Project research (outside the repo): `research/layered-architecture.md` in the project
  files, the canonical plan this doc feeds.
