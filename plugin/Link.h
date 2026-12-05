// The interface to a mixer.
#pragma once
#include <functional>
#include <map>
#include <string>
#include "../core/LinkEvent.h"
#include "../core/Model.h"

// A way of reaching the DAW's mixer.
class Link {
public:
    // Set before open(). Called without the link's own lock held.
    std::function<void(int strip, const snap::LinkEvent&)> onEvent;

    virtual ~Link() = default;
    virtual bool open() = 0;
    virtual void send(const snap::ParamId& p, double value) = 0;
    // The same for a recall with no fade time, for links that have a quicker way then.
    virtual void sendJump(const snap::ParamId& p, double value) { send(p, value); }
    virtual void tick(double seconds) = 0;
    virtual void resync() = 0;                     // replay everything known

    // Why the mixer cannot be reached just now; empty if it can.
    virtual std::string status() const { return {}; }
    // True once whenever the channel types change, for links that can simply see them.
    virtual bool takeTypes(std::map<std::string, std::string>&) { return false; }

    // For links whose strip ids are given to channels by name (see Show::known).
    virtual void setKnown(const snap::Names&) {}
    virtual bool takeKnown(snap::Names&) { return false; }

    // For links that see plug-ins: their ids by name (see Show::plugins).
    virtual void setPlugins(const snap::Names&) {}
    virtual bool takePlugins(snap::Names&) { return false; }

    // Channel type scan; only some links offer it.
    // Links that must go and look before a Store: sends, or channels out of view.
    virtual bool canReadSends() const { return false; }
    virtual void readSends(const std::vector<int>& /*strips*/) {}
    virtual bool sendsBusy() const { return false; }
    virtual bool sendsNotFound() const { return false; }

    virtual bool canScan() const { return false; }
    virtual void startScan() {}
    virtual bool scanning() const { return false; }
    // True once after a scan finishes, filling `types`.
    virtual bool takeScan(std::map<std::string, std::string>&) { return false; }
};
