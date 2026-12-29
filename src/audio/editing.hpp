#pragma once
#include "model.hpp"

namespace ml {
struct Rhythm {
    double bpm{},confidence{};
    vector<double> hits;
};
Rhythm detectRhythm(const Clip& clip,const Progress& cb={});
Clip bakeStretch(const Clip&,const Paths&,const Path& folder,double newLength,float semitones,bool formant,const Progress& cb={});
WarpMap makeWarp(const Clip&,const Timebase&);
Clip originalAudio(const Clip&,const WarpMap&);
Clip applyWarp(const Clip&,WarpMap,const Timebase&,const Paths&,const Path& folder,const Progress& cb={});
void quantizeWarp(WarpMap&,const vector<double>& hits,double step,float strength);
bool hasTempoAudio(const Project&);
struct TempoPolicy {
    bool audio{},automation{},markers{},loop{true},temporary{};
};
void conformTempo(Project&,const Timebase&,TempoPolicy,const Paths&,const Path& folder,const Progress& cb={});
Timebase warpLeader(const Project&,const Clip&);
void retimeAudio(Project&,double bpm,const Paths&,const Path& folder,const Progress& cb={});
void trimSilence(Clip&,float thresholdDb,double margin,const Timebase& bpm);
void autoCrossfade(Track& track,double maxSeconds);
struct MidiFile:Timebase {
    bool explicitTempo{};
    vector<Track> tracks;
};
MidiFile readMidi(const Path& file,const Timebase& sessionTempo,bool timingOnly=false);
void writeMidi(const Project&,const Path& file);
vector<Note> notesForHits(const Rhythm& pattern,const Timebase& timing,int key=36,double start=0);
}
