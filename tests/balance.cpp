#include "check.hpp"
#include "audio/balance.hpp"
#include "audio/workers.hpp"
#include "control/session.hpp"
#include <numeric>
using namespace ml;
namespace {
bool similar(const Report& a,const Report& b){
    return std::abs(a.integrated-b.integrated)<.0002&&std::abs(a.truePeak-b.truePeak)<.0002&&
        std::abs(a.rms-b.rms)<.0002&&std::abs(a.correlation-b.correlation)<.0002&&
        a.samples==b.samples&&a.peakQuarter==b.peakQuarter;
}
}
int main(int argc,char**)try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;p.master.fx.clear();p.rate=48000;
    auto input=[&](int hz,float gain,bool inverse=false,int sr=48000){
        vector<Frame> buf(3*sr);
        for(int i=sr/2;i<3*sr;++i){
            float v=std::sin(2*pi*hz*i/sr)*gain;
            buf[i]={v,inverse?-v:v};
        }
        return Source::fromPCM(std::move(buf),sr,temp.dir/(std::to_string(newId())+".wav"));
    };
    auto add=[&](string name,int hz,float gain,bool inverse=false){
        auto& t=p.addTrack(name);t.clips.push_back(Clip::audio(input(hz,gain,inverse)));return t.id;
    };
    Id a=add("Речь",440,.05f),b=add("Level",440,.2f);
    Id h=add("Head",1350,.11f,true);
    auto& muted=p.addTrack("=x,\"y\"");muted.mute=true;
    Id m=muted.id;
    muted.clips.push_back(Clip::audio(input(70,.05f)));
    auto single=p;
    auto& parent=p.addGroup("Group");Id g=parent.id;
    p.track(a)->output=g;p.track(b)->output=g;
    parent.fx={Fx::Limiter};
    p.master.fx={Fx::Eq,Fx::Limiter};
    p.master.fx.front().phase=1;
    p.track(h)->sends[0].amount=.3f;p.track(h)->sends[1].amount=.7f;
    p.returns[1].fx={Fx::Limiter};
    Range range{.12,2.38};
    auto study=scanChannels(p,dirs,range);
    auto reference=analyze(p,dirs,range);
    CHECK(similar(study.master.wet,reference.wet)&&similar(study.master.dry,reference.dry));
    CHECK(study.channels.size()==7&&study.find(a)->audible&&!study.find(m)->audible&&study.find(g)->sound.valid());
    CHECK(study.find(a)->activity>.75&&study.find(a)->activity<.95&&study.find(h)->sound.correlation<-.99);
    CHECK(study.find(a)->energy[3]>.95&&study.find(h)->energy[5]>.9);
    CHECK(study.find(p.returns[0].id)->sound.valid()&&study.find(p.returns[1].id)->sound.valid());
    double sum=0;
    for(auto& c:study.channels){
        sum+=c.share;
        if(!c.audible)continue;
        CHECK(c.sound.samples==reference.wet.samples);
        CHECK(std::abs(std::accumulate(c.energy.begin(),c.energy.end(),0.)-1)<.0005);
        CHECK(c.peakPosition>=range.start&&c.peakPosition<range.end);
    }
    CHECK(std::abs(sum-1)<.0001);
    for(auto id:{a,b,h}){
        auto solo=single;
        solo.track(id)->solo=true;
        auto measured=analyze(solo,dirs,range);
        CHECK(similar(measured.wet,study.find(id)->sound));
    }
    BalanceConfig params;params.limit=18;params.strength=100;params.gap=0;params.focus=a;
    params.exclude.insert(h);
    auto plan=suggestBalance(study,params);
    CHECK(plan.count==1&&std::abs(plan.moves[1].db+12.0412)<.01&&plan.moves[0].block==BalanceBlock::Focus);
    CHECK(plan.moves[2].block==BalanceBlock::Excluded);
    auto adjusted=p;
    applyBalance(adjusted,study,plan);
    CHECK(adjusted.track(a)->trim==0&&adjusted.track(b)->volume==p.track(b)->volume);
    auto after=scanChannels(adjusted,dirs,range);
    CHECK(std::abs(after.find(a)->sound.integrated-after.find(b)->sound.integrated)<.001f);
    params.mode=BalanceMode::Absolute;params.target=-26;params.scope=BalanceScope::Top;
    auto groups=suggestBalance(study,params);
    CHECK(groups.count==1&&groups.moves[4].change());
    params.scope=BalanceScope::Tracks;
    auto* lane=p.track(b)->lane(Target::Trim,0,0,true);lane->points={{0,1},{1,-2}};
    bool stale=false;try{applyBalance(p,study,plan);}catch(const Error&){stale=true;}
    CHECK(stale&&p.track(b)->trim==0);
    auto next=scanChannels(p,dirs,{0,1});
    auto skip=suggestBalance(next,params);CHECK(skip.moves[1].block==BalanceBlock::Automation);
    params.mode=BalanceMode::Peak;params.headroom=-9;params.strength=0;
    CHECK(suggestBalance(next,params).count==0);
    params.strength=100;
    auto peaks=suggestBalance(next,params);
    CHECK(std::abs(peaks.moves[0].db+next.find(a)->sound.truePeak+9)<.001f);
    auto file=temp.dir/path("Безопасный CSV.csv");
    writeBalanceTable(study,plan,file);
    CHECK(readText(file).find("\"'=x,\"\"y\"\"\"")!=string::npos);
    for(int n:{1,3,111,127,128,129,713}){
        auto sample=scanChannels(single,dirs,{1,1+double(n)/single.rate});
        CHECK(sample.find(a)->sound.samples==uint64_t(n));
    }
    AudioWorkers::preference(1);
    auto serial=scanChannels(p,dirs,range);
    AudioWorkers::preference(4);
    auto pool=scanChannels(p,dirs,range);
    for(auto& item:serial.channels)CHECK(similar(item.sound,pool.find(item.id)->sound));
    AudioWorkers::preference(0);
    {
        using namespace ctl;
        Context env;env.paths=dirs;env.version="v1";env.access=Access::Read;
        J settings={{"mode","relative"},{"focus",uid(a)},{"gap",2},{"strength",100},{"limit",18},
                    {"exclude",J::array({uid(h)})},{"fine",J::array({{{"bus",uid(b)},{"db",1}}})},{"verify",true}};
        J input={{"action","measure"},{"type","channels"},{"from",.1},{"to",2.5},{"balance",settings}};
        auto preview=run(single,env,input);
        auto& study=preview.data.at("measurements");
        CHECK(!preview.project&&study.at("adjustments")==1);
        CHECK(study.at("channels").at(0).at("status")=="focus"&&study.at("channels").at(2).at("status")=="excluded");
        CHECK(study.at("channels").at(1).at("levels").at("has_loudness")&&study.at("band_edges_hz").size()==11);
        settings["op"]="mix.balance";settings["from"]=.1;settings["to"]=2.5;
        J request={{"action","apply"},{"ops",J::array({settings})},{"version",env.version}};
        auto refuses=[&](J x){try{run(single,env,x);}catch(const Fault&){return true;}return false;};
        CHECK(refuses(request));
        env.access=Access::Edit;
        auto adjusted=run(single,env,request);
        CHECK(adjusted.project&&std::abs(adjusted.project->track(b)->trim+13.0412)<.01&&single.track(b)->trim==0);
        auto measured=analyze(*adjusted.project,dirs,{.1,2.5});
        CHECK(std::abs(study.at("after").at("lufs_i").get<float>()-measured.wet.integrated)<.0002);
        CHECK(study.at("after")==adjusted.data.at("changes").at(0).at("after"));
        auto bad=input;bad["balance"]["focus"]=uid(m);CHECK(refuses(bad));
        bad=input;bad["balance"]["from"]=1;CHECK(refuses(bad));
        bad=input;bad["type"]="quality";CHECK(refuses(bad));
        bad=request;bad["ops"][0]["fine"][0]["db"]=17;CHECK(refuses(bad));
        bad=request;bad["ops"].push_back({{"op","mix.balance"},{"focus","master"}});CHECK(refuses(bad));
        CHECK(single.track(b)->trim==0);
        J aliases=J::array({{{"op","track.copy"},{"as","$t"},{"track",uid(a)}},
            {{"op","mix.balance"},{"mode","absolute"},{"target",-22},{"exclude",J::array({"$t"})}}});
        auto cloned=run(single,env,{{"action","apply"},{"ops",aliases},{"version",env.version}});
        CHECK(cloned.project->tracks.back().trim==0);
    }
    if(argc>1){
        Project load;load.master.fx.clear();
        for(int i=0;i<24;++i){
            auto& t=load.addTrack("Meter");
            t.clips.push_back(Clip::audio(single.tracks[i%3].clips[0].src));
            t.fx={Fx::Eq,Fx::Comp};
        }
        auto t=now();
        auto test=scanChannels(load,dirs);
        std::cout<<"24 tracks, 3s at 48k, true peak, LUFS, spectrum and master in "<<now()-t<<" s\n";
    }
    std::cout<<"Per-channel single pass, nested latency, return levels, spectrum, guarded trim and stable loudness OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
