// Makes Bink audio (the DCT kind, 32000 Hz stereo) for a cutscene. Used by dub.py.
//
//   binkenc sound.raw counts.txt packets.bin [gain]
//
// sound.raw: mono 16-bit samples at 32000 Hz, put on both channels.
// counts.txt: how many blocks of sound each video frame's packet holds.
// packets.bin: per video frame, a u32 length and then that packet.
//
// Written from the format as FFmpeg's decoder (binkaudio.c) reads it.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

constexpr int kFrame = 1024;                 // samples a block decodes to
constexpr int kStep = kFrame - kFrame / 16;  // and how far it moves on
constexpr int kChannels = 2;
constexpr int kBands = 25;                   // for 32000 Hz
constexpr int kCritical[25] = {100,  200,  300,  400,  510,  630,  770,   920,   1080,
                               1270, 1480, 1720, 2000, 2320, 2700, 3150,  3700,  4400,
                               5300, 6400, 7700, 9500, 12000, 15500, 24500};
constexpr double kPi = 3.14159265358979323846;

[[noreturn]] void fail(const char* why) {
    std::fprintf(stderr, "binkenc: %s\n", why);
    std::exit(1);
}

struct Bits {
    std::vector<uint8_t> bytes;
    int used = 0; // bits used in the last byte; the first bit is the lowest

    void put(uint32_t value, int count) {
        for (int i = 0; i < count; ++i) {
            if (used == 0) bytes.push_back(0);
            bytes.back() |= uint8_t(((value >> i) & 1) << used);
            used = (used + 1) & 7;
        }
    }
    void align() {
        used = 0;
        while (bytes.size() % 4) bytes.push_back(0);
    }
    // The format's own small floating point: 5 bits power, 23 mantissa, sign.
    void put_float(double value) {
        const bool negative = value < 0;
        double size = std::fabs(value);
        int power = 0;
        while (size >= 1 && power < 31) size /= 2, ++power;
        // value = mantissa * 2^(power - 23)
        const uint32_t mantissa =
            uint32_t(std::min(8388607.0, std::floor(size * 8388608.0 + 0.5)));
        put(uint32_t(power), 5);
        put(mantissa, 23);
        put(negative ? 1 : 0, 1);
    }
};

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) fail("usage: binkenc sound.raw counts.txt packets.bin [gain]");
    std::vector<int16_t> pcm;
    FILE* in = std::fopen(argv[1], "rb");
    if (!in) fail("cannot read the sound");
    for (int16_t s; std::fread(&s, 2, 1, in) == 1;) pcm.push_back(s);
    std::fclose(in);
    // Turns a transform of 16-bit samples into the decoder's units.
    const double gain = argc > 4 ? std::atof(argv[4]) : 1.0;

    const double root = std::sqrt(double(kFrame)) / 32768.0;
    double quantum[96];
    for (int i = 0; i < 96; ++i) quantum[i] = std::exp(i * 0.15289164787221953) * root;
    int bands[kBands + 1];
    bands[0] = 2;
    for (int i = 1; i < kBands; ++i) bands[i] = (kCritical[i - 1] * kFrame / 16000) & ~1;
    bands[kBands] = kFrame;

    std::vector<double> cosine(4 * kFrame);
    for (int i = 0; i < 4 * kFrame; ++i) cosine[i] = std::cos(kPi * i / (2 * kFrame));

    FILE* counts = std::fopen(argv[2], "r");
    FILE* out = std::fopen(argv[3], "wb");
    if (!counts || !out) fail("cannot open the files");

    size_t block = 0;
    int count;
    while (std::fscanf(counts, "%d", &count) == 1) {
        Bits bits;
        if (count) bits.put(uint32_t(count) * kStep * kChannels * 2, 32);
        for (int n = 0; n < count; ++n, ++block) {
            double x[kFrame];
            for (int i = 0; i < kFrame; ++i) {
                const size_t at = block * kStep + i;
                x[i] = at < pcm.size() ? pcm[at] : 0;
            }
            double coefficient[kFrame];
            for (int k = 0; k < kFrame; ++k) {
                double sum = 0;
                for (int i = 0; i < kFrame; ++i) sum += x[i] * cosine[(k * (2 * i + 1)) % (4 * kFrame)];
                coefficient[k] = sum * gain;
            }

            // One step size per band: fine enough that the rounding noise is
            // about 36 dB below the band, and never finer than can be heard.
            int step[kBands];
            for (int b = 0; b < kBands; ++b) {
                double sum = 0;
                for (int k = bands[b]; k < bands[b + 1]; ++k) sum += coefficient[k] * coefficient[k];
                const double level = std::sqrt(sum / std::max(1, bands[b + 1] - bands[b]));
                const double wanted = std::max(level / 18.0, 6.0 * gain * std::sqrt(kFrame / 2.0));
                step[b] = std::clamp(
                    int(std::floor(std::log(wanted / root) / 0.15289164787221953)), 0, 95);
            }
            int value[kFrame] = {};
            for (int b = 0; b < kBands; ++b) {
                for (int k = bands[b]; k < bands[b + 1]; ++k) {
                    value[k] = std::clamp(int(std::lround(coefficient[k] / quantum[step[b]])),
                                          -32767, 32767);
                }
            }

            bits.put(0, 2);
            for (int channel = 0; channel < kChannels; ++channel) {
                bits.put_float(coefficient[0] / 2 / root);
                bits.put_float(coefficient[1] / root);
                for (int b = 0; b < kBands; ++b) bits.put(uint32_t(step[b]), 8);
                for (int i = 2; i < kFrame; i += 8) {
                    const int end = std::min(i + 8, kFrame);
                    int peak = 0;
                    for (int k = i; k < end; ++k) peak = std::max(peak, std::abs(value[k]));
                    int width = 0;
                    while (peak >> width) ++width;
                    bits.put(0, 1); // a run of eight
                    bits.put(uint32_t(width), 4);
                    for (int k = i; width && k < end; ++k) {
                        bits.put(uint32_t(std::abs(value[k])), width);
                        if (value[k]) bits.put(value[k] < 0 ? 1 : 0, 1);
                    }
                }
            }
            bits.align();
        }
        const uint32_t length = uint32_t(bits.bytes.size());
        std::fwrite(&length, 4, 1, out);
        std::fwrite(bits.bytes.data(), 1, length, out);
    }
    std::fclose(counts);
    std::fclose(out);
}
