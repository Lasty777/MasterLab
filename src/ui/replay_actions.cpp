#include "studio.hpp"
namespace ml::ui {
void Studio::replayStart(){
    if(recording()||transport.replay().armed())return;
    recall.seconds=clamp(recall.seconds,1,Replay::limit(doc.rate));
    transport.replay().arm(doc.rate,recall.seconds,recall.pre);
    close();
    message(tr("Память аудио включена   ·   Ctrl + Alt + C для выбора фрагмента",
               "Audio history enabled   ·   Ctrl + Alt + C to choose a range"),false,5);
}
void Studio::replayReset(){
    stopCue();
    transport.replay().clear();
    recall.index.reset();recall.clip={};recall.a=recall.b=0;
    message(tr("Память аудио выключена и очищена","Audio history disabled and cleared"));
}
void Studio::openReplay(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"),true);return;}
    auto& r=transport.replay();
    if(r.armed()&&r.rate()!=doc.rate)replayReset();
    recall.seconds=clamp(recall.seconds,1,Replay::limit(doc.rate));
    if(!r.armed()||!r.framesReady()){
        show(Window::Replay);return;
    }
    closeWriting();catalog.player.stop();catalog.requestPlay=false;
    if(transport.playing())pause();
    transport.stop();
    job(tr("Готовлю недавнее аудио","Preparing recent audio"),
        [this](const Progress& cb)->Action{
            auto take=make_shared<Replay::Snapshot>(transport.replay().snapshot());
            progress(cb,.22f);
            shared_ptr<Source> src;
            if(!take->samples.empty())src=Source::fromPCM(std::move(take->samples),take->rate);
            progress(cb,1.f);
            return [this,take,src]{
                if(src){
                    auto& d=recall;
                    d.clip=Clip::audio(src);
                    d.clip.fadeIn=d.clip.fadeOut=0;
                    d.index=take;
                    d.a=0;d.b=d.span=d.clip.duration;d.left=0;
                    if(!take->parts.empty()){
                        double a=double(take->parts.back().first)/take->rate;
                        if(d.b-a>=minSpan)d.a=a;
                    }
                    d.placement=take->timeline(frames(d.a,take->rate),src->count)>=0?0:1;
                }
                show(Window::Replay);
            };
        });
}
void Studio::replayRange(double a,double b,bool fit){
    auto& d=recall;
    if(!d.clip.src)return;
    const auto length=d.clip.duration;
    const int rate=d.clip.src->rate;
    if(a>b)std::swap(a,b);
    double minimum=std::min(minSpan,length);
    auto align=[&](double v){return double(frames(v,rate))/rate;};
    auto nextA=clamp(align(a),0.,length-minimum);
    auto nextB=clamp(align(b),nextA+minimum,length);
    if(nextA!=d.a||nextB!=d.b)stopCue();
    d.a=nextA;d.b=nextB;
    if(fit){d.left=0;d.span=length;}
    else if(d.left>d.a||d.left+d.span<d.b){
        d.span=std::min(length,std::max(d.span,(d.b-d.a)*1.1));
        d.left=clamp((d.a+d.b-d.span)*.5,0.,std::max(0.,length-d.span));
    }
}
void Studio::replayListen(){
    auto& d=recall;
    if(cuePlay){stopCue();return;}
    if(!d.clip.src||d.b-d.a+1.e-9<minSpan)return;
    Project p;
    p.rate=d.clip.src->rate;p.master.fx.clear();
    auto& c=p.addTrack("Recent audio").clips.emplace_back(d.clip);
    c.offset=d.a;c.duration=d.b-d.a;
    c.fadeIn=c.fadeOut=d.edges?float(std::min(.003,c.duration*.25)):0;
    p.loop=d.repeat;p.loopEnd=c.duration;
    Monitor m;m.gainDb=monitor.gainDb;m.dim=monitor.dim;m.mute=monitor.mute;
    transport.publish(p,m);graphDirty=true;
    pauseAt=edit.cursor;cuePlay=true;transport.play(0);
}
void Studio::replaySave(Path file,bool insert){
    auto& d=recall;
    if(!d.index||!d.clip.src||d.b-d.a+1.e-9<minSpan)return;
    if(insert&&doc.tracks.size()>=maxTracks){message(tr("Нет свободной дорожки","Track limit reached"),true);return;}
    stopCue();
    auto src=d.clip.src;
    const int rate=src->rate;
    auto first=clamp<int64_t>(frames(d.a,rate),0,src->count);
    auto last=clamp<int64_t>(frames(d.b,rate),first,src->count);
    if(last<=first)return;
    int64_t at=d.index->timeline(first,last);
    auto start=d.placement==2?doc.duration():d.placement==0&&at>=0?double(at)/rate:std::max(0.,edit.cursor);
    if(insert&&start+double(last-first)/rate>86400.){message(tr("За пределами проекта","Outside the project range"),true);return;}
    if(!insert&&file.empty()){
        choose(Pick::Save,"WAV","wav",prefs.renderPath/"Replay.wav",false,
            [this](Files files){if(!files.empty())replaySave(files.front(),false);});
        return;
    }
    if(file.empty())file=availableName(testing?screenshotDir/"replay":paths.data/"Recordings","Replay",".wav");
    auto fade=d.edges?std::min<int64_t>(frames(.003,rate),(last-first)/4):0;
    job(tr("Сохраняю выбранный фрагмент","Saving selection"),
        [this,src,file,first,last,fade,start,insert](const Progress& cb)->Action{
            const auto rate=src->rate;
            Writer writer(file,{Format::Float32,rate,false},last-first);
            std::array<Frame,4096> chunk;
            for(int64_t head=first;head<last;){
                int n=int(std::min<int64_t>(last-head,chunk.size()));
                std::copy_n(src->samples+head,n,chunk.data());
                if(fade&&(head-first<fade||last-head-n<fade)){
                    for(int i=0;i<n;++i){
                        auto distance=std::min(head+i-first,last-1-head-i);
                        if(distance<fade)chunk[i]=chunk[i]*float(.5-.5*std::cos(pi*distance/fade));
                    }
                }
                writer.write({chunk.data(),size_t(n)});
                head+=n;progress(cb,.7f*float(double(head-first)/(last-first)));
            }
            writer.finish();
            shared_ptr<Source> audio;
            if(insert)audio=Source::read(file,paths.cache,[&](float v){progress(cb,.7f+.3f*v);});
            return [this,file,audio,start]{
                if(!audio){message(tr("WAV сохранён   ·   ","WAV saved   ·   ")+utf8(file));return;}
                auto c=Clip::audio(audio,start);
                c.fadeIn=c.fadeOut=0;
                rememberChange(tr("Недавнее аудио","Recall recent audio"));
                auto& t=doc.addTrack(c.name);t.mute=true;
                auto id=c.id;
                t.clips.push_back(std::move(c));
                edit.clear();edit.track=t.id;edit.clip=id;
                focusBus(t.id);session=false;expand=false;tabId=Tab::Clip;
                fit();seek(start);
                message(tr("Звук добавлен на заглушённую дорожку. Нажмите M, чтобы включить её.",
                           "Audio added on a muted track. Click M to hear it."),false,5);
            };
        },false);
}
}
