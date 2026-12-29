#include "check.hpp"
#include "storage.hpp"
using namespace ml;
constexpr int rate=48000;
static Reference fixture(Path file,float volume,float hz){
    vector<Frame> buf(2*rate);
    for(int i=0;i<2*rate;++i){
        float v=float(volume*std::sin(2*pi*i*hz/rate))*(i<rate?.5f:1.f);
        buf[i]={v,v};
    }
    Writer w(file,{Format::Float32,rate,false});w.write(buf);w.finish();
    Reference ref;
    ref.file=file;ref.src=Source::fromPCM(std::move(buf),rate,file);
    ref.analysis=make_shared<const Analysis>(scanSource(*ref.src));
    return ref;
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;p.master.fx.clear();p.rate=rate;
    for(int i=0;i<referenceCount;++i)
        p.references[i]=fixture(temp.dir/("ref "+std::to_string(i)+".wav"),.1f+i*.02f,1000.f);
    auto& a=p.references[0];auto& b=p.references[1];
    auto low=scanSource(*a.src,{},0,1);
    auto high=scanSource(*a.src,{},1,2);
    CHECK(low.wet.samples==rate&&high.wet.samples==rate);
    CHECK(std::abs(high.wet.integrated-low.wet.integrated-6.02f)<.03f);
    a.start=1;a.end=1.5;a.offset=-.5;a.weight=.67f;
    b.start=0;b.end=.5;b.offset=-.5;b.weight=.33f;
    for(int i=2;i<referenceCount;++i)p.references[i].weight=0;
    auto target=referenceTarget(p,true);
    auto value=[&](auto& ref){return ref.analysis->spectrum[10]+p.target-ref.analysis->wet.integrated;};
    CHECK(std::abs(target.spectrum[10]-(value(a)*.67f+value(b)*.33f))<.00001);
    Analysis mix,ref;
    for(int i=0;i<20;++i){mix.spectrum[i]=-41;ref.spectrum[i]=-42+(i%2?7:-7);}
    auto eq=matchEqualizer(mix,ref,1,0,3,200,6000);
    for(int i=0;i<20;++i){
        if(graphicHz[i]<200||graphicHz[i]>6000)CHECK(eq.p[i]==0);
        else CHECK(std::abs(std::abs(eq.p[i])-3)<.001f);
    }
    Monitor mon;mon.mode=Monitor::Mode::Reference;mon.gainDb=0;
    MixGraph first(p,mon,false);AudioBlock data;
    CHECK(first.duration()==a.length());
    first.render(rate-256,512,data);
    CHECK(data.master[100].peak()==0&&data.listen[256].peak()<1e-5);
    for(int i:{1,20,115,369,444}){
        auto pos=rate+((rate/2-256+i)%(rate/2));
        CHECK((data.listen[i]-(*a.src)[pos]).peak()<.00001f);
    }
    p.referenceIndex=1;MixGraph second(p,mon,false,&first);
    second.render(rate+257,512,data);
    CHECK((data.listen[0]-(*a.src)[rate+257]).peak()<.00001f);
    CHECK((data.listen[300]-(*b.src)[257+300]).peak()<.00001f);
    MixGraph dry(p,mon,true);
    CHECK(dry.duration()==0);
    dry.render(1800,512,data);
    CHECK(data.master[87].peak()==0&&data.before[87].peak()==0);
    auto destination=temp.dir/"collected"/"ref.mlab";
    collectProject(p,destination);
    auto loaded=loadProject(destination,dirs,{});
    CHECK(loaded.warnings.empty()&&loaded.project.referenceIndex==1);
    CHECK(loaded.project.ref().offset==-.5&&loaded.project.ref().end==.5);
    for(auto& item:loaded.project.references)CHECK(item.src&&item.file.parent_path()==destination.parent_path()/"Media");
    bool caught=false;
    try{exportMix(p,dirs,p.references.back().file,{});}catch(const Error&){caught=true;}
    CHECK(caught&&Source::read(p.references.back().file,dirs.cache)->count==rate*2);
    std::cout<<"Reference regions, 5 ms swap, isolated output, weighted match, spectral range and six-slot collection OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
