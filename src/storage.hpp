#pragma once
#include "audio/render_queue.hpp"
#include "audio/transport.hpp"
#include "library.hpp"
#include "surface.hpp"
#include "plug_catalog.hpp"

namespace ml {
struct Preferences {
    bool software{},adaptive{true};
    int navigator{1},startupView{},archiveSlots{10};
    bool english{},eco{},follow{true},showHints{true},confirmExit{true},autosave{true},videoImport{true},relinkVst{true};
    bool dither{true},shaped{},verify{true},guard{},colors{true},showSeconds{true},askRate{},snap{true};
    int theme{},fps{60},scale{100},rate{48000},format{1},historyMinutes{2},tail{},launchGrid{4},defaultGrid{4};
    float volume{-6},target{-14},ceiling{-1};
    AudioOptions audio;
    LibraryPrefs browser;
    RecordOptions record;
    int scopeSize{2},scopeWindow{},scopeSpeed{1},scopeRange{2},scopeTilt{};
    bool scopeStereo{true},scopeOverlap{true};
    string midiInput;
    surface::Profile controls;
    MidiDestinations midiOutputs;
    int midiChannel{},midiTranspose{},midiCurve{};
    bool midiSustain{true},midiWrite{true};
    vector<Path> folders{plug::standardFolders()},recent;
    vector<plug::Info> plugins;
    plug::Catalog pluginCache;
    Path mediaPath,renderPath;
    int queueWorkers{1};
    vector<RenderPreset> renderPresets;
    void read(const Paths&);
    void save(const Paths&)const;
    void remember(Path);
};
struct LoadResult {
    Project project;
    vector<string> warnings;
};
string encodeProject(Project,const Path&,bool snapshotPlugins=true);
void saveProject(Project,const Path&,bool snapshotPlugins=true);
void collectProject(Project,const Path&,const Progress& cb={});
LoadResult loadProject(const Path&,const Paths&,const Preferences&,const Progress& cb={});
void savePreset(const Chain&,const Path&,const Macros& macros={});
Chain loadPreset(const Path&,const Paths&,const Preferences&,Macros* macros=nullptr);
bool samePlugin(const plug::Info&,const plug::Info&);
void reconnect(Chain&,int rate,const Paths&,const Preferences&,vector<string>& warnings);
}
