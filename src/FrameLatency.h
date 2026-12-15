#pragma once
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

// Milliseconds on the host's monotonic clock. Neither the command submission
// boundary nor Present returning says when a pixel is scanned out.
struct LatencySummary {
    double p50{}, p95{}, p99{};
    unsigned count{};
};

class LatencyWindow {
    static constexpr unsigned capacity = 512;
    std::array<double, capacity> values{};
    unsigned write{}, count{};
public:
    void reset() { write = count = 0; }
    void push(double ms) {
        if (!std::isfinite(ms) || ms < 0) return;
        values[write] = ms;
        write = (write + 1) % capacity;
        if (count < capacity) ++count;
    }
    LatencySummary summary() const {
        if (!count) return {};
        // Nearest rank. Never sort the circular storage in place.
        std::array<double, capacity> sorted;
        std::copy_n(values.begin(), count, sorted.begin());
        std::sort(sorted.begin(), sorted.begin() + count);
        auto rank = [&](unsigned percent) { return sorted[(count * percent - 1) / 100]; };
        return {rank(50), rank(95), rank(99), count};
    }
};

inline double hostMs(std::chrono::steady_clock::duration d) {
    return std::chrono::duration<double,std::milli>(d).count();
}
