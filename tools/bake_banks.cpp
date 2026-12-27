// Host tool: bakes PRISM's card wavetable banks (audio/WaveBanks.h, N-C5) from the exported CATHODE banks
// (content/data/wavetables/wtNNN.wt, DBWT v1, content/data/wavetables/FORMAT.md) into one data pack, BANKS.NPK (NPK1,
// storage/Npk.h), a "BANK" section a bank, by catalogue index. The card holds it as /FOLLY/PACKS/PRISM/BANKS.NPK
// (tools/make_sd_content.py); tools/check_all.sh makes content/data/banks/BANKS.NPK.
//
//   bake_banks <in dir> <out file> [catalogue index ...]      (no indices: every wtNNN.wt in the directory)
//
// Each source frame (2048 samples) is band-limited to harmonics 1..kLen/2-1 (its DC dropped) and resampled to kLen
// samples, then integrated the way tools/gen_prism_tables.py integrates PRISM's built-in frames: I[i] = sum_{j<i} x[j]
// / kLen, periodic. The source's 16 or 32 frames become kFrames by the same linear crossfade CATHODE plays between
// neighbours (an integral is linear in its frame). One scale per bank (its largest integral to 32767), stored as the
// section's unscale. The bake is deterministic: the same files make the same bytes.
#include <dirent.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include "audio/WaveBanks.h"

using audio::WaveBanks;
using storage::npkRd16;
using storage::npkRd32;
using storage::npkWr16;
using storage::npkWr32;

namespace {

constexpr int kSrcLen = 2048;
constexpr int kHarm = WaveBanks::kLen / 2 - 1;

bool readFile(const std::string& path, std::vector<uint8_t>& b) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) b.insert(b.end(), buf, buf + n);
    fclose(f);
    return true;
}

// One source frame -> its integral at kLen samples (cycles x amplitude).
std::vector<double> integralOf(const int16_t* x) {
    static std::vector<double> cs, sn;   // cos/sin of 2 pi k / kSrcLen
    if (cs.empty())
        for (int k = 0; k < kSrcLen; ++k) {
            cs.push_back(cos(2.0 * M_PI * k / kSrcLen));
            sn.push_back(sin(2.0 * M_PI * k / kSrcLen));
        }
    double re[kHarm + 1], im[kHarm + 1];
    for (int h = 1; h <= kHarm; ++h) {
        double a = 0, b = 0;
        for (int i = 0; i < kSrcLen; ++i) {
            const int k = (int)(((long)h * i) % kSrcLen);
            a += x[i] * cs[(size_t)k];
            b += x[i] * sn[(size_t)k];
        }
        re[h] = 2.0 * a / kSrcLen / 32767.0;
        im[h] = 2.0 * b / kSrcLen / 32767.0;
    }
    constexpr int N = WaveBanks::kLen;
    std::vector<double> I((size_t)N);
    double acc = 0;
    for (int i = 0; i < N; ++i) {
        I[(size_t)i] = acc;
        double v = 0;
        for (int h = 1; h <= kHarm; ++h) {
            const double t = 2.0 * M_PI * h * i / N;
            v += re[h] * cos(t) + im[h] * sin(t);
        }
        acc += v / N;
    }
    return I;
}

struct Bank {
    int id;
    char name[32];
    float unscale;
    std::vector<int16_t> q;
};

