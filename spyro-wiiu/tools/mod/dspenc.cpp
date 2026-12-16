// Converts one PS3 voice recording (Wwise IMA ADPCM, mono, big-endian) into the
// Wii U's sound compression (DSP ADPCM). Used by dub.py.
//
//   dspenc input.wem output.dsp
//
// Output: u32 sample count, 16 big-endian int16 coefficients, then 8-byte frames.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

constexpr int kSteps[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,
    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,
    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,   253,   279,
    307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,   876,   963,
    1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749,  3024,  3327,
    3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487,
    12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
constexpr int kIndexStep[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

uint32_t be32(const uint8_t* p) {
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

[[noreturn]] void fail(const char* why) {
    std::fprintf(stderr, "dspenc: %s\n", why);
    std::exit(1);
}

std::vector<int16_t> decode(const std::vector<uint8_t>& file) {
    if (file.size() < 12 || std::memcmp(file.data(), "RIFX", 4)) fail("not a RIFX recording");
    for (size_t at = 12; at + 8 <= file.size();) {
        const size_t size = be32(&file[at + 4]);
        if (!std::memcmp(&file[at], "fmt ", 4) && (file[at + 9] != 2 || file[at + 11] != 1)) {
            fail("not mono Wwise ADPCM");
        }
        if (std::memcmp(&file[at], "data", 4)) {
            at += 8 + size + (size & 1);
            continue;
        }
        const size_t end = std::min(file.size(), at + 8 + size);
        std::vector<int16_t> out;
        for (size_t block = at + 8; block + 36 <= end; block += 36) {
            int sample = int16_t(file[block] << 8 | file[block + 1]);
            int index = std::min<int>(file[block + 2], 88);
            out.push_back(int16_t(sample));
            // 64 nibbles are stored; the header is a sample too, so 63 are used.
            for (int n = 0; n < 63; ++n) {
                const int v = (file[block + 4 + n / 2] >> (n & 1 ? 4 : 0)) & 15;
                const int step = kSteps[index];
                int diff = step >> 3;
                if (v & 1) diff += step >> 2;
                if (v & 2) diff += step >> 1;
                if (v & 4) diff += step;
                sample = std::clamp(v & 8 ? sample - diff : sample + diff, -32768, 32767);
                index = std::clamp(index + kIndexStep[v & 7], 0, 88);
                out.push_back(int16_t(sample));
            }
        }
        return out;
    }
    fail("no sound data");
}

struct Pair {
    double a1 = 0, a2 = 0;
};

// Eight predictors that suit this recording: the best one for each 14-sample
// frame, grouped into eight.
void choose_predictors(const std::vector<int16_t>& pcm, int coefficient[8][2]) {
    std::vector<Pair> best;
    std::vector<double> weight;
    for (size_t at = 2; at + 14 <= pcm.size(); at += 14) {
        double r11 = 0, r12 = 0, r22 = 0, r01 = 0, r02 = 0;
        for (size_t i = at; i < at + 14; ++i) {
            const double x = pcm[i], p = pcm[i - 1], q = pcm[i - 2];
            r11 += p * p, r12 += p * q, r22 += q * q, r01 += x * p, r02 += x * q;
        }
        const double det = r11 * r22 - r12 * r12;
        if (det <= 1e-3 * r11 * r22 || r11 < 14 * 100) continue;
        Pair pair{(r01 * r22 - r02 * r12) / det, (r02 * r11 - r01 * r12) / det};
        pair.a2 = std::clamp(pair.a2, -0.99, 0.99);
        pair.a1 = std::clamp(pair.a1, -(1 - pair.a2), 1 - pair.a2);
        best.push_back(pair);
        weight.push_back(std::sqrt(r11));
    }
    Pair centre[8] = {{0, 0},       {0.95, 0},    {1.8, -0.82}, {1.5, -0.6},
                      {1.2, -0.3},  {0.6, 0},     {1.9, -0.92}, {0.3, -0.2}};
    for (int round = 0; round < 12; ++round) {
        Pair sum[8];
        double total[8] = {};
        for (size_t i = 0; i < best.size(); ++i) {
            int nearest = 0;
            double least = 1e30;
            for (int k = 0; k < 8; ++k) {
                const double d1 = best[i].a1 - centre[k].a1, d2 = best[i].a2 - centre[k].a2;
                const double d = d1 * d1 + d2 * d2;
                if (d < least) least = d, nearest = k;
            }
            sum[nearest].a1 += best[i].a1 * weight[i];
            sum[nearest].a2 += best[i].a2 * weight[i];
            total[nearest] += weight[i];
        }
        for (int k = 0; k < 8; ++k) {
            if (total[k] > 0) centre[k] = {sum[k].a1 / total[k], sum[k].a2 / total[k]};
        }
    }
    for (int k = 0; k < 8; ++k) {
        coefficient[k][0] = int(std::lround(centre[k].a1 * 2048));
        coefficient[k][1] = int(std::lround(centre[k].a2 * 2048));
    }
}

// The PS3 recordings are about 6 dB quieter than the game's own voices. Raises
// one to the same average loudness, rounding off the peaks instead of clipping.
void match_loudness(std::vector<int16_t>& pcm) {
    constexpr double kTarget = -13.0; // dB below full scale, pauses not counted
    double sum = 0;
    size_t count = 0;
    for (int x : pcm) {
        if (std::abs(x) > 500) sum += double(x) * x, ++count;
    }
    if (!count) return;
    const double level = 10 * std::log10(sum / count / (32768.0 * 32768.0));
    const double gain = std::pow(10.0, std::clamp(kTarget - level, 0.0, 9.0) / 20);
    constexpr double kKnee = 0.7;
    for (int16_t& x : pcm) {
        double y = x * gain / 32768;
        const double size = std::abs(y);
        if (size > kKnee) {
            y = std::copysign(kKnee + (1 - kKnee) * std::tanh((size - kKnee) / (1 - kKnee)), y);
        }
        x = int16_t(std::clamp<long>(std::lround(y * 32768), -32768, 32767));
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) fail("usage: dspenc input.wem output.dsp");
    FILE* in = std::fopen(argv[1], "rb");
    if (!in) fail("cannot read the input");
    std::vector<uint8_t> file;
    for (uint8_t buffer[65536];;) {
        const size_t got = std::fread(buffer, 1, sizeof buffer, in);
        if (!got) break;
        file.insert(file.end(), buffer, buffer + got);
    }
    std::fclose(in);
    std::vector<int16_t> pcm = decode(file);
    match_loudness(pcm);

    int coefficient[8][2];
    choose_predictors(pcm, coefficient);

    std::vector<uint8_t> out;
    const uint32_t count = uint32_t(pcm.size());
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(uint8_t(count >> shift));
    for (auto& pair : coefficient) {
        for (int value : pair) {
            out.push_back(uint8_t(value >> 8));
            out.push_back(uint8_t(value));
        }
    }

    int h1 = 0, h2 = 0; // the two samples the console will have decoded last
    double error_total = 0, signal_total = 0;
    for (size_t at = 0; at < pcm.size(); at += 14) {
        int target[14] = {};
        for (int i = 0; i < 14 && at + i < pcm.size(); ++i) target[i] = pcm[at + i];
        double least = 1e30;
        uint8_t frame[8] = {};
        int next1 = 0, next2 = 0;
        for (int k = 0; k < 8; ++k) {
            const int c1 = coefficient[k][0], c2 = coefficient[k][1];
            int peak = 0, p1 = h1, p2 = h2;
            for (int x : target) {
                peak = std::max(peak, std::abs(x - ((c1 * p1 + c2 * p2) >> 11)));
                p2 = p1, p1 = x;
            }
            int scale = 0;
            while (scale < 12 && (peak >> scale) > 7) ++scale;
            for (int s = std::max(scale - 1, 0); s <= std::min(scale + 1, 12); ++s) {
                uint8_t trial[8] = {uint8_t(k << 4 | s)};
                double error = 0;
                int y1 = h1, y2 = h2;
                for (int i = 0; i < 14; ++i) {
                    const int predicted = c1 * y1 + c2 * y2;
                    const double wanted = double(target[i] * 2048 - predicted) / (2048 << s);
                    const int nibble = std::clamp(int(std::lround(wanted)), -8, 7);
                    const int y = std::clamp(
                        (nibble * (2048 << s) + 1024 + predicted) >> 11, -32768, 32767);
                    error += double(y - target[i]) * (y - target[i]);
                    trial[1 + i / 2] |= uint8_t((nibble & 15) << (i & 1 ? 0 : 4));
                    y2 = y1, y1 = y;
                }
                if (error < least) {
                    least = error, next1 = y1, next2 = y2;
                    std::memcpy(frame, trial, 8);
                }
            }
        }
        h1 = next1, h2 = next2;
        out.insert(out.end(), frame, frame + 8);
        error_total += least;
        for (int x : target) signal_total += double(x) * x;
    }

    FILE* result = std::fopen(argv[2], "wb");
    if (!result || std::fwrite(out.data(), 1, out.size(), result) != out.size()) {
        fail("cannot write the output");
    }
    std::fclose(result);
    // How close the result is to the original, in decibels (higher is better).
    std::printf("%.1f\n", 10 * std::log10((signal_total + 1) / (error_total + 1)));
}
