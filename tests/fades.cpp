#include "check.hpp"
#include "storage.hpp"
#include "audio/fades.hpp"
using namespace ml;
namespace {
constexpr int rate=48000;
constexpr double epsilon=1.e-7;
int indexFor(double time){return int(std::llround(time*rate));}
void sameEnvelope(const Clip& original,const Clip& part){
    CHECK(std::abs(original.sourceAt(part.start-original.start)-part.sourceAt(0))<epsilon);
    double maxError=0;
    for(int i=0;i<indexFor(part.duration);++i){
        double t=i/double(rate);
        maxError=std::max(maxError,double(std::abs(original.envelope(part.start-original.start+t)-part.envelope(t))));
    }
    CHECK(maxError<.000005);
}
vector<Frame> decoded(Project p,const Paths& paths){
    vector<Frame> data;
    analyze(p,paths,{}, {},[&](auto x){data.insert(data.end(),x.begin(),x.end());});
    return data;
}
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project doc;doc.rate=rate;doc.master.fx.clear();
    auto& track=doc.addTrack("Stereo");
    auto file=temp.dir/path("Тест.wav");
    vector<Frame> pulse(rate*2);
    for(size_t i=0;i<pulse.size();++i){
        float v=.56f*std::sin(float(2*pi*500*i/rate));
        pulse[i]={v,v*.78f};
    }
    {Writer w(file,{Format::Float32,rate,false});w.write(pulse);w.finish();}
    auto audio=Source::fromPCM(std::move(pulse),rate,file);
    for(int k=0;k<fadeCurves;++k){
        for(float b:{-.98f,-.2f,0.f,.67f,.98f}){
            float prior=0;
            CHECK(fadeLevel(Curve(k),0,b)==0);
            for(int i=0;i<=1000;++i){
                auto v=fadeLevel(Curve(k),i*.001f,b);
                CHECK(v>=prior-1.e-6&&v>=0&&v<=1.00001f);
                prior=v;
                auto w=fadeLevel(Curve(k),1-i*.001f,-b);
                if(k==0||k==2)CHECK(std::abs(v+w-1)<.00001f);
                if(k>=3)CHECK(std::abs(v*v+w*w-1)<.00002f);
            }
            CHECK(prior==1);
        }
    }
    auto complete=Clip::audio(audio,.25);
    complete.fade(true,1.31f,Curve::EqualSmooth,.53f);
    complete.fade(false,1.22f,Curve::Root,-.65f);
    for(bool reverse:{false,true}){
        complete.reverse=reverse;
        auto part=complete.section(.57,2.01,doc);
        sameEnvelope(complete,part);
        sameEnvelope(complete,part.section(1.09,1.81,doc));
    }
    track.clips={complete};
    auto base=decoded(doc,dirs);
    track.split(complete.id,.715,doc);
    track.split(track.clips.back().id,1.85,doc);
    CHECK(track.clips.size()==3);
    auto edited=decoded(doc,dirs);
    CHECK(base.size()==edited.size());
    float error=0;
    for(size_t i=0;i<base.size();++i)error=std::max(error,(base[i]-edited[i]).peak());
    CHECK(error<.00001f);
    auto project=temp.dir/"fades.mlab";
    saveProject(doc,project);
    auto loaded=loadProject(project,dirs,{}).project;
    CHECK(loaded.tracks.size()==1&&loaded.tracks[0].clips[1].inShape.partial());
    auto copy=decoded(loaded,dirs);
    CHECK(copy.size()==base.size());
    for(size_t i=0;i<base.size();++i)error=std::max(error,(base[i]-copy[i]).peak());
    CHECK(error<.00001f);
    std::cout<<"Dry vs split and saved / reopened, maximum sample difference "<<error<<std::endl;
    complete.fadeIn=complete.fadeOut=0;
    for(bool reversed:{true,false}){
        complete.reverse=reversed;
        auto a=complete.section(.25,1.25,doc),b=complete.section(1.25,2.25,doc);
        auto o=fade::initial(a,b,fade::Mode::Join,rate);
        CHECK(!o.slide&&o.lengthMs==4);
        o.lengthMs=125;o.shiftMs=52;o.a=Curve::Smooth;o.bendA=.42f;
        auto result=fade::prepare(a,b,o,doc,rate);
        CHECK(result.valid&&std::abs(result.from-1.2395)<1.e-6&&std::abs(result.length()-.125)<1.e-6);
        CHECK(result.a.outShape.law==o.a&&result.a.outShape.bend==o.bendA);
        CHECK(result.b.inShape.law==o.a&&result.b.inShape.bend==-o.bendA);
        CHECK(result.a.start==a.start&&std::abs(result.b.end()-b.end())<epsilon&&fade::paired(result.a,result.b,rate));
        CHECK(std::abs(result.b.sourceAt(0)-complete.sourceAt(result.from-.25))<epsilon);
        fade::measure(result,o.mode,rate);
        CHECK(result.measured&&result.correlation>.999f&&fade::suggest(result)==Curve::Smooth);
        track.clips={a,b};fade::commit(track,result,o.mode);
        auto joined=decoded(doc,dirs);
        track.clips={complete};
        auto raw=decoded(doc,dirs);
        CHECK(raw.size()==joined.size());
        float diff=0;
        size_t worst=0;
        for(size_t i=0;i<raw.size();++i)if(auto err=(raw[i]-joined[i]).peak();err>diff){diff=err;worst=i;}
        if(diff>=.00001f)std::cerr<<"Mismatch in "<<(reversed?"reverse":"forward")<<" at sample "<<worst
            <<" with original "<<raw[worst].l<<", joined "<<joined[worst].l<<" and difference "<<diff
            <<". At edges "<<track.clips[0].start<<", "<<result.b.start<<", "<<result.a.end()
            <<", envelope sum "<<result.a.envelope(double(worst)/rate-result.a.start)+result.b.envelope(double(worst)/rate-result.b.start)
            <<", source positions "<<result.a.sourceAt(double(worst)/rate-result.a.start)*rate
            <<" and "<<result.b.sourceAt(double(worst)/rate-result.b.start)*rate<<std::endl;
        CHECK(diff<.00001f);
        std::cout<<"Common source "<<(reversed?"reverse":"forward")<<" null "<<diff<<std::endl;
        o.linked=false;o.b=Curve::Power;o.bendB=-.2f;
        auto res=fade::prepare(a,b,o,doc,rate);
        CHECK(res.b.edgeCurve(true)==Curve::Power&&res.b.inShape.bend==-.2f);
    }
    auto a=Clip::audio(audio),b=Clip::audio(audio,2);
    auto opts=fade::initial(a,b,fade::Mode::Join,rate);
    CHECK(opts.slide);
    opts.lengthMs=110.;
    auto moved=fade::prepare(a,b,opts,doc,rate);
    CHECK(moved.valid&&std::abs(moved.b.start-1.89)<epsilon&&moved.b.duration==2&&moved.a.duration==2);
    opts.slide=false;
    CHECK(!fade::prepare(a,b,opts,doc,rate).valid);
    opts.mode=fade::Mode::Out;
    auto edge=fade::prepare(a,b,opts,doc,rate);
    CHECK(edge.valid&&edge.a.fadeOut==.11f&&edge.a.fadeIn==0);
    auto at=fade::zero(a,.99977,rate);
    CHECK(std::abs(at-1)<.00005&&at!=.99977);
    CHECK(fade::zero(a,.99977,rate,.00001)==.99977);
    auto dc=Clip::audio(Source::fromPCM(vector<Frame>(48000,{.3f,.6f}),rate));
    CHECK(fade::zero(dc,.43,rate)==.43);
    track.frozen=audio;track.clips={a};
    try{fade::commit(track,edge,opts.mode);CHECK(false);}catch(const Error& e){CHECK(std::string(e.what()).find("false")==std::string::npos);}
    std::cout<<"Six shapes, split phase, sliding and anchored transitions, zero crossing OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
