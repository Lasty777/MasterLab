#include "studio.hpp"
namespace ml::ui {
void Studio::stopCodec(){
    if(!cuePlay)return;
    codecHead=transport.position();
    transport.stop(false);cuePlay=false;wasPlaying=false;graphDirty=true;
    transport.forgetIfStopped();
}
void Studio::openCodec(){
    if(recordMidi||recorder.active()||recordingSession){message(tr("Сначала завершите запись","Finish recording first"),true);return;}
    if(doc.duration()<=.04){message(tr("Добавьте аудио или MIDI на таймлайн","Add audio or MIDI to the arrangement first"),true);return;}
    if(transport.playing())pause();
    if(edit.range()&&edit.a<doc.duration())codecSpan=0;
    else if(!codecSpan)codecSpan=15;
    show(Window::Codec);
}
void Studio::playCodec(){
    if(!codec.original)return;
    Project test;test.rate=codec.original->rate;test.master.fx.clear();
    test.addTrack("A").clips.push_back(Clip::audio(codec.original));
    test.ref().src=codec.decoded;
    test.ref().offset=double(codec.delay)/test.rate;
    test.ref().gain=codecMatch&&codecMode!=2?codec.matchDb:0;
    test.loop=true;test.loopEnd=test.duration();
    Monitor out;
    out.mode=codecMode==0?Monitor::Mode::Master:codecMode==1?Monitor::Mode::Reference:Monitor::Mode::CodecDiff;
    out.gainDb=monitor.gainDb;out.mute=monitor.mute;out.dim=monitor.dim;
    transport.publish(test,out);graphDirty=true;
    if(!transport.playing()||!cuePlay){
        pauseAt=edit.cursor;cuePlay=true;transport.play(codecHead);
    }
}
void Studio::codecPanel(R b){
    auto range=[&]{
        double start=codecSpan?edit.cursor:edit.a;
        if(start>=doc.duration()-.04)start=0;
        double end=std::min({codecSpan?start+codecSpan:edit.b,doc.duration(),start+60});
        return Range{start,end,0};
    };
    R f=b.top(35).left(238);
    if(select(f,formats[codecFormat].name)){
        Choices rows;
        for(int i:auditionFormats)rows.emplace_back(formats[i].name,[this,i]{stopCodec();codecFormat=i;},nullptr,"",i==codecFormat);
        pop(std::move(rows),f);
    }
    auto name=[&](int seconds){return seconds?fmt(tr("%d с от курсора","%d s from cursor"),seconds):string(tr("Выделение · до 60 с","Selection · up to 60 s"));};
    R region=f.shift(249,0);
    if(select(region,name(codecSpan))){
        Choices rows;
        for(int seconds:{5,15,30,60,0})rows.emplace_back(name(seconds),[this,seconds]{stopCodec();codecSpan=seconds;},nullptr,"",seconds==codecSpan,
            !seconds&&(!edit.range()||edit.a>=doc.duration()));
        pop(std::move(rows),region);
    }
    auto span=range();
    bool valid=codec.original&&codec.format==codecFormat&&std::abs(codec.start-span.start)<.001&&std::abs(codec.original->duration()-(span.end-span.start))<.001;
    if(button(b.top(35).end(215),ic::AudioLines,valid?tr("Пересчитать","Recalculate"):tr("Подготовить","Prepare"),Primary,{},14)){
        job(tr("Кодирую и сравниваю","Encoding and measuring"),[this,p=doc,format=codecFormat,span](const Progress& cb)mutable{
            auto comparison=compareCodec(std::move(p),paths,span,format,cb);
            return [this,next=std::move(comparison)]()mutable{
                codec=std::move(next);codecMode=0;codecHead=0;show(Window::Codec);
            };
        });return;
    }
    auto foot=b.foot(34);
    box(foot.top(1).shift(0,-14),pal.line);
    if(!valid){
        auto area=b.sub(0,55,b.w,337);
        box(area,pal.graph,7);
        glyph(area.sub(0,43,b.w,56),ic::Headphones,pal.accent,35);
        text(area.sub(0,109,b.w,35),tr("Как будет звучать мастер после сжатия?","How will the encoded master sound?"),19,pal.ink,Strong,Center);
        text(area.sub(0,151,b.w,30),timecode(span.start)+"   →   "+timecode(span.end),14,pal.mint,Mono,Center);
        text(area.sub(0,200,b.w,27),tr("Нажмите «Подготовить», чтобы сравнить звук до и после кодирования.",
             "Press Prepare to compare the master with the encoded result."),14,pal.text,Regular,Center);
        text(area.sub(0,225,b.w,27),tr("Режим Δ воспроизводит только разницу сигналов.",
             "Use Δ to hear only the difference between the two signals."),14,pal.text,Regular,Center);
        text(foot.left(505),tr("Временные файлы удалятся после сравнения","Temporary files are removed after the test"),13,pal.muted);
    }else{
        bool playing=transport.playing()&&cuePlay;
        if(playing)codecHead=transport.position();
        auto& a=*codec.original;
        auto& coded=*codec.decoded;
        auto wave=b.sub(0,52,b.w,112);
        box(wave,pal.graph,7);
        auto area=wave.pad(12,9);
        float scale=1.f/std::max(.03f,std::max(a.peak,coded.peak));
        for(int row=0;row<2;++row){
            auto& src=row?coded:a;
            auto col=row?pal.accent:pal.mint;
            float y=area.y+(row+.5f)*area.h/2;
            auto graph=area.sub(24,y-area.y-21,area.w-24,42);
            text({area.x,graph.y,20,42},row?"B":"A",14,col,Strong);
            line(graph.x,y,graph.right(),y,alpha(col,75));
            for(int j=0;j<int(graph.w);++j){
                int64_t lo=int64_t(double(j)*a.count/graph.w)+(row?codec.delay:0);
                int64_t hi=int64_t(double(j+1)*a.count/graph.w)+(row?codec.delay:0);
                auto pk=src.overview(lo,hi);
                line(graph.x+j+.5f,y-pk.hi*20*scale,graph.x+j+.5f,y-pk.lo*20*scale+.6f,col);
            }
        }
        auto seekArea=area.sub(24,0,area.w-24,area.h);
        if(hot(seekArea))pointer();
        if(hit(seekArea)){
            codecHead=seekArea.nx(mouse.x)*a.duration();
            if(playing)transport.seek(codecHead);
        }
        float x=seekArea.x+clamp(float(codecHead/a.duration()),0.f,1.f)*seekArea.w;
        box({x-1,area.y,1.6f,area.h},pal.ink);
        R buttons=b.sub(0,178,b.w,33);
        bool changed=false;
        if(button(buttons.left(47),playing?ic::Pause:ic::Play,{},Bright,tr("Пробел","Space"),17)||
            (live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
            if(playing)stopCodec();else playCodec();
        }
        const char* labels[]={tr("A  ·  Мастер","A  ·  Master"),tr("B  ·  Кодек","B  ·  Codec"),tr("Δ  ·  Разница","Δ  ·  Difference")};
        for(int i=0;i<3;i++){
            if(button(buttons.sub(59+i*123,0,117,33),nullptr,labels[i],codecMode==i?Active:Fill)){
                codecMode=i;changed=true;
            }
        }
        if(toggle(buttons.end(246),tr("Выровнять громкость A/B","Loudness match A/B"),codecMatch))changed=true;
        if(changed&&playing)playCodec();
        R table=b.sub(0,225,b.w,106);
        box(table,pal.graph,6);
        float w=table.w/5;
        auto cell=[&](int col,int row,string_view label,C color,Face face=Regular){
            text(table.sub(w*col,4+row*32,w,32),label,13.4f,color,face,Center);
        };
        cell(0,0,tr("Сигнал","Signal"),pal.muted);
        cell(1,0,"LUFS-I",pal.muted);cell(2,0,"True Peak",pal.muted);cell(3,0,"RMS",pal.muted);
        cell(4,0,tr("Пики ≥ 0 dBFS","Frames ≥ 0 dBFS"),pal.muted);
        for(int i=0;i<2;++i){
            auto r=i?codec.output:codec.input;
            cell(0,i+1,labels[i],i?pal.accent:pal.mint,Strong);
            cell(1,i+1,level(r.integrated,2),pal.ink,Mono);
            cell(2,i+1,fmt("%.2f dBTP",r.truePeak),r.truePeak>=0?pal.red:r.truePeak>doc.ceiling?pal.gold:pal.ink,Mono);
            cell(3,i+1,fmt("%.2f dB",r.rms),pal.ink,Mono);
            cell(4,i+1,std::to_string(r.overs),r.overs?pal.red:pal.ink,Mono);
        }
        auto more=b.sub(0,338,b.w,31);
        text(more,fmt("Δ RMS  %.1f dBFS     ·     %.1f kHz     ·     %.2f MB     ·     %s  %d",codec.deltaDb,a.rate*.001,codec.sizeMB,tr("Сдвиг в сэмплах","Offset (samples)"),codec.delay),13,pal.text,Mono);
        if(codec.output.truePeak>=0)text(b.sub(0,368,b.w,28),tr("После сжатия пики достигают 0 dBTP. Уменьшите потолок лимитера.",
           "The encoded audio reaches 0 dBTP. Lower the limiter ceiling."),14,pal.red,Strong);
        else text(b.sub(0,368,b.w,28),tr("Уровни измерены без подстройки. Режим Δ вычитает декодированный сигнал из мастера.",
             "Levels are measured before matching. Δ subtracts the decoded signal from the master."),13.5f,pal.muted);
        text(foot.left(422),timecode(codecHead)+"    /    "+timecode(a.duration()),14,pal.ink,Mono);
    }
    if(button(foot.end(161),ic::Check,tr("Готово","Done"),Primary,{},14))close();
}
}
