// The start page's own words, by the names the firmware uses. The lists themselves come from web/manual/facts.json and content/deck/cards.json, so a new World,
// engine, effect or Starter is on the page at once: with its line from web/manual/words.txt and an empty frame until it has words here and a drawing in draw.mjs.

// World: paper, ink, what it is after, what it does, what it is good for
export const worlds = {
  Fireflies: ["#13263c", "#e8eedd", "Yoshiki Kuramoto's coupled oscillators, 1975",
    "Each keeps its own pace and feels the others. Raise the pull, and quite suddenly they agree.", "hats, shakers, high bells"],
  Aftershock: ["#33463c", "#f1efe0", "Fusakichi Omori's law of aftershocks, 1894",
    "It listens to another lane. Every hit runs off down a corridor, and comes back closer and quieter.", "percussion that follows a drum"],
  Sandpile: ["#e9c9a3", "#3c1c17", "Bak, Tang and Wiesenfeld's sandpile, 1987",
    "Most grains do nothing. Then one topples the next, and you get a fill nobody wrote.", "percussion and fills"],
  Loom: ["#e6d8bd", "#3a2616", "A weaver's draft",
    "A row of cloth to a step. A twill makes the drums chase each other, and a satin scatters them.", "hats, tambourine, hand drums"],
  Constellation: ["#1b2450", "#e6e8f4", "The HYG star catalogue",
    "Real stars, and the bright ones are loud. The loop slides against your four.", "bells, plucks, chord stabs"],
  Ringing: ["#d3e2e6", "#22361f", "English change ringing",
    "Neighbours swap places by a rule until the tune comes home. Left alone, nothing in it is random.", "tuned bells and toms"],
  Tombola: ["#223461", "#f1ead8", "Beads in a hexagon",
    "The box stays still and down moves. Lazy beads find a loop, and bouncy ones never do.", "crackle, clicks, small percussion"],
  Traffic: ["#cbd8a8", "#22301c", "Nagel and Schreckenberg's road, 1992",
    "Drivers mind the gap, and now and then one brakes for no reason. The jam has a rhythm.", "hats, claps, wood"],
  Owls: ["#2a2029", "#f8ecd8", "Call and response",
    "They keep quiet while you play. Then each one answers in its own way.", "plucks, bells and wood"],
  Switchyard: ["#7a3b2e", "#f8e9cf", "A tram depot, and the chopped break",
    "Every tram is a beat you wrote. They swap doors, and your own drums come out in another order.", "kicks, snares, hats and whole breaks"],
};

export const engines = {
  DRUM: "tone and noise", METAL: "clashing tones", FM: "tone on tone", MODAL: "bars and bells", STRING: "plucked, blown",
  BOW: "drawn, held",  PRISM: "the big synth", GRAIN: "a crumb cloud", SAMPLER: "any recording",
};
export const echoes = { DIGITAL: "clean", PINGPONG: "side to side", TAPE: "wears out", LORES: "rougher", REVERSE: "backwards", PITCH: "climbs or falls" };
export const rooms = { HALL: "large, smooth", PLATE: "dense, bright", ROOM: "small, close", SPRING: "an old amp", CLOUD: "an octave up" };

// What a lane can hold on FX
export const laneEffects = {
  DELAY: "its own echo", ROOM: "close walls", CHORUS: "drifts, or combs", CRUSH: "crumbles", AMP: "loud, in a box",
  PHASER: "a slow sweep", STUTTER: "says it again", RESONATOR: "rings in key", "BAD LINE": "drops out", ICE: "cracks far off", LAMP: "goes round", CREASE: "folds up", SINGER: "sings along",
};

// The pages whose eight knobs are on the page: the screen between them, or none (the names are docs/CONTROLS.md's: a face, or a page and its face)
export const knobs = { COLOUR: "colour", MIX: "mix_demo", "WHOLE MIX/MIX": "" };   // (and web/film/page-NAME.film moves it)

