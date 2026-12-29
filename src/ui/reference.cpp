#include "studio.hpp"
namespace ml::ui {
void Studio::referencePanel(R r){
    if(live&&!nextFocus){
        for(int i=0;i<referenceCount;++i)if(ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_1+i),false))switchReference(i);
        if(ImGui::IsKeyPressed(ImGuiKey_Space,false)){
            if(transport.playing())pause();else play();
        }
    }
    const float step=(r.w-37)/referenceCount;
    for(int i=0;i<referenceCount;++i){
        auto& item=doc.references[i];
        auto card=r.sub(i*step,0,step-6,58);
        bool active=i==doc.referenceIndex;
        auto col=colors[i],base=active?blend(pal.graph,col,.13f):hot(card)?pal.hot:pal.graph;
        box(card,base,6);
        if(active)outline(card,alpha(col,178),6);
        auto tag=card.sub(9,8,21,19);
        box(tag,alpha(col,40),4);text(tag,std::to_string(i+1),12,col,Mono,Center);
        auto name=utf8(item.file.stem());
        text(card.sub(37,6,card.w-42,23),name.empty()?tr("Добавить","Add"):name,13,item.src?pal.text:pal.muted,Strong);
        auto info=card.sub(10,30,card.w-15,21);
        if(item.analysis&&item.analysis->wet.valid()){
            text(info,fmt("%.1f LUFS",item.analysis->wet.integrated),12,col,Mono);
            if(item.region())glyph(info.end(21),ic::Repeat2,col,14);
        }else if(!item.src&&!item.file.empty())text(info,tr("Нет файла","Missing"),12,pal.red);
        else text(info,item.src?tr("Без LUFS","No LUFS"):"+",12,pal.faint);
        if(item.src)hint(card,utf8(item.file));
        if(hit(card)){
            if(item.src)switchReference(i);
            else{
                choose(Pick::Open,tr("Референсы","References"),mediaFilter(),prefs.mediaPath,true,[this,i](Files files){importReferences(std::move(files),i);});
                return;
            }
        }
        if(context(card)&&(item.src||!item.file.empty())){
            Choices m;
            m.emplace_back(tr("Заменить файл","Replace file"),[this,i]{
                choose(Pick::Open,tr("Референс","Reference"),mediaFilter(),prefs.mediaPath,false,[this,i](Files files){importReferences(std::move(files),i);});
            },ic::FolderOpen);
            m.emplace_back(tr("Очистить","Clear"),[this,i]{
                rememberChange(tr("Удаление референса","Clear reference"));doc.references[i]={};
                if(i==doc.referenceIndex)for(int j=0;j<referenceCount;++j)if(doc.references[j].src){switchReference(j);break;}
                syncReference();
            },ic::Trash2);
            popup(std::move(m),mouse);return;
        }
    }
    if(icon(r.sub(r.w-36,10,36,38),ic::FolderPlus,tr("Загрузить несколько референсов","Load multiple references"),false,pal.accent,19)){
        importReference();return;
    }
    auto& ref=doc.ref();
    if(!ref.src){
        auto empty=r.sub(0,81,r.w,310);
        box(empty,pal.graph,7);
        glyph(empty.sub(0,43,empty.w,75),ic::AudioWaveform,pal.accent,49);
        text(empty.sub(0,124,empty.w,34),tr("До шести референсов","Up to six references"),19,pal.ink,Strong,Center);
        text(empty.sub(0,167,empty.w,29),tr("Перетащите аудио или видео сюда для сравнения и Match EQ.","Drop audio or video here to compare levels and match EQ."),14,pal.muted,Regular,Center);
        if(button({empty.cx()-110,empty.y+221,220,36},ic::Plus,tr("Добавить файлы","Add files"),Primary))importReference();
        return;
    }
    auto color=colors[doc.referenceIndex];
    R source=r.sub(0,74,r.w-205,109);
    box(source,pal.graph,5);
    auto wave=source.pad(8,7);
    auto total=ref.src->duration();
    auto X=[&](double v){return wave.x+float(v/total)*wave.w;};
    Clip item;item.src=ref.src;item.duration=total;item.id=(Id(0x71)<<53)+doc.referenceIndex;
    waveform(wave,item,color,true);
    if(hit(wave)){
        refAnchor=refEdge=wave.nx(mouse.x)*total;refDrag=true;
    }
    if(refDrag)refEdge=wave.nx(mouse.x)*total;
    auto lo=refDrag?std::min(refAnchor,refEdge):ref.start,hi=refDrag?std::max(refAnchor,refEdge):ref.end;
    bool region=refDrag?hi-lo>=.4:ref.region();
    if(region){
        auto a=X(lo),b=X(hi);
        box(wave.left(a-wave.x),alpha(pal.base,165));
        box(wave.end(wave.right()-b),alpha(pal.base,165));
        box({a,wave.y,b-a,wave.h},alpha(color,28));
        line(a,wave.y,a,wave.bottom(),color,1.5f);line(b,wave.y,b,wave.bottom(),color,1.5f);
    }
    double position=cursor+ref.offset;
    if(ref.region())position=ref.start+position-std::floor(position/ref.length())*ref.length();
    if(position>=0&&position<=total)line(X(position),wave.y,X(position),wave.bottom(),pal.ink,1.5f);
    if(hot(wave)){
        pointer(ImGuiMouseCursor_Hand);
        hint(wave,tr("Щелчок совмещает позицию с курсором. Потяните для зацикленного фрагмента от 0,4 с. Правый клик сбрасывает диапазон.",
            "Click to align with the playhead. Drag to loop and measure a region of at least 0.4 s. Right-click to reset."));
    }
    if(refDrag&&!down){
        refDrag=false;
        if(region){setReferenceRegion(lo,hi);return;}
        rememberChange(tr("Совмещение референса","Align reference"));
        ref.offset=(ref.region()?clamp(refEdge,ref.start,ref.end)-ref.start:refEdge)-cursor;
    }
    if(context(wave)){setReferenceRegion(0,0);return;}
    R readings=r.sub(r.w-193,74,193,109);
    box(readings,pal.graph,6);
    auto stat=[&](int row,const char* label,string value){
        auto line=readings.sub(13,10+row*23,readings.w-26,21);
        text(line.left(69),label,12,pal.muted,Strong);
        text(line.end(93),value,13,row==1?color:pal.text,Mono,Right);
    };
    stat(0,region?tr("Фрагмент","Region"):tr("Длина","Length"),timecode(region?hi-lo:total));
    if(ref.analysis){
        auto& a=ref.analysis->wet;
        stat(1,"LUFS-I",a.valid()?fmt("%.1f",a.integrated):"—");
        stat(2,"dBTP",fmt("%+.1f",a.truePeak));
        stat(3,"LRA",fmt("%.1f LU",a.loudnessRange));
    }else if(button(readings.foot(53).pad(15,9),ic::Activity,tr("Измерить","Measure"),Active)){
        scanReferences(true);return;
    }
    auto controls=r.sub(0,195,r.w,31);
    auto label=[&](float x,float w,const char* title){text(controls.sub(x,0,w,31),title,13,pal.muted);};
    label(0,64,tr("Уровень","Gain"));
    if(field(controls.sub(68,0,106,31),ref.gain,valueParam("dB",-48,24,0,.1f,Unit::dB),true,{},pal.gold))syncReference();
    label(197,57,tr("Сдвиг","Offset"));
    if(button(controls.sub(256,0,113,31),nullptr,fmt("%+.3f s",ref.offset),Fill,tr("Сдвиг в секундах","Offset in seconds"))){
        returnTo=Window::Reference;
        prompt(tr("Сдвиг референса, с","Reference offset, seconds"),fmt("%.4f",ref.offset),[this](string value){
            std::replace(value.begin(),value.end(),',','.');
            auto seconds=std::stod(value);if(!std::isfinite(seconds))return;
            rememberChange(tr("Сдвиг референса","Reference offset"));
            doc.ref().offset=clamp(seconds,-86400.,86400.);
        });return;
    }
    label(391,55,tr("Вес","Weight"));
    if(fader(controls.sub(448,0,105,31),ref.weight,valueParam("",0,1,1,.01f),color,false,true,false))graphDirty=true;
    text(controls.sub(564,0,48,31),percent(ref.weight),12.5f,pal.text,Mono);
    if(button(controls.end(282).left(139),ic::Repeat2,tr("Весь файл","Full file"),ref.region()||ref.offset?Fill:Disabled)){
        setReferenceRegion(0,0);return;
    }
    if(button(controls.end(134),ic::Trash2,tr("Убрать","Clear"),Fill)){
        rememberChange(tr("Удаление референса","Clear reference"));ref={};
        for(int i=0;i<referenceCount;++i)if(doc.references[i].src){switchReference(i);break;}
        syncReference();return;
    }
    R actions=r.sub(0,237,r.w,32);
    if(button(actions.left(104),ic::Play,transport.playing()?tr("Пауза","Pause"):tr("Старт","Play"),transport.playing()?Active:Fill)){
        if(transport.playing())pause();else play();
    }
    if(button(actions.sub(110,0,105,32),ic::Headphones,"REF",monitor.mode==Monitor::Mode::Reference?Active:Fill)){
        monitor.mode=monitor.mode==Monitor::Mode::Reference?Monitor::Mode::Master:Monitor::Mode::Reference;graphDirty=true;
    }
    if(button(actions.sub(222,0,159,32),ic::Target,tr("К цели LUFS","Match target"),ref.analysis&&ref.analysis->wet.valid()?Fill:Disabled)){
        rememberChange(tr("Уровень референса","Match target"));ref.gain=clamp(doc.target-ref.analysis->wet.integrated,-48.f,24.f);syncReference();
    }
    if(button(actions.sub(388,0,221,32),ic::Equal,tr("Все к уровню микса","Match all to mix"),doc.duration()>0?Fill:Disabled)){
        measureForReference(true,false);return;
    }
    if(toggle(actions.end(276),tr("Сравнять «до» и «после»","Level-match Before / After"),monitor.match)){
        graphDirty=true;
        if(monitor.match&&(!hasScan||scanIsExport)){monitor.matchDb=0;measureForReference(false,false);return;}
    }
    box(r.sub(0,283,r.w,1),pal.line);
    auto header=r.sub(0,296,r.w,26);
    text(header.left(163),"Match EQ   ·   "+percent(matchAmount),15,pal.ink,Strong);
    fader(header.sub(160,0,157,26),matchAmount,valueParam("",0,1,.65f,.01f),pal.accent,false,false,false);
    toggle(header.sub(351,0,230,26),tr("Средний спектр","Weighted blend"),matchMany,
           tr("Учитывает все измеренные референсы с весом выше нуля после согласования по LUFS.",
              "Averages loudness-adjusted spectra of all measured references with a nonzero weight."));
    if(edit.range())toggle(header.end(292),tr("Только выделение микса","Measure mix selection"),matchRange);
    else{matchRange=false;text(header.end(253),tr("Анализ всего микса","Full mix comparison"),13,pal.muted,Regular,Right);}
    R chart=r.sub(0,334,r.w-339,117);
    box(chart,pal.graph,6);
    auto plot=chart.pad(11,14);
    auto* comparison=matchRange?(refMeasureRevision==revision&&refSelection.start==edit.a&&refSelection.end==edit.b?&refMeasure:nullptr):
        hasScan&&!scanIsExport?&report:nullptr;
    string issue;
    if(comparison&&ref.analysis){
        try{
            auto target=referenceTarget(doc,matchMany);
            auto eq=matchEqualizer(*comparison,target,matchAmount,int(matchSmooth),matchLimit,matchLow,matchHigh);
            const float dx=plot.w/20;
            line(plot.x,plot.cy(),plot.right(),plot.cy(),pal.border);
            V prev{};
            for(int i=0;i<20;++i){
                auto val=eq.p[i];
                auto x=plot.x+dx*(i+.5f),y=plot.cy()-val*(plot.h*.44f)/matchLimit;
                C tint=val<0?pal.accent:pal.mint;
                box({x-dx*.34f,std::min(y,plot.cy()),dx*.68f,std::max(.8f,std::abs(y-plot.cy()))},alpha(tint,112),2);
                if(i)line(prev.x,prev.y,x,y,pal.text,1.3f);
                prev={x,y};circ(x,y,2.4f,tint);
                if(i%4==0||i==19)text({x-23,chart.bottom()-19,46,17},graphicHz[i]<1000?fmt("%.0f Hz",graphicHz[i]):fmt("%.0f kHz",graphicHz[i]*.001f),10.5f,pal.muted,Mono,Center);
                hint({x-dx*.5f,plot.y,dx,plot.h},hz(graphicHz[i])+fmt("  ·  %+.2f dB",val));
            }
        }catch(const Error& e){issue=e.what();}
    }else{
        text(chart.top(68),tr("Коррекция по 20 полосам","20-band correction"),15,pal.text,Strong,Center);
        text(chart.foot(68),tr("Измерьте микс, чтобы увидеть предлагаемую кривую.","Measure your mix to preview the suggested curve."),13,pal.muted,Regular,Center);
    }
    if(!issue.empty())text(chart.pad(10,0),issue,13,pal.gold,Strong,Center);
    auto pair=[&](int i,const char* name,float& v,Param p){
        auto area=r.sub(r.w-319+(i%2)*166,330+i/2*64,151,59);
        text(area.top(26),name,12.5f,pal.muted,Strong);
        field(area.foot(31),v,p,false,{},pal.ink,false);
    };
    pair(0,tr("Предел","Max change"),matchLimit,valueParam("dB",1,12,5,.25f,Unit::dB));
    pair(1,tr("Сглаживание","Smoothing"),matchSmooth,valueParam("",0,6,2,1));
    pair(2,tr("Нижняя частота","Low frequency"),matchLow,valueParam("Hz",20,2000,25,1,Unit::Hz,true));
    pair(3,tr("Верхняя частота","High frequency"),matchHigh,valueParam("Hz",2200,20000,18000,1,Unit::Hz,true));
    auto foot=r.foot(36);
    text(foot.left(r.w-416),tr("1–6 · переключить    Пробел · пуск    ПКМ · заменить","1–6 · switch   Space · play   Right-click · replace"),13,pal.muted);
    if(button(foot.end(397).left(178),ic::Activity,tr("Измерить микс","Measure mix"),doc.duration()>0?Fill:Disabled)){
        measureForReference(false,false);return;
    }
    if(button(foot.end(210),ic::WandSparkles,tr("Применить EQ","Apply EQ"),ref.analysis&&doc.duration()>0&&issue.empty()?Primary:Disabled))
        measureForReference(false,true);
}
}
