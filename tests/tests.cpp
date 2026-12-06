// Tests for core/. Each block is independent; main() returns non-zero on failure.
#include "../core/TapTempo.h"
#include "../core/ax/Step.h"
#include "../core/osc/Ardour.h"
#include "../core/mcu/SendSession.h"
#include <cmath>
#include <cstdio>
#include "../core/Engine.h"
#include "../core/mcu/Mcu.h"
#include "../core/osc/Osc.h"
#include "../core/Serialize.h"

using namespace snap;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)
static bool near(double a, double b) { return std::abs(a - b) < 1e-9; }

// All the tests.
int main() {
    const ParamId level{1, Kind::Level, 0}, mute{1, Kind::Mute, 0}, safe{2, Kind::Level, 0};
    Show show;
    show.strips = {{1, "Lead \"Vox\""}, {2, "Talkback"}};
    show.store(10, "Verse", {{level, 1.0}, {mute, 1.0}, {safe, 1.0}});
    show.scenes[0].fadeSeconds = 2.0;
    show.scenes[0].notes = "house lights down";
    show.safes.strips.insert(2);
    show.cues = {10};

    Engine e([](const ParamId&, double) {});
    e.live = {{level, 0.0}, {mute, 0.0}, {safe, 0.2}};

    CHECK(e.go(show));
    e.tick(1.0);
    CHECK(near(e.live[level], 0.5));
    e.touched(level, 0.50001);         // echo from the mixer keeps fading
    CHECK(e.fading());
    CHECK(near(e.live[mute], 0.0));    // mute waits for the fade to end
    CHECK(near(e.live[safe], 0.2));    // global safe
    e.tick(1.5);
    CHECK(near(e.live[level], 1.0));
    CHECK(near(e.live[mute], 1.0));
    CHECK(!e.fading());
    CHECK(!e.go(show));                // end of list

    e.live[level] = 0.0;
    e.recall(show.scenes[0], show.safes, show.strips);
    e.touched(level, 0.3);             // manual override
    e.tick(5.0);
    CHECK(near(e.live[level], 0.3));

    e.live[level] = 0.0;
    e.recall(show.scenes[0], show.safes, show.strips);
    e.tick(1.0);
    e.touched(level, 0.25);            // late echo of an earlier step
    CHECK(e.fading());
    CHECK(near(e.live[level], 0.5));
    e.stop();
    CHECK(!e.fading());
    e.live[level] = 0.3;

    Show list;
    list.store(1, "A", {});
    list.store(2, "B", {});
    CHECK(list.addCue(1) && list.addCue(2) && list.addCue(1));
    CHECK(!list.addCue(9));
    list.position = 1;
    CHECK(list.moveCue(1, 1));
    CHECK(list.position == 2);         // follows the moved cue
    CHECK(!list.moveCue(2, 1));
    list.removeCue(0);
    CHECK(list.position == 1);
    list.deleteScene(2);
    CHECK(list.cues.size() == 1 && list.scenes.size() == 1 && list.position == 0);

    show.scenes[0].exclude.kinds.insert(Kind::Level);
    e.recall(show.scenes[0], show.safes, show.strips);
    CHECK(near(e.live[level], 0.3));   // scene recall scope

    Show copy;
    CHECK(load(save(show), copy));
    CHECK(save(copy) == save(show));
    CHECK(!load("garbage", copy));
    CHECK(!load("SNAP 1\nvalue 1 99 0 0.5\n", copy));
    CHECK(save(copy) == save(show));

    // A renamed or moved channel is not recalled.
    Scene named;
    named.values = {{level, 1.0}};
    named.names = {{1, "Vox"}};
    e.live = {{level, 0.0}};
    e.recall(named, {}, {{1, "Kick"}});
    CHECK(near(e.live[level], 0.0));
    e.recall(named, {}, {{1, "Vox"}});
    CHECK(near(e.live[level], 1.0));

    // Mackie protocol.
    std::vector<mcu::Bytes> sent;
    mcu::Surface unit([&](const mcu::Bytes& b) { sent.push_back(b); });
    const mcu::Bytes fader{0xE2, 0x7F, 0x7F}, muteOn{0x90, 0x12, 127}, flash{0x90, 0x12, 1};
    auto ev = unit.receive(fader.data(), fader.size());
    CHECK(ev.size() == 1 && ev[0].channel == 2 && near(ev[0].value, 1.0));
    ev = unit.receive(muteOn.data(), muteOn.size());
    CHECK(ev.size() == 1 && ev[0].type == mcu::Event::Type::Mute && ev[0].channel == 2);
    CHECK(unit.receive(flash.data(), flash.size()).empty());
    unit.setMute(2, true);
    CHECK(sent.empty());               // already muted: no toggle
    unit.setMute(2, false);
    CHECK(sent.size() == 2);
    sent.clear();
    unit.setFader(0, 0.5);
    CHECK(sent.size() == 2 && sent[0][1] == 0x68 && sent[1][0] == 0xE0);
    unit.tick(0.5);
    CHECK(sent.size() == 3 && sent[2][2] == 0);   // touch released
    const mcu::Bytes lcd{0xF0, 0, 0, 0x66, 0x15, 0x12, 7, 'K', 'i', 'c', 'k', ' ', ' ', ' ', 0xF7};
    unit.receive(lcd.data(), lcd.size());
    CHECK(unit.tick(0.1).empty());     // not settled yet
    ev = unit.tick(0.3);
    CHECK(ev.size() == 1 && ev[0].channel == 1 && ev[0].name == "Kick");

    mcu::Bytes row{0xF0, 0, 0, 0x66, 0x14, 0x12, 56, ' ', '-', '1', '0', ' ', ' ', ' ', 0xF7};
    ev = unit.receive(row.data(), row.size());
    CHECK(ev.size() == 1 && ev[0].type == mcu::Event::Type::Pan && near(ev[0].value, 54 / 127.0));
    sent.clear();
    unit.setPan(0, 57 / 127.0);        // three steps clockwise
    CHECK(sent.size() == 3 && sent[0][1] == 0x10 && sent[0][2] == 0x01);
    CHECK(unit.receive(row.data(), row.size()).empty());   // stale display ignored
    unit.setPan(0, 55 / 127.0);        // two back
    CHECK(sent.size() == 5 && sent[4][2] == 0x41);
    unit.setPanMode(false);
    unit.setPan(0, 1.0);
    CHECK(sent.size() == 5);

    mcu::Scanner scanner;
    scanner.start();
    int presses = 0, ticks = 0;
    while (!scanner.tick(0.6, {"Kick", ""}, [&](int, bool down) { presses += down; }) && ++ticks < 100) {}
    CHECK(!scanner.active() && presses == 14);
    CHECK(scanner.types["Kick"] == "Mixed");   // seen under every filter

    show.types["Kick"] = "Audio";
    show.scenes[0].names[1] = "Kick";
    CHECK(load(save(show), copy));
    CHECK(copy.types == show.types && copy.scenes[0].names == show.scenes[0].names);

    // OSC.
    const auto packet = osc::encode("/1/volume3", 0.5f);
    CHECK(packet.size() == 12 + 4 + 4);
    auto messages = osc::decode(packet.data(), packet.size());
    CHECK(messages.size() == 1 && messages[0].address == "/1/volume3" && messages[0].number == 0.5f);
    CHECK(osc::decode(packet.data(), 5).empty());          // truncated

    CHECK(Show{}.sendCount({}) == 0 && Show{}.sendCount({{{1, Kind::Send, 6}, 0.5}}) == 7);
    {   // A send added after a scene was stored is turned off when the scene is recalled.
        Engine engine([](const ParamId&, double) {});
        Scene scene;
        scene.names = { { 0, "Kick" } };
        engine.live = { { { 0, Kind::Send, 1 }, 0.7 }, { { 5, Kind::Send, 0 }, 0.7 } };
        const Names current{ { 0, "Kick" }, { 5, "New" } };
        CHECK(engine.changes(scene, {}, current).empty());        // sends never read
        scene.sendsKnown = true;
        const auto changes = engine.changes(scene, {}, current);  // not the new channel
        CHECK(changes.size() == 1 && changes[0].id.strip == 0 && changes[0].to == 0.0);
        Filter safe;
        safe.kinds.insert(Kind::Send);
        CHECK(engine.changes(scene, safe, current).empty());
        engine.live[{ 0, Kind::SendOn, 1 }] = 1.0;                // can be switched off instead
        const auto off = engine.changes(scene, {}, current);
        CHECK(off.size() == 1 && off[0].id.kind == Kind::SendOn && off[0].to == 0.0);
        CHECK(engine.changes(scene, safe, current).empty());
        engine.live.erase({ 0, Kind::SendOn, 1 });
        Show with, copy2;
        scene.id = 1;
        with.scenes.push_back(scene);
        CHECK(load(save(with), copy2) && copy2.scenes[0].sendsKnown);
    }
    show.link = "osc";
    CHECK(load(save(show), copy) && copy.link == "osc");

    // Channels are followed by name.
    const Names then{{0, "Kick"}, {1, "Vox"}, {2, "Gtr"}, {3, "Gtr"}};
    const Names moved{{0, "Vox"}, {1, "Kick"}, {2, "Gtr"}, {3, "Bass"}, {4, "Gtr"}};
    CHECK(follow(0, then, moved) == 1);
    CHECK(follow(1, then, moved) == 0);
    CHECK(follow(2, then, moved) == 2);    // duplicate, still in place
    CHECK(follow(3, then, moved) == -1);   // duplicate that moved
    CHECK(follow(9, then, moved) == 9);    // nothing recorded

    Scene reordered;
    reordered.names = then;
    reordered.values = {{{0, Kind::Level, 0}, 0.9}, {{1, Kind::Level, 0}, 0.8}};
    Filter vocalSafe;
    vocalSafe.strips = {1};
    vocalSafe.remember(then);
    std::map<ParamId, double> sentTo;
    Engine f([&](const ParamId& id, double v) { sentTo[id] = v; });
    f.recall(reordered, vocalSafe, moved);
    CHECK(sentTo.size() == 1);             // Vox stays safe at its new position
    CHECK(near(sentTo[{1, Kind::Level, 0}], 0.9));   // Kick followed

    Show kept;
    kept.safes = vocalSafe;
    Show reloaded;
    CHECK(load(save(kept), reloaded) && reloaded.safes.names == vocalSafe.names);

    // Safe matrix editing.
    const std::vector<int> all{0, 1, 2};
    const std::vector<Control> columns{{Kind::Level, 0}, {Kind::Send, 0}, {Kind::Send, 1}, {Kind::Mute, 0}};
    Filter m;
    m.setStrip(1, true, all, columns);
    CHECK(m.matches({1, Kind::Mute, 0}));
    m.setCell({1, Kind::Mute, 0}, false, all, columns);
    CHECK(!m.matches({1, Kind::Mute, 0}) && m.matches({1, Kind::Level, 0}) && m.matches({1, Kind::Send, 1}));
    m = {};
    m.setColumn({Kind::Level, 0}, true, all, columns);
    CHECK(m.matches({7, Kind::Level, 0}));     // channels added later too
    m.setCell({0, Kind::Level, 0}, false, all, columns);
    CHECK(!m.matches({0, Kind::Level, 0}) && m.matches({2, Kind::Level, 0}));
    m = {};
    m.setColumn({Kind::Send, 1}, true, all, columns);
    CHECK(m.matches({2, Kind::Send, 1}) && !m.matches({2, Kind::Send, 0}));
    m.setColumn({Kind::Send, 1}, false, all, columns);
    CHECK(m.params.empty() && m.kinds.empty());

    Engine preview([](const ParamId&, double) {});
    preview.live = {{{0, Kind::Level, 0}, 0.2}};
    Scene wanted;
    wanted.values = {{{0, Kind::Level, 0}, 0.6}};
    const auto wouldMove = preview.changes(wanted, Filter{});
    CHECK(wouldMove.size() == 1 && wouldMove[0].known && near(wouldMove[0].from, 0.2) && near(wouldMove[0].to, 0.6));
    CHECK(near(preview.live[{0, Kind::Level, 0}], 0.2));   // previewing moves nothing

    // A mixer that is only partly in view: send even what is believed to be there already.
    {
        std::vector<std::pair<int, double>> out;
        Engine blind([&](const ParamId& p, double v) { out.push_back({ p.strip, v }); });
        blind.resendAll = true;
        blind.live = { { { 0, Kind::Level, 0 }, 0.5 }, { { 9, Kind::Level, 0 }, 0.2 } };
        Scene s;
        s.values = { { { 0, Kind::Level, 0 }, 0.5 }, { { 9, Kind::Level, 0 }, 0.8 } };
        s.fadeSeconds = 1.0;
        CHECK(blind.changes(s, Filter{}).size() == 1);     // the preview still shows differences
        blind.recall(s, Filter{});
        CHECK(out.size() == 1 && out[0].first == 0);       // unchanged: once, at the start
        blind.tick(0.5);
        CHECK(out.size() == 2 && out[1].first == 9);       // and it takes no part in the fade
    }

    Show titled;
    titled.locked = true;
    Show restored;
    CHECK(load(save(titled), restored) && restored.locked);
    // Older saves carry a show title, which is read past.
    CHECK(load("SNAP 1\ntitle \"Sunday Service\"\nlocked 1\n", restored) && restored.locked);

    mcu::MasterFader ninth;
    std::vector<mcu::Bytes> sentBytes;
    const mcu::Surface::Send record = [&](const mcu::Bytes& b) { sentBytes.push_back(b); };
    const std::uint8_t moved9[] = {0xE8, 0x7F, 0x7F}, other[] = {0xE0, 0, 0};
    CHECK(!ninth.receive(other, 3) && ninth.level() < 0);
    CHECK(ninth.receive(moved9, 3) && near(ninth.level(), 1.0));
    ninth.set(0.0, record);
    CHECK(sentBytes.size() == 2 && sentBytes[0] == mcu::Bytes({0x90, 0x70, 127})
          && sentBytes[1] == mcu::Bytes({0xE8, 0, 0}));
    ninth.tick(1.0, record);
    CHECK(sentBytes.size() == 3 && sentBytes[2] == mcu::Bytes({0x90, 0x70, 0}));

    Show wired;
    CHECK(wired.port("2.send") == "Snapshots 2 to DAW" && wired.port("2.receive") == "Snapshots 2 from DAW");
    CHECK(wired.port("control") == "Snapshots Control");
    wired.ports = {{"1.send", "My cable A"}, {"control", ""}};
    Show rewired;
    CHECK(load(save(wired), rewired) && rewired.port("1.send") == "My cable A" && rewired.port("control").empty());

    // GO fires the picked cue, even the live one, then carries on from there.
    Show picked;
    picked.store(1, "A", {{{0, Kind::Level, 0}, 0.5}});
    picked.addCue(1);
    picked.addCue(1);
    picked.addCue(1);
    Engine goer([](const ParamId&, double) {});
    CHECK(goer.go(picked) && picked.position == 0 && picked.nextCue() == 1);
    picked.cued = 0;
    goer.live[{0, Kind::Level, 0}] = 0.1;
    CHECK(goer.go(picked) && picked.position == 0 && near(goer.live[{0, Kind::Level, 0}], 0.5));
    CHECK(picked.nextCue() == 1);
    picked.cued = 2;
    CHECK(goer.go(picked) && picked.position == 2 && !goer.go(picked));

    // Sends: only written once the surface confirms it is in flipped Sends view.
    for (bool confirm : {false, true}) {
        std::vector<std::pair<int, mcu::Bytes>> wire;
        mcu::SendSession* self = nullptr;
        mcu::SendSession session([&](int unit, const mcu::Bytes& b) {
            wire.push_back({unit, b});
            if (!confirm || b[0] != 0x90 || b[2] != 127) return;
            if (b[1] == 0x29) {                      // Send: light it and name one send
                const std::uint8_t led[] = {0x90, 0x29, 127};
                const std::uint8_t lcd[] = {0xF0, 0, 0, 0x66, 0x14, 0x12, 0, 'V', 'e', 'r', 'b', ' ', ' ', ' ', 0xF7};
                self->receive(0, led, 3);
                self->receive(0, lcd, sizeof lcd);
            }
            if (b[1] == 0x32) {
                const std::uint8_t led[] = {0x90, 0x32, 127};
                self->receive(0, led, 3);
            }
        });
        self = &session;
        const std::uint8_t lit[] = {0x90, 0x19, 127};
        if (confirm) session.receive(1, lit, 3);             // channel 9 is already selected
        session.write({{9, {{0, 1.0}, {1, 0.5}}}});
        for (int n = 0; n < 100 && session.active(); ++n) session.tick(0.5);
        int faders = 0;
        bool selected = false;
        for (auto& [unit, b] : wire) {
            faders += (b[0] & 0xF0) == 0xE0;
            selected = selected || (unit == 1 && b[1] == 0x19);     // channel 9: unit 2, strip 2
        }
        CHECK(!session.active() && selected);
        std::vector<int> selects;       // another channel first only if the target is selected
        for (auto& [unit, b] : wire)
            if (b[0] == 0x90 && b[2] == 127 && b[1] >= 0x18 && b[1] < 0x20) selects.push_back(unit * 8 + b[1] - 0x18);
        CHECK(selects == (confirm ? std::vector<int>{0, 9} : std::vector<int>{9}));
        CHECK(faders == (confirm ? 1 : 0));          // only the send that exists
        CHECK(session.skipped() == (confirm ? 0 : 1));
    }

    // Logic shows "Volume" in place of the name of a fader being moved; that is not a rename.
    {
        mcu::Surface surface([](const mcu::Bytes&) {});
        auto lcd = [&](const std::string& text) {          // channel 1's name cell
            mcu::Bytes b = { 0xF0, 0, 0, 0x66, 0x14, 0x12, 0 };
            const auto cell = (text + "       ").substr(0, 7);
            b.insert(b.end(), cell.begin(), cell.end());
            b.push_back(0xF7);
            surface.receive(b.data(), b.size());
        };
        int renames = 0;
        auto run = [&](double seconds) {
            for (double t = 0; t < seconds; t += 0.05)
                for (auto& e : surface.tick(0.05)) renames += e.type == LinkEvent::Type::Name;
        };
        lcd("Kick");
        run(1.0);
        CHECK(renames == 1);
        surface.setFader(0, 0.5);
        lcd("Volume");
        run(5.0);                                          // however long it stays up
        lcd("Kick");
        run(1.0);
        CHECK(renames == 1);
        lcd("Snare");                                      // a real rename still gets through
        run(1.0);
        CHECK(renames == 2);
    }

    // Extenders that mirror the first unit add no channels.
    {
        const Names one = { { 0, "Kick" }, { 1, "Snare" } };
        Names three = one;
        three.insert({ { 8, "Kick" }, { 9, "Snare" }, { 16, "Kick" }, { 17, "Snare" } });
        CHECK(withoutMirrors(three, 8) == one);
        Names more = one;                                   // a real second bank
        more.insert({ { 8, "Kick" }, { 9, "Tom" } });
        CHECK(withoutMirrors(more, 8) == more);
    }

    // Ardour: strips and sends addressed directly.
    {
        std::vector<osc::Message> sent;
        osc::Ardour ardour([&](const osc::Bytes& b) {
            for (auto& m : osc::decode(b.data(), b.size())) sent.push_back(m);
        });
        ardour.tick(0.01);
        CHECK(sent.size() == 2 && sent[0].address == "/set_surface" && sent[0].args.size() == 7);
        auto name = osc::encodeList("/strip/fader", { osc::i32(3), osc::f32(0.25) });
        auto events = ardour.receive(name.data(), name.size());
        CHECK(events.size() == 1 && events[0].first == 2 && events[0].second.value == 0.25);
        sent.clear();
        ardour.set({ 2, Kind::SendOn, 4 }, 0.0);
        CHECK(sent.back().address == "/strip/send/enable" && sent.back().args.size() == 3
              && sent.back().args[0].number == 3 && sent.back().args[1].number == 5
              && sent.back().args[2].number == 0);
        sent.clear();
        ardour.set({ 2, Kind::Send, 4 }, 0.5);
        CHECK(sent.size() == 1 && sent[0].address == "/strip/send/fader" && sent[0].args.size() == 3
              && sent[0].args[0].number == 3 && sent[0].args[1].number == 5);
    }

    // Accessibility: step until no closer, even when the target cannot be hit.
    {
        long long at = 0;
        int stalls = 0, steps = 0;
        auto get = [&] { return at; };
        while (ax::stepToward(25, get, [&](long long t) { at += t > at ? 10 : -10; }, stalls) && steps < 50) ++steps;
        CHECK(steps < 5 && (at == 20 || at == 30));
        steps = 0;
        while (ax::stepToward(99, get, [](long long) {}, stalls) && steps < 50) ++steps;
        CHECK(steps < 5);                                  // a slider that will not move
    }

    // Ids given to channels by name survive a save.
    {
        Show s, copy;
        s.known = { { 0, "Kick" }, { 3, "Sub 1" } };
        CHECK(load(save(s), copy) && copy.known == s.known);
    }

    // Text typed to jump a fader, at points read from Logic.
    CHECK(ax::faderText(173) == "0.0" && ax::faderText(233) == "6.0" && ax::faderText(113) == "-6.0");
    CHECK(ax::faderText(143) == "-3.0" && ax::faderText(0) == "-96.0" && ax::faderText(83) == "-12.0");

    // Only a recall without a fade time is marked as one to jump.
    {
        std::vector<bool> jumps;
        Engine* self = nullptr;
        Engine e([&](const ParamId&, double) { jumps.push_back(self->immediate()); });
        self = &e;
        Scene scene;
        const ParamId fader{ 0, Kind::Level, 0 };
        scene.names[0] = "A";
        scene.values[fader] = 0.9;
        e.live[fader] = 0.1;
        e.recall(scene, {}, { { 0, "A" } });
        CHECK(jumps.size() == 1 && jumps[0]);
        jumps.clear();
        scene.fadeSeconds = 1;
        e.live[fader] = 0.1;
        e.recall(scene, {}, { { 0, "A" } });
        e.tick(0.5);
        e.tick(0.6);
        CHECK((jumps == std::vector<bool>{ false, false }));
    }

    // The scene list: reordering, stepping, undo, copy, update and what is saved.
    {
        Show s;
        s.strips = { { 0, "A" }, { 1, "B" } };
        const ParamId a{ 0, Kind::Level, 0 }, b{ 1, Kind::Level, 0 };
        s.store(1, "one", { { a, 0.1 } });
        s.store(2, "two", { { a, 0.2 } });
        s.store(3, "three", { { a, 0.3 } });
        s.cues = { 3, 1 };
        s.setUseCues(false);
        CHECK((s.playlist() == std::vector<int>{ 1, 2, 3 }));
        Engine engine([](const ParamId&, double) {});
        engine.live = { { a, 0.9 }, { b, 0.5 } };
        CHECK(engine.go(s) && s.position == 0 && s.lastScene == 1 && s.nextCue() == 1);
        CHECK(near(engine.live[a], 0.1));
        CHECK(engine.canUndo() && engine.undo(s) && near(engine.live[a], 0.9) && s.position == -1);
        CHECK(!engine.undo(s));
        engine.go(s);
        s.step(1);
        CHECK(s.cued == 2 && s.position == 0);           // Next moves, nothing is recalled
        s.step(5);
        CHECK(s.cued == 2);
        CHECK(s.moveItem(0, 2) && s.position == 2 && s.cued == 1);
        CHECK((s.playlist() == std::vector<int>{ 2, 3, 1 }));
        s.setUseCues(true);                              // pointers stay on their scenes
        CHECK(s.position == 1 && s.cued == 0);
        s.setUseCues(false);
        s.options.autoIncrement = false;
        engine.fire(s, 0);
        CHECK(s.nextCue() == 0);
        s.scenes[1].locked = true;                       // "three"
        s.copyContent(2, 3);
        CHECK(near(s.scenes[1].values[a], 0.3));
        s.update({ 1, 3 }, { Kind::Level }, { 1 }, engine.live);
        CHECK(s.find(1)->values.count(b) == 1 && s.find(3)->values.count(b) == 0);
        s.deleteScene(2);
        CHECK(s.position == -1 && s.lastScene == 0);
        s.altView = true;
        s.options.autoStore = true;
        Show copy;
        CHECK(load(save(s), copy) && copy.altView && !copy.useCues && copy.options.autoStore
              && !copy.options.autoIncrement && copy.find(3)->locked && !copy.find(1)->locked);
    }

    // Plug-in bypass: recalled, left alone once the plug-in has gone, and saved.
    {
        std::vector<ParamId> sent;
        Engine engine([&](const ParamId& p, double) { sent.push_back(p); });
        const ParamId eq{ 0, Kind::InsertBypass, 0 };
        Show s;
        s.strips = { { 0, "A" } };
        s.plugins = { { 0, "Channel EQ" } };
        s.store(1, "one", { { eq, 1.0 } });
        engine.live = { { eq, 0.0 } };
        engine.recall(s.scenes[0], {}, s.strips);
        CHECK(sent.size() == 1 && near(engine.live[eq], 1.0));
        engine.gone(eq);
        sent.clear();
        engine.recall(s.scenes[0], {}, s.strips);
        CHECK(sent.empty() && !engine.canUndo() && engine.changes(s.scenes[0], {}, s.strips).empty());
        Show copy;
        CHECK(load(save(s), copy) && copy.plugins == s.plugins && copy.scenes[0].values.count(eq) == 1);
    }

    // Tempo: recalled at once, undone, filtered out, left alone when blank, and saved.
    {
        std::vector<std::pair<ParamId, double>> sent;
        Engine engine([&](const ParamId& p, double v) { sent.push_back({ p, v }); });
        Show s;
        s.store(1, "one", {});
        s.scenes[0].tempo = 96.5;
        s.scenes[0].fadeSeconds = 5;
        engine.tempo = 78;
        engine.recall(s.scenes[0], {}, {});
        CHECK(sent.size() == 1 && sent[0].first.kind == Kind::Tempo && near(sent[0].second, 96.5));
        CHECK(engine.canUndo() && engine.undo(s) && near(engine.tempo, 78) && near(sent.back().second, 78));
        sent.clear();
        s.scenes[0].exclude.kinds.insert(Kind::Tempo);
        engine.recall(s.scenes[0], {}, {});
        s.scenes[0].exclude.kinds.clear();
        engine.tempo = 0;                       // not seen: nothing to put back, so not set
        engine.recall(s.scenes[0], {}, {});
        engine.tempo = 78;
        s.scenes[0].tempo = 0;
        engine.recall(s.scenes[0], {}, {});
        CHECK(sent.empty() && !engine.canUndo());
        engine.setTempo(100.4);
        CHECK(near(engine.tempo, 100) && sent.size() == 1 && near(sent[0].second, 100));
        s.scenes[0].tempo = 96.5;
        Show copy;
        CHECK(load(save(s), copy) && near(copy.scenes[0].tempo, 96.5));
    }

    {
        snap::TapTempo taps;
        CHECK(near(taps.tap(0.0), 0.0));
        CHECK(near(taps.tap(0.5), 120.0));
        CHECK(near(taps.tap(1.0), 120.0));
        CHECK(near(taps.tap(5.0), 0.0));        // a pause starts again
        CHECK(near(taps.tap(5.75), 80.0));
    }

    std::printf(failures ? "%d failure(s)\n" : "all tests passed\n", failures);
    return failures != 0;
}
