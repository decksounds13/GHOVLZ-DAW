#pragma once
#include "model/Project.h"
#include "engine/TabMonitor.h"
#include <array>
#include <string>
#include <vector>

namespace ghovlz {
using Grip=std::vector<int>; // lowest string first, -1 means silent
struct NeckSetup {const char* name; Grip tuning; int model;};
const std::vector<NeckSetup>& neckSetups();
struct TabHit {
    double q=0, length=0;
    Grip frets{-1,-1,-1,-1,-1,-1};
    std::string chord, touch;
    Grip fingers() const;
};
struct TabPart {
    std::string name;
    std::vector<TabHit> hits;
    std::vector<TabHit> original;
    Grip source,display;
    bool generated=false;
    std::string trackId;
    bool matches(const Track& t) const {return !generated && (trackId.empty()?name==t.name:trackId==t.id);}
    int active(double quarter) const;
};
struct GuitarTab {
    Grip tuning{40,45,50,55,59,64};
    std::vector<TabPart> parts;
    std::vector<std::pair<double,std::string>> sections;
    int part=0;
    std::string title,sourceFile;
    void follow(const Track& track) {
        for(size_t i=0;i<parts.size();i++)if(parts[i].matches(track)){part=int(i);return;}
    }
    const Grip& strings() const;
    std::vector<TabStroke> strokes() const;
    int setup() const;
    bool changeNeck(int id,std::string& status);
    int section(double quarter) const;
    bool load(const std::string& path,std::string& error);
    // Append a playable reduction to this session without changing the source notes.
    bool phrase(const std::vector<Note>& notes,double start,double length,bool assistant,std::string& info);
};
}

