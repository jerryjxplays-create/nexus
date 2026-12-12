// Dependency-free test runner: each TEST registers itself, CHECK counts failures.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "app/image_util.hpp"
#include "contracts/events.hpp"
#include "contracts/state.hpp"
#include "core/json.hpp"
#include "core/json_peek.hpp"
#include "core/module_host.hpp"
#include "modules/flags/flag_presets.hpp"
#include "modules/flags/flags_module.hpp"
#include "modules/launch/launch_module.hpp"
#include "modules/launch/link_parser.hpp"
#include "modules/account/roblox_api.hpp"
#include "modules/license/license.hpp"
#include "modules/loadouts/loadouts_module.hpp"
#include "modules/macros/library.hpp"
#include "modules/macros/macro.hpp"
#include "modules/party/party.hpp"
#include "modules/tweaks/basic_settings.hpp"
#include "modules/tweaks/tweaks.hpp"
#include "modules/update/update.hpp"
#include "platform/fake/fake_client_host.hpp"
#include "shell/ui/lotus.hpp"

using namespace nexus;
namespace c = nexus::contracts;

static int failures = 0;
static std::vector<std::pair<const char*, void (*)()>> tests;

#define CHECK(x)                                                              \
    do {                                                                      \
        if (!(x)) {                                                           \
            ++failures;                                                       \
            std::printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #x);        \
        }                                                                     \
    } while (0)

#define TEST(name)                                                                 \
    static void name();                                                            \
    static const bool name##_registered = (tests.push_back({#name, name}), true); \
    static void name()

static c::FlagValue B(bool v) { return c::FlagValue{std::in_place_index<0>, v}; }
static c::FlagValue I(std::int64_t v) { return c::FlagValue{std::in_place_index<1>, v}; }
static c::FlagValue S(const char* v) { return c::FlagValue{std::in_place_index<2>, std::string(v)}; }

// ---------- kernel ----------

struct Ping {
    int n;
    struct Reply {
        int doubled;
    };
};

TEST(event_bus_delivers_by_type_and_unsubscribes) {
    core::EventBus bus;
    int got = 0;
    auto id = bus.subscribe<c::evt::GameJoined>([&](const c::evt::GameJoined& e) { got += int(e.place_id); });
    bus.subscribe<c::evt::StageChanged>([&](const c::evt::StageChanged&) { got += 1000; });
    bus.publish(c::evt::GameJoined{7, "", ""});
    CHECK(got == 7);
    bus.unsubscribe(id);
    bus.publish(c::evt::GameJoined{7, "", ""});
    CHECK(got == 7);
}

TEST(command_bus_has_one_handler_and_reports_missing) {
    core::CommandBus bus;
    CHECK(!bus.send(Ping{1}).ok());
    CHECK(bus.send(Ping{1}).error().code == "no_handler");
    CHECK(bus.handle<Ping>([](const Ping& p) -> core::Result<Ping::Reply> { return Ping::Reply{p.n * 2}; }));
    CHECK(!bus.handle<Ping>([](const Ping&) -> core::Result<Ping::Reply> { return Ping::Reply{0}; }));
    auto r = bus.send(Ping{21});
    CHECK(r.ok() && r.value().doubled == 42);
}

TEST(state_store_only_owner_writes_and_subscribers_see_snapshots) {
    core::StateStore store;
    CHECK(store.claim<c::state::FlagsState>("flags"));
    CHECK(!store.claim<c::state::FlagsState>("plugin"));
    std::size_t seen = 0;
    store.subscribe<c::state::FlagsState>([&](const std::shared_ptr<const c::state::FlagsState>& s) { seen = s->warnings.size(); });
    CHECK(!store.publish("plugin", c::state::FlagsState{{}, {"x"}}));
    CHECK(store.get<c::state::FlagsState>() == nullptr);
    CHECK(store.publish("flags", c::state::FlagsState{{}, {"a", "b"}}));
    CHECK(seen == 2);
    CHECK(store.get<c::state::FlagsState>()->warnings.size() == 2);
}

struct Probe final : core::Module {
    core::Manifest m;
    std::vector<std::string>* log;
    Probe(core::Manifest m, std::vector<std::string>* log) : m(std::move(m)), log(log) {}
    core::Manifest manifest() const override { return m; }
    core::Result<void> start(core::Context&) override {
        log->push_back("start " + m.name);
        return {};
    }
    void stop() override { log->push_back("stop " + m.name); }
};

TEST(module_host_starts_in_dependency_order_and_stops_in_reverse) {
    std::vector<std::string> log;
    core::ModuleHost host{[](std::string_view, std::string_view) {}};
    host.add(std::make_unique<Probe>(core::Manifest{"c", {}, {"b"}}, &log));
    host.add(std::make_unique<Probe>(core::Manifest{"b", {}, {"storage"}}, &log));
    host.add(std::make_unique<Probe>(core::Manifest{"a", {"storage"}, {}}, &log));
    CHECK(host.start_all().ok());
    host.stop_all();
    CHECK((log == std::vector<std::string>{"start a", "start b", "start c", "stop c", "stop b", "stop a"}));
}

TEST(module_host_refuses_missing_dependencies_and_cycles) {
    std::vector<std::string> log;
    core::ModuleHost missing{[](std::string_view, std::string_view) {}};
    missing.add(std::make_unique<Probe>(core::Manifest{"party", {}, {"presence"}}, &log));
    auto r = missing.start_all();
    CHECK(!r.ok() && r.error().code == "missing_dependency");

    core::ModuleHost cycle{[](std::string_view, std::string_view) {}};
    cycle.add(std::make_unique<Probe>(core::Manifest{"p", {}, {"q"}}, &log));
    cycle.add(std::make_unique<Probe>(core::Manifest{"q", {}, {"p"}}, &log));
    r = cycle.start_all();
    CHECK(!r.ok() && r.error().code == "dependency_cycle");
    CHECK(log.empty());
}

// ---------- flags ----------

TEST(flag_stack_top_layer_wins_and_keeps_provenance) {
    flags::FlagStack stack;
    stack.set({"DFIntFps", I(60), c::Layer::Base, "loadout Base"});
    stack.set({"DFIntFps", I(30), c::Layer::Session, "session"});
    stack.set({"DFIntFps", I(240), c::Layer::Loadout, "loadout Competitive"});
    auto resolved = stack.resolve_all();
    CHECK(resolved.size() == 1);
    CHECK(resolved[0].value == I(30));
    CHECK(resolved[0].chain.size() == 3);
    CHECK(resolved[0].chain[0].source == "loadout Base");
    CHECK(resolved[0].chain[1].source == "loadout Competitive");
    CHECK(resolved[0].chain[2].layer == c::Layer::Session);
}

