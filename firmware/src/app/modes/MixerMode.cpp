#include "app/modes/MixerMode.h"

#include "app/Panel.h"

namespace app {

void MixerMode::bindings(Bind b[8]) const {
    if (sub_ == 3) { setBind(b, 3, AutoDeg); setBind(b, 4, CpuLoad); setBind(b, 5, DegradeB); return; }
    for (int i = 0; i < kSounds; ++i) setBind(b, i, sub_ == 0 ? BD::PartLevel : sub_ == 1 ? BD::PartVoices : BD::PartPrio, i);   // a knob for each part, A on T1
    if (sub_ == 0) setBind(b, 7, BD::Master);
    if (sub_ == 1) setBind(b, 7, CostB);
}

bool MixerMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    switch (bd.id) {
        case AutoDeg: c.label.add("AUTO DEGRADE"); c.value.add(p_.autoDegrade_ ? "ON" : "OFF"); return true;
        case CpuLoad: {
            const float load = p_.autoDegrade_ ? p_.status().cpuLoad() : 0.0f;
            c.label.add("CPU LOAD"); c.value.num(jsRound(load * 100)).ch('%'); c.ro = true;
            c.bar = load < 1 ? load : 1; c.warn = load >= 0.85f;
            return true;
        }
        case DegradeB: {
            const int lvl = p_.degradeLevel();
            c.label.add("DEGRADE"); c.value.num(lvl).ch('/').num(p_.ladder().count); c.ro = true; c.warn = lvl > 0;
            return true;
        }
        case CostB: {
            const float total = voiceTotal(pj);
            const int lvl = p_.degradeLevel();
            c.label.add("COST"); c.value.fixed(total, 1).ch('/').num(kVoiceBudget); c.ro = true;
            c.warn = total > kVoiceBudget; c.bar = total / kVoiceBudget < 1 ? total / kVoiceBudget : 1;
            if (lvl > 0) { c.tag.add("EFF ").fixed(effTotal(pj, p_.ladder(), lvl), 1); c.costTag = true; }
            return true;
        }
        default: return false;
    }
}

bool MixerMode::apply(const Bind& bd, int d) {
    switch (bd.id) {
        case AutoDeg: p_.autoDegrade_ = d > 0; p_.engine().setAutoDegrade(p_.autoDegrade_); return true;
        default: return false;
    }
}

bool MixerMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    switch (bd.id) {
        case AutoDeg: value = p_.autoDegrade_ ? 1 : 0; lo = 0; hi = 1; return true;
        default: return false;
    }
}

// The bar describe() sets on the CPU LOAD / COST read-outs, without building the cell (Ui::knobPlace). Must track describe() above.
float MixerMode::bar(const Bind& bd) const {
    switch (bd.id) {
        case CpuLoad: { const float load = p_.autoDegrade_ ? p_.status().cpuLoad() : 0.0f; return load < 1 ? load : 1; }
        case CostB: { const float total = voiceTotal(p_.project()); return total / kVoiceBudget < 1 ? total / kVoiceBudget : 1; }
        default: return -1.0f;
    }
}

// the MIXER key again is the next view; from another mode it only opens the mixer (Panel::pressKey)
bool MixerMode::key(Key k) {
    if (k != Key::Mixer) return false;
    cycleView();
    return true;
}

void MixerMode::cycleView() {
    static const char* const kViews[4] = {"MIXER 1/4: LEVELS", "MIXER 2/4: VOICES", "MIXER 3/4: PRIORITY", "MIXER 4/4: CPU AND DEGRADE"};
    sub_ = (sub_ + 1) % 4;
    p_.say(kViews[sub_]);
}

}  // namespace app
