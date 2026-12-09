#pragma once

#include <atomic>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "contracts/keys.hpp"
#include "core/result.hpp"

// Nexus macros: a small line-by-line language (press, hold, click, wait, repeat...) and the code that runs it.
namespace nexus::macros {

using contracts::Key;

enum class Op { Press, Down, Up, Hold, Click, Move, Scroll, Type, Wait, Repeat, End };

struct Step {
    Op op = Op::Wait;
    Key key = Key::None;
    int button = 0;         // Click: 0 left, 1 right, 2 middle
    int x = 0, y = 0;       // Move, and Click when at_point
    bool at_point = false;
    int amount = 0;         // Wait and Hold: milliseconds. Scroll: notches, up is positive. Repeat: times, 0 forever.
    std::string text;       // Type
};

// A parsed macro: its steps, and the key that starts and stops it, if it has one.
struct Script {
    std::optional<Key> toggle;
    std::vector<Step> steps;
};

// The error says which line is wrong and why, for people to read.
core::Result<Script> parse(const std::string& text);
std::string describe(const Script& s);  // e.g. "Press F6 to start and stop it."

// What a running macro does to the world. The real one sends input to Roblox; tests record the calls.
class Input {
public:
    virtual ~Input() = default;
    virtual bool in_front() = 0;     // Roblox is the window in front
    virtual bool held(Key k) = 0;    // the player is holding this key now
    virtual void key(Key k, bool down) = 0;
    virtual void mouse(int button, bool down) = 0;
    virtual void move(int x, int y) = 0;
    virtual void scroll(int notches) = 0;
    virtual void text(const std::string& utf8) = 0;
    virtual void sleep(int ms) = 0;
};

// Runs until the script ends or quit is set. A script with a toggle key waits for that key, runs, and stops on
// the next press. Everything pauses, with held keys let go, while Roblox isn't the window in front.
void run(const Script& s, Input& in, const std::atomic<bool>& quit);

// run() on its own thread; destroying it stops the macro and lets go of every key.
class Runner {
public:
    Runner(Script s, std::unique_ptr<Input> in);
    ~Runner();
    Runner(const Runner&) = delete;
    Runner& operator=(const Runner&) = delete;

private:
    std::unique_ptr<Input> in_;
    std::atomic<bool> quit_{false};
    std::thread thread_;
};

}  // namespace nexus::macros
