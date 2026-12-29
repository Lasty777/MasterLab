#include "editing.hpp"

namespace ml {
namespace {
double interpolate(double t,double a,double b,double x,double y){
    return std::lerp(x,y,clamp((t-a)/std::max(1.e-12,b-a),0.,1.));
}
}
double WarpMap::sourceAtBeat(double beat)const{
    auto it=std::upper_bound(markers.begin(),markers.end(),beat,[](double beat,const WarpPoint& p){return beat<p.beat;});
    WarpPoint left=it==markers.begin()?WarpPoint{}:*std::prev(it);
    WarpPoint right=it==markers.end()?WarpPoint{duration,beats}:*it;
    return interpolate(beat,left.beat,right.beat,left.source,right.source);
}
double WarpMap::beatAtSource(double second)const{
    auto it=std::upper_bound(markers.begin(),markers.end(),second,[](double sec,const WarpPoint& p){return sec<p.source;});
    WarpPoint left=it==markers.begin()?WarpPoint{}:*std::prev(it);
    WarpPoint right=it==markers.end()?WarpPoint{duration,beats}:*it;
    return interpolate(second,left.source,right.source,left.beat,right.beat);
}
void WarpMap::setBeats(double length){
    if(length<=0||!std::isfinite(length))return;
    if(beats>0)for(auto& x:markers)x.beat*=length/beats;
    beats=length;
}
int WarpMap::insert(double source){
    if(source<.005||source>duration-.005||markers.size()>=4096)return -1;
    auto it=std::lower_bound(markers.begin(),markers.end(),source,[](WarpPoint p,double s){return p.source<s;});
    if(it!=markers.end()&&it->source-source<.005)return int(it-markers.begin());
    if(it!=markers.begin()&&source-(it-1)->source<.005)return int(it-markers.begin()-1);
    auto point=WarpPoint{source,beatAtSource(source)};
    auto index=int(it-markers.begin());
    markers.insert(it,point);
    return index;
}
void WarpMap::move(int i,double beat){
    if(i<0||i>=int(markers.size())||!std::isfinite(beat))return;
    auto& p=markers[i];
    WarpPoint a=i?markers[i-1]:WarpPoint{};
    WarpPoint b=i+1<int(markers.size())?markers[i+1]:WarpPoint{duration,beats};
    auto clock=localTime();
    double begin=clock.seconds(a.beat),end=clock.seconds(b.beat);
    auto lo=clock.quarter(std::max(begin+(p.source-a.source)*.12501,end-(b.source-p.source)*7.999));
    auto hi=clock.quarter(std::min(end-(b.source-p.source)*.12501,begin+(p.source-a.source)*7.999));
    if(hi>lo)p.beat=clamp(beat,lo,hi);
}
bool WarpMap::valid()const{
    if(!src||duration<.01||offset<0||beats<=0||tempo<30||tempo>320||markers.size()>4096||
       offset+duration>src->duration()+.0001||!std::isfinite(offset+duration+beats+tempo+transpose))return false;
    double second=0,beat=0;
    for(auto marker:markers){
        if(!std::isfinite(marker.source+marker.beat)||marker.source<=second||marker.beat<=beat||
           marker.source>=duration||marker.beat>=beats)return false;
        second=marker.source;beat=marker.beat;
    }
    return true;
}
WarpMap makeWarp(const Clip& c,const Timebase& timing){
    if(!c.src||c.midi||c.duration<.01)throw Error(tr("Выберите аудиоклип от 10 мс","Select an audio clip at least 10 ms long"));
    WarpMap w;
    w.src=c.src;w.file=c.file;w.stream=c.stream;w.offset=c.offset;w.duration=c.duration*c.speed;
    w.beats=timing.spanBeats(c.start,c.duration);
    auto window=timing.window(c.start,w.beats);
    w.tempo=window.bpm;w.rendered=window.tempoMap;w.reverse=c.reverse;
    if(!c.warp||!c.warp->valid())return w;
    // Translate a trim, split or reversal of an already warped render back
    // into the coordinates of the original media, without stretching twice.
    const auto& base=*c.warp;
    double startBeat=base.beatAtFraction(c.offset/c.src->duration());
    double endBeat=base.beatAtFraction((c.offset+c.duration*c.speed)/c.src->duration());
    const double a=base.sourceAtBeat(startBeat),b=base.sourceAtBeat(endBeat);
    if(b-a<.01)return w;
    w.src=base.src;w.file=base.file;w.stream=base.stream;
    w.transpose=base.transpose;w.formant=base.formant;w.follow=base.follow;
    w.offset=base.offset+(base.reverse?base.duration-b:a);
    w.duration=b-a;w.reverse=base.reverse!=c.reverse;
    if(base.follow&&std::abs(c.speed-1)<1e-8)w.beats=endBeat-startBeat;
    for(auto m:base.markers)if(m.source>a+.00001&&m.source<b-.00001){
        double rel=(m.beat-startBeat)/(endBeat-startBeat);
        w.markers.push_back({c.reverse?b-m.source:m.source-a,(c.reverse?1-rel:rel)*w.beats});
    }
    if(c.reverse)std::reverse(w.markers.begin(),w.markers.end());
    window=timing.window(c.start,w.beats);w.tempo=window.bpm;w.rendered=window.tempoMap;
    return w;
}
Clip originalAudio(const Clip& c,const WarpMap& w){
    Clip result=c;result.warp.reset();result.tuning.reset();result.src=w.src;result.file=w.file;result.stream=w.stream;
    result.speed=1;result.duration=w.duration;result.offset=w.offset;result.reverse=w.reverse;
    result.constrain();
    return result;
}
void quantizeWarp(WarpMap& w,const vector<double>& hits,double step,float strength){
    if(hits.empty()||step<=0)return;
    w.markers.clear();
    double last=0;
    for(double hit:hits){
        if(w.markers.size()>=1024||hit>=w.duration-.025)break;
        double beat=hit*w.beats/w.duration;
        double nearest=std::round(beat/step)*step;
        if(hit<.025||nearest<=0||nearest>=w.beats||nearest<=last)continue;
        auto idx=w.insert(hit);
        if(idx<0)continue;
        w.move(idx,std::lerp(beat,nearest,double(clamp(strength,0.f,1.f))));
        last=nearest;
    }
}
bool hasTempoAudio(const Project& p){
    for(auto& t:p.tracks)for(auto* items:{&t.clips,&t.takes})for(auto& c:*items)if(c.warp&&c.warp->follow)return true;
    return false;
}
void retimeAudio(Project& p,double bpm,const Paths& paths,const Path& folder,const Progress& cb){
    conformTempo(p,p.rebased(clamp(bpm,30.,320.),p.signature),{false,false,false,false},paths,folder,cb);
}
void conformTempo(Project& project,const Timebase& next,TempoPolicy settings,const Paths& paths,const Path& folder,const Progress& cb){
    progress(cb,0);
    if(project.sameTiming(next)){progress(cb,1);return;}
    // Work on an independent arrangement. A cancelled stretch or invalid pin
    // must not commit a mixture of old and new timing to the original project.
    Project result=project;
    auto convert=[&](double value){return project.convert(value,next);};
    bool change=project.bpm!=next.bpm;
    if(!change&&(project.tempoMap||next.tempoMap)){
        auto differs=[](const Timebase& a,const Timebase& b){
            for(auto& k:a.tempoPoints()){
                auto x=a.segmentAtBeat(k.beat),y=b.segmentAtBeat(k.beat);
                if(std::abs(a.seconds(k.beat)-b.seconds(k.beat))>1.e-7||
                   std::abs(y.speed(b.seconds(k.beat))-k.bpm)>1.e-7||std::abs(x.slope-y.slope)>1.e-7)return true;
            }
            return false;
        };
        change=differs(project,next)||differs(next,project);
    }
    struct Rendered {
        vector<Path> files;
        ~Rendered(){
            std::error_code ec;
            for(auto& file:files)fs::remove(file,ec);
        }
    } rendered;
    int total=0,index=0;
    for(auto& t:result.tracks)for(auto* items:{&t.clips,&t.takes})for(auto& c:*items){
        bool warped=c.warp&&c.warp->follow;
        if(!change)continue;
        if(t.frozen&&(c.midi||warped||settings.audio))
            throw Error(tr("Разморозьте дорожку перед изменением темпа","Unfreeze this track before changing tempo")+string(" · ")+t.name);
        if(warped){
            if(!c.warp->valid())throw Error(tr("Отсутствует исходник Warp","Warp source missing"));
            ++total;
        }
    }
    for(auto& t:result.tracks)for(auto* items:{&t.clips,&t.takes})for(auto& c:*items)if(!c.midi&&change){
        if(c.warp&&c.warp->follow){
            auto map=makeWarp(c,project);
            c.start=convert(c.start);
            c=applyWarp(c,map,next,paths,folder,[&](float v){progress(cb,(index+v)/total);});
            rendered.files.push_back(c.file);
            ++index;
        }else if(settings.audio)c.start=convert(c.start);
    }
    if(change){
        if(settings.automation)result.eachBus([&](Bus& b){
            for(auto& lane:b.lanes)for(auto& point:lane.points.edit())point.t=convert(point.t);
        });
        if(settings.markers)for(auto& marker:result.markers)marker.time=convert(marker.time);
        if(settings.loop){result.loopStart=convert(result.loopStart);result.loopEnd=convert(result.loopEnd);}
    }
    result.changeTimebase(next,change);
    if(result.duration()>86400)throw Error(tr("Новый темп выводит проект за пределы 24 часов","New timing exceeds 24 hours"));
    if(result.loop&&result.loopEnd-result.loopStart<.01)throw Error(tr("Цикл короче 10 мс","The loop would be shorter than 10 ms"));
    progress(cb,1);project=std::move(result);
    if(!settings.temporary)rendered.files.clear();
}
Timebase warpLeader(const Project& p,const Clip& c){
    auto w=makeWarp(c,p);
    if(!c.warp||w.markers.empty())throw Error(tr("Добавьте метки Warp на аудиоклип","First place warp markers on the audio clip"));
    double q0=p.quarter(c.start),q1=q0+w.beats;
    auto old=p.tempoPoints();
    vector<TempoPoint> marks;
    for(auto point:old)if(point.beat<q0-1e-7)marks.push_back(point);
    if(!marks.empty()&&marks.back().ramp&&q0-marks.back().beat>1.e-5){
        auto q=q0-1.e-6;
        marks.push_back({q,p.tempoAt(p.seconds(q)),{0,0},false});
    }
    auto meterAt=[&](double q){
        for(auto& point:old)if(std::abs(point.beat-q)<1.e-7)return point.meter;
        return Signature{0,0};
    };
    WarpPoint left{};
    auto push=[&](WarpPoint right){
        double bpm=(right.beat-left.beat)*60./(right.source-left.source);
        if(bpm<30.-1e-6||bpm>320.+1e-6)
            throw Error(tr("Одна из пар меток выходит за диапазон 30–320 BPM",
                           "A pair of warp markers falls outside 30–320 BPM"));
        double q=q0+left.beat;
        marks.push_back({q,clamp(bpm,30.,320.),meterAt(q),false});left=right;
    };
    for(auto& m:w.markers)push(m);
    push({w.duration,w.beats});
    auto after=p.segmentAtBeat(q1);
    marks.push_back({q1,p.tempoAt(p.seconds(q1)),meterAt(q1),after.slope!=0});
    for(auto& point:old)if(point.beat>q1+1e-7)marks.push_back(point);
    // Retain time-signature changes that are not on a warp marker.
    for(auto& point:old)if(point.beat>q0&&point.beat<q1&&point.meter.valid()){
        auto it=std::lower_bound(marks.begin(),marks.end(),point.beat,[](auto& a,double q){return a.beat<q;});
        if(it!=marks.end()&&std::abs(it->beat-point.beat)<1e-7)continue;
        if(it!=marks.begin()&&std::abs(std::prev(it)->beat-point.beat)>=1e-7)
            marks.insert(it,{point.beat,std::prev(it)->bpm,point.meter,false});
    }
    return Timebase::build(std::move(marks));
}
}
