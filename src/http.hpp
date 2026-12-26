#pragma once
#include <atomic>
#include <cstdio>
#include <stdexcept>
#include <string>

namespace opds {
using std::string;
struct Progress {
    std::atomic<bool> cancel{false};
    std::atomic<int> percent{-1};
};
struct Failure : std::runtime_error {
    bool unavailable;
    explicit Failure(const string& why, bool missing=false)
        : std::runtime_error(why), unavailable(missing) {}
};
void initNetwork();
string get(const string& path, Progress& progress, FILE* file=nullptr);
}
