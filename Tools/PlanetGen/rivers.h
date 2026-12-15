// planetgen: rivers cutting rising land. The stream power law (uplift against strength * sqrt(flow) *
// slope) solved implicitly along the drainage tree, receivers first (Braun & Willett 2013); basins
// without an outlet are joined over their lowest passes (Cordonnier et al. 2019).
#pragma once

#include "grid.h"

#include <numeric>

struct Rivers {
    const Grid& g;
    std::vector<int32_t> number;  // cell -> land number, -1 sea
    std::vector<int32_t> cell;    // land number -> cell
    std::vector<float> height;    // m, by land number like everything below
    std::vector<float> uplift, erodible, rain, slopeLimit;
    std::vector<int32_t> receiver;  // itself: an end (the sea or a pit)
    std::vector<uint8_t> toSea;     // this end runs into the sea
    std::vector<float> reach;       // km to the receiver
    std::vector<int32_t> order;     // receivers before their donors
    std::vector<float> flow;        // km2 of catchment, weighted by rain

    explicit Rivers(const Grid& grid) : g(grid) {}

    void Neighbours(int64_t n, int64_t next[8], double steps[8]) const {
        int f, i, j;
        g.Split(cell[static_cast<size_t>(n)], f, i, j);
        g.Steps(i, j, steps);
        for (int k = 0; k < 8; ++k) {
            next[k] = g.Next(f, i, j, k);
        }
    }

    // Steepest way down, with some chance: always the same one of eight directions makes combs.
    void FindReceivers(uint64_t salt, double chance) {
        receiver.resize(cell.size());
        toSea.assign(cell.size(), 0);
        reach.resize(cell.size());
        Parallel(static_cast<int64_t>(cell.size()), [&](int64_t from, int64_t to, int) {
            int64_t next[8];
            double steps[8];
            for (int64_t n = from; n < to; ++n) {
                const size_t s = static_cast<size_t>(n);
                Neighbours(n, next, steps);
                double best = 0.0;
                receiver[s] = static_cast<int32_t>(n);
                reach[s] = static_cast<float>(steps[0]);
                uint64_t random = Hash(static_cast<uint64_t>(cell[s]) * 31 + salt);
                for (int k = 0; k < 8; ++k) {
                    const int32_t other = number[static_cast<size_t>(next[k])];
                    const double below = other < 0 ? 0.0 : height[static_cast<size_t>(other)];
                    double slope = (height[s] - below) / steps[k];
                    if (slope <= 0.0) {
                        continue;
                    }
                    random = Hash(random);
                    slope *= 1.0 + chance * (Unit(random) - 0.5);
                    if (slope > best) {
                        best = slope;
                        receiver[s] = other < 0 ? static_cast<int32_t>(n) : other;
                        toSea[s] = other < 0 ? 1 : 0;
                        reach[s] = static_cast<float>(steps[k]);
                    }
                }
            }
        });
    }

    void BuildOrder() {
        const size_t count = cell.size();
        std::vector<int32_t> first(count + 1, 0), donor(count);
        for (size_t n = 0; n < count; ++n) {
            if (receiver[n] != static_cast<int32_t>(n)) {
                ++first[static_cast<size_t>(receiver[n]) + 1];
            }
        }
        for (size_t n = 0; n < count; ++n) {
            first[n + 1] += first[n];
        }
        order.clear();
        order.reserve(count);
        for (size_t n = 0; n < count; ++n) {
            if (receiver[n] != static_cast<int32_t>(n)) {
                donor[static_cast<size_t>(first[static_cast<size_t>(receiver[n])]++)] = static_cast<int32_t>(n);
            } else {
                order.push_back(static_cast<int32_t>(n));
            }
        }
        // Each start moved on to the next one's: back by one.
        for (size_t n = count; n > 0; --n) {
            first[n] = first[n - 1];
        }
        first[0] = 0;
        for (size_t k = 0; k < order.size(); ++k) {
            const size_t n = static_cast<size_t>(order[k]);
            for (int32_t d = first[n]; d < first[n + 1]; ++d) {
                order.push_back(donor[static_cast<size_t>(d)]);
            }
        }
    }

