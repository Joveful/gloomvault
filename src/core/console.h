#pragma once

#include <deque>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace gv {

struct Cvar {
    std::string name;
    std::string value;
    std::string default_value;
    float number = 0.0f;

    void set(std::string_view v);
    bool enabled() const { return number != 0.0f; }
};

// Quake-style console: commands, cvars, a command buffer and a scrollback.
class Console {
public:
    using Args = std::vector<std::string>;
    using CommandFn = std::function<void(const Args& args)>;

    Console();

    void add_command(std::string name, CommandFn fn);
    // Returns a reference that stays valid for the console's lifetime.
    Cvar& register_cvar(std::string name, std::string default_value);
    Cvar* find_cvar(std::string_view name);

    void print(std::string line);
    // Runs one line now. ';' separates several commands.
    void execute(std::string_view line);
    // Queues a line to run on the next run_queued() (e.g. command-line "+" args).
    void queue(std::string line);
    void run_queued();

    const std::deque<std::string>& scrollback() const { return scrollback_; }

    // Line editing for the on-screen prompt.
    std::string input;
    void submit_input();

    static Args tokenize(std::string_view line);
    // "game +map e1m1 +screenshot" -> {"map e1m1", "screenshot"}
    static std::vector<std::string> parse_command_line(int argc, const char* const* argv);

private:
    void execute_one(std::string_view line);

    std::map<std::string, CommandFn, std::less<>> commands_;
    std::map<std::string, Cvar, std::less<>> cvars_;
    std::deque<std::string> scrollback_;
    std::vector<std::string> queued_;
    static constexpr std::size_t kMaxScrollback = 256;
};

}  // namespace gv
