// play_run SCRIPT...: each script's play-through report (PlayRun.h) on stdout, between "== NAME" lines. The same source
// is the host's tool and, compiled to WebAssembly (tests/play/CMakeLists.txt under emcmake), what web/test/play.mjs
// runs in Node and holds to the host's goldens.
#include "PlayRun.h"

int main(int argc, char** argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: play_run SCRIPT.play...\n");
        return 2;
    }
    for (int i = 1; i < argc; ++i) {
        const std::string out = play::playFile(argv[i]);
        printf("== %s\n%s", argv[i], out.c_str());
    }
    return 0;
}
