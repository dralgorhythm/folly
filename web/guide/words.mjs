// The start page's own words, by the names the firmware uses. The lists themselves come from web/manual/facts.json and content/deck/cards.json, so a new World,
// engine, effect or Starter is on the page at once: with its line from web/manual/words.txt and an empty frame until it has words here and a drawing in draw.mjs.

// World: paper, ink, what it is after, what it does, what it is good for
export const worlds = {
  Fireflies: ["#13263c", "#e8eedd", "Yoshiki Kuramoto's coupled oscillators, 1975",
    "Each one blinks at its own pace and gets pulled along by the others. Turn the pull up far enough and they all blink together.", "hats, shakers, high bells"],
  Aftershock: ["#33463c", "#f1efe0", "Fusakichi Omori's law of aftershocks, 1894",
    "It listens to another lane. Every hit there sets off a run of answers that die away.", "percussion that follows a drum"],
  Sandpile: ["#e9c9a3", "#3c1c17", "Bak, Tang and Wiesenfeld's sandpile, 1987",
    "Most grains just land. Every so often one sets off a slide, and the slide plays as a fill.", "percussion and fills"],
  Loom: ["#e6d8bd", "#3a2616", "A weaver's draft",
    "Each step is a row of cloth. A twill weave makes the drums chase each other. A satin weave scatters them.", "hats, tambourine, hand drums"],
  Constellation: ["#1b2450", "#e6e8f4", "The HYG star catalogue",
    "These are real stars, and the brighter ones play louder. The loop has its own length, so it drifts against your 4/4.", "bells, plucks, chord stabs"],
  Ringing: ["#d3e2e6", "#22361f", "English change ringing",
    "Bells next to each other swap places by a fixed rule until they're back in the order they started in. It's only random if you turn MISCHIEF up.", "tuned bells and toms"],
  Tombola: ["#223461", "#f1ead8", "Beads in a hexagon",
    "The hexagon stays still and gravity turns. With a little bounce the beads settle into a loop. With a lot they never do.", "crackle, clicks, small percussion"],
  Traffic: ["#cbd8a8", "#22301c", "Nagel and Schreckenberg's road, 1992",
    "Drivers keep their distance, and now and then one brakes for no reason. That can start a jam, and the jam changes the rhythm.", "hats, claps, wood"],
  Owls: ["#2a2029", "#f8ecd8", "Call and response",
    "They wait while you play. Then each owl answers in its own way: backwards, at half speed, or with only the loud parts.", "plucks, bells and wood"],
  Switchyard: ["#7a3b2e", "#f8e9cf", "A tram depot, and the chopped break",
    "Each tram carries one beat you wrote. The trams swap doors, so your own drums play in a different order.", "kicks, snares, hats and whole breaks"],
};

export const engines = {
  DRUM: "tone and noise", METAL: "clashing tones", FM: "tone on tone", MODAL: "bars and bells", STRING: "plucked, blown",
  BOW: "bowed, blown", PRISM: "the big synth", GRAIN: "tiny pieces", SAMPLER: "any recording",
};
export const echoes = { DIGITAL: "clean", PINGPONG: "side to side", TAPE: "wears out", LORES: "rougher", REVERSE: "backwards", PITCH: "climbs or falls" };
export const rooms = { HALL: "large, smooth", PLATE: "dense, bright", ROOM: "small, close", SPRING: "an old amp", CLOUD: "an octave up" };

// What a lane can hold on FX
export const laneEffects = {
  DELAY: "its own echo", ROOM: "a small room", CHORUS: "thickens, or combs", CRUSH: "fewer bits", AMP: "a driven amp",
  PHASER: "a slow sweep", STUTTER: "repeats bits", RESONATOR: "rings in key", "BAD LINE": "drops out", ICE: "a frozen lake", LAMP: "a turning speaker", CREASE: "folds the sound", SINGER: "gives it a voice",
};

// The pages whose eight knobs are on the page: the screen between them, or none (the names are docs/CONTROLS.md's: a face, or a page and its face)
export const knobs = { COLOUR: "colour", MIX: "mix_demo", "WHOLE MIX/MIX": "" };   // (and web/film/page-NAME.film moves it)

// Four cards that have a drawing, by the names they carry
export const cards = {
  "Wrong Foot": ["foot", "This lane gets seven steps to the bar's sixteen."],
  "Deep Water": ["water", "Closes the filter on every lane."],
  "Music Box": ["machine", "Only the highest lane, in a wash of reverb."],
  Trapdoor: ["trap", "Mutes the kick and snare for one bar."],
};

// Six Starters to hear on the page (web/film/song-NAME.film), and why each is there. Not those the Worlds already play
export const songs = {
  "Mirror Ball": "Dance music: four on the floor, slapped bass and a tune on top.",
  "Last Carousel": "A music box under a slow tune. Good if you like to start from a melody.",
  "Long Cable": "Slow dub with effects on most of its lanes, and plenty of space to play with.",
  "Second Hand": "Strings and piano records, already cut into pieces for you to rearrange.",
  "Loud Mouth": "A garage band with room left in the middle for a voice.",
  "Market Day": "Four worlds playing one song at the same time.",
};

// Films (web/film): the line under each lesson's title and its chapter in the manual, in the order to watch them
export const lessons = {
  "play-it": ["The first minute", "Play, tap along, fill.", "play"],
  "make-a-beat": ["Make a beat", "Kick, hat and clap.", "first"],
  "find-a-sound": ["Find a sound", "Try them in the song.", "sounds"],
  "give-a-lane-to-a-world": ["Add a world", "Keep the parts you like.", "worlds"],
  "play-the-band": ["Play the band", "All ten, or one.", "home"],
  "break-and-build": ["Break and build", "ENERGY down, then up.", "energy"],
  "an-effect-that-moves": ["Add an effect", "Then make its knob move.", "fx"],
  "find-its-place": ["Place it in the mix", "Left or right, near or far.", "mix"],
  "throw-an-echo": ["Throw an echo", "For as long as you hold a key.", "fx"],
  "play-a-card": ["Play a card", "Change one rule, then undo it.", "perform"],
  "change-songs": ["Change songs", "Without stopping.", "projects"],
};

// The keys in the order they sit, three to a row: name on the page, a few words, and the colour of their part in the first drawing
const play = "#d2603a", page = "#3f7ea6", move = "#8b6aa5", sound = "#4d8a68", hold = "#c24d6b", plain = "#9fb0bb";
export const left = {
  STOP: ["Stop", "", play], PLAY: ["Play", "", play], REC: ["Record", "what you tap", play],
  PRINT: ["Print", "into steps", move], "LANE UP": ["Lane up", "", move], CLEAR: ["Clear", "empty, reset", move],
  "FACE BACK": ["Back", "part before", move], OK: ["OK", "yes", move], "FACE ON": ["On", "next part", move],
  COPY: ["Copy", "", move], "LANE DOWN": ["Lane down", "", move], PASTE: ["Paste", "", move],
  MUTE: ["Mute", "silence a lane", hold], FILL: ["Fill", "build up", hold], TEMP: ["Temp", "try, then let go", hold],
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
