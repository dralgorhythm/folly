// The start page's own words, by the names the firmware uses. The lists themselves come from web/manual/facts.json and content/deck/cards.json, so a new World,
// engine, effect or Starter is on the page at once: with its line from web/manual/words.txt and an empty frame until it has words here and a drawing in draw.mjs.

// World: paper, ink, what it is after, what it does, what it is good for
export const worlds = {
  Fireflies: ["#13263c", "#e8eedd", "Yoshiki Kuramoto's coupled oscillators, 1975",
    "Each one keeps its own pace, and feels the average of all the others. Raise the pull and at some point, quite suddenly, they agree.", "hats, shakers, high bells"],
  Aftershock: ["#33463c", "#f1efe0", "Fusakichi Omori's law of aftershocks, 1894",
    "It listens to another lane. Every hit it hears runs off down a corridor, and what comes back gets closer and quieter, or thins out like real tremors.", "percussion that follows a drum"],
  Sandpile: ["#e9c9a3", "#3c1c17", "Bak, Tang and Wiesenfeld's abelian sandpile, 1987",
    "Most grains do nothing. Then one sets off the ones beside it, and those the next, and you get a fill nobody wrote. It ends on the one.", "percussion and fills"],
  Loom: ["#e6d8bd", "#3a2616", "A weaver's draft",
    "Eight threads, one row of cloth to a step. A twill makes the drums chase each other. A satin scatters them, in loops of five, seven or eight.", "hats, tambourine, hand drums"],
  Constellation: ["#1b2450", "#e6e8f4", "The HYG star catalogue",
    "Real stars, and the bright ones are loud. The zodiac has 12 signs, the nakshatras are 27 and the Chinese lodges 28, so the loop slides against your four.", "bells, plucks, chord stabs"],
  Ringing: ["#d3e2e6", "#22361f", "English change ringing",
    "Neighbours swap places by a rule until every bell has wandered through the row and the tune is home. Left alone, nothing in it is random.", "tuned bells and toms"],
  Tombola: ["#223461", "#f1ead8", "Beads in a hexagon",
    "The box stays still and down moves. A sixth of a turn puts a hexagon back on itself, so lazy beads find a loop, and bouncy ones never do.", "crackle, clicks, small percussion"],
  Traffic: ["#cbd8a8", "#22301c", "Nagel and Schreckenberg's road, 1992",
    "Every driver speeds up, minds the gap, and now and then brakes for no reason. That is enough to make a jam out of nothing, and the jam has a rhythm.", "hats, claps, wood"],
  Owls: ["#2a2029", "#f8ecd8", "Call and response",
    "It keeps quiet while you play. Then the barn owl says your phrase backwards, the long-eared one says it slowly, the tawny one repeats it, and the little one shouts the loud bits twice.", "plucks, bells and wood, answering a drum or a tune"],
};

export const engines = {
  DRUM: "two layers of tone and noise", METAL: "tones that clash", FM: "one tone shaking another", MODAL: "something struck", STRING: "plucked, or blown",
  PRISM: "the big synth", GRAIN: "a cloud of crumbs", SAMPLER: "whatever is on your card",
};
export const echoes = { DIGITAL: "clean", PINGPONG: "side to side", TAPE: "wears out", LORES: "rougher each time", REVERSE: "backwards", PITCH: "climbs, or falls" };
export const rooms = { HALL: "large, smooth", PLATE: "dense, bright", ROOM: "small, close", SPRING: "an old amp", CLOUD: "with an octave above" };

// What a lane can hold on FX
export const laneEffects = {
  DELAY: "its own echo", ROOM: "walls close by", CHORUS: "two of it, drifting", CRUSH: "crumbles", AMP: "loud, in a box",
  PHASER: "a slow sweep", STUTTER: "says it again", RESONATOR: "rings in your key",
};

