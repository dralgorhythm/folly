"use strict";
// Made by tools/gen_web_state.cpp from web/src/WebState.def: do not edit.
// What wb_state (web_api.cpp) hands the page: how many values, and their names.
const STATE = 16;
const readState = (a) => ({ mode: a[0], lane: a[1], page: a[2], playing: a[3], master: a[4], bpm: a[5], knob: a.slice(6, 14), projSub: a[14], exportKind: a[15] });