TEST(flag_validation_catches_unknown_wrong_type_and_disallowed) {
    flags::FlagCatalog catalog;
    catalog.add({"FFlagOk", flags::FlagType::Bool, true});
    catalog.add({"DFIntNum", flags::FlagType::Int, true});
    catalog.add({"FFlagOld", flags::FlagType::Bool, false});
    flags::FlagStack stack;
    stack.set({"FFlagOk", B(true), c::Layer::Base, ""});
    stack.set({"DFIntNum", S("fast"), c::Layer::Base, ""});
    stack.set({"FFlagOld", B(true), c::Layer::Base, ""});
    stack.set({"FFlagTypo", B(true), c::Layer::Base, ""});
    auto issues = flags::validate(stack.resolve_all(), catalog);
    CHECK(issues.size() == 3);  // sorted by key: DFIntNum, FFlagOld, FFlagTypo
    CHECK(issues[0].kind == flags::IssueKind::WrongType && issues[0].message == "expected int, got string");
    CHECK(issues[1].kind == flags::IssueKind::NotAllowed);
    CHECK(issues[2].kind == flags::IssueKind::UnknownKey);
}

TEST(settings_json_writes_types_and_escapes) {
    flags::FlagStack stack;
    stack.set({"B", B(false), c::Layer::Base, ""});
    stack.set({"A", I(-5), c::Layer::Base, ""});
    stack.set({"C", S("q\"\\\n\x01"), c::Layer::Base, ""});
    CHECK(flags::to_settings_json(stack.resolve_all()) == "{\n  \"A\": -5,\n  \"B\": false,\n  \"C\": \"q\\\"\\\\\\n\\u0001\"\n}\n");
    CHECK(flags::to_settings_json({}) == "{}\n");
}

// ---------- loadouts ----------

TEST(loadouts_flatten_parent_first_and_bind_per_experience) {
    loadouts::LoadoutRegistry reg;
    CHECK(reg.add({"Base", "", {{"DFIntFps", I(60)}}}).ok());
    CHECK(reg.add({"Competitive", "Base", {{"DFIntFps", I(240)}}}).ok());
    CHECK(!reg.add({"Base", "", {}}).ok());
    CHECK(!reg.add({"", "", {}}).ok());
    reg.set_default("Base");
    reg.bind(1818, "Competitive");
    CHECK(reg.loadout_for(1818) == "Competitive");
    CHECK(reg.loadout_for(5) == "Base");

    auto flat = reg.flatten("Competitive");
    CHECK(flat.ok() && flat.value().size() == 2);
    CHECK(flat.value()[0].layer == c::Layer::Base && flat.value()[0].source == "loadout Base");
    CHECK(flat.value()[1].layer == c::Layer::Loadout && flat.value()[1].value == I(240));
}

TEST(loadouts_report_cycles_and_missing_parents) {
    loadouts::LoadoutRegistry reg;
    CHECK(reg.add({"X", "Y", {}}).ok());
    CHECK(reg.add({"Y", "X", {}}).ok());
    CHECK(reg.add({"Orphan", "Gone", {}}).ok());
    CHECK(reg.flatten("X").error().code == "loadout_cycle");
    CHECK(reg.flatten("Orphan").error().code == "unknown_loadout");
}

// ---------- launch link and log parsing ----------

static const char* player_link =
    "roblox-player:1+launchmode:play+gameinfo:SECRET-TICKET+launchtime:1+placelauncherurl:"
    "https%3A%2F%2Fassetgame.roblox.com%2Fgame%2FPlaceLauncher.ashx%3Frequest%3DRequestGameJob"
    "%26placeId%3D1818%26gameId%3Dabc-123+browsertrackerid:1";

TEST(launch_links_parse_place_and_server) {
    auto a = launch::parse_launch_link(player_link);
    CHECK(a.ok() && a.value().place_id == 1818 && a.value().server_id == "abc-123");
    auto b = launch::parse_launch_link("roblox://experiences/start?placeId=606849621&gameInstanceId=0f1c-77");
    CHECK(b.ok() && b.value().place_id == 606849621 && b.value().server_id == "0f1c-77");
    auto follow = launch::parse_launch_link("roblox://experiences/start?userId=1");
    CHECK(follow.ok() && follow.value().place_id == 0);
}

TEST(launch_links_reject_hostile_input) {
    CHECK(!launch::parse_launch_link("https://example.com/?placeId=1").ok());
    CHECK(!launch::parse_launch_link("roblox://placeId=99999999999999999999").ok());
    CHECK(!launch::parse_launch_link("roblox://placeId=12x").ok());
    CHECK(!launch::parse_launch_link("roblox://placeId=12&gameInstanceId=a<script>").ok());
    CHECK(!launch::parse_launch_link("roblox://placeId=12\" --evil").ok());
}

TEST(place_references_from_links_and_ids) {
    auto a = launch::parse_place_reference("  https://www.roblox.com/games/920587237/Adopt-Me?privateServerLinkCode=1 ");
    CHECK(a && a->place_id == 920587237 && a->name == "Adopt Me");
    auto b = launch::parse_place_reference("4924922222");
    CHECK(b && b->place_id == 4924922222 && b->name.empty());
    auto c2 = launch::parse_place_reference("roblox://experiences/start?placeId=606849621");
    CHECK(c2 && c2->place_id == 606849621);
    auto d = launch::parse_place_reference("https://www.roblox.com/games/1818");
    CHECK(d && d->place_id == 1818 && d->name.empty());
    CHECK(!launch::parse_place_reference("hello"));
    CHECK(!launch::parse_place_reference("0"));
    CHECK(!launch::parse_place_reference("https://www.roblox.com/games/x"));
    CHECK(!launch::parse_place_reference(""));
}

TEST(json_peek_reads_fields_and_unescapes) {
    const std::string games = R"({"data":[{"id":1,"rootPlaceId":2,"name":"Café \"Run\" 🚀","creator":{"name":"x"}}]})";
    CHECK(core::json_string_field(games, "name", games.find("\"data\"")) == "Caf\xC3\xA9 \"Run\" \xF0\x9F\x9A\x80");
    CHECK(core::json_int_field(R"({"universeId": 1686885941})", "universeId") == 1686885941);
    CHECK(!core::json_int_field(R"({"universeId":null})", "universeId"));
    CHECK(!core::json_string_field(R"({"name":"unterminated)", "name"));
}

TEST(join_line_parses) {
    // Shape copied from a real client log (ids changed).
    auto j = launch::parse_join_line("2026-12-08T21:36:38.188Z,4548.188965,b6c0,6 [FLog::Output] ! Joining game 'abc-123' place 1818 at 128.116.1.2");
    CHECK(j && j->place_id == 1818 && j->server_id == "abc-123" && j->address == "128.116.1.2");
    CHECK(!launch::parse_join_line("unrelated line"));
    CHECK(launch::parse_server_line("2026-12-08T21:36:39.201Z,4549.201965,b6c0,6 [FLog::Network] serverId: 128.116.1.2|51670") == "128.116.1.2");
    CHECK(!launch::parse_server_line("[FLog::Network] UDMUX Address = 128.116.1.2, Port = 51670 | RCC Server Address = 10.0.0.1, Port = 51670"));
    CHECK(!launch::parse_server_line("serverId: 128.116.1.2/x|51670") && !launch::parse_server_line("serverId: example.com|51670"));
}

