// Presents the plugin to Logic as one TouchOSC iPad.
// Advertising ported from rosasynthesiz/logic-pro-mcp (MIT, see THIRD_PARTY.md).
#include "OscPlugin.h"
#include "../../core/osc/Logic.h"

#if JUCE_MAC
 #include <spawn.h>
 extern char** environ;
#endif

namespace {

constexpr int kLogicPort = 7000;        // Logic's OSC receiver
constexpr int kOurPort = 9000;

// Logic ignores devices on loopback, so we need a real network address.
juce::String networkAddress() {
    for (auto& ip : juce::IPAddress::getAllAddresses(false)) {
        const auto text = ip.toString();
        if (!text.startsWith("127.") && !text.startsWith("169.254.") && text != "0.0.0.0")
            return text;
    }
    return {};
}

class LogicPlugin : public OscPlugin {
public:
    bool open(juce::DatagramSocket& socket) override {
        address = networkAddress();
        if (address.isEmpty() || !socket.bindToPort(kOurPort)) return false;
        advertise();
        return true;
    }
    juce::String host() const override { return address; }
    int port() const override { return kLogicPort; }
    // Only Logic on this machine, which sends from the advertised address.
    bool accepts(const juce::String& from, int) const override { return from == address; }
    std::unique_ptr<snap::osc::Driver> createDriver(snap::osc::Driver::Send send) override {
        return std::make_unique<snap::osc::Logic>(std::move(send));
    }

private:
    // Registers the service Logic looks for, in a separate process. It must outlive the
    // plugin: the original project measured Logic crashing when the service of a connected
    // device disappears. So it is never stopped here.
    void advertise() {
   #if JUCE_MAC
        const std::string n = "1";
        const std::string check = "/usr/bin/pgrep -f 'dns-sd -P Snapshots" + n + " ' >/dev/null";
        if (std::system(check.c_str()) == 0) return;
        const std::string name = "Snapshots" + n + " [iPad] (TouchOSC)",
                          host = "snapshots" + n + ".local",
                          port = std::to_string(kOurPort),
                          ip = address.toStdString();
        const char* args[] = { "/usr/bin/dns-sd", "-P", name.c_str(), "_osc._udp", "local",
                               port.c_str(), host.c_str(), ip.c_str(), nullptr };
        posix_spawnattr_t attributes;
        posix_spawnattr_init(&attributes);
        posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSID | POSIX_SPAWN_CLOEXEC_DEFAULT);
        pid_t pid = 0;
        posix_spawn(&pid, args[0], nullptr, &attributes, const_cast<char* const*>(args), environ);
        posix_spawnattr_destroy(&attributes);
   #else
   #endif
    }

    juce::String address;               // this machine's network address
};

} // namespace

std::unique_ptr<OscPlugin> createLogicPlugin() { return std::make_unique<LogicPlugin>(); }
