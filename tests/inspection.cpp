#include "check.hpp"
#include "audio/inspection.hpp"
using namespace ml;
namespace {
constexpr int rate=48000;
void segments(const TestArea& area){
    vector<Frame> input(8*rate+77);
    for(int i=0;i<int(input.size());++i){
        float v=.08f*std::sin(float(2*pi)*float(i%48)/48);
        Frame z{v,v};
        if(i>=rate&&i<rate*2)z.r=-v;
        if(i>=rate*2&&i<rate*4)z.l*=.04f;
        if(i>=rate*4&&i<rate*6)z.l+=.02f;
        if(i>=rate*6&&i<rate*7)z={};
        input[i]=z;
    }
    input[11400]={-.94f,.05f};
    input.back()={1.18f,.6f};
    auto data=Source::fromPCM(std::move(input),rate);
    auto a=scanSource(*data);
    CHECK(a.history.size()==81&&a.wet.overs==1);
    auto end=double(data->count-1)/rate;
    CHECK(std::abs(peakTime(a.wet.peakQuarter,rate)-end)<2./rate);
    CHECK(std::abs(a.history.back().peak-a.wet.truePeak)<.0001f);
    CHECK(a.history.back().overs==1);
    CHECK(std::abs(a.history[14].correlation+1)<.00001);
    auto issues=inspect(a);
    for(int i=0;i<int(Issue::Count);++i){
        std::cout<<findingName(Issue(i)).en<<" "<<issues.counts[i]<<"\n";
        CHECK(issues.counts[i]==(i==0?2:1));
    }
    auto& p=issues.list.back();
    CHECK(p.kind==Issue::FullScale&&p.count==1&&std::abs(p.focus-end)<1.e-10);
    CHECK(std::abs(issues.list[0].focus-11400./rate)<1./rate);
    CHECK(inspect(a,{.ceiling=0}).counts[0]==1);
    auto file=area.dir/path("Проверка.csv"),txt=area.dir/path("Проверка.txt");
    saveMeasurements(a,file);
    string csv=readText(file);
    CHECK(std::count(csv.begin(),csv.end(),'\n')==82);
    CHECK(csv.starts_with("start_s,end_s,lufs_m,lufs_s,true_peak_dbtp"));
    CHECK(csv.find("8.000,8.001604,")!=string::npos);
    bool interrupted=false;
    try{saveMeasurements(a,file,[](float){throw Cancelled();});}catch(const Cancelled&){interrupted=true;}
    CHECK(interrupted&&readText(file)==csv);
    english=false;writeReport(a,txt);CHECK(readText(txt).find("Смещение DC")!=string::npos);
    english=true;writeReport(a,txt);CHECK(readText(txt).find("Maximum true peak position")!=string::npos);
    CHECK(a.wet.truePeak>0&&a.wet.valid());
}
void distribution(){
    // Compare each block distribution with a direct sort and relative gate.
    Meter m(8000),plain(8000,false);
    vector<Frame> buf(800);
    uint32_t rng=7162;
    for(int i=0;i<1017;++i){
        float gain=toGain(-33.f+17.f*std::sin(i*.048f)+14.f*std::cos(i*.105f));
        for(auto& x:buf){
            rng=rng*1664525u+1013904223u;
            float v=float(rng>>8)/8388608-1.f;x={v*gain,v*gain*.73f};
        }
        m.add(buf);plain.add(buf);
        if(i%37!=0||i<30)continue;
        auto& history=m.history();
        vector<double> mvals,svals;
        for(size_t j=0;j<history.size();++j){
            auto& p=history[j];
            if(j>=3&&p.momentary>=-70)mvals.push_back(std::pow(10.,(p.momentary+.691)/10.));
            if(j>=29&&p.shortTerm>=-70)svals.push_back(std::pow(10.,(p.shortTerm+.691)/10.));
        }
        auto mean=[](const auto& v){
            double sum=0;for(auto a:v)sum+=a;return sum/std::max<size_t>(1,v.size());
        };
        double gate=mean(mvals)*.1;
        std::erase_if(mvals,[&](double v){return v<gate;});
        gate=mean(svals)*.01;
        std::erase_if(svals,[&](double v){return v<gate;});
        std::sort(svals.begin(),svals.end());
        auto val=[&](double f){return toLU(svals[size_t(std::llround(f*(svals.size()-1)))]);};
        auto levels=m.read(true);
        CHECK(std::abs(levels.integrated-toLU(mean(mvals)))<.0001);
        CHECK(std::abs(levels.loudnessRange-(val(.95)-val(.10)))<.0001);
    }
    m.add({buf.data(),21});plain.add({buf.data(),21});
    vector<HistoryPoint> history;
    auto r=std::move(m).finish(&history);
    CHECK(plain.history().empty());
    auto s=std::move(plain).finish();
    CHECK(s.integrated==r.integrated&&s.truePeak==r.truePeak&&s.loudnessRange==r.loudnessRange);
    CHECK(s.momentary==r.momentary&&s.shortTerm==r.shortTerm&&s.peakQuarter==r.peakQuarter);
    CHECK(history.size()==1018);
}
void benchmark(){
    Meter m(8000);
    vector<Frame> buf(800);
    uint32_t rng=187;
    double start=now();
    for(int i=0;i<108000;++i){
        float gain=toGain(-16.f-13.f*std::sin(i*.0017f)-11.f*std::sin(i*.122f)-8.f*std::sin(i*.018f));
        for(auto& x:buf){
            rng=rng*1664525u+1013904223u;
            float v=float(rng>>8)/8388608-1.f;x={v*gain,v*gain*.73f};
        }
        m.add(buf);
    }
    std::cout<<"hours 3 in "<<now()-start<<"s\n";
    for(bool range:{false,true}){
        double t=now();
        Report r;
        double total=0;
        int n=range?120:1200;
        for(int i=0;i<n;++i){r=m.read(range);total+=r.integrated+r.loudnessRange;}
        std::cout<<(range?"LRA":"LUFS")<<" avg ms "<<(now()-t)*1e3/n<<" avg reading "<<total/n<<"\n";
    }
    std::cout.precision(11);
    auto r=std::move(m).finish();
    std::cout<<r.integrated<<" "<<r.loudnessRange<<" "<<r.truePeak<<" "<<r.peakQuarter<<"\n";
}
void timing(){
    for(int sr:{8000,11025,22050,44100,48000,88200,96000,192000}){
        Meter m(sr);vector<Frame> samples(sr*2);
        for(int i=0;i<20;++i){
            int end=(sr*(i+1)+5)/10;
            samples[end-1]={.95f,-.5f};
        }
        m.add(samples);
        vector<HistoryPoint> history;
        auto r=m.finish(&history);auto plain=m.finish();
        CHECK(r.integrated==plain.integrated&&r.truePeak==plain.truePeak&&r.overs==0&&history.size()==20);
        for(int i=0;i<20;++i){
            int end=(sr*(i+1)+5)/10;
            CHECK(std::abs(history[i].peak-toDb(.95f))<.001f);
            CHECK(history[i].peakQuarter==4*uint64_t(end-1));
        }
    }
    vector<Frame> v(rate*4);
    for(int i=0;i<int(v.size());++i){
        auto t=double(i)/rate;
        float z=float(std::sin(i*.5*pi+.25*pi)*std::exp(-std::pow((t-.99998)*100,2)));
        v[i]={z,z};
    }
    auto a=scanSource(*Source::fromPCM(std::move(v),rate));
    CHECK(a.wet.truePeak>-.1f&&a.wet.samplePeak<-2.9f);
    CHECK(std::abs(peakTime(a.wet.peakQuarter,a.rate)-1.)<.0002);
    CHECK(a.wet.peakQuarter%4!=0);
    CHECK(inspect(a).counts[0]==1);
    std::cout<<"Inter-sample error "<<std::abs(peakTime(a.wet.peakQuarter,a.rate)-1.)*1000<<" ms\n";
}
}
int main(int argc,char** argv)try{
    if(argc>1&&string_view(argv[1])=="--bench")benchmark();
    TestArea temp;
    segments(temp);timing();distribution();
    std::cout<<"Inspection, timing and reports OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