TEST(server_place_reads_ipinfo) {
    CHECK(launch::server_place(R"({"ip": "128.116.0.1", "city": "Ashburn", "region": "Virginia", "country": "US", "org": "AS22697 Roblox"})") ==
          "Ashburn, Virginia, US");
    CHECK(launch::server_place(R"({"city": "Singapore", "region": "Singapore", "country": "SG"})") == "Singapore, SG");
    CHECK(launch::server_place(R"({"ip": "10.0.0.1", "bogon": true})").empty());
}

// ---------- the whole pre-flight sequence, on the fake platform ----------

struct Rig {
    platform::FakeClientHost host;  // declared first: outlives the kernel that references it
    core::ModuleHost kernel{[](std::string_view, std::string_view) {}};
    std::vector<c::evt::StageChanged> stages;
    std::vector<c::evt::GameJoined> joins;
    std::vector<std::string> servers;

    Rig() {
        flags::FlagCatalog catalog;
        catalog.add({"FFlagA", flags::FlagType::Bool, true});
        catalog.add({"DFIntB", flags::FlagType::Int, true});
        catalog.add({"FFlagBanned", flags::FlagType::Bool, false});

        loadouts::LoadoutRegistry reg;
        (void)reg.add({"Base", "", {{"FFlagA", B(false)}, {"DFIntB", I(60)}}});
        (void)reg.add({"Competitive", "Base", {{"DFIntB", I(240)}, {"FFlagBanned", B(true)}}});
        reg.bind(1818, "Competitive");

        kernel.add(std::make_unique<launch::LaunchModule>(host));  // added first: the kernel must reorder
        kernel.add(std::make_unique<flags::FlagsModule>(host, std::move(catalog)));
        kernel.add(std::make_unique<loadouts::LoadoutsModule>(std::move(reg)));
        CHECK(kernel.start_all().ok());
        kernel.events().subscribe<c::evt::StageChanged>([this](const c::evt::StageChanged& e) { stages.push_back(e); });
        kernel.events().subscribe<c::evt::GameJoined>([this](const c::evt::GameJoined& e) { joins.push_back(e); });
        kernel.events().subscribe<c::evt::ServerConnected>([this](const c::evt::ServerConnected& e) { servers.push_back(e.address); });
    }

    core::Result<c::cmd::Launch::Reply> launch(bool skip_verify = false, const char* link = player_link) {
        return kernel.commands().send(c::cmd::Launch{link, skip_verify});
    }
    std::shared_ptr<const c::state::LaunchState> state() { return kernel.state().get<c::state::LaunchState>(); }
};

TEST(preflight_runs_every_stage_and_restores_flags) {
    Rig rig;
    rig.host.installed = "v1";
    rig.host.latest = "v2";
    rig.host.settings = "{\"Mine\": true}\n";
    rig.host.log_lines = {"noise", "! Joining game 'abc-123' place 1818 at 10.0.0.7", "[FLog::Network] serverId: 128.116.1.2|51670"};

    CHECK(rig.launch().ok());
    CHECK((rig.host.installs == std::vector<std::string>{"v2"}));
    CHECK(rig.host.settings_while_running == "{\n  \"DFIntB\": 240,\n  \"FFlagA\": false\n}\n");
    CHECK(rig.host.settings == "{\"Mine\": true}\n");  // Stand down put the user's file back
    CHECK(rig.host.started_links.size() == 1 && rig.host.started_links[0] == player_link);
    CHECK(rig.joins.size() == 1 && rig.joins[0].server_id == "abc-123");
    CHECK((rig.servers == std::vector<std::string>{"128.116.1.2"}));

    auto st = rig.state();
    for (auto s : st->stages) CHECK(s == c::StageStatus::Done);
    CHECK(st->loadout == "Competitive");
    for (const auto& lines : st->logs)
        for (const auto& line : lines) CHECK(line.find("SECRET-TICKET") == std::string::npos);

    auto fs = rig.kernel.state().get<c::state::FlagsState>();
    CHECK(fs->warnings.size() == 1 && fs->warnings[0].starts_with("FFlagBanned"));
    const auto& dfint = fs->flags[0];  // sorted: DFIntB first
    CHECK(dfint.key == "DFIntB" && dfint.chain.size() == 2 && dfint.chain.back().source == "loadout Competitive");
    CHECK(rig.stages.size() == 12);  // Running + Done for each of six stages
}

TEST(preflight_without_fastflags_gives_roblox_an_empty_file_then_puts_it_back) {
    Rig rig;
    rig.host.settings = "{\"FromAnotherTool\": true}\n";
    CHECK(rig.launch(false, "roblox://experiences/start?placeId=5").ok());
    CHECK(rig.host.settings_while_running == "{}\n");
    CHECK(rig.host.settings == "{\"FromAnotherTool\": true}\n");
}

TEST(preflight_adds_player_fastflags_and_opens_the_app_without_a_link) {
    Rig rig;
    const std::vector<c::FlagAssignment> mine{{"DFIntB", I(144), c::Layer::Session, "FastFlag Settings"},
                                              {"FFlagNotInCatalog", B(true), c::Layer::Session, "FastFlag Settings"}};
    CHECK(rig.kernel.commands().send(c::cmd::Launch{"", false, false, mine}).ok());
    CHECK(rig.host.started_links.size() == 1 && rig.host.started_links[0].empty());
    CHECK(rig.host.settings_while_running == "{\n  \"DFIntB\": 144,\n  \"FFlagNotInCatalog\": true\n}\n");
}

TEST(preflight_cancelled_before_roblox_starts_puts_the_file_back) {
    Rig rig;
    rig.host.settings = "{\"Mine\": true}\n";
    std::atomic<bool> cancel = false;
    rig.kernel.events().subscribe<c::evt::StageChanged>([&](const c::evt::StageChanged& e) {
        if (e.stage == c::Stage::Configure && e.status == c::StageStatus::Done) cancel = true;  // Cancel pressed mid-launch
    });
    auto r = rig.kernel.commands().send(c::cmd::Launch{player_link, false, false, {}, &cancel});
    CHECK(!r.ok() && r.error().code == "cancelled");
    CHECK(rig.host.started_links.empty());
    CHECK(rig.host.settings == "{\"Mine\": true}\n");
}

