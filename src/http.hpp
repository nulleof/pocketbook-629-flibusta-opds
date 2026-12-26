#pragma once
#include <atomic>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace opds {
using std::string;
struct Progress {
    std::atomic<bool> cancel{false};
    // Downloads are capped at 96 MiB. Keep the counters lock-free on ARMv7.
    std::atomic<unsigned> bytes{0}, total{0};
    std::atomic<bool> checking{false};
    void resetTransfer() {bytes=0;total=0;checking=false;}
};
struct Failure : std::runtime_error {
    bool unavailable;
    explicit Failure(const string& why, bool missing=false)
        : std::runtime_error(why), unavailable(missing) {}
};
void initNetwork();
string get(const string& path, Progress& progress, FILE* file=nullptr);
}
