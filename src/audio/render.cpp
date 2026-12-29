#include "render.hpp"
#include "field_scan.hpp"
#include "space.hpp"
#include "inspection.hpp"
#include "tuning.hpp"
#include <numeric>

namespace ml {
namespace {
struct Profile {
    Spectrum fft;
    std::array<Frame,Spectrum::size> buffer;
    size_t cursor{};
    std::array<double,20> powers{};
    int chunks{},every{},index{};
    explicit Profile(int rate,double seconds){
        every=std::max(1,int(rate*seconds/(2048*Spectrum::size)));
    }
    void add(std::span<const Frame> x,int rate){
        while(!x.empty()){
            size_t n=std::min(buffer.size()-cursor,x.size());
            std::copy_n(x.begin(),n,buffer.data()+cursor);cursor+=n;x=x.subspan(n);
            if(cursor==buffer.size()){
                cursor=0;
                if((index++%every)!=0)continue;
                fft.compute(buffer);
                for(size_t i=0;i<powers.size();++i){
                    float peak=fft.value(graphicHz[i],rate);
                    auto lo=std::max(1,int(graphicHz[i]*.842*Spectrum::size/rate));
                    auto hi=std::min(Spectrum::bins-1,int(graphicHz[i]*1.19*Spectrum::size/rate));
                    for(int j=lo;j<=hi;++j)peak=std::max(peak,fft.db()[j]);
                    powers[i]+=std::pow(10.,double(peak)*.1);
                }
                ++chunks;
            }
        }
    }
    std::array<float,20> values()const{
        std::array<float,20> v{};
        for(int i=0;i<20;++i)v[i]=float(10*std::log10(std::max(1.e-14,powers[i]/std::max(1,chunks))));
        return v;
    }
};
Progress sub(const Progress& cb,float begin,float end) {
    return [=](float x){progress(cb,std::lerp(begin,end,x));};
}
double lengthOf(const Project& p,Range span) {
    double end=span.end>span.start?span.end:p.duration();
    return std::max(0.,end-std::max(0.,span.start))+std::max(0.,span.tail);
}
void checkDestination(const Project& p,const Path& file) {
    auto compare=[&](const Path& source){
        if(source.empty()||!fs::exists(file))return;
        std::error_code ec;
        if(fs::equivalent(source,file,ec))throw Error(tr("Выберите другое имя, чтобы сохранить оригинал","Choose a different filename to protect the original"));
    };
    for(auto& t:p.tracks){compare(t.sampleFile);compare(t.frozenFile);for(auto& [key,pad]:t.pads)compare(pad.file);for(auto& layer:t.layers)compare(layer.file);for(auto* clips:{&t.clips,&t.takes})for(auto& c:*clips){compare(c.file);if(c.warp)compare(c.warp->file);if(c.tuning)compare(c.tuning->file);}}
    for(auto& reference:p.references)compare(reference.file);
    compare(p.album.artFile);
    auto checkRack=[&](const Bus& b){for(auto& s:b.fx)if(s.impulse)compare(s.impulse->file);};
    checkRack(p.master);for(auto& r:p.returns)checkRack(r);
    for(auto& g:p.groups)checkRack(g);
    for(auto& t:p.tracks)checkRack(t);
    for(auto& v:p.versions)if(v)for(auto& b:v->mix)checkRack(b);
}
void copyFader(Bus& dest,const Bus& src){
    dest.crossfade=src.crossfade;dest.crossLaw=src.crossLaw;
    if(auto* l=src.lane(Target::Crossfade))dest.lanes.push_back(*l);
}
Project isolated(const Project& doc,size_t i,bool freeze=false) {
    Project p;
    p.rate=doc.rate;static_cast<Timebase&>(p)=doc;p.target=doc.target;p.ceiling=doc.ceiling;p.master.fx.clear();
    auto& t=p.tracks.emplace_back(doc.tracks[i]);
    t.solo=t.mute=false;t.sends={};t.output=0;
    t.macros.isolateMotion(true,!freeze,false);
    if(freeze){
        t.crossGroup=0;t.trackDelay=0;
        t.frozen.reset();t.frozenFile.clear();t.pan=0;t.volume=t.trim=0;t.width=1;t.mono=t.invert=false;
        std::erase_if(t.lanes,[](auto& l){return l.target!=Target::Parameter&&l.target!=Target::Macro;});
    }else {
        copyFader(p.master,doc.master);
        std::erase_if(t.lanes,[](auto& l){return isSend(l.target);});
    }
    // Retain pre-rack sidechain sources in isolated renders without mixing them in.
    vector<Id> required;
    for(auto& m:t.fx)if(m.enabled&&m.sidechain&&m.sidechain!=t.id)required.push_back(m.sidechain);
    for(auto& d:t.macros.modulators)if(d.enabled&&d.source&&d.source!=t.id&&d.wave==ModWave::Follower)required.push_back(d.source);
    for(auto& src:doc.tracks)if(std::find(required.begin(),required.end(),src.id)!=required.end()){
        auto& copy=p.tracks.emplace_back(src);
        copy.mute=true;copy.solo=false;copy.output=0;copy.sends={};
        std::erase_if(copy.fx,[](auto& slot){return slot.type!=Fx::Arp&&slot.type!=Fx::Poly;});
        copy.macros.isolateMotion(true,false,false);
    }
    return p;
}
void leveled(const Source& src,float gain,float ceiling,bool limit,const Sink& sink,const Progress& cb,float trim=0) {
    Slot m(Fx::Limiter);m.p[1]=ceiling;m.p[0]=0;m.p[2]=130;
    Processor limiter(m,src.rate);int lag=limit?limiter.latency():0;
    float mul=toGain(gain),post=toGain(trim);
    std::array<Frame,blockMax> data;
    MidiBuffer none;
    for(int64_t at=0;at<src.count+lag;at+=blockMax){
        int n=int(std::min<int64_t>(blockMax,src.count+lag-at));
        for(int i=0;i<n;++i)data[i]=src[at+i]*mul;
        if(limit)limiter.process(m,{data.data(),size_t(n)},{src.rate,at,120,none,true});
        int skip=int(clamp<int64_t>(lag-at,0,n));
        if(trim!=0)for(int i=skip;i<n;++i)data[i]=data[i]*post;
        if(skip<n)sink({data.data()+skip,size_t(n-skip)});
        if((at&65535)==0)progress(cb,std::min(1.f,float(double(at)/src.count)));
    }
    progress(cb,1.f);
}
}
string Analysis::summary()const{
    const auto& r=wet;
    string s=r.valid()?fmt("%.1f LUFS",r.integrated):"— LUFS";
    s+=r.truePeak>-100?fmt("  ·  %.1f dBTP",r.truePeak):"  ·  — dBTP";
    s+=fmt("  ·  %.1f LU LRA",r.loudnessRange);
    if(encoderPasses>1)s+=fmt("  ·  %d× %+.2f dB",encoderPasses,encoderTrim);
    return s;
}
Analysis analyze(Project p,const Paths& paths,Range span,const Progress& cb,const Sink& sink,const MixObserver& observer){
    enableFloatMode();
    progress(cb,0);
    if(p.duration()<=0||lengthOf(p,span)<=0)throw Error(tr("В проекте нет аудио","The project has no audio"));
    for(auto& t:p.tracks)if(!t.mute&&!t.frozen)for(auto& c:t.clips){
        if(c.muted||c.sessionOnly)continue;
        if(!c.src&&!c.midi)throw Error(string(tr("Нет исходника — ","Missing source — "))+c.name);
        if(c.midi&&t.instrument==Instrument::Sample&&!t.sampler&&!c.notes.empty())
            throw Error(string(tr("Загрузите сэмпл на дорожку ","Load a sample on track "))+t.name);
        if(c.midi&&t.instrument==Instrument::Multi&&!c.notes.empty()){
            if(t.layers.empty())throw Error(string(tr("Нет зон в мультисэмплере · ","Empty multisampler · "))+t.name);
            for(auto& layer:t.layers)if(!layer.muted&&!layer.src)
                throw Error(string(tr("Нет файла зоны · ","Missing sample layer · "))+t.name+" · "+layer.name);
        }
        if(c.midi&&t.instrument==Instrument::Pads)for(auto& note:c.notes){
            auto it=t.pads.find(note.key);
            if(!note.muted&&it!=t.pads.end()&&!it->second.src)
                throw Error(string(tr("Нет файла для пэда ","Missing pad sample "))+noteName(note.key)+" · "+t.name);
        }
    }
    preparePlugins(p,paths,true,true);
    int sr=p.rate;
    auto length=lengthOf(p,span);
    int64_t first=frames(std::max(0.,span.start),sr),count=frames(length,sr);
    auto pre=std::min<int64_t>(first,sr*2);
    MixGraph graph(p,{},true);
    int64_t skip=pre+graph.latency(),total=count+skip;
    Meter wet(sr),dry(sr,false);Profile profile(sr,length);float maxReduction=0;
    AudioBlock block;
    for(int64_t i=0;i<total;){
        int n=int(std::min<int64_t>(blockMax,total-i));
        graph.render(first-pre+i,n,block);
        maxReduction=std::max(maxReduction,block.levels.reduction);
        if(!block.ok)throw Error(tr("Сбой обработки. Экспорт остановлен, чтобы не потерять эффект.","Processing failed. Export stopped to avoid a missing effect."));
        if(observer)observer(graph,i-pre,n,count);
        int start=int(clamp<int64_t>(skip-i,0,n));
        if(start<n){
            auto size=size_t(n-start);
            std::span<const Frame> audio(block.master.data()+start,size);
            wet.add(audio);dry.add({block.before.data()+start,size});
            profile.add(audio,sr);
            if(sink)sink(audio);
        }
        i+=n;
        if(i%16384==0)progress(cb,float(double(i)/total));
    }
    Analysis a;
    a.ceiling=p.ceiling;a.rate=sr;a.maxReduction=maxReduction;a.wet=std::move(wet).finish(&a.history);a.dry=std::move(dry).finish();a.spectrum=profile.values();
    progress(cb,1);
    return a;
}
Analysis scanSource(const Source& src,const Progress& cb,double start,double end,const Sink& sink){
    enableFloatMode();
    auto first=clamp<int64_t>(frames(start,src.rate),0,src.count);
    auto last=end>start?clamp<int64_t>(frames(end,src.rate),first,src.count):src.count;
    Meter wet(src.rate);Profile profile(src.rate,double(last-first)/src.rate);
    for(int64_t i=first;i<last;i+=16384) {
        size_t n=size_t(std::min<int64_t>(16384,last-i));
        std::span<const Frame> data(src.samples+i,n);
        wet.add(data);profile.add(data,src.rate);
        if(sink)sink(data);
        progress(cb,float(double(i+n-first)/(last-first)));
    }
    Analysis r;r.rate=src.rate;r.wet=r.dry=std::move(wet).finish(&r.history);r.spectrum=profile.values();
    return r;
}
Analysis scanMedia(const Path& file,const Paths& paths,const Progress& cb,int audioStream){
    enableFloatMode();
    Analysis result;
    float high=0;
    // Keep only decoder buffers, meter history and the current FFT window.
    withDecodedFile(file,paths,[&](const Path& input,const Progress& range){
        std::optional<Meter> meter;
        std::unique_ptr<Profile> spectrum;
        decodeAudio(input,[&](const DecodeInfo& info,std::span<const Frame> chunk){
            if(!meter){
                result.rate=info.rate;
                meter.emplace(info.rate);
                spectrum=std::make_unique<Profile>(info.rate,double(info.estimatedFrames)/info.rate);
            }
            meter->add(chunk);spectrum->add(chunk,info.rate);
        },range);
        result.wet=result.dry=std::move(*meter).finish(&result.history);
        result.spectrum=spectrum->values();
    },[&](float x){high=std::max(high,x);progress(cb,high);},audioStream);
    return result;
}
Analysis exportMix(Project p,const Paths& paths,const Path& output,RenderOptions opts,const Progress& cb){
    checkDestination(p,output);
    int format=clamp(opts.format,0,int(formats.size()-1));
    if(opts.rate>0)p.rate=opts.rate;
    p.rate=formatRate(format,p.rate);
    auto count=frames(lengthOf(p,opts.span),p.rate);
    if(count<=0)throw Error(tr("Пустой диапазон","Empty range"));
    bool external=format>=8;
    auto code=external?(format==10?Format::Wav16:format==11?Format::Wav24:Format::Float32):Format(format);
    const bool guard=opts.normalize||opts.guard;
    const bool protect=guard&&opts.verify;
    const float cap=clamp(p.ceiling,-12.f,0.f);
    Analysis result;
    shared_ptr<Source> src;
    float db=0,ceiling=std::max(-12.f,cap-.04f);
    bool limit=false;
    // Render plug-ins only once. Every subsequent encode starts with the same float mix.
    if(guard) {
        PCMStore spool(paths.cache,p.rate);
        result=analyze(p,paths,opts.span,sub(cb,0,.41f),[&](auto x){spool.append(x);});
        src=spool.finish({},false);
        db=opts.normalize&&result.wet.valid()?clamp(p.target-result.wet.integrated,-60.f,36.f):0.f;
        limit=result.wet.truePeak+db>cap;
        if(limit&&!opts.normalize){db=cap-result.wet.truePeak;limit=false;}
        // Account for rounding and dither in peak-normalized integer files.
        if(protect&&!limit){
            const bool pcm16=code==Format::Wav16||code==Format::Flac16;
            const bool pcm24=code==Format::Wav24||code==Format::Flac24||format==9;
            if(pcm16||pcm24)db=std::min(db,cap-(pcm16?.003f:.00004f)-result.wet.truePeak);
        }
        if(limit)for(int trial=0;trial<3;++trial){
            Meter check(p.rate,false);
            leveled(*src,db,ceiling,true,[&](auto x){check.add(x);},sub(cb,.41f+.065f*trial,.475f+.065f*trial));
            auto r=std::move(check).finish();
            if(r.truePeak>cap)ceiling=std::max(-12.f,ceiling-(r.truePeak-cap)-.03f);
            auto delta=p.target-r.integrated;
            if(!r.valid()||std::abs(delta)<.08)break;
            db=clamp(db+clamp(delta,-3.f,3.f),-60.f,36.f);
        }
    }
    const bool lossy=std::find(auditionFormats.begin(),auditionFormats.end(),format)!=auditionFormats.end();
    constexpr std::array<float,5> ends={.888f,.947f,.977f,.992f,.999f};
    constexpr std::array<float,4> margins={.04f,.16f,.48f,1.25f};
    float start=guard?.61f:0.f,trim=0,first=-160;
    for(size_t pass=0;;++pass){
        TemporaryFile pcm(paths.cache/("pcm-"+std::to_string(newId())+".wav"));
        TemporaryFile final(output.parent_path()/("ml-render-"+std::to_string(newId())+formats[format].suffix));
        const float stop=protect?ends[pass]:.999f;
        const float encoded=opts.verify?std::lerp(start,stop,.56f):stop;
        const float written=external?std::lerp(start,encoded,.62f):encoded;
        {
            Writer w(external?pcm.name:final.name,{code,p.rate,opts.dither,opts.shaped},uint64_t(count));
            auto range=sub(cb,start,written);
            if(src){
                Meter meter(p.rate);
                leveled(*src,db,ceiling,limit,[&](auto x){w.write(x);if(!opts.verify)meter.add(x);},range,trim);
                if(!opts.verify)result.wet=std::move(meter).finish(&result.history);
            }else result=analyze(p,paths,opts.span,range,[&](auto x){w.write(x);});
            w.finish();
        }
        if(external){
            convert(pcm.name,final.name,format,paths,sub(cb,written,encoded));
            std::error_code ec;
            if(fs::remove(pcm.name,ec))pcm.name.clear();
        }
        if(opts.verify) {
            auto r=scanMedia(final.name,paths,sub(cb,encoded,stop));
            if(!pass)first=r.wet.truePeak;
            if(protect&&r.wet.truePeak>cap){
                if(pass>=margins.size())throw Error(fmt(tr(
                    "Пик файла %.3f dBTP выше потолка %.3f dBTP. Файл назначения не изменён.",
                    "Decoded peak %.3f dBTP exceeds %.3f dBTP. Destination unchanged."),r.wet.truePeak,cap));
                // Trim after the limiter, leaving its transfer curve and release unchanged.
                trim+=cap-r.wet.truePeak-(lossy?margins[pass]:.003f);
                start=stop;
                continue;
            }
            r.dry=result.dry;r.verified=true;r.maxReduction=result.maxReduction;
            result=std::move(r);
        }
        result.initialPeak=first;result.encoderTrim=trim;result.encoderPasses=int(pass)+1;
        result.appliedGain=db+trim;result.ceiling=cap;
        progress(cb,1);
        replaceFile(final.name,output);
        break;
    }
    if(opts.report){
        auto report=output;report+=".txt";
        writeReport(result,report);
    }
    return result;
}
void writeReport(const Analysis& a,const Path& dest,const Inspection* custom){
    auto r=a.wet;
    string s=tr("MasterLab 2.0  |  Контроль качества стерео\n","MasterLab 2.0  |  Stereo QC\n");
    s+=a.verified?tr("Измерено после декодирования готового файла\n","Measured after decoding the exported file\n"):
        tr("Измерено на выходе обработки\n","Measured at processor output\n");
    s+=fmt(tr("Длина %s   Частота %d Гц\n","Duration %s   Sample rate %d Hz\n"),timecode(r.seconds).c_str(),a.rate);
    s+=fmt(tr("Громкость %.2f LUFS   LRA %.2f LU\nМакс. LUFS-S %.2f   Макс. LUFS-M %.2f\n",
              "Integrated %.2f LUFS   LRA %.2f LU\nShort-term max %.2f LUFS   Momentary max %.2f LUFS\n"),
              r.integrated,r.loudnessRange,r.maxShort,r.maxMomentary);
    s+=fmt(tr("Истинный пик (оценка 4×) %.2f dBTP   Пик отсчётов %.2f dBFS\nЛевый %.2f dBFS   Правый %.2f dBFS\n",
              "True peak (4x estimate) %.2f dBTP   Sample peak %.2f dBFS\nLeft %.2f dBFS   Right %.2f dBFS\n"),
              r.truePeak,r.samplePeak,r.peakL,r.peakR);
    s+=fmt(tr("RMS %.2f dBFS   Пик-фактор %.2f дБ   Корреляция %.4f   DC %.5f\n",
              "RMS %.2f dBFS   Crest %.2f dB   Correlation %.4f   DC %.5f\n"),r.rms,r.crest,r.correlation,r.dc);
    s+=fmt(tr("Кадры от 0 dBFS  %llu   Усиление %+.2f дБ\n","Frames at or above 0 dBFS %llu   Trim %+.2f dB\n"),
           static_cast<unsigned long long>(r.overs),a.appliedGain);
    if(a.verified&&a.encoderPasses>0){
        s+=fmt(tr("Проходов кодера %d   Первое измерение %.3f dBTP   Поправка после проверки %+.3f дБ\n",
                  "Encoding passes %d   Initial decode %.3f dBTP   Verification trim %+.3f dB\n"),
               a.encoderPasses,a.initialPeak,a.encoderTrim);
    }
    if(a.field){
        auto& f=*a.field;
        s+=tr("\nСтерео и пики\n","\nStereo and peaks\n");
        if(f.total.valid()){
            s+=fmt("Mid %.2f dBFS   Side %.2f dBFS   Side %.2f%%   Mono %+.2f dB\n",
                toDb(f.total.mid()),toDb(f.total.side()),f.total.sidePercent(),f.total.monoDb());
        }
        for(int i=0;i<int(f.bands.size());++i){
            auto& v=f.bands[i];if(!v.valid())continue;
            s+=fmt("%d–%d Hz   RMS %.2f dBFS   Side %.2f%%   Mono %+.2f dB",phaseEdges[i],std::min(a.rate/2,phaseEdges[i+1]),
                toDb(v.rms()),v.sidePercent(),v.monoDb());
            if(v.validPair())s+=fmt(tr("   Корреляция %+.3f","   Correlation %+.3f"),v.correlation());
            s+="\n";
        }
        if(!f.peaks.empty())s+=tr("Заметные частоты и время максимума\n","Prominent frequencies and time of maximum\n");
        for(auto& p:f.peaks)s+=fmt("%.1f Hz   %.2f dBFS   Q %.2f   %.3f s\n",p.hz,p.level,p.q,p.seconds);
        if(!f.events.empty()){
            s+=fmt(tr("Участки с отрицательной корреляцией   %.3f с\n","Negative correlation intervals   %.3f s\n"),f.negativeSeconds);
            for(auto& item:f.events)s+=fmt("%.3f–%.3f s   %+.3f   Mono %+.2f dB\n",
                item.begin,item.end,item.value.correlation(),item.value.monoDb());
        }
    }
    s+=custom?diagnosticSummary(a,*custom,custom->list.size()):diagnosticSummary(a,inspect(a,{.ceiling=a.ceiling}));
    saveText(dest,s);
}
string safeName(string s) {
    for(char& c:s)if(uint8_t(c)<32||string_view("\\/:*?\"<>|").find(c)!=string_view::npos)c='_';
    while(!s.empty()&&(s.back()=='.'||s.back()==' '))s.pop_back();
    if(s.size()>120){size_t pos=120;while(pos&&(uint8_t(s[pos])&0xc0)==0x80)--pos;s.resize(pos);}
    if(s.empty())s="Master";
    return s;
}
Path availableName(const Path& folder,string stem,string suffix){
    fs::create_directories(folder);
    stem=safeName(stem);
    auto p=folder/path(stem+suffix);
    for(int i=2;fs::exists(p);++i)p=folder/path(stem+" ("+std::to_string(i)+")"+suffix);
    return p;
}
Multiple exportTracks(Project p,const Paths& paths,const Path& folder,RenderOptions opts,const Progress& cb){
    Multiple r;
    if(opts.span.end<=opts.span.start)opts.span.end=p.duration();
    for(size_t i=0;i<p.tracks.size();++i){
        progress(cb,float(i)/p.tracks.size());
        auto solo=isolated(p,i);
        if(solo.duration()<=0)continue;
        try{
            auto name=availableName(folder,fmt("%02d ",int(i+1))+p.tracks[i].name,formats.at(opts.format).suffix);
            exportMix(std::move(solo),paths,name,opts,sub(cb,float(i)/p.tracks.size(),float(i+1)/p.tracks.size()));++r.count;
        }catch(const Cancelled&){throw;}
        catch(const std::exception& e){r.errors.push_back(p.tracks[i].name+" — "+e.what());}
    }
    return r;
}
Multiple exportGroups(Project p,const Paths& paths,const Path& folder,RenderOptions opts,const Progress& cb){
    Multiple r;
    if(opts.span.end<=opts.span.start)opts.span.end=p.duration();
    for(size_t i=0;i<p.groups.size();++i){
        auto id=p.groups[i].id;
        progress(cb,float(i)/p.groups.size());
        Project solo=p;
        solo.master=Bus{};
        copyFader(solo.master,p.master);
        for(auto& ret:solo.returns)ret=Bus{};
        bool haveSource=false;
        // Keep muted off-group sources available for pre-rack sidechains.
        for(auto& t:solo.tracks)if(!p.memberOf(t.id,id)){
            t.mute=true;std::erase_if(t.fx,[](auto& slot){return slot.type!=Fx::Arp&&slot.type!=Fx::Poly;});
        }else haveSource|=t.end()>0;
        if(!haveSource)continue;
        for(auto& g:solo.groups)if(g.id!=id&&!p.memberOf(g.id,id)){
            g.fx.clear();g.lanes.clear();g.macros={};
        }
        solo.eachBus([](Bus& b){
            b.solo=false;b.sends={};b.macros.isolateMotion(true,true,false);
            std::erase_if(b.lanes,[](const Lane& l){return isSend(l.target);});
        });
        auto& current=solo.groups[i];
        current.output=0;current.mute=false;
        try{
            auto name=availableName(folder,fmt("%02d ",int(i+1))+current.name,formats.at(opts.format).suffix);
            exportMix(std::move(solo),paths,name,opts,sub(cb,float(i)/p.groups.size(),float(i+1)/p.groups.size()));++r.count;
        }catch(const Cancelled&){throw;}
        catch(const std::exception& e){r.errors.push_back(p.groups[i].name+" — "+e.what());}
    }
    progress(cb,1);
    return r;
}
Multiple exportReturns(Project p,const Paths& paths,const Path& folder,RenderOptions opts,const Progress& cb){
    Multiple result;
    if(opts.span.end<=opts.span.start)opts.span.end=p.duration();
    Bus master;
    copyFader(master,p.master);
    p.master=std::move(master);
    for(auto& channel:p.returns)channel.solo=false;
    for(size_t i=0;i<p.returns.size();++i){
        auto& current=p.returns[i];
        progress(cb,float(i)/p.returns.size());
        if(current.mute)continue;
        auto active=[&](auto& b){return !b.mute&&!b.sends[i].mute&&b.sendsTo(int(i));};
        if(!std::any_of(p.tracks.begin(),p.tracks.end(),active)&&!std::any_of(p.groups.begin(),p.groups.end(),active))continue;
        current.solo=true;
        try{
            string stem=current.name;
            if(!stem.starts_with(fmt("%c · ",'A'+int(i))))stem=fmt("%c · ",'A'+int(i))+stem;
            auto name=availableName(folder,stem,formats.at(opts.format).suffix);
            exportMix(p,paths,name,opts,sub(cb,float(i)/p.returns.size(),float(i+1)/p.returns.size()));
            ++result.count;
        }catch(const Cancelled&){throw;}
        catch(const std::exception& e){result.errors.push_back(current.name+" — "+e.what());}
        current.solo=false;
    }
    progress(cb,1);
    return result;
}
Multiple batchMaster(const vector<Path>& files,Project p,const Paths& paths,const Path& folder,RenderOptions opts,const Progress& cb){
    Multiple r;p.tracks.clear();p.groups.clear();p.returns.clear();opts.span={0,0,opts.span.tail};
    for(size_t i=0;i<files.size();++i){
        auto slice=sub(cb,float(i)/files.size(),float(i+1)/files.size());
        try {
            auto src=importMedia(files[i],paths,sub(slice,0,.16f));
            p.tracks.clear();p.addTrack(utf8(files[i].stem())).clips.push_back(Clip::audio(src));
            auto name=availableName(folder,utf8(files[i].stem())+" - Master",formats.at(opts.format).suffix);
            exportMix(p,paths,name,opts,sub(slice,.16f,1));++r.count;
        }catch(const Cancelled&){throw;}
        catch(const std::exception& e){r.errors.push_back(utf8(files[i].filename())+" — "+e.what());}
    }
    return r;
}
Path freezeTrack(Project p,Id id,const Paths& paths,const Path& folder,const Progress& cb){
    for(size_t i=0;i<p.tracks.size();++i)if(p.tracks[i].id==id) {
        auto single=isolated(p,i,true);
        auto file=availableName(folder,"Freeze "+p.tracks[i].name,".wav");
        RenderOptions opt;opt.format=2;opt.verify=false;opt.dither=false;
        opt.span.end=p.tracks[i].end();opt.span.tail=std::max(1.,effectTail(single,true));
        exportMix(std::move(single),paths,file,opt,cb);
        return file;
    }
    throw Error(tr("Выберите дорожку","Select a track"));
}
void autoMaster(Project& p,const Analysis& a) {
    if(!a.wet.valid())throw Error(tr("Для анализа нужен слышимый фрагмент от 400 мс","Use at least 400 ms of audible material"));
    auto& master=p.master;
    if(master.mute||master.bypass)throw Error(tr("Включите мастер и цепочку эффектов","Enable the master and its processing chain"));
    if(master.fx.empty()||master.fx.back().parent||master.fx.back().type!=Fx::Limiter){
        if(master.fx.size()>=maxSlots)throw Error(tr("В цепи нет места для лимитера","No free slot for the limiter"));
        master.fx.emplace_back(Fx::Limiter);
    }
    auto& m=master.fx.back();
    for(int k:{0,1,4}){
        auto* map=master.macros.find(m.id,k);
        if(master.directLane(m.id,k)||(map&&map->on))
            throw Error(tr("Вход, потолок или режим лимитера управляется автоматизацией или макросом. Отключите назначение либо добавьте отдельный финальный лимитер.",
                "The limiter input, ceiling or peak mode is mapped. Disable that automation or macro, or add a separate final limiter."));
    }
    m.enabled=true;
    m.p[0]=clamp(m.p[0]+p.target-a.wet.integrated,-24.f,36.f);
    m.p[1]=clamp(p.ceiling-std::max(0.f,master.volume+master.trim),-12.f,0.f);
    m.p[4]=1;
}
Analysis referenceTarget(const Project& p,bool blend){
    if(!blend){
        if(!p.ref().src||!p.ref().analysis)throw Error(tr("Сначала измерьте референс","Analyze the reference first"));
        return *p.ref().analysis;
    }
    Analysis out;
    float weight=0;
    for(const auto& item:p.references){
        auto* profile=item.analysis.get();
        if(!profile||!profile->wet.valid()||item.weight<=0||!item.src)continue;
        float offset=clamp(p.target-profile->wet.integrated,-48.f,24.f);
        for(int i=0;i<20;++i)out.spectrum[i]+=item.weight*(profile->spectrum[i]+offset);
        weight+=item.weight;
    }
    if(weight<=.00001f)throw Error(tr("Выберите непустые референсы с весом выше нуля","Choose measured references with nonzero weight"));
    for(auto& value:out.spectrum)value/=weight;
    return out;
}
Slot matchEqualizer(const Analysis& src,const Analysis& ref,float amount,int smooth,float limit,float low,float high){
    smooth=clamp(smooth,0,6);limit=clamp(limit,0.f,12.f);amount=clamp(amount,0.f,1.f);
    auto include=[&](int i){return graphicHz[i]>=low&&graphicHz[i]<=high;};
    Slot eq(Fx::Graphic);
    auto& a=src.spectrum;auto& b=ref.spectrum;
    float total=0;int valid=0;
    for(int i=0;i<20;++i)if(include(i)&&a[i]>-88&&b[i]>-88){total+=b[i]-a[i];++valid;}
    if(valid<3)throw Error(tr("Недостаточно данных спектра","Insufficient spectral content"));
    for(int i=0;i<20;++i) {
        float sum=0,weight=0;
        if(!include(i))continue;
        for(int j=std::max(0,i-smooth);j<=std::min(19,i+smooth);++j)if(include(j)&&a[j]>-88&&b[j]>-88) {
            float k=float(smooth+1-std::abs(j-i));weight+=k;sum+=(b[j]-a[j]-total/valid)*k;
        }
        if(weight>0)eq.p[i]=clamp(sum/weight*.7f,-limit,limit)*amount;
    }
    return eq;
}
}
