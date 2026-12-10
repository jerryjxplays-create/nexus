// lotus.py in C++, step for step: the same flower, timeline, light and colours. The flower is a cloud of samples on
// petal surfaces and a gold seed pod; each frame projects them into a grid of text cells, the nearest winning each cell.
#include "shell/ui/lotus.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>

namespace nexus::ui {

namespace {

constexpr float pi = std::numbers::pi_v<float>;
constexpr char ramp[] = ".,'-~:;!=+*%#$&@";         // dim to bright
constexpr char msg[] = "let it bloom ";            // shows through in the brightest highlights
constexpr char glitch[] = "#%&@$*+=?/\\|<>{}[]01";  // flickers where the flower first appears
constexpr float t_type = 1.2f, t_grow = 3.0f, t_open = 5.0f, t_wind = 8.6f;  // the timeline in seconds
constexpr float fade = 1.0f, settle = 0.25f, keep_share = 0.3f;  // dust life (s), glitch time (s), share of the petals kept as dust
constexpr float cam = 5.5f;  // camera distance in world units: closer gives stronger perspective
constexpr float empty = 9e9f;

struct Ring {
    int petals;
    float half_width, len, r0, shut, open, delay, offset;  // tilt from vertical closed and open (rad), bloom delay, offset in petals
};
constexpr Ring rings[] = {{8, 0.62f, 1.75f, 0.28f, 0.33f, 1.05f, 0.0f, 0.0f},
                          {8, 0.55f, 1.5f, 0.24f, 0.30f, 0.58f, 0.15f, 0.5f},
                          {6, 0.45f, 1.35f, 0.20f, 0.28f, 0.30f, 0.30f, 0.25f}};

// Light from just above-left of us: faces turned our way shine, edges go dark.
const float light_len = std::sqrt(0.2f * 0.2f + 0.15f * 0.15f + 1.0f);
const float lx = -0.2f / light_len, ly = 0.15f / light_len, lz = -1.0f / light_len;

float clamp01(float x) { return std::min(1.0f, std::max(0.0f, x)); }
float lerp(float a, float b, float k) { return a + (b - a) * k; }
float smooth(float x) {
    x = clamp01(x);
    return x * x * (3 - 2 * x);
}
float spin(float t) { return 0.3f * t + 2 * pi * smooth((t - t_open) / (t_wind - t_open)); }  // a slow turn plus one full turn
// Rows per world unit that keep the whole bloom in the grid, as big as it goes.
float fit(int cols, int rows, float aspect) { return std::min(float(cols) / (aspect * 4.85f), float(rows) / 3.35f); }

constexpr unsigned char pinks[][3] = {{24, 2, 14},     {110, 10, 60},   {185, 25, 105},  {235, 50, 140},  // black, plum, dark and hot pink,
                                      {255, 105, 175}, {255, 160, 205}, {255, 210, 233}, {255, 255, 255}};  // pink, light, blush, white
constexpr unsigned char golds[][3] = {{30, 14, 0},    {100, 48, 0},    {190, 105, 5}, {245, 165, 30},  // the seed pod and stamens
                                      {255, 210, 90}, {255, 240, 180}, {255, 255, 240}};

// The colour for brightness x (0-1), blended between a palette's evenly spaced stops; optionally brightened.
template <std::size_t N>
unsigned shade(const unsigned char (&pal)[N][3], float x, float k, float add) {
    const float f = x * float(N - 1);
    const std::size_t j = std::min(std::size_t(f), N - 2);
    unsigned out = 0;
    for (int c = 0; c < 3; ++c) out = out << 8 | unsigned(std::min(255.0f, lerp(pal[j][c], pal[j + 1][c], f - float(j)) * k + add));
    return out;
}

// By palette (pink, gold), look (plain, bright rim, glitch) and 32 brightness steps.
struct Colours {
    unsigned at[2][3][32];
    Colours() {
        constexpr float looks[3][2] = {{1.0f, 0.0f}, {1.25f, 15.0f}, {0.5f, 115.0f}};
        for (int look = 0; look < 3; ++look)
            for (int s = 0; s < 32; ++s) {
                at[0][look][s] = shade(pinks, float(s) / 31.0f, looks[look][0], looks[look][1]);
                at[1][look][s] = shade(golds, float(s) / 31.0f, looks[look][0], looks[look][1]);
            }
    }
};
const Colours colours;

}  // namespace

std::string Lotus::typed(float t) {
    if (t >= t_type) return {};
    const int n = std::clamp(int((t - 0.1f) / 0.09f) + 1, 0, int(sizeof word) - 1);
    return std::string(word, std::size_t(n)) + (int(t * 3) % 2 == 0 ? "_" : " ");
}

const std::vector<Lotus::Cell>& Lotus::frame(float t, int cols, int rows, float aspect) {
    cols = std::max(cols, 1);
    rows = std::max(rows, 1);
    const std::size_t n = std::size_t(cols) * std::size_t(rows);
    if (cols != cols_ || rows != rows_ || aspect != aspect_) {  // a new size: resample the flower so it has no holes
        cols_ = cols, rows_ = rows, aspect_ = aspect;
        build(std::min(24.0f, 1.8f * fit(cols, rows, aspect)));
        last_t_ = 1e9f;
    }
    if (t < last_t_) first_on_.assign(n, -1.0f);  // a new loop or size: forget which cells have already appeared
    last_t_ = t;
    zb_.assign(n, empty);
    lum_.assign(n, 0.0f);
    tone_.assign(n, 0.0f);
    kind_.assign(n, 0);
    cells_.assign(n, Cell{});
    if (t < t_type) return cells_;  // only the typing so far; the kit draws that
    project(t, cols, rows, aspect);
    fill_pinholes(cols, rows);
    paint(t, cols, rows);
    return cells_;
}

// The flower as samples, `density` per world unit. Each one knows when the wind takes it (td).
void Lotus::build(float density) {
    std::mt19937 gen(11);
    std::uniform_real_distribution<float> uni(0.0f, 1.0f);
    const auto rnd = [&] { return uni(gen); };
    const auto dust = [&](float td, float life, float drift, bool keep) {
        const float phase = rnd() * 6.28f, rise = rnd(), dz = rnd() - 0.5f;  // flutter, rise, sideways
        return Dust{td, life, drift, keep, phase, rise, dz};
    };

    petals_.clear();
    for (int ri = 0; ri < 3; ++ri) {
        const Ring& g = rings[ri];
        for (int k = 0; k < g.petals; ++k) {
            const float az = (float(k) + g.offset) * 2 * pi / float(g.petals) + (rnd() - 0.5f) * 0.15f;
            const float len = g.len * (0.9f + rnd() * 0.2f), lean = (rnd() - 0.5f) * 0.24f;
            const float bright = 1.1f + (rnd() - 0.5f) * 0.3f;  // no two petals quite the same shade
            const float windward = (1 + std::cos(az + spin(t_wind))) / 2;  // 0 on the side the wind hits first
            const int U = std::max(4, int(std::lround(len * density))), V = std::max(2, int(std::lround(2 * g.half_width * density)));
            Petal p{ri, az, len, lean, g.r0, {}};
            p.pts.reserve(std::size_t(U) * std::size_t(V + 1));
            for (int i = 1; i <= U; ++i) {
                const float u = float(i) / float(U);
                // half-width: a broad, rounded petal with a soft point (max: sin(pi) is a hair below 0 in floats)
                const float hw = g.half_width * std::pow(std::max(0.0f, std::sin(pi * std::pow(u, 0.7f))), 0.6f);
                for (int j = 0; j <= V; ++j) {  // tips, outer petals and the windward side go first
                    const float v = 2.0f * float(j) / float(V) - 1;  // little light gets deep into the cup or between petals
                    const float reach = bright * lerp(0.3f, 1.0f, smooth(u / 0.7f)) * (1 - 0.55f * std::pow(std::abs(v), 3.0f));
                    const float td = t_wind + 0.05f + float(ri) * 0.12f + (1 - u) * 0.3f + windward * 0.25f + rnd() * 0.2f;
                    const bool keep = rnd() < keep_share;
                    p.pts.push_back({u, v, hw, reach, dust(td, fade, 1.0f, keep)});
                }
            }
            petals_.push_back(std::move(p));
        }
    }

    pod_.clear();
    // Lingers after the petals, then fades where it is; reach under 1 keeps it gold.
    const auto heart = [&](float x, float y, float z, float nx, float ny, float nz, float reach) {
        const float td = t_wind + 0.9f + rnd() * 0.2f;
        pod_.push_back({x, y, z, nx, ny, nz, reach, dust(td, 0.6f, 0.15f, true)});
    };
    const int m = int(0.36f * density);
    for (int a = -m; a <= m; ++a)  // flat top
        for (int b = -m; b <= m; ++b)
            if (std::hypot(float(a), float(b)) <= 0.36f * density) heart(float(a) / density, 0.42f, float(b) / density, 0, 1, 0, 0.8f);
    const int na = std::max(12, int(std::lround(2.3f * density))), nh = std::max(3, int(std::lround(0.42f * density)));
    for (int ia = 0; ia < na; ++ia) {  // tapered side
        const float c = std::cos(float(ia) * 2 * pi / float(na)), s = std::sin(float(ia) * 2 * pi / float(na));
        for (int ih = 0; ih <= nh; ++ih) {
            const float k = float(ih) / float(nh), r = lerp(0.16f, 0.36f, k);
            heart(r * c, 0.42f * k, r * s, 0.9f * c, -0.43f, 0.9f * s, lerp(0.4f, 0.8f, k));
        }
    }
    for (int i = 0; i < 48; ++i) {  // ring of stamens
        const float c = std::cos(float(i) / 48 * 2 * pi), s = std::sin(float(i) / 48 * 2 * pi);
        for (int ih = 0; ih < 9; ++ih) {
            const float k = float(ih) / 8, r = 0.38f + 0.14f * k;
            heart(r * c, 0.05f + 0.4f * k, r * s, 0.6f * c, 0.8f, 0.6f * s, lerp(0.3f, 0.9f, k));
        }
    }
}

// Every sample into the grid at time t. Per cell: depth, light (picks the glyph), kind and tone (picks the colour:
// the light, dimmed where little of it reaches).
void Lotus::project(float t, int cols, int rows, float aspect) {
    const float grow = lerp(0.04f, 1, smooth((t - t_type) / (t_grow - t_type)));  // the bud grows from a dot
    const float B = clamp01((t - 2.8f) / (t_open - 2.8f));
    const float sp = clamp01((t - t_open) / (t_wind - t_open));
    const float pitch = lerp(0.45f, 0.75f, smooth(B)) + 0.06f * std::sin(pi * sp);  // the camera rises to look into the bloom
    const float aim = lerp(0.94f, 0.41f, smooth(B));  // and re-aims, from the middle of the bud to the middle of the open bowl
    const float roll = 0.05f * std::sin(2 * pi * sp);
    const float cP = std::cos(pitch), sP = std::sin(pitch), cR = std::cos(roll), sR = std::sin(roll);
    const float unit = fit(cols, rows, aspect) * grow;  // rows per world unit
    const float pod_s = lerp(0.5f, 1, smooth(B));
    const float sway = smooth((t - t_wind) / 0.4f) * (0.06f + 0.03f * std::sin(t * 13));  // trembles in the first gust
    const float cx = float(cols) / 2 - 0.5f, cy = float(rows) / 2;

    const auto put = [&](float x, float y, float z, float nx, float ny, float nz, bool gold, float reach, float age, const Dust& d) {
        float q = y * cP + z * sP;  // camera pitch, then roll
        z = z * cP - y * sP;
        y = x * sR + q * cR;
        x = x * cR - q * sR;
        if (age > 0) {  // blown loose: rush downwind, spread out, flutter
            x += d.drift * (age * (2.2f + 3.0f * age) + 0.15f * std::sin(age * 5 + d.phase));
            y += d.drift * (age * 1.6f * (d.rise - 0.35f) + 0.12f * std::sin(age * 4 + 2 * d.phase));
            z += d.drift * d.dz * age * 2;
        } else {
            x += sway * (y + 1);
        }
        const float zv = z + cam, f = unit * cam / zv;
        const float colf = cx + x * f * aspect, rowf = cy - (y - aim) * f;
        if (!(colf >= 0 && colf < float(cols) && rowf >= 0 && rowf < float(rows))) return;
        const int i = int(rowf) * cols + int(colf);
        if (zv >= zb_[i]) return;
        q = ny * cP + nz * sP;
        nz = nz * cP - ny * sP;
        ny = nx * sR + q * cR;
        nx = nx * cR - q * sR;
        if (nz > 0) nx = -nx, ny = -ny, nz = -nz;  // petals are two-sided: shade the face we see
        const float dl = (nx * lx + ny * ly + nz * lz) / std::sqrt(nx * nx + ny * ny + nz * nz);
        float light = 0.2f + (dl > 0 ? 0.8f * dl : -0.3f * dl);  // deep shade to full light; a thin petal's far side glows a bit
        if (age > 0) light = (0.55f + 0.45f * light) * std::pow(1 - age / d.life, 1.2f);  // loose dust stays bright as it fades
        const float tn = std::min(1.0f, light * reach);  // crevices go dark in colour while the glyph keeps the surface solid
        const unsigned char kd = (gold ? 2 : 1) + (age > 0 ? 2 : 0);
        zb_[i] = zv, lum_[i] = light, kind_[i] = kd, tone_[i] = tn;
        if (age <= 0 && int(colf) + 1 < cols && zv + 0.05f < zb_[i + 1])  // cells are narrow: fill the right neighbour too,
            zb_[i + 1] = zv + 0.05f, lum_[i + 1] = light, kind_[i + 1] = kd, tone_[i + 1] = tn;  // but let a real sample win
    };

    const float spin_t = spin(t);
    for (const Petal& p : petals_) {
        const Ring& g = rings[p.ring];
        const float e = smooth((B - g.delay) / 0.7f);  // closed: a tight egg-shaped bud; open: a deep cupped bowl
        const float th = lerp(g.shut, g.open, e) + p.lean * (0.3f + 0.7f * e);  // a tidy bud, an uneven open flower
        const float curl = lerp(0.5f, 0.16f, e), cup = lerp(0.55f, 0.45f, e), wf = lerp(0.7f, 1, e);
        const float st = std::sin(th), ct = std::cos(th), c0 = std::cos(p.az + spin_t), s0 = std::sin(p.az + spin_t);
        for (const PetalPoint& q : p.pts) {
            const float age = t - q.dust.td;
            float c = c0, s = s0;
            if (age > 0) {
                if (!q.dust.keep || age >= q.dust.life) continue;
                c = std::cos(p.az + spin(q.dust.td)), s = std::sin(p.az + spin(q.dust.td));  // loose bits stop following the spin
            }
            const float w = q.half_width * wf;
            const float off = curl * p.len * q.u * q.u + cup * w * q.v * q.v;  // lengthwise curl + sideways cup
            const float r = p.r0 + p.len * q.u * st - off * ct, side = q.v * w;
            const float nr = -ct - 2 * curl * q.u * st, ns = -2 * cup * q.v;
            put(r * c - side * s, p.len * q.u * ct + off * st, r * s + side * c, nr * c - ns * s, st - 2 * curl * q.u * ct, nr * s + ns * c,
                false, q.reach, age, q.dust);
        }
    }
    for (const PodPoint& q : pod_) {  // the gold heart grows as it opens
        const float age = t - q.dust.td;
        if (age >= q.dust.life) continue;
        const float a = spin(std::min(t, q.dust.td)), c = std::cos(a), s = std::sin(a);
        put((q.x * c - q.z * s) * pod_s, q.y * pod_s, (q.x * s + q.z * c) * pod_s, q.nx * c - q.nz * s, q.ny, q.nx * s + q.nz * c, true,
            q.reach, age, q.dust);
    }
}

// At big sizes the samples thin out: fill each one-cell gap in a surface from its nearer neighbour.
void Lotus::fill_pinholes(int cols, int rows) {
    for (int i = cols; i < cols * rows - cols; ++i) {
        if (kind_[i]) continue;
        for (const auto& [a, b] : {std::pair{i - 1, i + 1}, std::pair{i - cols, i + cols}}) {
            const bool same_surface = kind_[a] > 0 && kind_[a] < 3 && kind_[b] > 0 && kind_[b] < 3 && std::abs(zb_[a] - zb_[b]) < 0.3f;
            if (!same_surface) continue;
            const int j = zb_[a] < zb_[b] ? a : b;
            zb_[i] = zb_[j], lum_[i] = lum_[j], kind_[i] = kind_[j], tone_[i] = tone_[j];
            break;
        }
    }
}

// A character and a colour for every cell.
void Lotus::paint(float t, int cols, int rows) {
    constexpr int ramp_len = int(sizeof ramp) - 1, msg_len = int(sizeof msg) - 1;
    for (int i = 0; i < cols * rows; ++i) {
        const int kd = kind_[i];
        if (!kd) continue;
        const float x = lum_[i];
        float tn = tone_[i];
        const bool gold = kd % 2 == 0;
        const float g = kd <= 2 ? 0.3f + 0.7f * x : x;  // dense glyphs on the flower, so it looks solid; dust thins out as it fades
        int look = 0;
        char ch = ramp[std::min(ramp_len - 1, int(g * ramp_len))];
        if (kd <= 2) {  // still attached
            const int r = i / cols, c = i % cols;
            const float d = zb_[i];
            const float nb[4] = {c > 0 ? zb_[i - 1] : empty, c + 1 < cols ? zb_[i + 1] : empty,  // left, right,
                                 r > 0 ? zb_[i - cols] : empty, r + 1 < rows ? zb_[i + cols] : empty};  // up, down
            const float farthest = *std::max_element(nb, nb + 4), nearest = *std::min_element(nb, nb + 4);
            if (farthest > 9e8f) {  // on the outline: draw it with a line character
                const float gx = std::min(nb[1], d + 1) - std::min(nb[0], d + 1), gy = std::min(nb[3], d + 1) - std::min(nb[2], d + 1);
                look = 1, tn = std::max(tn, 0.8f);  // a bright rim outlines the flower, like a glow
                if (std::abs(gx) > 2 * std::abs(gy)) ch = '|';
                else if (std::abs(gy) > 2 * std::abs(gx)) ch = gy < 0 ? '_' : '-';
                else ch = gx * gy > 0 ? '/' : '\\';
            } else if (farthest - d > 0.5f) {  // the rim of a petal lying in front of another: make it glow
                look = 1, tn = std::max(tn, 0.6f);
            } else if (d - nearest > 0.5f) {  // just behind that rim: a dark seam keeps the two petals apart
                tn *= 0.3f;
            } else if (x > 0.86f && msg[(c + r * 5) % msg_len] != ' ') {
                ch = msg[(c + r * 5) % msg_len];
            }
            if (t < t_open) {  // glitch for a moment where the flower first appears
                if (first_on_[i] < 0) first_on_[i] = t;
                if (t - first_on_[i] < settle) look = 2, ch = glitch[glitch_() % (sizeof glitch - 1)];
            }
        }
        cells_[i] = {ch, colours.at[gold ? 1 : 0][look][std::min(31, int(tn * 32))]};
    }
}

}  // namespace nexus::ui
