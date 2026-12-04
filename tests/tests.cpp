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
    while (!scanner.tick(0.6, {"Kick", ""}, [&](int) { ++presses; }) && ++ticks < 100) {}
    CHECK(!scanner.active() && presses == 9);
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

    std::vector<osc::Message> out;
    osc::Device device([&](const osc::Bytes& b) {
        for (auto& m : osc::decode(b.data(), b.size())) out.push_back(m);
    });
    auto got = device.receive(packet.data(), packet.size());
    CHECK(got.size() == 1 && got[0].type == LinkEvent::Type::Level && got[0].channel == 2);
    const auto send2 = osc::encode("/2/send28", 0.25f);    // send 2, strip 8
    got = device.receive(send2.data(), send2.size());
    CHECK(got.size() == 1 && got[0].type == LinkEvent::Type::Send && got[0].index == 1 && got[0].channel == 7);

    osc::Bytes nameMessage{'/','1','/','t','r','a','c','k','n','a','m','e','1',0,0,0, ',','s',0,0, 'V','o','x',0};
    osc::Bytes bundle{'#','b','u','n','d','l','e',0, 0,0,0,0,0,0,0,1, 0,0,0,(std::uint8_t) nameMessage.size()};
    bundle.insert(bundle.end(), nameMessage.begin(), nameMessage.end());
    got = device.receive(bundle.data(), bundle.size());
    CHECK(got.size() == 1 && got[0].name == "Vox" && got[0].channel == 0);

    device.setPan(0, 0.75);
    CHECK(out.size() == 2 && out[0].address == "/2" && out[1].address == "/2/pan1");
    out.clear();
    device.setLevel(0, 1.0);
    CHECK(out.size() == 2 && out[0].address == "/1" && out[1].address == "/1/volume1");
    out.clear();
    device.setMute(0, true);
    CHECK(out.size() == 1 && out[0].address == "/1/mute/1/1" && out[0].number == 1.0f);
    device.setMute(0, true);
    CHECK(out.size() == 1);                                // already muted
    device.tick(1.1);
    CHECK(out.size() == 2 && out[1].address == "/2");      // idle page alternation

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

    std::printf(failures ? "%d failure(s)\n" : "all tests passed\n", failures);
    return failures != 0;
}
