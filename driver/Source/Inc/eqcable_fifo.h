#pragma once

// One bounded queue per cable. PCM16 stereo frames (four bytes).
// This class has no OS dependencies; the driver holds a lane spinlock.
struct EqCableFifo {
    static constexpr unsigned FrameBytes = 4;
    static constexpr unsigned Capacity = 4096;
    static constexpr unsigned Prefill = 480;
    unsigned char frames[Capacity][FrameBytes]{};
    unsigned head = 0, count = 0;
    bool primed = false, render = false, capture = false, blocked = false;

    void reset() { head = count = 0; primed = false; }
    void setRunning(bool input, bool running) {
        auto& active = input ? capture : render;
        if (active != running) { active = running; reset(); }
    }
    void setProtected(bool value) {
        if (blocked != value) { blocked = value; reset(); }
    }
    void push(const unsigned char* source, unsigned n) {
        if (!render || !capture || blocked) return;
        if (n > Capacity) { source += (n - Capacity) * FrameBytes; n = Capacity; }
        if (count + n > Capacity) {
            const unsigned drop = count + n - Capacity;
            head = (head + drop) % Capacity;
            count -= drop;
        }
        for (unsigned i = 0; i < n; ++i) {
            auto& frame = frames[(head + count + i) % Capacity];
            for (unsigned c = 0; c < FrameBytes; ++c) frame[c] = source[i * FrameBytes + c];
        }
        count += n;
    }
    void pull(unsigned char* destination, unsigned n) {
        if (!primed && count >= Prefill) primed = true;
        unsigned available = render && capture && !blocked && primed ? (n < count ? n : count) : 0;
        for (unsigned i = 0; i < available; ++i) {
            const auto& frame = frames[(head + i) % Capacity];
            for (unsigned c = 0; c < FrameBytes; ++c) destination[i * FrameBytes + c] = frame[c];
        }
        for (unsigned i = available * FrameBytes; i < n * FrameBytes; ++i) destination[i] = 0;
        head = (head + available) % Capacity;
        count -= available;
        if (available < n) primed = false;
    }
};