TEST(fastflags_parse_values_and_point_at_mistakes) {
    auto r = flags::parse_fastflags("{\n \"FFlagA\": true,\n \"DFIntB\": 144, \"FStringC\": \"x\\\"y\", \"DFIntD\": \"60\",\n}",
                                    c::Layer::Session, "FastFlag Settings");
    CHECK(r.ok() && r.value().size() == 4);
    if (!r.ok() || r.value().size() != 4) return;
    CHECK(std::get<bool>(r.value()[0].value));
    CHECK(std::get<std::int64_t>(r.value()[1].value) == 144);
    CHECK(std::get<std::string>(r.value()[2].value) == "x\"y");
    CHECK(std::get<std::string>(r.value()[3].value) == "60");
    CHECK(r.value()[0].layer == c::Layer::Session && r.value()[0].source == "FastFlag Settings");

    auto none = flags::parse_fastflags("  \n ", c::Layer::Session, "");
    CHECK(none.ok() && none.value().empty());
    auto bad = flags::parse_fastflags("{\n \"A\": true\n \"B\": 1}", c::Layer::Session, "");
    CHECK(!bad.ok() && bad.error().message == "line 3: expected , or } after the value");
    CHECK(!flags::parse_fastflags("{\"A\": [1]}", c::Layer::Session, "").ok());
    CHECK(!flags::parse_fastflags("{\"A\": tru}", c::Layer::Session, "").ok());
    CHECK(!flags::parse_fastflags("{\"A\": 1} x", c::Layer::Session, "").ok());
}

static const flags::Preset& preset(const std::vector<flags::Preset>& all, std::string_view title) {
    return *std::ranges::find(all, title, [](const flags::Preset& p) { return std::string_view(p.title); });
}

TEST(fastflag_switches_read_and_write_the_players_list) {
    auto parsed = flags::parse_fastflags(
        "{\"FFlagDebugSkyGray\": \"True\", \"FFlagMine\": 5, \"DFFlagTextureQualityOverrideEnabled\": true, \"DFIntTextureQualityOverride\": 0}",
        c::Layer::Session, "FastFlag Settings");
    CHECK(parsed.ok());
    if (!parsed.ok()) return;
    auto list = parsed.value();
    const auto& sky = preset(flags::graphics_presets(), "Gray sky");
    const auto& textures = preset(flags::graphics_presets(), "Texture quality");
    CHECK(flags::matching_option(sky, list) == 1);       // "True" as text counts as on
    CHECK(flags::matching_option(textures, list) == 1);  // Lowest, typed as true and 0
    CHECK(flags::matching_option(preset(flags::graphics_presets(), "Anti-aliasing (MSAA)"), list) == 0);  // unset: Roblox decides

    flags::apply_option(textures, 3, list);  // Medium
    CHECK(flags::matching_option(textures, list) == 3);
    flags::apply_option(sky, 0, list);
    CHECK(flags::matching_option(sky, list) == 0);
    CHECK(list.size() == 3 && list[0].key == "FFlagMine");  // other flags stay, in order

    list.push_back({"DFIntTextureQualityOverride", I(7), c::Layer::Session, ""});
    CHECK(flags::matching_option(textures, list) == -1);  // set some other way: no option claims it

    // Performance's shortcut writes the same flags FastFlag Settings reads.
    flags::apply_option(preset(flags::performance_presets(), "Lower texture quality"), 1, list);
    CHECK(flags::matching_option(textures, list) == 1);
    CHECK(std::ranges::count(list, std::string("DFIntTextureQualityOverride"), &c::FlagAssignment::key) == 1);
}

TEST(preflight_can_start_roblox_ahead_of_other_apps) {
    Rig rig;
    CHECK(rig.kernel.commands().send(c::cmd::Launch{.link = player_link, .high_priority = true}).ok());
    CHECK(rig.host.started_high_priority);
    CHECK(rig.launch().ok());
    CHECK(!rig.host.started_high_priority);
}

TEST(preflight_scrubs_at_verify_then_launches_anyway) {
    Rig rig;
    rig.host.installed = "v1";
    rig.host.latest = "v2";
    rig.host.fail_install = true;

    auto r = rig.launch();
    CHECK(!r.ok());
    CHECK(rig.state()->message == "Scrubbed at Verify: download failed");
    CHECK(rig.state()->stages[size_t(c::Stage::Configure)] == c::StageStatus::Pending);
    CHECK(rig.host.writes.empty());  // nothing touched before the scrub

    CHECK(rig.launch(/*skip_verify=*/true).ok());
    CHECK(rig.state()->stages[size_t(c::Stage::Verify)] == c::StageStatus::Skipped);
    CHECK(rig.state()->message.empty());
}

TEST(preflight_scrubbed_after_configure_reverts_flags) {
    Rig rig;
    rig.host.fail_start = true;  // no settings file to begin with

    CHECK(!rig.launch().ok());
    CHECK(rig.state()->message == "Scrubbed at Ignite: client did not start");
    CHECK(rig.host.writes.size() == 2);  // loadout flags, then the delete that restores "no file"
    CHECK(!rig.host.settings.has_value());
}

// ---------- features ----------

namespace fs = std::filesystem;

// A fresh folder under the temp folder, removed when the test ends.
struct TempDir {
    fs::path path;
    TempDir() {
        path = fs::temp_directory_path() / ("nexus-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

static void put(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

static std::string slurp(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}

TEST(json_reads_nested_values_and_rejects_bad_text) {
    auto j = core::Json::parse(R"({"a":[1,2,{"b":"x\"y"}],"n":-3.5e2,"t":true,"z":null,"big":1234567890123456789})");
    CHECK(j.has_value());
    CHECK((*j)["a"][2]["b"].string() == "x\"y");
    CHECK((*j)["big"].integer() == 1234567890123456789);
    CHECK((*j)["t"].kind == core::Json::Kind::Bool && (*j)["t"].flag);
    CHECK((*j)["missing"]["deeper"][3].kind == core::Json::Kind::Null);
    CHECK(!(*j)["n"].integer().has_value());  // -350 written as a float isn't an id
    CHECK(!core::Json::parse("{\"a\":}"));
    CHECK(!core::Json::parse("[1,2"));
    CHECK(!core::Json::parse("{} trailing"));
    CHECK(!core::Json::parse(std::string(100, '[') + std::string(100, ']')));  // deeper than 64
}

using contracts::Key;

// Records what a macro does; time moves only when the macro sleeps.
struct FakeInput : macros::Input {
    int clock = 0;
    std::vector<std::pair<int, std::string>> log;
    std::function<bool(int)> front = [](int) { return true; };
    std::function<bool(Key, int)> pressed = [](Key, int) { return false; };
    std::atomic<bool>* quit = nullptr;
    int quit_at = -1;

