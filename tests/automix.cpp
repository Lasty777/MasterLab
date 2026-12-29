#include "check.hpp"
#include "audio/automix.hpp"
#include "audio/graph.hpp"
#include "storage.hpp"
using namespace ml;

static Clip signal(Path file,double bpm,int rate,double intro,double duration,float gain=.5){
    // Isolated timing and key tests only. No source recordings or MIDI material.
    auto count=frames(duration,rate);vector<Frame> buf(count);
    if(bpm){
        for(int j=0;;++j){
            auto pos=frames(intro+j*60/bpm,rate);
            if(pos>=count)break;
            for(int i=0;i<rate/16&&pos+i<count;++i){
                double t=double(i)/rate;
                float f=float(std::exp(-80*t)*std::cos((j%4?160:79)*2*pi*t)*(j%4?.4:1)*gain);
                buf[pos+i]={f,f*.9f};
                if(j%2&&pos+i+frames(30/bpm,rate)<count)buf[pos+i+frames(30/bpm,rate)]={f*.08f,-f*.08f};
            }
        }
    }else{
        for(int i=0;i<count;++i){
            double t=double(i)/rate;
            float v=float(.11*std::sin(440*2*pi*t)+.06*std::sin(554.365*2*pi*t)+.06*std::sin(659.255*2*pi*t));
            buf[i]={v,v};
        }
    }
    Writer w(file,{Format::Float32,rate,false},count);w.write(buf);w.finish();
    return Clip::audio(Source::fromPCM(std::move(buf),rate,file));
}
static double peakTime(const Track& tr,double t,double radius){
    double best=0,time=0;
    for(auto& c:tr.clips)if(c.end()>t-radius&&c.start<t+radius){
        int sr=c.src->rate;
        for(int64_t i=frames(t-radius,sr);i<frames(t+radius,sr);++i){
            double local=double(i)/sr-c.start;
            if(local<0||local>=c.duration)continue;
            double v=(*c.src)[frames(c.sourceAt(local),sr)].peak()*c.envelope(local);
            if(v>best){best=v;time=double(i)/sr;}
        }
    }
    return time;
}
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    auto clock=now();
    auto a=signal(temp.dir/"A.wav",120,44100,.347,37.42);
    auto b=signal(temp.dir/"B.wav",128,48000,.581,36.16,.22);
    auto c=signal(temp.dir/"C.wav",95.45,32000,.213,27.23);
    auto pad=signal(temp.dir/"Chord.wav",0,32000,0,6);
    DJSet set;
    for(auto& clip:{a,b,c,pad}){
        auto d=scanDeck(clip);
        double mean=0,peak=0;int strong=0;for(auto& h:d.hits){mean+=h.weight;peak=std::max(peak,double(h.weight));strong+=h.weight>.68f;}
        std::cout<<"Hits "<<d.hits.size()<<" mean "<<mean/std::max<size_t>(1,d.hits.size())<<" peak "<<peak<<" strong "<<strong<<"  "<<d.clip.name<<"  tempo "<<d.bpm<<"  confidence "<<d.confidence<<"  anchor "<<d.anchor<<"  key "<<d.keyName()<<"  "<<d.lufs<<" LUFS\n";
        set.decks.push_back(std::move(d));
    }
    CHECK(std::abs(set.decks[0].bpm-120)<.05&&std::abs(set.decks[1].bpm-128)<.05);
    CHECK(std::abs(set.decks[2].bpm-95.45)<.12);
    CHECK(std::abs(std::remainder(set.decks[0].anchor-.347,2))<.01);
    CHECK(std::abs(std::remainder(set.decks[1].anchor-.581,240./128))<.01);
    CHECK(set.decks[3].confidence<.33f&&set.decks[3].key==9);
    set.syncLinks();
    CHECK(set.plan(0).locked&&!set.plan(1).locked&&!set.plan(2).locked);
    std::cout<<"Scan took "<<now()-clock<<" s\n";
    {
        auto edited=set;
        edited.level=-16.75f;edited.skip=false;edited.match=false;
        edited.links[0].out=27;edited.links[0].in=1;edited.links[0].style=DJStyle::Filter;
        edited.links[1].in=2;edited.links[2].frequency=317;edited.links[2].speed=DJSpeed::Free;
        edited.decks[1].bpm=127.2f;edited.decks[2].clip.reverse=true;edited.decks[2].clip.gain=-1;
        auto native=temp.dir/path("Порядок.mldj");
        saveDJList(edited,native);
        auto reloaded=readDJList(native,dirs);
        CHECK(reloaded.links==edited.links&&reloaded.level==edited.level&&!reloaded.skip&&!reloaded.match);
        CHECK(reloaded.decks[1].bpm==127.2f&&reloaded.decks[1].clip.id==b.id&&reloaded.decks[2].clip.reverse);
        CHECK(reloaded.decks[0].clip.file==a.file&&reloaded.decks[2].clip.gain==-1);
        reloaded.move(1,2);
        CHECK(reloaded.decks[2].clip.id==b.id&&reloaded.links[0].out==27&&reloaded.links[0].in==2&&reloaded.links[1].in==1);
        reloaded.move(1,-1);
        CHECK(reloaded.decks.size()==3&&reloaded.links.size()==2&&reloaded.decks[1].clip.id==b.id&&reloaded.links[0].in==1);
        auto standard=temp.dir/path("Локальный.m3u8");saveDJList(reloaded,standard);
        auto list=readDJList(standard,dirs);CHECK(list.decks[1].clip.file==b.file&&list.decks.size()==3);
        saveText(standard,"#EXTM3U\nhttps://example.invalid/silence.wav\n");
        bool reject=false;try{readDJList(standard,dirs);}catch(const Error&){reject=true;}CHECK(reject);
        auto preview=mixDJ(edited,dirs,temp.dir/"Preview-set");
        CHECK(std::abs(edited.timeline().back()-preview.end)<.0002);
    }
    set.organize();CHECK(set.decks[0].clip.id==a.id);
    std::erase_if(set.decks,[&](auto& d){return d.clip.id==c.id||d.clip.id==pad.id;});
    set.syncLinks();set.links[0].bars=4;
    auto p=set.plan(0);
    CHECK(p.locked&&p.beats==16&&p.style==DJStyle::Bass);
    CHECK(std::abs(p.lenA-8)<.001&&std::abs(p.lenB-7.5)<.001);
    CHECK(std::abs(p.clock(16)-p.duration)<1e-8);
    for(int i=0;i<=16;++i)CHECK(std::abs(p.progressAt(p.clock(i))*16-i)<1e-8);
    auto folder=temp.dir/"DJ";
    auto preview=mixDJ(set,dirs,folder,{},0);
    CHECK(preview.start<=3.001&&preview.tracks.size()==2&&fs::is_empty(folder));
    auto result=mixDJ(set,dirs,folder);
    CHECK(result.tracks.size()==2&&result.markers.size()==1);
    auto times=set.timeline();
    CHECK(times.size()==3&&std::abs(times.front())<.0001&&std::abs(times[1]-result.start)<.0002&&std::abs(times.back()-result.end)<.0002);
    auto& left=result.tracks[0];auto& right=result.tracks[1];
    CHECK(left.clips.size()==2&&right.clips.size()==2);
    CHECK(left.clips[0].src==a.src&&right.clips[1].src==b.src);
    CHECK(left.clips[1].warp&&right.clips[0].warp);
    double maxError=0,maxSync=0;
    for(int j=1;j<16;++j){
        double t=result.start+p.clock(j);
        double x=peakTime(left,t,.09),y=peakTime(right,t,.09);
        maxError=std::max({maxError,std::abs(t-x),std::abs(t-y)});
        maxSync=std::max(maxSync,std::abs(x-y));
    }
    std::cout<<"120 -> 128 BPM, max absolute error "<<maxError*1000<<" ms, beat alignment "<<maxSync*1000<<" ms\n";
    CHECK(maxError<.035&&maxSync<.045);
    CHECK(left.lane(Target::Volume)->rawAt(result.start)==0);
    CHECK(right.lane(Target::Volume)->rawAt(result.start)==-100.f);
    CHECK(!left.fx.empty()&&!right.fx.empty());
    CHECK(left.lane(Target::Parameter,left.fx[0].id,1)->rawAt(result.start+p.duration)==-18);
    double at=result.start;
    Project doc;doc.addTrack("A").clips.push_back(a);doc.addTrack("B").clips.push_back(b);
    insertDJ(doc,std::move(result),set,1.25);
    CHECK(doc.tracks.size()==4&&doc.tracks[0].clips[0].muted&&doc.tracks[1].clips[0].muted);
    CHECK(doc.groups.size()==1&&doc.tracks.back().output==doc.groups[0].id);
    CHECK(doc.markers[0].time==at+1.25);
    auto file=temp.dir/"DJ.mlab";saveProject(doc,file);
    auto restored=loadProject(file,dirs,{});
    CHECK(restored.warnings.empty()&&restored.project.tracks.back().clips.front().warp->valid());
    MixGraph graph(restored.project,{},true);AudioBlock block;
    int64_t head=frames(doc.markers.front().time,doc.rate);
    float peak=0;
    for(int i=0;i<1000;++i){
        graph.render(head+i*512,512,block);CHECK(block.ok);
        for(int j=0;j<512;++j){CHECK(std::isfinite(block.master[j].l));peak=std::max(peak,block.master[j].peak());}
    }
    CHECK(peak>.02f&&peak<.95f);
    set.links[0].speed=DJSpeed::Free;
    for(int style=1;style<=5;++style){
        set.links[0].style=DJStyle(style);auto mix=mixDJ(set,dirs,folder);
        CHECK(mix.tracks[0].clips.size()==1&&mix.tracks[1].clips.size()==1);
        CHECK(std::abs(mix.tracks[0].end()-mix.tracks[1].clips.front().start-8)<1e-6);
    }
    set.links[0].speed=DJSpeed::Ramp;
    bool cancelled=false;
    try{mixDJ(set,dirs,temp.dir/"cancel",[](float p){if(p>.51)throw Cancelled{};});}catch(const Cancelled&){cancelled=true;}
    CHECK(cancelled&&fs::is_empty(temp.dir/"cancel"));
    std::cout<<"Automatic beat grid, tempo ramp, EQ swap, fade modes, cancellation and save OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
