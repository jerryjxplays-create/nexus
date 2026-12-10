#pragma once

#include <random>
#include <string>
#include <vector>

namespace nexus::ui {

// The starting screen's loading animation, ported from lotus.py: "loading..." is typed, a pink lotus bud flickers in
// and grows from a dot, opens and turns, then the wind blows it away as dust and its gold heart fades last.
// Only the maths: kit.cpp draws the cells with the monospaced font.
class Lotus {
public:
    static constexpr float loop_seconds = 11.2f;
    static constexpr char word[] = "loading...";  // typed before the flower shows (lotus.py types "bloom")

    struct Cell {
        char glyph = 0;    // 0: nothing here
        unsigned rgb = 0;  // 0xRRGGBB
    };
    // The picture t seconds into the loop: cols x rows cells, row by row. aspect: a cell's height over its width.
    const std::vector<Cell>& frame(float t, int cols, int rows, float aspect);
    // What has been typed by t, with a blinking cursor; "" once the flower shows.
    static std::string typed(float t);

private:
    struct Dust {  // when the wind takes a sample, and how it flies off
        float td, life, drift;
        bool keep;
        float phase, rise, dz;
    };
    struct PetalPoint {
        float u, v, half_width, reach;
        Dust dust;
    };
    struct Petal {
        int ring;
        float az, len, lean, r0;
        std::vector<PetalPoint> pts;
    };
    struct PodPoint {
        float x, y, z, nx, ny, nz, reach;
        Dust dust;
    };

    void build(float density);
    void project(float t, int cols, int rows, float aspect);
    void fill_pinholes(int cols, int rows);
    void paint(float t, int cols, int rows);

    std::vector<Petal> petals_;
    std::vector<PodPoint> pod_;
    int cols_ = 0, rows_ = 0;
    float aspect_ = 0, last_t_ = 1e9f;
    std::vector<float> zb_, lum_, tone_, first_on_;
    std::vector<unsigned char> kind_;  // 0 empty, 1 petal, 2 gold heart, 3 petal dust, 4 gold dust
    std::vector<Cell> cells_;
    std::minstd_rand glitch_{7};
};

}  // namespace nexus::ui