    bool in_front() override { return front(clock); }
    bool held(Key k) override { return pressed(k, clock); }
    void key(Key k, bool down) override { log.push_back({clock, contracts::key_label(k) + (down ? " down" : " up")}); }
    void mouse(int b, bool down) override { log.push_back({clock, "mouse" + std::to_string(b) + (down ? " down" : " up")}); }
    void move(int x, int y) override { log.push_back({clock, "move " + std::to_string(x) + "," + std::to_string(y)}); }
    void scroll(int n) override { log.push_back({clock, "scroll " + std::to_string(n)}); }
    void text(const std::string& t) override { log.push_back({clock, "type " + t}); }
    void sleep(int ms) override {
        clock += ms;
        if (quit && quit_at >= 0 && clock >= quit_at) *quit = true;
    }
    std::vector<std::string> events() const {
        std::vector<std::string> out;
        for (const auto& e : log) out.push_back(e.second);
        return out;
    }
};

TEST(macro_runs_steps_in_order) {
    auto s = macros::parse("# a comment\n; another\npress e\nclick right 10 20\nscroll down 2\ntype hi\nrepeat 2\npress 1\nend\n");
    CHECK(s.ok());
    if (!s.ok()) return;
    CHECK(macros::describe(s.value()) == "Set a key to start and stop it.");
    std::atomic<bool> quit{false};
    FakeInput in;
    macros::run(s.value(), in, quit);
    CHECK((in.events() == std::vector<std::string>{"E down", "E up", "move 10,20", "mouse1 down", "mouse1 up", "scroll -2", "type hi",
                                                   "1 down", "1 up", "1 down", "1 up"}));
    CHECK(in.clock >= 3 * 50 + 30);  // three presses held and spaced, one click held
}

TEST(macro_parser_explains_mistakes) {
    const auto error = [](const char* text) {
        auto r = macros::parse(text);
        return r.ok() ? std::string() : r.error().message;
    };
    CHECK(error("").size() > 0);
    CHECK(error("press nosuchkey").starts_with("Line 1"));
    CHECK(error("press a\nwait -1").starts_with("Line 2"));
    CHECK(error("repeat\npress e\nend").size() > 0);  // forever, with nothing to slow it down
    CHECK(error("repeat 3\npress e").size() > 0);      // no end
    CHECK(error("end").size() > 0);
    CHECK(error("toggle f6\nrepeat\npress e\nwait 0.1\nend").empty());
    CHECK(macros::describe(macros::parse("toggle f6\npress e").value()) == "Press F6 to start and stop it.");
    CHECK(macros::describe(macros::parse("repeat\npress e\nwait 1\nend").value()) == "Set a key to start and stop it.");
}

TEST(macro_toggle_key_starts_and_stops_it) {
    auto s = macros::parse("toggle f6\nrepeat\npress a\nwait 0.1\nend");
    CHECK(s.ok());
    if (!s.ok()) return;
    std::atomic<bool> quit{false};
    FakeInput in;
    in.pressed = [](Key k, int t) { return k == Key::F6 && ((t >= 100 && t < 120) || (t >= 600 && t < 620)); };
    in.quit = &quit;
    in.quit_at = 1000;
    macros::run(s.value(), in, quit);
    int downs = 0, ups = 0;
    for (const auto& [t, e] : in.log) {
        if (e == "A down") {
            ++downs;
            CHECK(t >= 100 && t < 600);  // only between the two F6 presses
        }
        if (e == "A up") ++ups;
    }
    CHECK(downs >= 3 && downs <= 4);
    CHECK(ups >= downs);  // nothing left held down
}

TEST(macro_pauses_while_roblox_is_not_in_front) {
    auto s = macros::parse("down w\nwait 1\nup w\npress e");
    CHECK(s.ok());
    if (!s.ok()) return;
    std::atomic<bool> quit{false};
    FakeInput in;
    in.front = [](int t) { return t < 200 || t >= 400; };
    macros::run(s.value(), in, quit);
    bool released = false;
    for (const auto& [t, e] : in.log) {
        if (e.ends_with(" down")) CHECK(t < 200 || t >= 400);  // never presses into another app
        if (e == "W up" && t >= 200 && t < 400) released = true;
    }
    CHECK(released);  // let go of W when Roblox lost focus
    CHECK(in.events().back() == "E up");
}

TEST(macro_library_lists_switches_and_adds_files) {
    TempDir dir;
    macros::Library lib(dir.path / "Macros");
    CHECK(lib.list(0).empty());
    auto made = lib.add_new(606849621);
    CHECK(made.ok() && made.value().filename() == "New macro.txt");
    auto entries = lib.list(606849621);
    CHECK(entries.size() == 1 && entries[0].enabled && !entries[0].broken && !entries[0].ahk);
    CHECK(lib.places() == std::vector<std::int64_t>{606849621});
    CHECK(lib.set_enabled(entries[0].file, false).ok());
    CHECK(!lib.list(606849621)[0].enabled);
    CHECK(lib.set_enabled(entries[0].file, true).ok());
    CHECK(lib.list(606849621)[0].enabled);

    put(lib.folder(0) / "Bad.txt", "press nosuchkey");
    put(lib.folder(0) / "Script.ahk", "#Requires AutoHotkey v2.0\nF1::Send \"x\"\n");
    put(lib.folder(0) / "Noted.ahk", "#Requires AutoHotkey v2.0\r\n;\r\n  ;; Right-click also parries.  \r\nRButton::f\r\n; later note\r\n");
    put(lib.folder(0) / "notes.md", "not a macro");
    auto all = lib.list(0);
    CHECK(all.size() == 3);
    for (const auto& e : all) {
        if (e.name == "Bad") CHECK(e.broken && e.about.starts_with("Line 1"));
        if (e.name == "Script") CHECK(e.ahk && e.v2 && !e.broken && e.about == "AutoHotkey v2 script");
        if (e.name == "Noted") CHECK(e.ahk && e.v2 && e.about == "Right-click also parries.");
    }
    put(dir.path / "tool.exe", "MZ");
    CHECK(!lib.add_copy(0, dir.path / "tool.exe").ok());
    auto copy = lib.add_copy(0, lib.folder(0) / "Bad.txt");
    CHECK(copy.ok() && copy.value().filename() == "Bad 2.txt");
}

TEST(macro_library_sorts_kinds_and_sets_keys) {
    TempDir dir;
    macros::Library lib(dir.path / "Macros");
    const auto game = lib.folder(4111023553);
    put(game / "Silentheart" / "Mayhem.ahk", "#Requires AutoHotkey v2.0\r\n; Five attacks.\r\nBind := \"\"  ; the key\r\nFlowKey := \"\"\r\n");
    put(game / "Loose.ahk", "#Requires AutoHotkey v2.0\nF1::Send \"x\"\n");
    put(game / "Chat" / "Hi.txt", "# says hi\n\ntype hi\n");
    put(game / ".hidden" / "Skip.txt", "toggle F6\npress e\n");
    std::vector<macros::Entry> all = lib.list(4111023553);
    const auto find = [&](const std::string& name) {
        const auto it = std::ranges::find(all, name, &macros::Entry::name);
        return it == all.end() ? macros::Entry{} : *it;
    };
    CHECK(all.size() == 3);
    const auto mayhem = find("Mayhem"), loose = find("Loose"), hi = find("Hi");
    CHECK(mayhem.category == "Silentheart" && mayhem.takes_key && mayhem.key.empty() && mayhem.about == "Five attacks.");
    CHECK(loose.category.empty() && !loose.takes_key);
    CHECK(hi.category == "Chat" && hi.takes_key && hi.key.empty() && hi.about == "Set a key to start and stop it.");

    CHECK(lib.set_key(mayhem, "XButton1").ok());
    CHECK(slurp(mayhem.file) == "#Requires AutoHotkey v2.0\r\n; Five attacks.\r\nBind := \"XButton1\"  ; the key\r\nFlowKey := \"\"\r\n");
    CHECK(!lib.set_key(mayhem, "a\" b").ok());  // the key goes into the script as text
    CHECK(!lib.set_key(loose, "z").ok());       // no Bind line: it sets its own keys
    CHECK(!lib.set_key(hi, "XButton1").ok());   // Nexus macros take keyboard keys
    CHECK(lib.set_key(hi, "F7").ok());
    CHECK(slurp(hi.file) == "# says hi\n\ntoggle F7\ntype hi\n");
    CHECK(lib.set_key(hi, "z").ok());
    CHECK(slurp(hi.file) == "# says hi\n\ntoggle z\ntype hi\n");
    all = lib.list(4111023553);
    CHECK(find("Mayhem").key == "XButton1" && find("Hi").key == "Z" && find("Hi").about == "Press Z to start and stop it.");

    CHECK(lib.set_enabled(mayhem.file, false).ok());
    CHECK(slurp(dir.path / "Macros" / "disabled.txt") == "4111023553/Silentheart/Mayhem.ahk\n");
    all = lib.list(4111023553);
    CHECK(!find("Mayhem").enabled && find("Hi").enabled);
    const auto made = lib.add_new(4111023553, "Chat");
    CHECK(made.ok() && made.value() == game / "Chat" / "New macro.txt");
    CHECK(!lib.add_new(4111023553, "..").ok() && !lib.add_new(4111023553, "a/b").ok());
}

TEST(roblox_api_reads_public_answers_only) {
    CHECK(account::valid_username("Roblox"));
    CHECK(account::valid_username("a_b_9"));
    CHECK(!account::valid_username("ab"));
    CHECK(!account::valid_username("has space"));
    CHECK(!account::valid_username("waytoolongusername_123"));
    auto u = account::parse_lookup(R"({"data":[{"requestedUsername":"roblox","hasVerifiedBadge":true,"id":1,"name":"Roblox","displayName":"Roblox"}]})");
    CHECK(u.ok() && u.value().id == 1 && u.value().name == "Roblox" && u.value().display_name == "Roblox");
    CHECK(!account::parse_lookup(R"({"data":[]})").ok());
    CHECK(!account::parse_lookup("not json").ok());

    auto url = account::parse_image_url(R"({"data":[{"targetId":1,"state":"Completed","imageUrl":"https://tr.rbxcdn.com/abc/150/150/AvatarHeadshot/Png/noFilter","version":"x"}]})");
    CHECK(url && url->host == "tr.rbxcdn.com" && url->path == "/abc/150/150/AvatarHeadshot/Png/noFilter");
    CHECK(!account::parse_image_url(R"({"data":[{"imageUrl":"https://evil.example.com/a.png"}]})"));
    CHECK(!account::parse_image_url(R"({"data":[{"imageUrl":"https://tr.rbxcdn.com.evil.com/a.png"}]})"));
    CHECK(!account::parse_image_url(R"({"data":[{"imageUrl":"https://evilrbxcdn.com/a.png"}]})"));
    CHECK(!account::parse_image_url(R"({"data":[{"imageUrl":"http://tr.rbxcdn.com/a.png"}]})"));

    auto favs = account::parse_favorites(
        R"({"previousPageCursor":null,"nextPageCursor":null,"data":[{"id":13058,"name":"Natural Disaster Survival","rootPlace":{"id":189707,"type":"Place"}},{"id":5,"name":"No place"}]})");
    CHECK(favs.size() == 1 && favs[0].place_id == 189707 && favs[0].name == "Natural Disaster Survival");
}

TEST(basic_settings_edit_only_the_value) {
    std::string xml = R"(<roblox><Item class="UserGameSettings"><Properties><int name="FramerateCap">240</int>)"
                      R"(<bool name="Fullscreen">false</bool><float name="MasterVolume">0.100000001</float></Properties></Item></roblox>)";
    CHECK(tweaks::basic_setting(xml, "FramerateCap") == "240");
    CHECK(tweaks::basic_setting(xml, "MasterVolume") == "0.100000001");
    CHECK(!tweaks::basic_setting(xml, "Missing"));
    CHECK(tweaks::set_basic_setting(xml, "FramerateCap", "144"));
    CHECK(tweaks::basic_setting(xml, "FramerateCap") == "144");
    CHECK(!tweaks::set_basic_setting(xml, "Missing", "1"));
    CHECK(!tweaks::set_basic_setting(xml, "Fullscreen", "<true>"));
    CHECK(xml.find(R"(<bool name="Fullscreen">false</bool>)") != std::string::npos);
    for (const auto& s : tweaks::basic_settings())  // every choice has a label for each value
        CHECK(s.kind != tweaks::SettingKind::Choice || s.labels.size() == s.values.size());
}

TEST(mods_go_in_and_come_back_out) {
    TempDir dir;
    const auto mods = dir.path / "Mods", client = dir.path / "client", backup = dir.path / "backup";
    put(mods / "content/sounds/ouch.ogg", "mine");
    put(mods / "content/fonts/extra.ttf", "new");
    put(client / "content/sounds/ouch.ogg", "roblox");
    auto n = tweaks::apply_mods(mods, client, backup);
    CHECK(n.ok() && n.value() == 2);
    CHECK(slurp(client / "content/sounds/ouch.ogg") == "mine");
    CHECK(fs::exists(client / "content/fonts/extra.ttf"));
    CHECK(tweaks::mods_applied(backup));
    CHECK(tweaks::revert_mods(backup).ok());
    CHECK(slurp(client / "content/sounds/ouch.ogg") == "roblox");
    CHECK(!fs::exists(client / "content/fonts/extra.ttf"));
    CHECK(!tweaks::mods_applied(backup));
    CHECK(tweaks::revert_mods(backup).ok());  // nothing applied: nothing to do
}

TEST(profiles_save_and_load_settings_files) {
    TempDir dir;
    const auto data = dir.path / "data", root = dir.path / "Profiles";
    const std::vector<std::string> files = {"fastflags.json", "settings.txt"};
    put(data / "fastflags.json", "{\"A\":1}");
    put(data / "settings.txt", "theme=white\n");
    CHECK(tweaks::save_profile(root, "Competitive", data, files).ok());
    put(data / "fastflags.json", "{}");
    CHECK(tweaks::load_profile(root, "Competitive", data, files).ok());
    CHECK(slurp(data / "fastflags.json") == "{\"A\":1}");
    CHECK(tweaks::list_profiles(root) == std::vector<std::string>{"Competitive"});
    CHECK(!tweaks::valid_profile_name(""));
    CHECK(!tweaks::valid_profile_name("../x"));
    CHECK(!tweaks::save_profile(root, "../evil", data, files).ok());
    CHECK(!tweaks::load_profile(root, "Missing", data, files).ok());
}

TEST(discord_messages_are_valid_json) {
    CHECK(tweaks::valid_discord_app_id("123456789012345678"));
    CHECK(!tweaks::valid_discord_app_id("12345"));
    CHECK(!tweaks::valid_discord_app_id("12345678901234567x"));
    auto h = core::Json::parse(tweaks::discord_hello("123456789012345678"));
    CHECK(h && (*h)["client_id"].string() == "123456789012345678" && (*h)["v"].integer() == 1);
    auto j = core::Json::parse(tweaks::discord_activity(42, "Game \"Q\"", 606849621, 1700000000, 7));
    CHECK(j.has_value());
    if (!j) return;
    CHECK((*j)["cmd"].string() == "SET_ACTIVITY");
    CHECK((*j)["args"]["pid"].integer() == 42);
    CHECK((*j)["args"]["activity"]["details"].string() == "Playing Game \"Q\"");
    CHECK((*j)["args"]["activity"]["timestamps"]["start"].integer() == 1700000000);
    CHECK((*j)["args"]["activity"]["buttons"][0]["url"].string() == "https://www.roblox.com/games/606849621");
}

TEST(game_icons_come_only_from_roblox_image_servers) {
    auto icons = account::parse_game_icons(
        R"({"data":[{"targetId":189707,"state":"Completed","imageUrl":"https://tr.rbxcdn.com/180DAY-ac1c/150/150/Image/Png/noFilter","version":"TN3"},)"
        R"({"targetId":5,"state":"Blocked","imageUrl":""},{"targetId":6,"state":"Completed","imageUrl":"https://evil.example.com/x.png"}]})");
    CHECK(icons.size() == 1 && icons[0].first == 189707 && icons[0].second.host == "tr.rbxcdn.com");
    CHECK(account::game_icons_path({1, 2}) == "/v1/places/gameicons?placeIds=1,2&returnPolicy=PlaceHolder&size=150x150&format=Png&isCircular=false");
    CHECK(account::parse_game_icons("not json").empty());
}

TEST(lotus_types_loading_then_blooms_and_blows_away) {
    CHECK(ui::Lotus::typed(1.0f).starts_with("loading..."));  // where lotus.py types "bloom"
    CHECK(ui::Lotus::typed(2.0f).empty());
    ui::Lotus flower;
    const auto shown = [&](float t) {
        const auto& cells = flower.frame(t, 100, 30, 2.0f);
        return std::count_if(cells.begin(), cells.end(), [](const ui::Lotus::Cell& c) { return c.glyph != 0; });
    };
    CHECK(shown(0.5f) == 0);    // only the typing at first
    CHECK(shown(5.5f) > 300);   // in full bloom
    const auto& bloom = flower.frame(5.5f, 100, 30, 2.0f);
    const auto has = [&](auto test) { return std::any_of(bloom.begin(), bloom.end(), [&](const ui::Lotus::Cell& c) { return c.glyph && test(c.rgb); }); };
    CHECK(has([](unsigned rgb) { return (rgb >> 16) < 150; }));             // dark pink in the shade
    CHECK(has([](unsigned rgb) { return ((rgb >> 8) & 255) > 200; }));      // near white in the light
    CHECK(shown(ui::Lotus::loop_seconds - 0.01f) == 0);  // blown away before the loop starts again
}

TEST(shrink_averages_without_darkening_edges) {
    // 2x2: opaque red, see-through black, see-through black, opaque red -> one pixel, red at half cover
    platform::Image in{2, 2, {255, 0, 0, 255, 0, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 255}};
    const auto one = app::shrink(in, 1);
    CHECK(one.width == 1 && one.rgba.size() == 4);
    CHECK(one.rgba[0] == 255 && one.rgba[1] == 0 && one.rgba[3] == 128);
    CHECK(app::shrink(in, 4).width == 2);  // never grows
    platform::Image grey{3, 3, std::vector<unsigned char>(36, 100)};
    const auto g = app::shrink(grey, 2);
    CHECK(g.width == 2 && g.rgba[0] == 100 && g.rgba[3] == 100 && g.rgba[15] == 100);
}

TEST(update_reads_the_release_and_swaps_the_program_in) {
    // Shaped like GitHub's answer about the release tagged "latest" (December 2026), trimmed.
    const std::string release = R"j({"name": "Nexus (newest build)", "target_commitish": "7a5b3366e8227d2c9c388ece8828e288811be745", )j"
                                R"("assets": [{"name": "Nexus-Mac.zip", "uploader": {"login": "github-actions[bot]"}, "size": 2019543}, )"
                                R"({"name": "nexus.exe", "uploader": {"login": "github-actions[bot]"}, "size": 1610752}]})";
    const auto r = update::parse_release(release);
    CHECK(r && r->commit == "7a5b3366e8227d2c9c388ece8828e288811be745" && r->exe_size == 1610752);
    CHECK(!update::parse_release(R"({"target_commitish": "main", "assets": [{"name": "nexus.exe", "size": 5}]})"));
    CHECK(!update::parse_release(R"({"target_commitish": "7a5b3366e8227d2c9c388ece8828e288811be745", "assets": []})"));
    CHECK(!update::parse_release("Not Found"));

    TempDir dir;
    const auto exe = dir.path / "nexus.exe";
    put(exe, "first");
    CHECK(update::replace_program(exe, "second").ok());
    CHECK(slurp(exe) == "second" && slurp(dir.path / "nexus.exe.old") == "first");
    CHECK(update::replace_program(exe, "third").ok());  // the first one goes now
    CHECK(slurp(exe) == "third" && slurp(dir.path / "nexus.exe.old") == "second" && !fs::exists(dir.path / "nexus.exe.new"));
}

// ---------- key lock ----------

TEST(license_file_round_trips_and_expires) {
    using namespace license;
    const auto s = parse_saved(format_saved({"ABCD1234-EF567890", 1000}));
    CHECK(s.key == "ABCD1234-EF567890" && s.checked == 1000);
    const auto t = parse_saved(format_saved({"ABCD1234", 5, "0a1b", "c2d3"}));
    CHECK(t.machine == "0a1b" && t.seal == "c2d3");
    CHECK(parse_saved("key=bad\"key\r\nchecked=5\r\n").key.empty());  // a hand-edited file can't slip quotes into the request
    constexpr std::int64_t day = 86400;
    CHECK(still_good({"ABCD1234", 0}, 13 * day));
    CHECK(!still_good({"ABCD1234", 0}, 14 * day));
    CHECK(!still_good({"ABCD1234", 3 * day}, day));  // checked "in the future": the clock was moved back
    CHECK(!still_good({"", 0}, 0));
}

TEST(license_keys_are_cleaned_and_answers_read) {
    using namespace license;
    CHECK(clean_key("  1A2B3C4D-5E6F7A8B \n") == "1A2B3C4D-5E6F7A8B");
    CHECK(!clean_key("short") && !clean_key("1A2B3C4D\"},\"x\":\"") && !clean_key(std::string(65, 'A')));
    CHECK(verify_body("prod", "1A2B3C4D", false) == R"({"product_id":"prod","license_key":"1A2B3C4D","increment_uses_count":"false"})");
    const std::string good = R"({"success": true, "uses": 3, "purchase": {"refunded": false, "disputed": false, "dispute_won": false, )"
                             R"("chargebacked": false, "subscription_ended_at": null}})";
    CHECK(read_answer(good, true).ok);
    CHECK(!read_answer("", false).ok);
    CHECK(!read_answer(R"({"success":false,"message":"That license does not exist for the provided product."})", false).ok);
    const auto with = [&](const std::string& from, const std::string& to) {
        auto s = good;
        s.replace(s.find(from), from.size(), to);
        return s;
    };
    CHECK(!read_answer(with("\"refunded\": false", "\"refunded\": true"), false).ok);
    CHECK(!read_answer(with("\"chargebacked\": false", "\"chargebacked\": true"), false).ok);
    CHECK(!read_answer(with("\"disputed\": false", "\"disputed\": true"), false).ok);
    CHECK(read_answer(with("\"disputed\": false, \"dispute_won\": false", "\"disputed\": true, \"dispute_won\": true"), false).ok);
    CHECK(!read_answer(with("\"subscription_ended_at\": null", "\"subscription_ended_at\": \"2026-12-01T00:00:00Z\""), false).ok);
    CHECK(!read_answer(with("\"uses\": 3", "\"uses\": 6"), true).ok);
    CHECK(read_answer(with("\"uses\": 3", "\"uses\": 6"), false).ok);  // later checks don't count PCs
}

// ---------- parties ----------

TEST(party_codes_and_messages) {
    CHECK(party::new_code(0) == "AAAA" && party::new_code(25) == "ZAAA" && party::new_code(26) == "ABAA");
    CHECK(party::clean_code(" ab cd ") == "ABCD");
    CHECK(!party::clean_code("ABC") && !party::clean_code("ABCDE") && !party::clean_code("AB1D"));
    const party::Member m{"1a2b3c4d", "Edward Yuset", 72, false};
    const auto back = party::decode(party::encode(m));
    CHECK(back && back->id == m.id && back->name == m.name && back->health == 72 && !back->leaving);
    const auto bye = party::decode(party::encode({"1a2b3c4d", "x", -1, true}));
    CHECK(bye && bye->leaving);
    const auto cleaned = party::decode(party::encode({"1a2b3c4d", "a|b\nc", 5, false}));
    CHECK(cleaned && cleaned->name == "a b c");
    CHECK(!party::decode("nexus1|1a2b3c4d|101|x") && !party::decode("nexus1|zzzzzzzz|5|x") && !party::decode("nexus1|1a2b3c4d|5|"));
    CHECK(!party::decode("other|1a2b3c4d|5|x") && !party::decode("nexus1|1a2b3c4d|5"));
}

TEST(party_health_is_read_from_screen_words) {
    // What Windows' text recognition read off a real Deepwoken screenshot, plus the look-alike mistakes it makes.
    CHECK(party::health_from_text("ooo POSTURE\n100% HEALTH\n00%'ARMOR") == 100);
    CHECK(party::health_from_text("U 100% HEALTH") == 100);
    CHECK(party::health_from_text("v - - , IOO%HEALTH") == 100);
    CHECK(party::health_from_text("S57 % health") == 57);
    CHECK(party::health_from_text("0% POSTURE\n7* HEALTH") == 7);
    CHECK(!party::health_from_text("POSTURE\nHEALTH") && !party::health_from_text("100 HEALTH") && !party::health_from_text("0% POSTURE"));
    // Read close up, the % can come out as 0/0, 0/ö or 0b.
    CHECK(party::health_from_text("POSTURE\nHEALTH\n930/\xC3\xB6HEALTH") == 93);
    CHECK(party::health_from_text("IOO/OHEALTH") == 10 && party::health_from_text("OO/OHEALTH") == 0);
    CHECK(party::health_from_text("1000/0 HEALTH") == 100 && party::health_from_text("330/\xC3\x96HEALTH") == 33);
    CHECK(!party::health_from_text("75/0 HEALTH") && !party::health_from_text("0/0 HEALTH"));
    CHECK(party::health_from_text("HEALTH\n740bHEALTH") == 74 && party::health_from_text("1000b HEALTH") == 100);
}

TEST(party_health_is_read_from_the_bar) {
    // A row across a bar like Deepwoken's, just under its words: orange up to the health, a dark line, dark grey after,
    // in a light grey frame. HEALTH is 45 wide, a little right of the bar's middle (299.5), as "NN% " comes first.
    const auto row = [](int health) {
        std::vector<unsigned char> px(600 * 4, 20);
        for (std::size_t x = 49; x <= 550; ++x) {
            const int i = int(x) - 50;
            const unsigned char frame[] = {200, 190, 190}, full[] = {43, 104, 192}, line[] = {30, 25, 25}, empty[] = {66, 63, 64};
            const unsigned char* c = i < 0 || i >= 500 ? frame : i < health * 5 ? full : i == health * 5 ? line : empty;
            std::copy(c, c + 3, px.begin() + std::ptrdiff_t(x * 4));
        }
        return px;
    };
    CHECK(party::health_from_bar(row(40).data(), 600, 293, 45) == 40);
    CHECK(party::health_from_bar(row(100).data(), 600, 293, 45) == 100 && party::health_from_bar(row(0).data(), 600, 293, 45) == 0);
    CHECK(!party::health_from_bar(row(40).data(), 600, 150, 45));  // HEALTH far from the bar's middle
    CHECK(!party::health_from_bar(row(40).data(), 600, 293, 70) && !party::health_from_bar(row(40).data(), 600, 293, 30));  // wrong size
    CHECK(!party::health_from_bar(row(40).data(), 400, 293, 45));  // no frame on the right: it runs off the picture
}

TEST(party_mqtt_packets) {
    using namespace party::mqtt;
    CHECK(connect("ab", 30) == std::string("\x10\x0e\x00\x04MQTT\x04\x02\x00\x1e\x00\x02" "ab", 16));
    CHECK(subscribe(1, "t") == std::string("\x82\x06\x00\x01\x00\x01t\x00", 8));
    const std::string big(200, 'x');  // over 127 bytes: a two-byte length
    const auto p = publish("t", big);
    CHECK(p.substr(0, 3) == std::string("\x30\xcb\x01", 3));
    Reader r;
    r.feed(p.substr(0, 2));
    CHECK(!r.next());  // half a packet: wait for the rest
    r.feed(p.substr(2) + std::string("\x20\x02\x00\x00", 4));
    const auto got = r.next();
    CHECK(got && got->type == 3 && got->topic == "t" && got->payload == big);
    const auto ack = r.next();
    CHECK(ack && ack->type == 2 && ack->code == 0 && !r.next() && !r.broken());
    Reader bad;
    bad.feed(std::string("\x30\xff\xff\xff\xff\x01", 6));
    CHECK(!bad.next() && bad.broken());
}

int main() {
    for (auto& [name, fn] : tests) {
        const int before = failures;
        fn();
        std::printf("%s %s\n", failures == before ? "ok  " : "FAIL", name);
    }
    std::printf("\n%zu tests, %d failed checks\n", tests.size(), failures);
    return failures == 0 ? 0 : 1;
}
