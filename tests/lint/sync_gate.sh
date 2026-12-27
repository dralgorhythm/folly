#!/usr/bin/env bash
# SYNC OUT goes straight to the processor: a mono plug joins its ring (PA12) to its sleeve (PA11), and one of them high would drive into the other (#2126;
# docs/HARDWARE_AUDIT.md, Sync). So gpio.c sets both low at the start, and no other file touches either.
cd "$(dirname "$0")/../.."
bad=0
hits=$(grep -rnE 'SYNC_OUT_(GATE|GND)' firmware/src firmware/platform/Src --include='*.c' --include='*.cpp' --include='*.h' | grep -v 'platform/Src/gpio.c')
if [ -n "$hits" ]; then printf '%s\n' "$hits"; echo "SYNC OUT's ring and sleeve stay low: a mono plug joins them"; bad=1; fi
gpio=firmware/platform/Src/gpio.c
if ! grep -q 'HAL_GPIO_WritePin(GPIOA, SYNC_OUT_PULSE_Pin|SYNC_OUT_GND_Pin|SYNC_OUT_GATE_Pin, GPIO_PIN_RESET);' $gpio || [ "$(grep -cE 'SYNC_OUT_(GATE|GND)' $gpio)" != 3 ]; then
    grep -nE 'SYNC_OUT_(GATE|GND)' $gpio; echo "gpio.c sets SYNC OUT's ring and sleeve low, once, and nothing else"; bad=1; fi
[ $bad = 0 ] && echo "sync_gate: SYNC OUT's ring and sleeve stay low"
exit $bad
