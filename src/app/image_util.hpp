#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "platform/os.hpp"

namespace nexus::app {

// A smaller copy of a square picture, size x size. Each new pixel averages the ones it covers, weighted by how
// see-through they are, so edges don't darken. Drawing at the picture's own pixel size keeps it sharp: the GPU
// only blends 4 neighbours, which turns a big shrink grainy.
inline platform::Image shrink(const platform::Image& in, int size) {
    if (size <= 0 || in.width <= 0 || in.height <= 0 || (size >= in.width && size >= in.height) ||
        in.rgba.size() < std::size_t(in.width) * std::size_t(in.height) * 4)
        return in;
    platform::Image out{size, size, std::vector<unsigned char>(std::size_t(size) * std::size_t(size) * 4)};
    const double sx = double(in.width) / size, sy = double(in.height) / size;
    for (int j = 0; j < size; ++j) {
        for (int i = 0; i < size; ++i) {
            const double x0 = i * sx, x1 = x0 + sx, y0 = j * sy, y1 = y0 + sy;
            double acc[4] = {0, 0, 0, 0};
            for (int y = int(y0); y < std::min(in.height, int(std::ceil(y1))); ++y) {
                const double wy = std::min(y + 1.0, y1) - std::max(double(y), y0);
                for (int x = int(x0); x < std::min(in.width, int(std::ceil(x1))); ++x) {
                    const double w = wy * (std::min(x + 1.0, x1) - std::max(double(x), x0));
                    const unsigned char* p = &in.rgba[(std::size_t(y) * std::size_t(in.width) + std::size_t(x)) * 4];
                    const double a = p[3] * w;
                    acc[0] += p[0] * a;
                    acc[1] += p[1] * a;
                    acc[2] += p[2] * a;
                    acc[3] += a;
                }
            }
            unsigned char* o = &out.rgba[(std::size_t(j) * std::size_t(size) + std::size_t(i)) * 4];
            for (int c = 0; c < 3; ++c) o[c] = acc[3] > 0 ? static_cast<unsigned char>(std::lround(acc[c] / acc[3])) : 0;
            o[3] = static_cast<unsigned char>(std::lround(std::min(255.0, acc[3] / (sx * sy))));
        }
    }
    return out;
}

}  // namespace nexus::app