// What the eight knobs do at each stop down the page, by the names the screen gives them (docs/CONTROLS.md)
export const knobs = {
  COLOUR: { FILTER: "darker, or thinner", RESO: "rings at the edge", ENV: "each hit moves it", "ENV DECAY": "for how long", DRIVE: "warm, then dirty", BITS: "grainy", RATE: "hollow", DRIFT: "each hit a bit off" },
  MIX: { LEVEL: "how loud", PAN: "left, or right", LOW: "low notes", HIGH: "high notes", COMP: "evens out the hits", PUMP: "bows to the kick", DELAY: "how much goes", REVERB: "how much goes" },
  "KNOBS HELD": { FILTER: "darker, or thinner", WIDTH: "mono to wide", LOW: "all the lows", HIGH: "all the highs", COMP: "holds it together", LENGTH: "how long the bow is", "INTO REVERB": "echoes go in too", MAIN: "the volume" },
};

// Four cards that have a drawing, by the names they carry
export const cards = {
  "Wrong Foot": ["foot", "The lane you're on gets seven steps to the bar's sixteen."],
  "Deep Water": ["water", "Closes the filter on every lane."],
  "Music Box": ["machine", "Only the highest lane is left, in a wash of reverb."],
  Trapdoor: ["trap", "Kick and snare fall out for one bar."],
};

// Films (web/film): the line under each lesson's title, in the order to watch them
export const lessons = {
  "play-it": ["The first minute", "Play, tap along, fill, next part."],
  "make-a-beat": ["Make a beat", "Kick, hat and clap from an empty song."],
  "find-a-sound": ["Find a sound", "Try them inside the song, keep one."],
  "give-a-lane-to-a-world": ["Give a lane to a world", "Pick one, turn its knobs, print what you like."],
  "break-and-build": ["Break and build", "ENERGY down, fill, and up to the peak."],
  "an-effect-that-moves": ["Put an effect on a lane", "One on the chords, and a knob that moves by itself."],
  "find-its-place": ["Find its place in the mix", "To the side, further back, and out of the kick's way."],
  "throw-an-echo": ["Throw an echo", "One lane into the delay while you hold a key."],
  "play-a-card": ["Play a card", "One change of rules, and back again."],
  "change-songs": ["Change songs", "On the bar, without stopping."],
};

// The keys in the order they sit, three to a row: name on the page, a few words, and the colour of their part in the first drawing
const play = "#d2603a", page = "#3f7ea6", move = "#8b6aa5", sound = "#4d8a68", hold = "#c24d6b", plain = "#9fb0bb";
export const left = {
  STOP: ["Stop", "", play], PLAY: ["Play", "", play], REC: ["Record", "what you tap", play],
  PRINT: ["Print", "what a lane played becomes steps", move], "LANE UP": ["Lane up", "", move], CLEAR: ["Clear", "hold, turn: a knob goes home", move],
  "FACE BACK": ["Back", "the part before", move], OK: ["OK", "yes, that one", move], "FACE ON": ["On", "the next part, on the bar", move],
  COPY: ["Copy", "a lane", move], "LANE DOWN": ["Lane down", "", move], PASTE: ["Paste", "", move],
  MUTE: ["Mute", "hold, tap lanes", hold], FILL: ["Fill", "hold: it builds. Let go: it lands", hold], TEMP: ["Temp", "hold, turn, let go: all back", hold],
  KNOBS: ["Knobs", "hold and turn: big steps, or a new choice", plain],
};
export const right = {
  PROJECTS: ["Songs", "", page], SOUNDS: ["Sounds", "tried in the song", page], MIX: ["Mix", "your lanes, on a stage", page],
  WORLD: ["World", "", sound], SOURCE: ["Source", "who plays this lane, how fast", sound], STEP: ["Step", "lane keys become steps", sound],
  EXCITE: ["Excite", "what strikes it", sound], BODY: ["Body", "what rings", sound], COLOUR: ["Colour", "filter and grit", sound],
  MOD: ["Movers", "a sound that moves by itself", sound], FX: ["Effects", "three on each lane", sound], DECK: ["Deck", "hold: your cards. Tap: song order too", sound],
  HOME: ["Home", "the ten lanes. Hold: the Grounds", plain], INFO: ["Info", "key and chords", plain], UNDO: ["Undo", "256 back", plain],
  SHIFT: ["Shift", "hold: the screen names every key", plain],
};
