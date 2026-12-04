#pragma once
#include <functional>
#include <map>
#include <string>
#include "../core/LinkEvent.h"
#include "../core/Model.h"

// A way of reaching Logic's mixer. McuLink and OscLink implement it.
class Link {
public:
    // Set before open(). Called without the link's own lock held.
    std::function<void(int strip, const snap::LinkEvent&)> onEvent;

    virtual ~Link() = default;
    virtual bool open() = 0;
    virtual void send(const snap::ParamId& p, double value) = 0;
    virtual void tick(double seconds) = 0;
    virtual void resync() = 0;                     // replay everything known

    // Channel type scan; only some links offer it.
    virtual bool canScan() const { return false; }
    virtual void startScan() {}
    virtual bool scanning() const { return false; }
    // True once after a scan finishes, filling `types`.
    virtual bool takeScan(std::map<std::string, std::string>&) { return false; }
};
