#include "check.hpp"
#include "storage.hpp"
#include "audio/tuning.hpp"
using namespace ml;
namespace {
constexpr int rate=48000;
double midiAt(double frequency){return 69+12*std::log2(frequency/440);}
Clip calibration(int sr,double hz,bool inverse=false,bool weak=false){
    vector<Frame> buf(int(1.7*sr));
    for(int i=0;i<int(buf.size());++i){
        double t=double(i)/sr;
        if(t<.2||t>=1.45)continue;
        float gain=float(clamp(std::min(t-.2,1.45-t)*120,0.,1.));
        double w=t*hz*2*pi;
        float a=float((weak?.063:.31)*std::sin(w)+.26*std::sin(2*w+.2)+.087*std::cos(w*3))*gain;
        buf[i]={a,inverse?-a:a*.7f};
    }
    return Clip::audio(Source::fromPCM(std::move(buf),sr));
}
double readPitch(const Source& src,double a,double b){
    int64_t first=frames(a,src.rate),last=frames(b,src.rate);
    double one=0,end=0,n=0;
    for(auto i=first;i<last-1;++i){
        auto x=src[i].l,y=src[i+1].l;
        if(x<0&&y>=0){
            double t=i-x/(y-x);
            if(!n)one=t;
            end=t;++n;
        }
    }
    CHECK(n>5);return (n-1)*src.rate/(end-one);
}
void detector(){
    float worst=0;
    double start=now();
    for(int sr:{8000,44100,48000,96000,192000})for(double tone:{39.2,73.4,118.3,219.87,443.7,997.3,1392.4}){
        auto c=calibration(sr,tone,true,sr>8000);
        auto p=studyPitch(c);
        float err=std::abs(p.dots[83].pitch-float(midiAt(tone)))*100;
        if(err>5||p.map.notes.size()!=1)std::cerr<<"Test "<<sr<<" Hz, f0 "<<tone<<", count "<<p.map.notes.size()<<", cents "<<err<<", quality "<<p.dots[83].confidence<<"\n";
        if(err>=5||p.map.notes.size()!=1){
            for(auto& note:p.map.notes)std::cerr<<note.first<<".."<<note.last<<" cent "<<note.center<<" rms "<<note.level<<"\n";
            for(int i=18;i<=23;++i)std::cerr<<i<<" pitch "<<p.dots[i].pitch<<" dB "<<p.dots[i].level<<" q "<<p.dots[i].confidence<<"\n";
        }
        CHECK(err<5&&p.map.notes.size()==1);
        CHECK(std::abs(p.map.notes[0].center-midiAt(tone))<.055);
        worst=std::max(worst,err);
    }
    std::cout<<"35 pitch measurements, worst error "<<worst<<" cents in "<<now()-start<<"s\n";
    uint32_t state=3281;
    vector<Frame> noise(rate*3);
    for(auto& v:noise){
        state=state*1664525u+1013904223u;
        float x=(int(state>>8)-8388608)/67108864.f;
        v={x,x};
    }
    auto noTone=studyPitch(Clip::audio(Source::fromPCM(std::move(noise),rate)));
    CHECK(noTone.map.notes.empty());
    auto silence=studyPitch(Clip::audio(Source::fromPCM(vector<Frame>(rate),rate)));
    CHECK(silence.map.notes.empty());
}
void editing(TestArea& area){
    Paths paths{path(SDL_GetBasePath()),area.dir,{},area.dir};
    vector<Frame> samples(rate*2+37);
    for(int i=0;i<int(samples.size());++i){
        double t=double(i)/rate;
        double phase=2*pi*449.7*t;
        float x=.31f*float(std::sin(phase))*(t>.15&&t<1.88);
        samples[i]={x,x*.7f};
    }
    Path input=area.dir/path("Тест высоты.wav");
    Writer w(input,{Format::Float32,rate,false});w.write(samples);w.finish();
    auto clip=Clip::audio(Source::read(input,paths.cache),1.25);
    clip.gain=1.5;clip.fadeIn=.1;clip.fadeOut=.17;
    auto p=studyPitch(clip);
    auto& notes=p.map.notes;
    CHECK(notes.size()==1&&notes[0].target==69&&notes[0].center>69.3f);
    CHECK(p.split(0,1.0));CHECK(notes.size()==2);
    CHECK(!p.split(1,1.001));CHECK(!p.join(1));
    CHECK(p.join(0)&&notes.size()==1&&notes[0].target==69);
    p.map.opt.reference=442;p.correct();
    CHECK(std::abs(notes[0].target-midiAt(442))<.0001);
    p.map.opt.reference=440;
    p.map.opt.key={0,1};p.snap(true);
    CHECK(p.map.opt.key.contains(int(notes[0].target)));
    auto preview=auditionTuning(p,{.17,1.81},paths);
    CHECK(preview.before->count==frames(1.64,rate)&&preview.after->count==preview.before->count);
    double wet=readPitch(*preview.after,.3,1.35);
    std::cout<<"Tone "<<readPitch(*preview.before,.3,1.35)<<" -> "<<wet<<" Hz\n";
    CHECK(std::abs(wet-440)<1);
    Track guide;
    auto& part=guide.clips.emplace_back(Clip::pattern(clip.start,4,120));
    part.notes.push_back({0,4,70,100});
    CHECK(p.guide(guide,clip.start,120)==1&&notes[0].manual&&notes[0].target==70);
    auto midi=p.midi(clip,120,true);
    CHECK(midi.start==clip.start&&midi.midi&&midi.notes.size()==1&&midi.notes[0].key==70&&midi.controllers.contains(pitchBend));
    p.move(0,71.25f);CHECK(notes[0].target==71.25f);
    auto adjusted=bakeTuning(clip,p,paths,area.dir);
    CHECK(adjusted.id==clip.id&&adjusted.gain==clip.gain&&adjusted.fadeOut==clip.fadeOut&&adjusted.src->count==clip.src->count);
    double freq=readPitch(*adjusted.src,.4,1.72);
    std::cout<<"Manual +225 cents above A4 -> "<<freq<<" Hz\n";
    CHECK(std::abs(midiAt(freq)-71.25)<.04);
    Project project;
    project.addTrack("Input").clips.push_back(adjusted);
    auto file=area.dir/"Pitch.mlab";saveProject(project,file);
    auto opened=loadProject(file,paths,{});
    CHECK(opened.warnings.empty());
    auto edit=studyPitch(opened.project.tracks[0].clips[0]);
    CHECK(edit.map.notes[0].manual&&edit.map.notes[0].target==71.25f);
    CHECK(std::abs(readPitch(*edit.map.src,.4,1.72)-449.7)<.1);
    auto reprocessed=bakeTuning(adjusted,edit,paths,area.dir);
    for(int64_t i=0;i<clip.src->count;++i)CHECK(((*adjusted.src)[i]-(*reprocessed.src)[i]).peak()<.00001f);
    Path collected=area.dir/"Collected"/"Mix.mlab";
    collectProject(project,collected);
    auto copy=loadProject(collected,paths,{});
    auto& result=copy.project.tracks[0].clips[0];
    CHECK(result.tuning&&result.tuning->file!=input&&result.tuning->src&&result.file!=adjusted.file);
    CHECK(result.tuning->fits(result)&&result.tuning->valid());
    edit.map.notes[0].bypass=true;edit.correct();
    auto same=bakeTuning(clip,edit,paths,area.dir);
    for(int64_t i=0;i<clip.src->count;++i)CHECK(((*clip.src)[i]-(*same.src)[i]).peak()==0);
    clip.speed=1.5;clip.reverse=true;clip.duration=1.;clip.offset=.25;
    auto accelerated=studyPitch(clip);
    CHECK(std::abs(accelerated.dots[52].pitch-midiAt(449.7*1.5))<.03);
    accelerated.map.opt.strength=0;accelerated.correct();
    auto off=auditionTuning(accelerated,{},paths);
    CHECK(off.after->count==rate);
    for(int64_t i=0;i<rate;++i)CHECK(((*off.before)[i]-(*off.after)[i]).peak()==0);
    bool interrupted=false;
    try{bakeTuning(clip,accelerated,paths,area.dir,[](float v){if(v>.2f)throw Cancelled();});}catch(const Cancelled&){interrupted=true;}
    CHECK(interrupted);
    std::cout<<"Manual correction, split/join, MIDI guide and expression, bypass, reverse, repeated render, collect and cancel OK\n";
}
}
int main()try{
    TestArea temp;
    detector();editing(temp);
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