// Four cards that have a drawing, by the names they carry
export const cards = {
  "Wrong Foot": ["foot", "This lane gets seven steps to the bar's sixteen."],
  "Deep Water": ["water", "Closes the filter on every lane."],
  "Music Box": ["machine", "Only the highest lane, in a wash of reverb."],
  Trapdoor: ["trap", "Kick and snare fall out for one bar."],
};

// Six Starters to hear on the page (web/film/song-NAME.film), and why each is there. Not those the Worlds already play
export const songs = {
  "Mirror Ball": "For dancing. Four on the floor, a slapped bass and a tune on top.",
  "Last Carousel": "For a tune. A music box that nobody remembered to switch off.",
  "Long Cable": "For space. Slow dub, with effects on most of its lanes.",
  "Second Hand": "For cutting up. Strings and piano records, already in pieces.",
  "Loud Mouth": "For a voice. A garage band that leaves the middle to you.",
  "Market Day": "For getting lost. Four worlds play it at once.",
};

// Films (web/film): the line under each lesson's title and its chapter in the manual, in the order to watch them
export const lessons = {
  "play-it": ["The first minute", "Play, tap along, fill.", "play"],
  "make-a-beat": ["Make a beat", "Kick, hat and clap.", "first"],
  "find-a-sound": ["Find a sound", "Try them in the song.", "sounds"],
  "give-a-lane-to-a-world": ["Add a world", "Print what you like.", "worlds"],
  "play-the-band": ["Play the band", "All ten, or one.", "home"],
  "break-and-build": ["Break and build", "ENERGY down, then up.", "energy"],
  "an-effect-that-moves": ["Add an effect", "And let its knob move.", "fx"],
  "find-its-place": ["Place it in the mix", "To the side, further back.", "mix"],
  "throw-an-echo": ["Throw an echo", "While you hold a key.", "fx"],
  "play-a-card": ["Play a card", "One rule, and back again.", "perform"],
  "change-songs": ["Change songs", "Without stopping.", "projects"],
};

// The keys in the order they sit, three to a row: name on the page, a few words, and the colour of their part in the first drawing
const play = "#d2603a", page = "#3f7ea6", move = "#8b6aa5", sound = "#4d8a68", hold = "#c24d6b", plain = "#9fb0bb";
export const left = {
  STOP: ["Stop", "", play], PLAY: ["Play", "", play], REC: ["Record", "what you tap", play],
  PRINT: ["Print", "into steps", move], "LANE UP": ["Lane up", "", move], CLEAR: ["Clear", "empty, reset", move],
  "FACE BACK": ["Back", "part before", move], OK: ["OK", "yes", move], "FACE ON": ["On", "next part", move],
  COPY: ["Copy", "", move], "LANE DOWN": ["Lane down", "", move], PASTE: ["Paste", "", move],
  MUTE: ["Mute", "a lane rests", hold], FILL: ["Fill", "the band climbs", hold], TEMP: ["Temp", "try, then let go", hold],
  KNOBS: ["Knobs", "eight more", plain],
};
export const right = {
  PROJECTS: ["Songs", "", page], SOUNDS: ["Sounds", "", page], HAND: ["Hand", "your cards", page],
  WORLD: ["World", "what plays it", sound], NOTES: ["Notes", "which notes", sound], STEPS: ["Steps", "when it plays", sound],
  EXCITE: ["Excite", "what strikes it", sound], BODY: ["Body", "what rings", sound], COLOUR: ["Colour", "filter, grit", sound],
  MOD: ["Movers", "LFOs", sound], FX: ["Effects", "three a lane", sound], MIX: ["Mix", "its place", sound],
  HOME: ["Home", "the ten lanes", plain], HARMONY: ["Harmony", "key, chords", plain], UNDO: ["Undo", "256 back", plain],
  SHIFT: ["Shift", "all ten lanes", plain],
};