    // The receivers from the lowest pass of a closed basin to its pit turn round. Returns how many basins there were.
    int JoinBasins() {
        const size_t count = cell.size();
        std::vector<int32_t> basin(count, -1);
        int32_t basins = 1;  // 0: the sea's
        for (const int32_t n : order) {
            const size_t s = static_cast<size_t>(n);
            basin[s] = receiver[s] != n ? basin[static_cast<size_t>(receiver[s])] : toSea[s] ? 0 : basins++;
        }
        if (basins == 1) {
            return 0;
        }
        struct Pass {
            float height;
            int32_t low, high;      // basins
            int32_t inLow, inHigh;  // land numbers (-1: the sea)
        };
        std::vector<std::vector<Pass>> found(std::max(1u, std::thread::hardware_concurrency()));
        Parallel(static_cast<int64_t>(count), [&](int64_t from, int64_t to, int thread) {
            int64_t next[8];
            double steps[8];
            for (int64_t n = from; n < to; ++n) {
                const size_t s = static_cast<size_t>(n);
                if (basin[s] == 0) {
                    continue;  // seen from the other side
                }
                Neighbours(n, next, steps);
                for (int k = 0; k < 8; ++k) {
                    const int32_t other = number[static_cast<size_t>(next[k])];
                    const int32_t theirs = other < 0 ? 0 : basin[static_cast<size_t>(other)];
                    if (theirs < basin[s]) {
                        found[static_cast<size_t>(thread)].push_back(
                            {std::max(height[s], other < 0 ? 0.0f : height[static_cast<size_t>(other)]), theirs, basin[s], other, static_cast<int32_t>(n)});
                    }
                }
            }
        });
        std::vector<Pass> passes;
        for (std::vector<Pass>& part : found) {
            passes.insert(passes.end(), part.begin(), part.end());
            std::vector<Pass>().swap(part);
        }
        std::sort(passes.begin(), passes.end(), [](const Pass& x, const Pass& y) {
            return x.height != y.height ? x.height < y.height : x.inHigh != y.inHigh ? x.inHigh < y.inHigh : x.inLow < y.inLow;
        });
        std::vector<int32_t> root(static_cast<size_t>(basins));
        std::iota(root.begin(), root.end(), 0);
        auto find = [&](int32_t b) {
            while (root[static_cast<size_t>(b)] != b) {
                b = root[static_cast<size_t>(b)] = root[static_cast<size_t>(root[static_cast<size_t>(b)])];
            }
            return b;
        };
        std::vector<std::vector<Pass>> links(static_cast<size_t>(basins));
        for (const Pass& pass : passes) {
            const int32_t x = find(pass.low), y = find(pass.high);
            if (x != y) {
                root[static_cast<size_t>(std::max(x, y))] = std::min(x, y);
                links[static_cast<size_t>(pass.low)].push_back(pass);
                links[static_cast<size_t>(pass.high)].push_back(pass);
            }
        }
        std::vector<uint8_t> seen(static_cast<size_t>(basins), 0);
        std::vector<int32_t> queue{0};
        seen[0] = 1;
        for (size_t k = 0; k < queue.size(); ++k) {
            for (const Pass& pass : links[static_cast<size_t>(queue[k])]) {
                const bool up = pass.low == queue[k];
                const int32_t there = up ? pass.high : pass.low;
                if (seen[static_cast<size_t>(there)]) {
                    continue;
                }
                seen[static_cast<size_t>(there)] = 1;
                queue.push_back(there);
                int32_t here = up ? pass.inHigh : pass.inLow;
                int32_t onto = up ? pass.inLow : pass.inHigh;
                float distance = static_cast<float>(g.CellKm());
                for (;;) {
                    const size_t s = static_cast<size_t>(here);
                    const int32_t before = receiver[s];
                    const float was = reach[s];
                    receiver[s] = onto < 0 ? here : onto;
                    toSea[s] = onto < 0 ? 1 : 0;
                    reach[s] = distance;
                    if (before == here) {
                        break;
                    }
                    onto = here;
                    here = before;
                    distance = was;
                }
            }
        }
        return basins - 1;
    }

    void Accumulate() {
        flow.resize(cell.size());
        Parallel(static_cast<int64_t>(cell.size()), [&](int64_t from, int64_t to, int) {
            for (int64_t n = from; n < to; ++n) {
                int f, i, j;
                g.Split(cell[static_cast<size_t>(n)], f, i, j);
                flow[static_cast<size_t>(n)] = static_cast<float>(g.Area(i, j)) * rain[static_cast<size_t>(n)];
            }
        });
        for (size_t k = order.size(); k-- > 0;) {
            const size_t s = static_cast<size_t>(order[k]);
            if (receiver[s] != order[k]) {
                flow[static_cast<size_t>(receiver[s])] += flow[s];
            }
        }
    }

    int Drain(uint64_t salt, double chance) {
        FindReceivers(salt, chance);
        BuildOrder();
        const int pits = JoinBasins();
        if (pits > 0) {
            BuildOrder();
        }
        Accumulate();
        return pits;
    }

    // Some years (in millions) of rising, cutting and slipping; hollows fill with silt.
    int Step(double years, uint64_t salt, double strength, double chance) {
        const int pits = Drain(salt, chance);
        constexpr double kLeastFall = 0.02;  // m per km
        for (const int32_t n : order) {
            const size_t s = static_cast<size_t>(n);
            const double below = receiver[s] == n ? 0.0 : height[static_cast<size_t>(receiver[s])];
            const double floor = below + kLeastFall * reach[s];
            const double risen = height[s] + uplift[s] * years;
            const double cut = strength * erodible[s] * std::sqrt(flow[s]) * years / reach[s];
            const double h = risen > floor ? (risen + cut * below) / (1.0 + cut) : floor;
            height[s] = static_cast<float>(std::max(std::min(h, below + slopeLimit[s] * reach[s]), floor));
        }
        return pits;
    }
};
