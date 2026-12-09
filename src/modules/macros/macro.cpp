#include "modules/macros/macro.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <utility>

namespace nexus::macros {

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> words(const std::string& line) {
    std::vector<std::string> out;
    std::istringstream in(line);
    for (std::string w; in >> w;) out.push_back(w);
    return out;
}

bool number(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && std::isfinite(out);
}

bool whole(const std::string& s, int& out, int lo, int hi) {
    double d = 0;
    if (!number(s, d) || d != std::floor(d) || d < lo || d > hi) return false;
    out = int(d);
    return true;
}

struct OpenRepeat {
    std::size_t step;
    int line;
    bool waits;  // a wait or hold inside, so it can't flood the game with input
};

}  // namespace

core::Result<Script> parse(const std::string& text) {
    Script s;
    std::vector<OpenRepeat> open;
    std::istringstream in(text);
    int n = 0;
    for (std::string line; std::getline(in, line);) {
        ++n;
        auto fail = [&](const std::string& what) { return core::Error{"macro", "Line " + std::to_string(n) + ": " + what}; };
        if (n > 2000) return fail("a macro can be 2000 lines at most.");
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string::npos || line[first] == '#' || line[first] == ';') continue;  // blank, or a note
        const auto w = words(line);
        const std::string cmd = lower(w[0]);
        auto key_at = [&](std::size_t i) { return i < w.size() ? contracts::key_from_name(w[i]) : std::nullopt; };
        auto bad_key = [&](std::size_t i) {
            return fail(i < w.size() ? "\"" + w[i] + "\" isn't a key Nexus knows." : cmd + " needs a key, like: " + cmd + " e");
        };

        Step st;
        if (cmd == "toggle") {
            const auto k = key_at(1);
            if (!k) return bad_key(1);
            if (s.toggle) return fail("a macro can have only one toggle key.");
            s.toggle = *k;
            continue;
        } else if (cmd == "press" || cmd == "down" || cmd == "up") {
            const auto k = key_at(1);
            if (!k) return bad_key(1);
            st.op = cmd == "press" ? Op::Press : cmd == "down" ? Op::Down : Op::Up;
            st.key = *k;
        } else if (cmd == "hold") {
            const auto k = key_at(1);
            double secs = 0;
            if (!k) return bad_key(1);
            if (w.size() < 3 || !number(w[2], secs) || secs <= 0 || secs > 3600) return fail("hold needs a key and seconds, like: hold w 2");
            st.op = Op::Hold;
            st.key = *k;
            st.amount = int(secs * 1000);
            for (auto& o : open) o.waits = true;
        } else if (cmd == "click") {
            st.op = Op::Click;
            std::size_t i = 1;
            if (i < w.size() && !std::isdigit(static_cast<unsigned char>(w[i][0]))) {
                const auto b = lower(w[i++]);
                st.button = b == "left" ? 0 : b == "right" ? 1 : b == "middle" ? 2 : -1;
                if (st.button < 0) return fail("click can be left, right or middle.");
            }
            if (i < w.size()) {
                if (i + 1 >= w.size() || !whole(w[i], st.x, 0, 20000) || !whole(w[i + 1], st.y, 0, 20000))
                    return fail("to click a spot, give two numbers: click 400 300");
                st.at_point = true;
            }
        } else if (cmd == "move") {
            if (w.size() < 3 || !whole(w[1], st.x, 0, 20000) || !whole(w[2], st.y, 0, 20000)) return fail("move needs two numbers: move 400 300");
            st.op = Op::Move;
        } else if (cmd == "scroll") {
            const auto dir = w.size() > 1 ? lower(w[1]) : "";
            int count = 1;
            if ((dir != "up" && dir != "down") || (w.size() > 2 && !whole(w[2], count, 1, 100))) return fail("scroll needs up or down, like: scroll up 3");
            st.op = Op::Scroll;
            st.amount = dir == "up" ? count : -count;
        } else if (cmd == "type") {
            auto pos = first + w[0].size();
            if (pos < line.size()) ++pos;  // the space after "type"
            st.op = Op::Type;
            st.text = line.substr(std::min(pos, line.size()));
            if (st.text.empty()) return fail("type needs some text, like: type hello");
            if (st.text.size() > 500) return fail("type can be 500 letters at most.");
        } else if (cmd == "wait" || cmd == "sleep") {
            double v = 0;
            const bool ok = w.size() > 1 && number(w[1], v) && v >= 0 && v <= (cmd == "wait" ? 3600 : 3600000);
            if (!ok) return fail(cmd == "wait" ? "wait needs seconds, like: wait 0.5" : "sleep needs milliseconds, like: sleep 500");
            st.op = Op::Wait;
            st.amount = int(cmd == "wait" ? v * 1000 : v);
            if (st.amount > 0)
                for (auto& o : open) o.waits = true;
        } else if (cmd == "repeat" || cmd == "loop") {
            st.op = Op::Repeat;
            if (w.size() > 1 && !whole(w[1], st.amount, 1, 1000000)) return fail(cmd + " takes how many times, like: repeat 10 (or nothing, for forever)");
            open.push_back({s.steps.size(), n, false});
        } else if (cmd == "end") {
            if (open.empty()) return fail("this end has no repeat before it.");
            const auto o = open.back();
            open.pop_back();
            if (s.steps[o.step].amount == 0 && !o.waits)
                return fail("the repeat on line " + std::to_string(o.line) +
                            " never stops and has no wait in it, so it would press keys as fast as your computer can. Add a wait inside it.");
            st.op = Op::End;
        } else {
            return fail("\"" + w[0] + "\" isn't something a macro can do. Try press, hold, click, wait, repeat or type.");
        }
        s.steps.push_back(std::move(st));
    }
    if (!open.empty()) return core::Error{"macro", "Line " + std::to_string(open.back().line) + ": this repeat has no end."};
    if (s.steps.empty()) return core::Error{"macro", "This macro doesn't do anything yet: it has no steps."};
    return s;
}

