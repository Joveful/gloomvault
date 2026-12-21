#include "core/console.h"

#include <cctype>
#include <cstdlib>

namespace gv {

void Cvar::set(std::string_view v) {
    value = std::string(v);
    number = std::strtof(value.c_str(), nullptr);
}

Console::Console() {
    add_command("echo", [this](const Args& a) {
        std::string out;
        for (std::size_t i = 1; i < a.size(); ++i) {
            if (i > 1) out += ' ';
            out += a[i];
        }
        print(out);
    });
    add_command("set", [this](const Args& a) {
        if (a.size() < 3) {
            print("usage: set <cvar> <value>");
            return;
        }
        if (Cvar* cv = find_cvar(a[1])) {
            cv->set(a[2]);
        } else {
            register_cvar(a[1], a[2]);
        }
    });
    add_command("cvarlist", [this](const Args&) {
        for (const auto& [name, cv] : cvars_) print(name + " \"" + cv.value + "\"");
    });
    add_command("cmdlist", [this](const Args&) {
        for (const auto& [name, fn] : commands_) print(name);
    });
}

void Console::add_command(std::string name, CommandFn fn) {
    commands_[std::move(name)] = std::move(fn);
}

Cvar& Console::register_cvar(std::string name, std::string default_value) {
    auto [it, inserted] = cvars_.try_emplace(name);
    if (inserted) {
        it->second.name = name;
        it->second.default_value = default_value;
        it->second.set(default_value);
    }
    return it->second;
}

Cvar* Console::find_cvar(std::string_view name) {
    auto it = cvars_.find(name);
    return it == cvars_.end() ? nullptr : &it->second;
}

void Console::print(std::string line) {
    scrollback_.push_back(std::move(line));
    while (scrollback_.size() > kMaxScrollback) scrollback_.pop_front();
}

Console::Args Console::tokenize(std::string_view line) {
    Args out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace(static_cast<unsigned char>(line[i]))) ++i;
        if (i >= line.size()) break;
        std::string tok;
        if (line[i] == '"') {
            ++i;
            while (i < line.size() && line[i] != '"') tok += line[i++];
            if (i < line.size()) ++i;  // closing quote
        } else {
            while (i < line.size() && !std::isspace(static_cast<unsigned char>(line[i])))
                tok += line[i++];
        }
        out.push_back(std::move(tok));
    }
    return out;
}

void Console::execute(std::string_view line) {
    // Split on ';' outside quotes.
    bool quoted = false;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= line.size(); ++i) {
        if (i < line.size() && line[i] == '"') quoted = !quoted;
        if (i == line.size() || (line[i] == ';' && !quoted)) {
            execute_one(line.substr(start, i - start));
            start = i + 1;
        }
    }
}

void Console::execute_one(std::string_view line) {
    const Args args = tokenize(line);
    if (args.empty()) return;
    if (auto it = commands_.find(args[0]); it != commands_.end()) {
        it->second(args);
        return;
    }
    if (Cvar* cv = find_cvar(args[0])) {
        if (args.size() >= 2) {
            cv->set(args[1]);
        } else {
            print(cv->name + " is \"" + cv->value + "\" (default \"" + cv->default_value + "\")");
        }
        return;
    }
    print("Unknown command \"" + args[0] + "\"");
}

void Console::queue(std::string line) { queued_.push_back(std::move(line)); }

void Console::run_queued() {
    // Commands may queue more commands; run only what was queued before this call.
    // "wait" stops the buffer until the next call (next frame), as in the classic engines.
    std::vector<std::string> batch;
    batch.swap(queued_);
    for (std::size_t i = 0; i < batch.size(); ++i) {
        if (tokenize(batch[i]) == Args{"wait"}) {
            queued_.insert(queued_.begin(), batch.begin() + static_cast<std::ptrdiff_t>(i) + 1,
                           batch.end());
            return;
        }
        execute(batch[i]);
    }
}

void Console::submit_input() {
    print("] " + input);
    const std::string line = std::move(input);
    input.clear();
    execute(line);
}

std::vector<std::string> Console::parse_command_line(int argc, const char* const* argv) {
    std::vector<std::string> out;
    for (int i = 1; i < argc; ++i) {
        std::string_view arg = argv[i];
        if (!arg.empty() && arg[0] == '+') {
            out.emplace_back(arg.substr(1));
        } else if (!out.empty()) {
            std::string& cur = out.back();
            const bool needs_quotes = arg.find(' ') != std::string_view::npos;
            cur += ' ';
            if (needs_quotes) cur += '"';
            cur += arg;
            if (needs_quotes) cur += '"';
        }
    }
    return out;
}

}  // namespace gv
