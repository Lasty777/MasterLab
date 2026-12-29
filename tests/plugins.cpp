#include "check.hpp"
#include "storage.hpp"
#include <SDL3/SDL.h>
using namespace ml;
using namespace ml::plug;
int main(int argc,char** argv)try{
    CHECK(argc==3);
    auto dir=path(SDL_GetBasePath());
    auto f2=dir/path(argv[1]).filename(),f3=dir/path(argv[2]).filename();
    TestArea temp;
    Paths paths{dir,temp.dir,{},temp.dir};
    Path folder=temp.dir/path("Плагины"),other=temp.dir/path("Проверка");
    fs::create_directories(folder);fs::create_directories(other);
    auto v2=folder/f2.filename(),v3=folder/f3.filename();
    auto invalid=folder/"Invalid.vst3";
    fs::copy_file(f2,v2);fs::copy_file(f3,v3);
    saveText(invalid,"This is not a plug-in");
    auto defaults=standardFolders();
#ifdef _WIN32
    CHECK(defaults.size()>=4);
    CHECK(std::any_of(defaults.begin(),defaults.end(),[](auto& p){return p.filename()=="VST3"&&p.parent_path().filename()=="Common Files";}));
#endif
    std::cout<<"Default plug-in roots: "<<defaults.size()<<'\n';
    vector<Path> roots{folder,folder};
    auto start=now();
    auto full=discover(dir,roots,{}, {},Refresh::Changed);
    auto elapsed=now()-start;
    CHECK(full.found.size()==2&&full.failed==1&&full.launched==3&&full.cache.records.size()==3);
    CHECK(!full.cache.records.at(invalid).error.empty());
    auto& one=full.found.at(0);auto& two=full.found.at(1);
    auto original=one.kind==Kind::Vst3?one:two;
    CHECK(original.kind==Kind::Vst3&&standardId(original)=="54fba200542a02fe4608c71732046460");
    auto swapped=original;swapped.uid=flipClassId(original.uid);
    CHECK(compatible(original,swapped));
    swapped.uid[2]=swapped.uid[2]=='d'?'1':'d';
    CHECK(!compatible(original,swapped));
    auto legacy=original;legacy.uid.clear();CHECK(compatible(original,legacy));
    full.cache.star(original);full.cache.timeout=27;
    Preferences prefs;
    prefs.plugins=full.found;prefs.pluginCache=full.cache;prefs.save(paths);
    Preferences loaded;loaded.read(paths);
    CHECK(loaded.plugins.size()==2&&loaded.pluginCache.favorite(original)&&loaded.pluginCache.timeout==27);
    CHECK(loaded.pluginCache.records.at(v3).modified==full.cache.records.at(v3).modified);
    CHECK(loaded.pluginCache.records.at(invalid).error==full.cache.records.at(invalid).error);
    start=now();
    auto quick=discover(dir,roots,loaded.pluginCache,loaded.plugins,Refresh::Changed);
    std::cout<<"Cold "<<1000*elapsed<<" ms, warm "<<(now()-start)*1000<<" ms\n";
    CHECK(quick.reused==3&&quick.launched==0&&quick.failed==1&&quick.found.size()==2);
    auto retry=discover(dir,{},quick.cache,quick.found,Refresh::Retry);
    CHECK(retry.launched==1&&retry.failed==1&&retry.found.size()==2);
    fs::last_write_time(v2,fs::last_write_time(v2)-std::chrono::seconds(2));
    auto change=discover(dir,roots,quick.cache,quick.found,Refresh::Changed);
    CHECK(change.reused==2&&change.launched==1&&change.found.size()==2);
    auto moved=other/f3.filename();fs::copy_file(v3,moved);
    auto pinned=discover(dir,vector<Path>{moved},change.cache,change.found,Refresh::Selected);
    CHECK(pinned.launched==1&&pinned.found.size()==3&&pinned.cache.records.at(moved).pinned);
    CHECK(discover(dir,roots,pinned.cache,pinned.found,Refresh::Changed).found.size()==3);
    auto duplicate=original;duplicate.file=moved;
    auto bad=original;bad.file=folder/"Empty.vst3";fs::create_directories(bad.file);
    CHECK(resolvePlugin(original,{bad,duplicate,original},true)->file==v3);
    CHECK(resolvePlugin(original,{bad,duplicate},true)->file==moved);
    CHECK(!resolvePlugin(original,{bad,duplicate},false));
    CHECK(!resolvePlugin(original,{swapped},true));
    fs::remove(bad.file);
    pinned.cache.ignore(pinned.found,v3,true);
    CHECK(pinned.found.size()==2&&pinned.cache.disabled(v3));
    auto off=discover(dir,roots,pinned.cache,pinned.found,Refresh::Full);
    CHECK(off.ignored==1&&off.launched==3&&off.found.size()==2);
    off.cache.ignore(off.found,v3,false);
    auto again=discover(dir,roots,off.cache,off.found,Refresh::Changed);
    CHECK(again.launched==1&&again.found.size()==3&&again.ignored==0&&again.reused==3);
    bool cancelled=false;
    try{discover(dir,roots,again.cache,again.found,Refresh::Full,[](float){throw Cancelled();});}catch(const Cancelled&){cancelled=true;}
    CHECK(cancelled&&again.found.size()==3);
    auto saved=Bridge::create(dir,original,48000);
    CHECK(saved->set(0,.35f));
    auto state=saved->save();
    saved.reset();
    Chain list{Fx::Plugin};list[0].info=original;list[0].state=make_shared<vector<uint8_t>>(state);
    vector<string> warnings;prefs.plugins={bad,duplicate};
    prefs.relinkVst=false;reconnect(list,48000,paths,prefs,warnings);
    CHECK(!warnings.empty()&&list[0].missing());
    warnings.clear();prefs.relinkVst=true;reconnect(list,48000,paths,prefs,warnings);
    CHECK(warnings.empty()&&list[0].info.file==moved&&!list[0].missing());
    CHECK(std::abs(list[0].plugin->parameters(0).at(0).value-.35f)<.0001);
    std::cout<<"Plug-in discovery, refresh, pins, failure cache, ignore, exact identity and recovery passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
