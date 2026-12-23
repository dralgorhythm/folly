# Inspiration and external sources

The instruments and firmwares Folly learns from, what we took from each, and what is still there to take. The design itself is in `docs/DESIGN.md` and
the pages it names. Links read 2026-12-18 and 19.

Folly is custom firmware in the modular tradition: small DSP blocks with fixed caps, patched into a playable whole, shipped as source anyone can fork.
The contract discipline is Korg's, the building blocks Mutable Instruments', the community culture Phazerville's and the Deluge's, the panel grammar
Hydrasynth's, Elektron's, Torso's and Teenage Engineering's, and the audiovisual play Love Hultén's.

## Firmware and DSP

| Source | What it taught us, and where that is | Still there to take |
|---|---|---|
| **Korg logue SDK** ([repo](https://github.com/korginc/logue-sdk), BSD-3; [docs](https://korginc.github.io/logue-sdk/)). The NTS-1 mkII is an STM32H725, our chip's sibling, so [its limits](https://raw.githubusercontent.com/korginc/logue-sdk/master/platform/nts-1_mkii/README.md) are a working reference | Every unit declares its size, memory and parameters up front, and takes external memory in `init` only (`engines/Engine.h`, `core/Capacity.h`). A delay line is cleared over several blocks, never in one go (the lane effects' line) | Parameters that name their display type, for units made by others. A thin adapter that compiles open logue units in: they assume 48 kHz, so times and rates need rescaling per unit |
| **Mutable Instruments** ([pichenettes/eurorack](https://github.com/pichenettes/eurorack), MIT) | Small blocks with interpolated parameters; one scratch arena per voice, as big as the largest engine and not their sum; a registry of engines. Plaits itself is only in the host's reference (`tests/ref/dsp/thirdparty/plaits`) | Rings' and Elements' exciter and resonator pairs beside our Modal engine; Clouds' buffer beside Grain |
| **Aodyo Anyma Phi** ([product](https://aodyo.com/anyma-phi), [manual](https://downloads.aodyo.com/anymaphi/anymaphi-manual.pdf), caps on pp. 15, 24-31) | Every cap is a memory budget you can see. Modulators are a pool of slots, rhythm among them, and not a fixed LFO and envelope (our movers and listens) | Heatshrink, a compressor with a very small footprint, if flash or the card ever becomes the limit |
| **Phazerville**, Ornament & Crime ([repo](https://github.com/djphazer/O_C-Phazerville)) | Two rates: sound in the interrupt, pictures beside it from a snapshot. A unit's whole state in a few bytes (`cap::kWorldBytes`) | |
| **Deluge community firmware** ([repo](https://synthstromaudible.github.io/DelugeFirmware), [1.0](https://cdm.link/2023/12/deluge-community-firmware-is-here/)) | A hardware groovebox can be run by its community | |
| **OWL** ([OwlProgram](https://github.com/RebelTechnology/OwlProgram)) | | Faust to C++, to try DSP in the browser build before writing the winner by hand |
| **Daisy** ([forum](https://forum.electro-smith.com/c/software-development/15)), an STM32H750 | | Its forum is a record of SDRAM and DMA traps on this family: look there before solving one from scratch |

## Panels and play

| Source | What it taught us, and where that is |
|---|---|
| **Hydrasynth** ([in depth](https://www.perfectcircuit.com/signal/asm-hydrasynth-in-depth), [review](https://www.soundonsound.com/reviews/asm-hydrasynth)) | Keys laid out in signal order. Cheap stages that bend an oscillator's phase or shape, instead of new oscillators (PRISM's SHAPE, TIMBRE and MORPH) |
| **Elektron** ([Digitakt II manual](https://www.analoguehaven.com/elektron/digitakt-ii/manual.pdf)) | A value locked to a step, and conditions on a hit |
| **Torso T-1** ([overview](https://www.perfectcircuit.com/signal/torso-t-1)) | Euclidean rhythm with phrase and pitch layered on it; TEMP, which gives a change back when it is let go |
| **Teenage Engineering OP-1** ([product](https://teenage.engineering/products/op-1)) | One legible picture per engine instead of numbers |
| **EP-133 K.O. II** ([guide](https://teenage.engineering/guides/ep-133), [review](https://www.soundonsound.com/reviews/teenage-engineering-ep-133-ko-ii)) | Effects that are held and not switched. A good accident kept with one press, in a copy, so nothing that worked is written over |
| **HX Stomp** ([manual](https://www.fullcompass.com/common/files/59569-HXStompUserGuide.pdf)) | Snapshots that recall what is on and at which value (our Grounds). Its MIDI map is the draft for effects over DIN (#400) |
| **Zoom MS-70CDR** ([manual](https://zoomcorp.com/manuals/ms-70cdrplus-en/)) | A few effects in any order, each on a page of its own (FX, a lane's three slots) |
| **Alexander Syntax Error** ([manual](https://static1.squarespace.com/static/54a5d748e4b034981b4a71c8/t/61c8ecf741e13560a8ec3e71/1640557815606/Syntax+Error+2+Manual+Web+101.pdf)) | The same knobs after every mode, and a latch beside the hold |
| **Love Hultén** ([interview](https://www.designboom.com/design/love-hulten-woodworking-electronics-audiovisual-synths-interview-04-26-2024/), [Doodlestation](https://www.engadget.com/love-hulten-rainbow-puke-synth-doodlestation-155515977.html)) | The picture is driven by the notes, and the piece still has to work as an instrument. That is the tone of the Worlds: a small living system you can watch and play |

## Rules for borrowing

1. **Licence first.** Folly is GPL-3.0 or later: MIT, BSD and GPL-3 code can come in, with a row in `THIRD_PARTY_NOTICES.md` and the commit it came from.
   Re-implementing an idea needs no row.
2. **Rate check.** Most sources assume 48 kHz and we run at 44.1. Rescale every constant in samples or Hz.
3. **Number first.** Instructions from the ARM build or cycles from the board (`embedded-perf`). An idea with no number stays here.
4. **Compiled in.** A unit is a file and a registry row, never a binary loaded at run time.
