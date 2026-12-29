#include "check.hpp"
#include "audio/space.hpp"
#include "audio/dsp.hpp"
#include "storage.hpp"

using namespace ml;
namespace {
constexpr int rate=48000;
uint32_t seed=12;
float noise(){seed=1664525u*seed+1013904223u;return (seed>>8)/8388608.f-1.f;}
vector<Frame> run(const Slot& m,vector<Frame> x,double bpm=120,bool side=false){
    MidiBuffer notes;
    Processor p(m,rate);
    std::array<Frame,blockMax> aux;
    aux.fill({.5f,-.5f});
    for(int i=0;i<int(x.size());){
        auto n=std::min(int(x.size())-i,1+(i*19+527)%blockMax);
        CHECK(p.process(m,{x.data()+i,size_t(n)},{rate,i,bpm,notes,true,side?aux.data():nullptr}));
        i+=n;
    }
    return x;
}
void convolution(){
    for(int size:{1,30,128,896,897,3968,3969,24001,rate*8}){
        vector<Frame> h(size);
        for(auto& x:h)x={noise()*.02f,noise()*.018f};
        h[0]={.6f,.2f};h.back()={-.9f,.3f};
        vector<Frame> input(size+24000);
        for(int i:{0,17,127,128,895,896,1024,3968,4095,4096,8156,10369})input[i]={noise(),noise()};
        vector<Frame> expected(input.size());
        for(int i=0;i<int(input.size())-size-impulseLatency;++i)if(input[i].peak()>0){
            for(int j=0;j<size;++j)expected[i+j+impulseLatency]+=h[j]*input[i];
        }
        PartitionedIR ir(h);float maxError=0;
        for(int n:{0,1}){
            ir.reset();
            auto output=input;
            double start=now();
            for(int i=0;i<int(output.size());){
                int len=std::min(int(output.size())-i,n?64:1+(i*19+267)%1024);
                ir.process({output.data()+i,size_t(len)});i+=len;
            }
            double seconds=now()-start;
            for(int i=0;i<int(output.size());++i)maxError=std::max(maxError,(expected[i]-output[i]).peak());
            if(size==rate*8)std::cout<<"8 s stereo IR, "<<(n?"64":"variable")<<" block, "<<output.size()/rate/seconds<<"x real time\n";
        }
        std::cout<<"Taps "<<size<<", max error "<<maxError<<"\n";
        CHECK(maxError<.000003f);
    }
}
void controls(){
    for(int n=0;n<Impulse::spaces;++n){
        Impulse spec;spec.preset=n;
        auto ir=impulseWave(spec,44100);
        double energy=0;
        for(auto z:ir)energy+=z.l*z.l+z.r*z.r;
        CHECK(std::abs(energy-1.28)<.00001);
    }
    Impulse spec;
    spec.preset=-1;spec.normalize=false;
    vector<Frame> h(15000);h[0]={1,1};h[22]={.5f,.3f};h[14000]={-.7f,.82f};
    spec.src=Source::fromPCM(h,rate);
    Slot m(Fx::Convolution);m.mix=1;
    m.p[0]=0;m.p[1]=10;m.p[2]=22000;m.p[7]=0;
    m.impulse=make_shared<Impulse>(spec);
    CHECK(latencyOf(m,rate)==impulseLatency);
    vector<Frame> impulse(rate);impulse[0]={1,1};
    auto data=run(m,impulse);
    for(int i=0;i<int(h.size());++i)CHECK((data[impulseLatency+i]-h[i]).peak()<.000002f);
    spec.start=20./rate;spec.end=100./rate;spec.reverse=true;
    m.impulse=make_shared<Impulse>(spec);
    m.p[0]=10;data=run(m,impulse);
    CHECK((data[impulseLatency+480+77]-h[22]).peak()<.000002f);
    spec.start=spec.end=0;spec.size=150;spec.reverse=false;
    CHECK(impulseWave(spec,rate).size()==22500);
    m.mix=0;data=run(m,impulse);
    CHECK(data[impulseLatency].peak()==1&&data[0].peak()==0);
}
void tails(){
    Project p;
    p.master.fx.clear();
    auto& t=p.addTrack("Tail");
    auto src=Source::fromPCM(vector<Frame>(rate),rate);
    t.clips.push_back(Clip::audio(src));
    CHECK(effectTail(p)==0);
    t.sends[0].amount=.2f;t.sends[1].amount=.3f;
    CHECK(effectTail(p)>1&&effectTail(p)<6);
    t.sends[0].amount=t.sends[1].amount=0;
    t.fx={Fx::Convolution};
    auto h=make_shared<Impulse>();h->preset=4;
    t.fx[0].impulse=h;
    CHECK(effectTail(p)>5&&effectTail(p)<6);
    t.output=p.addGroup("Group").id;
    p.groups[0].fx={Fx::Delay};
    CHECK(effectTail(p)>7);
    auto& later=p.addTrack("Late");later.clips.push_back(Clip::audio(src,20));
    CHECK(effectTail(p)==0&&effectTail(p,true)>7);
    p.master.fx={Fx::Echo};p.master.fx.front().p[4]=98;
    CHECK(effectTail(p)==30);
}
void storage(){
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;
    auto file=temp.dir/path("Импульс.wav");
    vector<Frame> h(15000);h[0]={1,1};h[22]={.5f,.3f};h[14000]={-.7f,.82f};
    {Writer w(file,{Format::Float32,rate,false},h.size());w.write(h);w.finish();}
    auto spec=make_shared<Impulse>();
    spec->preset=-1;spec->file=file;spec->src=Source::read(file,dirs.cache);
    spec->start=.02;spec->end=.25;spec->reverse=true;spec->size=150;spec->attack=12;spec->slope=-3;
    p.master.fx={Fx::Convolution,Fx::Echo};
    p.master.fx[0].impulse=spec;
    p.versions[0]=p.captureMix("Room test");
    auto preset=temp.dir/"IR.mlp";savePreset(p.master.fx,preset);
    auto fx=loadPreset(preset,dirs,{});
    CHECK(fx[0].impulse->src&&fx[0].impulse->reverse&&fx[0].impulse->slope==-3&&fx[1].type==Fx::Echo);
    auto original=temp.dir/"Original.mlab";saveProject(p,original);
    auto dest=temp.dir/"Bundle"/"IR.mlab";
    collectProject(p,dest);
    auto after=temp.dir/"Moved";fs::rename(dest.parent_path(),after);
    fs::rename(file,temp.dir/"Moved.wav");
    auto loaded=loadProject(after/"IR.mlab",dirs,{});
    CHECK(loaded.warnings.empty()&&loaded.project.master.fx[0].impulse->src);
    auto& ref=loaded.project.master.fx[0].impulse;
    CHECK(ref->file.parent_path()==after/"Media"&&ref->preset==-1&&ref->size==150&&ref->attack==12);
    auto old=ref->src;
    CHECK(loaded.project.recallMix(*loaded.project.versions[0],true)==1);
    CHECK(loaded.project.master.fx[0].impulse->src==old);
    auto broken=loadProject(original,dirs,{});
    CHECK(!broken.warnings.empty()&&broken.project.master.fx[0].impulse->missing());
    CHECK(latencyOf(broken.project.master.fx[0],rate)==0);
    vector<Frame> tone(500);tone[21]={1,-1};
    CHECK(run(broken.project.master.fx[0],tone)[21].l==1);
}
void echo(){
    CHECK(delayMilliseconds(11,10,120)==375&&delayMilliseconds(9,10,120)==250);
    CHECK(delayMilliseconds(0,456,210)==456);
    Slot m(Fx::Echo);m.mix=1;m.p[4]=50;m.p[5]=100;m.p[6]=10;m.p[7]=22000;m.p[8]=m.p[10]=0;
    vector<Frame> impulse(rate*2);impulse[0]={1,0};
    for(double bpm:{90.,120.,150.}){
        auto result=run(m,impulse,bpm);
        int a=int(std::round(.75*60*rate/bpm));
        int b=int(std::round(.5*60*rate/bpm));
        int i=a;
        for(;i<int(result.size())&&result[i].peak()<.001f;++i){}
        CHECK(i==a&&std::abs(result[a].l-1)<.0001f);
        CHECK(std::abs(result[a+b].r-.5f)<.0001f&&std::abs(result[a+b+a].l-.25f)<.0001f);
        for(int k=0;k<a-1;++k)CHECK(result[k].peak()<.0001f);
    }
    m.p[12]=100;
    CHECK(run(m,impulse,120,true)[18000].peak()<.0001f);
}
}
int main()try{
    convolution();controls();echo();storage();tails();
    std::cout<<"Impulse and echo OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