bool bake(const std::string& path, Bank& out) {
    std::vector<uint8_t> b;
    if (!readFile(path, b) || b.size() < 64 || memcmp(b.data(), "DBWT", 4) != 0 || npkRd16(b.data() + 4) != 1 ||
        npkRd16(b.data() + 6) != 1) {
        fprintf(stderr, "%s: not a DBWT v1 file\n", path.c_str());
        return false;
    }
    const int frames = (int)npkRd16(b.data() + 8), L = (int)npkRd16(b.data() + 10);
    if (L != kSrcLen || frames < 2 || (size_t)frames * L * 2 + 64 != b.size()) {
        fprintf(stderr, "%s: size or frame length\n", path.c_str());
        return false;
    }
    out.id = (int)npkRd16(b.data() + 14);
    if (out.id >= WaveBanks::kIds) {
        fprintf(stderr, "%s: catalogue index %d past %d\n", path.c_str(), out.id, WaveBanks::kIds);
        return false;
    }
    memset(out.name, 0, sizeof out.name);
    memcpy(out.name, b.data() + 32, 31);
    std::vector<std::vector<double>> src;
    std::vector<int16_t> fr((size_t)L);
    for (int f = 0; f < frames; ++f) {
        memcpy(fr.data(), b.data() + 64 + (size_t)f * L * 2, (size_t)L * 2);   // little endian, as the host
        src.push_back(integralOf(fr.data()));
    }
    constexpr int F = WaveBanks::kFrames, N = WaveBanks::kLen;
    std::vector<std::vector<double>> dst;
    double big = 1e-12;
    for (int k = 0; k < F; ++k) {
        const double p = (double)k * (frames - 1) / (F - 1);
        const int a = std::min((int)p, frames - 2);
        const double t = p - a;
        std::vector<double> I((size_t)N);
        for (int i = 0; i < N; ++i) {
            I[(size_t)i] = src[(size_t)a][(size_t)i] * (1.0 - t) + src[(size_t)a + 1][(size_t)i] * t;
            big = std::max(big, fabs(I[(size_t)i]));
        }
        dst.push_back(I);
    }
    const double scale = 32767.0 / big;
    out.unscale = (float)(1.0 / scale);
    out.q.clear();
    for (const auto& I : dst) {
        for (int i = 0; i < N; ++i) out.q.push_back((int16_t)lrint(I[(size_t)i] * scale));
        out.q.push_back(out.q[out.q.size() - N]);   // the wrap sample
    }
    return true;
}

}   // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        fprintf(stderr, "usage: bake_banks <in dir> <out file> [catalogue index ...]\n");
        return 2;
    }
    const std::string in = argv[1];
    std::vector<std::string> files;
    if (argc > 3) {
        for (int i = 3; i < argc; ++i) {
            char n[32];
            snprintf(n, sizeof n, "wt%03d.wt", atoi(argv[i]));
            files.push_back(n);
        }
    } else if (DIR* d = opendir(in.c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            if (n.size() == 8 && n.compare(0, 2, "wt") == 0 && n.compare(5, 3, ".wt") == 0) files.push_back(n);
        }
        closedir(d);
    }
    std::sort(files.begin(), files.end());
    std::vector<Bank> banks;
    for (const std::string& f : files) {
        Bank b;
        if (!bake(in + "/" + f, b)) return 1;
        banks.push_back(b);
    }
    std::sort(banks.begin(), banks.end(), [](const Bank& a, const Bank& b) { return a.id < b.id; });
    for (size_t i = 1; i < banks.size(); ++i)
        if (banks[i].id == banks[i - 1].id) {
            fprintf(stderr, "catalogue index %d twice\n", banks[i].id);
            return 1;
        }
    const uint32_t n = (uint32_t)banks.size(), table = storage::kNpkHeader + n * storage::kNpkEntry;
    std::vector<uint8_t> o(table + n * WaveBanks::kSectionBytes, 0);
    memcpy(o.data(), "NPK1", 4);
    npkWr16(o.data() + 4, storage::kNpkFormat);
    npkWr16(o.data() + 6, n);
    npkWr32(o.data() + 8, (uint32_t)o.size());
    for (uint32_t i = 0; i < n; ++i) {
        const Bank& b = banks[i];
        const uint32_t at = table + i * WaveBanks::kSectionBytes;
        uint8_t* e = o.data() + storage::kNpkHeader + i * storage::kNpkEntry;
        memcpy(e, "BANK", 4);
        npkWr32(e + 4, at);
        npkWr32(e + 8, WaveBanks::kSectionBytes);
        uint8_t* s = o.data() + at;
        npkWr16(s, (uint32_t)b.id);
        s[2] = WaveBanks::kFrames;
        npkWr16(s + 4, WaveBanks::kLen);
        uint32_t u;
        memcpy(&u, &b.unscale, 4);
        npkWr32(s + 8, u);
        uint8_t* q = s + WaveBanks::kHeadBytes;
        for (size_t k = 0; k < b.q.size(); ++k) npkWr16(q + 2 * k, (uint16_t)b.q[k]);
        npkWr32(s + 12, ~storage::npkCrcUpdate(0xFFFFFFFFu, q, WaveBanks::kSampleBytes));
        memcpy(s + 16, b.name, 32);
    }
    npkWr32(o.data() + 12,
            ~storage::npkCrcUpdate(0xFFFFFFFFu, o.data() + storage::kNpkHeader, o.size() - storage::kNpkHeader));
    FILE* f = fopen(argv[2], "wb");
    if (!f || fwrite(o.data(), 1, o.size(), f) != o.size()) {
        fprintf(stderr, "can't write %s\n", argv[2]);
        return 1;
    }
    fclose(f);
    printf("%u banks, %zu bytes\n", n, o.size());
    return 0;
}
