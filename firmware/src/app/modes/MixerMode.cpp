#include "app/modes/MixerMode.h"

#include "app/Ui.h"

namespace app {

static const char* const kPrio[4] = {"LOW", "MID", "HIGH", "KEEP"};

void MixerMode::bindings(Bind b[8]) const {
    auto set = [&](int i, B id, int arg = 0) { b[i].id = id; b[i].arg = (int8_t)arg; };
    if (sub_ == 3) { set(3, B::AutoDeg); set(4, B::CpuLoad); set(5, B::DegradeB); return; }
    for (int i = 0; i < kParts; ++i) set(i, sub_ == 0 ? B::MixLevel : sub_ == 1 ? B::Voices : B::Prio, i);   // a knob for each part, A on T1
    if (sub_ == 0) set(7, B::Master);
    if (sub_ == 1) set(7, B::CostB);
}

bool MixerMode::describe(const Bind& bd, int, Cell& c) {
    const Project& pj = ui_.pj_;
    const int arg = bd.arg;
    switch (bd.id) {
        case B::Prio:
            c.label.add("PRIO ").add(kPartName[arg]); c.value.add(kPrio[pj.parts[arg].priority]);
            c.col = kPartHex[arg]; c.bar = pj.parts[arg].priority / 3.0f;
            return true;
        case B::AutoDeg: c.label.add("AUTO DEGRADE"); c.value.add(ui_.autoDegrade_ ? "ON" : "OFF"); return true;
        case B::CpuLoad: {
            const float load = ui_.autoDegrade_ ? ui_.status_.cpuLoad() : 0.0f;
            c.label.add("CPU LOAD"); c.value.num(jsRound(load * 100)).ch('%'); c.ro = true;
            c.bar = load < 1 ? load : 1; c.warn = load >= 0.85f;
            return true;
        }
        case B::DegradeB: {
            const int lvl = ui_.degradeLevel();
            c.label.add("DEGRADE"); c.value.num(lvl).ch('/').num(ui_.ladder().count); c.ro = true; c.warn = lvl > 0;
            return true;
        }
        case B::MixLevel:
            c.label.add("LEVEL ").add(kPartName[arg]); c.value.num(pj.parts[arg].level);
            c.bar = pj.parts[arg].level / 127.0f; c.col = kPartHex[arg];
            return true;
        case B::Master: c.label.add("MASTER"); c.value.num(pj.master); c.bar = pj.master / 127.0f; return true;
        case B::Voices:
            c.label.add("VOICES ").add(kPartName[arg]); c.value.num(pj.parts[arg].voices);
            c.warn = voiceTotal(pj) > kVoiceBudget; c.col = kPartHex[arg];
            return true;
        case B::CostB: {
            const float total = voiceTotal(pj);
            const int lvl = ui_.degradeLevel();
            c.label.add("COST"); c.value.fixed(total, 1).ch('/').num(kVoiceBudget); c.ro = true;
            c.warn = total > kVoiceBudget; c.bar = total / kVoiceBudget < 1 ? total / kVoiceBudget : 1;
            if (lvl > 0) { c.tag.add("EFF ").fixed(effTotal(pj, ui_.ladder(), lvl), 1); c.costTag = true; }
            return true;
        }
        default: return false;
    }
}

bool MixerMode::apply(const Bind& bd, int d) {
    Project& pj = ui_.pj_;
    const int sg = signOf(d), arg = bd.arg;
    switch (bd.id) {
        case B::Prio: pj.parts[arg].priority = (uint8_t)clampi(pj.parts[arg].priority + sg, 0, 3); return true;
        case B::AutoDeg: ui_.autoDegrade_ = d > 0; ui_.engine_.setAutoDegrade(ui_.autoDegrade_); return true;
        case B::MixLevel: pj.parts[arg].level = (uint8_t)clampi(pj.parts[arg].level + d, 0, 127); return true;
        case B::Master: pj.master = (uint8_t)clampi(pj.master + d, 0, 127); return true;
        case B::Voices: pj.parts[arg].voices = (uint8_t)clampi(pj.parts[arg].voices + sg, 1, ui_.isSamplerPart(arg) ? 8 : 5); return true;
        default: return false;
    }
}

bool MixerMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const Project& pj = ui_.pj_;
    switch (bd.id) {
        case B::Prio: value = pj.parts[bd.arg].priority; lo = 0; hi = 3; return true;
        case B::AutoDeg: value = ui_.autoDegrade_ ? 1 : 0; lo = 0; hi = 1; return true;
        case B::Voices: value = pj.parts[bd.arg].voices; lo = 1; hi = ui_.isSamplerPart(bd.arg) ? 8 : 5; return true;
        default: return false;
    }
}

bool MixerMode::gap(const Bind& bd, float& g) const {
    if (bd.id != B::Prio) return false;
    g = 1.0f / 3.0f;
    return true;
}

// the MIXER key again is the next view; from another mode it only opens the mixer (Ui::pressKey)
bool MixerMode::key(Key k) {
    if (k != Key::Mixer) return false;
    cycleView();
    return true;
}

void MixerMode::cycleView() {
    static const char* const kViews[4] = {"MIXER 1/4: LEVELS", "MIXER 2/4: VOICES", "MIXER 3/4: PRIORITY", "MIXER 4/4: CPU AND DEGRADE"};
    sub_ = (sub_ + 1) % 4;
    ui_.say(kViews[sub_]);
}

}  // namespace app
