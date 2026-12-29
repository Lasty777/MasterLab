#include "check.hpp"
#include "audio/field_scan.hpp"
#include "control/session.hpp"
#include <iostream>
using namespace ml;
namespace {
void scan(int rate){
    FieldScan a(rate),b(rate);
    vector<Frame> data(rate*2+131);
    for(int i=0;i<int(data.size());++i){
        double t=double(i)/rate;
        float x=.5f*float(std::sin(t*2*pi*187.5)),y=.2f*float(std::sin(t*2*pi*1500));
        data[i]={x+y,x-y};
    }
    a.add(data);
    auto r=a.finish();
    CHECK(r->total.count==int64_t(data.size())&&r->rate==rate&&a.finish()==r);
    CHECK(std::abs(r->total.correlation()-(.25-.04)/(.25+.04))<.002);
    CHECK(std::abs(r->total.sidePercent()-4./29.*100)<.06);
    CHECK(std::abs(r->total.monoDb()-10*std::log10(25./29))<.002);
    CHECK(std::abs(r->bands[2].rms()-.5/std::sqrt(2))<.001);
    CHECK(std::abs(r->bands[5].rms()-.2/std::sqrt(2))<.001);
    CHECK(r->bands[2].correlation()>.999&&r->bands[5].correlation()<-.999);
    std::cout<<rate<<" Hz mono "<<r->bands[5].monoDb()<<" dB, low "<<r->bands[2].rms()<<" high "<<r->bands[5].rms()<<"\n";
    CHECK(r->bands[5].monoDb()<-36);
    CHECK(r->peaks.size()>=2);
    CHECK(std::abs(r->peaks[0].hz-187.5)<.2&&std::abs(r->peaks[1].hz-1500)<.2);
    CHECK(r->peaks[0].seconds>=0&&r->peaks[0].seconds<2.1);
    CHECK(r->peaks[0].q>=.7f&&r->peaks[0].q<=12&&r->peaks[1].prominence>10);
    if(rate==48000){
        CHECK(std::abs(r->peaks[0].level+6.02)<.16&&std::abs(r->peaks[1].maximum+13.98)<.06);
    }
    for(size_t i=0;i<data.size();i+=479)b.add({data.data()+i,std::min<size_t>(479,data.size()-i)});
    auto q=b.finish();
    CHECK(q->windows==r->windows&&q->peaks.size()==r->peaks.size());
    CHECK(q->total.left==r->total.left&&q->bands[5].cross==r->bands[5].cross);
    CHECK(q->peaks[0].level==r->peaks[0].level&&q->peaks[1].seconds==r->peaks[1].seconds);
}
void boundaries(){
    FieldScan a(48000),b(48000),c(48000);
    vector<Frame> single(1,Frame{-.5f,.5f});
    a.add(single);
    auto v=a.finish();
    CHECK(v->total.count==1&&v->total.monoDb()<=-120&&v->total.sidePercent()==100);
    double sum=0;
    for(auto& band:v->bands)sum+=band.left;
    CHECK(std::abs(sum-.25*19980/24000)<.00015);
    CHECK(v->events.size()==1&&v->events[0].begin==0);
    vector<Frame> signal(48000*3,Frame{-.05f,.05f});
    signal[48000]={.9f,-.9f};
    b.add(signal);
    v=b.finish();
    CHECK(v->events.size()==12&&std::abs(v->negativeSeconds-3)<1.e-6&&std::abs(v->events[0].begin-1.)<1.e-7);
    CHECK(v->total.correlation()==-1);
    signal.assign(389,{});c.add(signal);
    CHECK(c.finish()->peaks.empty()&&!c.finish()->total.valid()&&c.finish()->events.empty());
    StereoMeter::Stats longFile;
    longFile.count=INT64_C(4000000000);longFile.left=longFile.right=longFile.cross=INT64_C(1000000000);
    CHECK(longFile.mid()==.5f&&longFile.rms()==.5f&&longFile.rmsL()==.5f&&longFile.monoDb()==0);
}
void script(){
    using namespace ml::ctl;
    Context env;env.version="qa";env.access=Access::Read;
    Project p;p.master.fx.clear();p.rate=48000;
    vector<Frame> data(2*p.rate);
    for(int i=0;i<2*p.rate;++i){
        float x=.25f*float(std::sin(i*437.*2*pi/p.rate));
        data[i]={x,i>=p.rate?-x:x};
    }
    auto src=Source::fromPCM(std::move(data),p.rate);
    auto& t=p.addTrack("Probe");
    t.clips.push_back(Clip::audio(src));
    J req={{"action","measure"},{"type","stereo"},{"from",1.2},{"to",1.8}};
    auto out=run(p,env,req);
    auto profile=out.data.at("measurements").at("stereo");
    CHECK(!out.project&&profile["bands"].size()==9&&profile["correlation"].get<double>()<-.999);
    CHECK(profile["seconds_negative"].get<double>()>.59);
    CHECK(profile["phase_events"][0]["from"].get<double>()>=1.2&&profile["phase_events"].size()==3);
    auto& tone=profile["peaks"][0];
    CHECK(std::abs(tone["hz"].get<double>()-437)<.5&&tone["time"].get<double>()>=1.2&&tone["time"].get<double>()<1.8);
    auto& ref=p.references[2];ref.src=src;ref.start=.1;ref.end=.9;
    req={{"action","measure"},{"type","spectrum"},{"reference",2}};
    auto reference=run(p,env,req).data.at("measurements");
    CHECK(reference["stereo"]["correlation"].get<double>()>.999&&reference["stereo"]["phase_events"].empty());
    CHECK(reference["stereo"]["peaks"][0]["time"].get<double>()>=.1&&reference["spectrum_db"].size()==20);
    req={{"action","measure"},{"type","mix"}};
    CHECK(!run(p,env,req).data["measurements"].contains("stereo"));
    t.mute=true;
    req["type"]="stereo";
    auto silent=run(p,env,req).data["measurements"]["stereo"];
    CHECK(silent["correlation"].is_null()&&silent["side_percent"].is_null()&&silent["peaks"].empty());
}
}
int main()try{
    for(int rate:{8000,44100,48000,96000,192000,384000})scan(rate);
    boundaries();script();
    std::cout<<"Whole-file stereo power, phase windows, resonances, endpoints, silence and scripts passed\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