std::string describe(const Script& s) {
    const bool loops = std::ranges::any_of(s.steps, [](const Step& st) { return st.op == Op::Repeat && st.amount == 0; });
    if (s.toggle) return "Press " + contracts::key_label(*s.toggle) + " to start and stop it.";
    return loops ? "Starts when you join the game and keeps going." : "Runs once when you join the game.";
}

namespace {

struct Exec {
    const Script& s;
    Input& in;
    const std::atomic<bool>& quit;
    bool active = false, was_down = false;
    std::vector<Key> keys;
    std::vector<int> buttons;

    void poll() {
        if (!s.toggle) return;
        const bool down = in.held(*s.toggle);
        if (down && !was_down) active = !active;
        was_down = down;
    }

    void release() {
        for (Key k : keys) in.key(k, false);
        for (int b : buttons) in.mouse(b, false);
        keys.clear();
        buttons.clear();
    }

    // False when this run should stop. Waits here while Roblox isn't in front.
    bool go() {
        for (;;) {
            if (quit) return false;
            poll();
            if (s.toggle && !active) return false;
            if (in.in_front()) return true;
            release();
            in.sleep(50);
        }
    }

    bool wait(int ms) {
        for (int left = ms; left > 0; left -= 10) {
            if (!go()) return false;
            in.sleep(std::min(left, 10));
        }
        return go();
    }

    void down(Key k) {
        in.key(k, true);
        if (std::ranges::find(keys, k) == keys.end()) keys.push_back(k);
    }

    void up(Key k) {
        in.key(k, false);
        std::erase(keys, k);
    }

    void steps() {
        struct Loop {
            std::size_t start;
            long long left;  // < 0: forever
        };
        std::vector<Loop> loops;
        for (std::size_t pc = 0; pc < s.steps.size();) {
            if (!go()) return;
            const Step& st = s.steps[pc];
            switch (st.op) {
                case Op::Press:  // held a moment so the game sees it, then a gap so two presses stay two
                    down(st.key);
                    if (!wait(40)) return;
                    up(st.key);
                    if (!wait(10)) return;
                    break;
                case Op::Down: down(st.key); break;
                case Op::Up: up(st.key); break;
                case Op::Hold:
                    down(st.key);
                    if (!wait(st.amount)) return;
                    up(st.key);
                    break;
                case Op::Click:
                    if (st.at_point) in.move(st.x, st.y);
                    in.mouse(st.button, true);
                    buttons.push_back(st.button);
                    if (!wait(30)) return;
                    in.mouse(st.button, false);
                    std::erase(buttons, st.button);
                    break;
                case Op::Move: in.move(st.x, st.y); break;
                case Op::Scroll: in.scroll(st.amount); break;
                case Op::Type: in.text(st.text); break;
                case Op::Wait:
                    if (!wait(st.amount)) return;
                    break;
                case Op::Repeat: loops.push_back({pc + 1, st.amount > 0 ? st.amount : -1}); break;
                case Op::End: {
                    Loop& l = loops.back();
                    if (l.left < 0 || --l.left > 0) {
                        pc = l.start;
                        continue;
                    }
                    loops.pop_back();
                    break;
                }
            }
            ++pc;
        }
    }
};

}  // namespace

void run(const Script& s, Input& in, const std::atomic<bool>& quit) {
    Exec e{s, in, quit};
    e.active = !s.toggle;
    if (s.toggle) e.was_down = in.held(*s.toggle);  // a key already down when the game opens isn't a press
    while (!quit) {
        if (s.toggle && !e.active) {
            e.poll();
            in.sleep(20);
            continue;
        }
        e.steps();
        e.release();
        if (!s.toggle) break;
        e.active = false;
    }
    e.release();
}

Runner::Runner(Script s, std::unique_ptr<Input> in) : in_(std::move(in)), thread_([this, s = std::move(s)] { run(s, *in_, quit_); }) {}

Runner::~Runner() {
    quit_ = true;
    if (thread_.joinable()) thread_.join();
}

}  // namespace nexus::macros
