#include <string>

#include "check.h"
#include "core/console.h"

TEST_CASE("tokenize splits on spaces and keeps quoted strings") {
    const auto t = gv::Console::tokenize("  bind  x \"say hello world\"  ");
    CHECK(t.size() == 3);
    CHECK(t[0] == "bind");
    CHECK(t[1] == "x");
    CHECK(t[2] == "say hello world");
}

TEST_CASE("command line + args become commands") {
    const char* argv[] = {"gloomvault", "+map", "e1m1", "+screenshot", "+echo", "two words"};
    const auto cmds = gv::Console::parse_command_line(6, argv);
    CHECK(cmds.size() == 3);
    CHECK(cmds[0] == "map e1m1");
    CHECK(cmds[1] == "screenshot");
    CHECK(cmds[2] == "echo \"two words\"");
}

TEST_CASE("cvars register, set and read") {
    gv::Console con;
    gv::Cvar& fov = con.register_cvar("fov", "90");
    CHECK(fov.number == 90.0f);
    con.execute("fov 110");
    CHECK(fov.number == 110.0f);
    con.execute("set fov 75.5");
    CHECK(fov.number == 75.5f);
    // Re-registering keeps the current value.
    CHECK(con.register_cvar("fov", "90").number == 75.5f);
}

TEST_CASE("semicolons run several commands, not inside quotes") {
    gv::Console con;
    int calls = 0;
    std::string last;
    con.add_command("hit", [&](const gv::Console::Args& a) {
        ++calls;
        if (a.size() > 1) last = a[1];
    });
    con.execute("hit; hit \"a;b\"; hit");
    CHECK(calls == 3);
    CHECK(last == "a;b");
}

TEST_CASE("unknown command prints an error") {
    gv::Console con;
    con.execute("nonsense");
    CHECK(!con.scrollback().empty());
    CHECK(con.scrollback().back().find("Unknown command") != std::string::npos);
}

TEST_CASE("queued commands run on run_queued") {
    gv::Console con;
    int calls = 0;
    con.add_command("x", [&](const gv::Console::Args&) { ++calls; });
    con.queue("x");
    con.queue("x");
    CHECK(calls == 0);
    con.run_queued();
    CHECK(calls == 2);
}

TEST_CASE("wait defers the rest of the buffer to the next run") {
    gv::Console con;
    int calls = 0;
    con.add_command("x", [&](const gv::Console::Args&) { ++calls; });
    con.queue("x");
    con.queue("wait");
    con.queue("x");
    con.run_queued();
    CHECK(calls == 1);
    con.run_queued();
    CHECK(calls == 2);
}
