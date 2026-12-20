#pragma once

#include "model/Project.h"

namespace ghovlz {

// One gesture on the UI thread. Times passed by the transport are absolute.
// Project data is left alone until commit, which consumes the gesture.
struct AutomationTake {
    void begin(double q, double loopStart, double loopEnd, bool looping);
    // Supply the pre-touch value after begin. Used only for a new or empty lane.
    void setBase(const std::string& id, float value);
    // An enabled track envelope takes precedence over the base value when
    // creating a clip override. The source is never edited.
    void setParent(const std::string& id, const Lane& track);
    void write(const std::string& id, double q, float value, bool discrete);
    const std::vector<AutoPoint>* preview(const std::string& id) const {
        const auto it=controls.find(id);
        if(it==controls.end() || it->second.passes.empty()) return nullptr;
        return &it->second.passes.back();
    }
    bool commit(std::vector<Lane>& lanes, double endQ, double clipStart = 0, double clipLength = 0);
    void clear();

private:
    struct Control {
        std::optional<float> base;
        std::vector<AutoPoint> parent;
        bool discrete = false;
        std::vector<std::vector<AutoPoint>> passes;
    };
    std::map<std::string, Control> controls;
    double start = 0, position = 0, left = 0, right = 0;
    bool active = false, loop = false;
    void advance(double q);
};
} // namespace ghovlz
