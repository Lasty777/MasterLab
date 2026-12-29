#include "studio.hpp"

namespace ml::ui {
namespace {
constexpr Text styles[]={{"Авто","Auto"},{"Кроссфейд","Crossfade"},{"Смена баса","Bass swap"},
                         {"Фильтр","Filter"},{"Эхо","Echo"},{"Срез","Cut"}};
constexpr Text speeds[]={{"Авто","Automatic"},{"По битам","Beat sync"},{"Свободно","Free time"}};
}
void Studio::djRow(R r,int row,const DJPlan& p){
    int index=dj.pair+row;
    auto& set=dj.set;
    auto& d=set.decks[index];
    auto& link=set.links[dj.pair];
    auto shade=row?pal.accent:pal.mint;
    double start=row?p.b:p.a,duration=row?p.lenB:p.lenA;
    double& manual=row?link.in:link.out;
    float tempo=float(row?p.bpmB:p.bpmA);
    box(r,pal.graph,7);outline(r,pal.line,7);
    R title=r.sub(10,6,231,25);
    box(title.left(24),alpha(shade,42),5);
    text(title.left(24),row?"B":"A",14,shade,Bold,Center);
    R name=title.sub(32,0,168,25);
    text(name,d.clip.name,13,pal.ink,Strong);
    hint(name,utf8(d.clip.file));
    if(!dj.options&&(icon(title.end(26),ic::Ellipsis,tr("Порядок треков и удаление","Track order and removal"))||context(name))){
        Choices list;
        auto move=[this,index](int k){
            if(k<0||k>=int(dj.set.decks.size()))return;
            djMove(index,k);
        };
        list.emplace_back(tr("Выше в списке","Move up"),[=]{move(index-1);},ic::ArrowUp,"",false,index==0);
        list.emplace_back(tr("Ниже в списке","Move down"),[=]{move(index+1);},ic::ArrowDown,"",false,index+1==int(set.decks.size()));
        list.emplace_back(tr("Сбросить BPM и точку","Reset tempo and cue"),[this,index,row]{
            auto& d=dj.set.decks[index];d.bpm=d.detected;
            auto& link=dj.set.links[dj.pair];(row?link.in:link.out)=-1;
            djReset();
        },ic::RotateCcw);
        list.emplace_back(tr("Убрать из списка","Remove from set"),[this,index]{
            djMove(index,-1);
        },ic::Trash2);
        pop(std::move(list),title,230);
    }
    text(r.sub(11,31,76,20),d.keyName(),11.5f,pal.text,Mono);
    text(r.sub(89,31,110,20),fmt("%.1f LUFS",d.lufs),11.5f,pal.muted,Mono);
    text(r.sub(170,31,71,20),timecode(d.clip.duration,false),11.5f,pal.muted,Mono,Right);
    R bpm=r.sub(10,57,109,26);
    bool unknown=d.bpm<=0;
    if(dj.options){
        text(bpm.left(116),tempo>0?fmt("%.2f BPM",tempo):tr("Без сетки","Free time"),13,shade,Mono);
        text(bpm.end(1).shift(7).left(114),fmt("%+.1f dB",djGain(set,d)),12,pal.text,Mono,Right);
    }else{
    if(button(bpm,nullptr,unknown?tr("Задать BPM","Set BPM"):fmt("%.2f BPM",d.bpm),Fill,
        fmt(tr("Изменить темп · уверенность %.0f%%","Edit tempo · confidence %.0f%%"),100*d.confidence),12,unknown?pal.gold:shade)){
        djReset();returnTo=Window::AutoMix;
        prompt(tr("Темп трека","Track tempo"),fmt("%.2f",unknown?doc.tempoAt(cursor):double(d.bpm)),[this,index](string s){
            std::replace(s.begin(),s.end(),',','.');
            auto v=std::strtof(s.c_str(),nullptr);
            if(std::isfinite(v)&&v>=30&&v<=320)dj.set.decks[index].bpm=v;
            else dj.warning=tr("Допустимый темп от 30 до 320 BPM","Tempo must be between 30 and 320 BPM");
            show(Window::AutoMix);
        },tr("Укажите фактический темп трека в BPM.","Enter the track's actual tempo in BPM."));
    }
    if(button(bpm.shift(115).left(38),nullptr,"÷2",d.bpm>=60?Fill:Disabled)&&d.bpm>=60){d.bpm*=.5f;djReset();}
    if(button(bpm.shift(158).left(38),nullptr,"×2",!unknown&&d.bpm<=160?Fill:Disabled)&&!unknown&&d.bpm<=160){d.bpm*=2;djReset();}
    if(icon(bpm.shift(201).left(30),ic::RotateCcw,tr("Вернуть автоматическую точку","Restore automatic cue"),false,manual<0?pal.faint:shade)){
        manual=-1;djReset();
    }
    }
    R view=r.sub(250,1,r.w-251,r.h-2);
    clip(view);
    R g=view.pad(0,0);
    float left=g.x+g.w*.135f,right=g.right()-g.w*.135f;
    g.x=left;g.w=right-left;
    R wave=view.sub(0,22,view.w,view.h-24);
    auto& c=d.clip;
    auto local=[&](float x){
        double t=(x-left)/g.w;
        if(t<=0)return start+t*duration;
        if(t>=1)return start+duration*t;
        return start+duration*p.progressAt(t*p.duration);
    };
    box(g,alpha(shade,13));
    int64_t lo,hi;
    for(float x=wave.x;x<wave.right();++x){
        double t=local(x),z=local(x+1);
        if(z<=0||t>=c.duration)continue;
        lo=frames(c.sourceAt(std::max(0.,t)),c.src->rate);
        hi=frames(c.sourceAt(std::min(z,c.duration)),c.src->rate);
        if(hi<lo)std::swap(hi,lo);
        auto peak=c.src->overview(lo,std::max(lo+1,hi));
        float a=clamp(peak.hi/std::max(.01f,c.src->peak),0.f,1.f);
        float b=clamp(-peak.lo/std::max(.01f,c.src->peak),0.f,1.f);
        float y=wave.cy()-a*wave.h*.45f,h=std::max(1.f,(a+b)*wave.h*.45f);
        bool in=x>=left&&x<=right;
        float dim=(row?x<left:x>right)?.24f:in?.66f:.48f;
        auto color=blend(shade,pal.ink,clamp(peak.air*.48f,0.f,.44f));
        box({x,y,1,h},alpha(color,int(dim*255)));
    }
    V prev{};
    for(int j=0;j<=96;++j){
        float u=j/96.f;
        float gain=djFader(p,row!=0,u);
        V next{left+u*g.w,wave.bottom()-5-(wave.h-11)*gain};
        if(j)dl->AddLine(prev,next,shade,2.f);
        prev=next;
    }
    if(p.locked)for(int j=1;j<p.beats;++j){
        bool bar=j%p.meter==0;
        if(!bar&&p.beats>64)continue;
        float x=left+g.w*float(p.clock(j)/p.duration);
        line(x,wave.y,x,wave.bottom(),alpha(shade,bar?104:33),bar?1.15f:1.f);
    }
    float swap=g.x+p.swap*g.w;
    line(swap,wave.y-4,swap,wave.bottom(),pal.gold,1.4f);
    line(g.x,view.y+3,g.x,view.bottom(),shade,1.5f);
    line(g.right(),view.y+3,g.right(),view.bottom(),shade,1.5f);
    text(view.sub(8,0,left-view.x-15,22),row?tr("Вход","Mix in"):tr("Выход","Mix out"),11.5f,shade,Strong,Right);
    text(g.top(22).pad(8,0),timecode(start),11.5f,shade,Mono);
    text(g.top(22).pad(8,0),timecode(start+duration),11.5f,pal.text,Mono,Right);
    string middle=p.locked?fmt(tr("%d такт.  ·  %.2f BPM","%d bars  ·  %.2f BPM"),p.bars,tempo):tr("Исходный темп","Original tempo");
    text(g.top(22),middle,11.5f,pal.muted,Mono,Center);
    if(cuePlay&&dj.prepared){
        float x=left+float((transport.position()-dj.prepared->start)/p.duration)*g.w;
        line(x,view.y,x,view.bottom(),pal.ink,1.7f);
    }
    if(hot(view)){
        pointer(ImGuiMouseCursor_ResizeEW);
        hint(view,tr("Тяните волну, чтобы выбрать начало перехода. Shift — без привязки. Колесо — шаг. ПКМ — сброс.",
                     "Drag the waveform to adjust the cue. Shift for free movement. Wheel to nudge. Right-click to reset."));
        if(pressed){startDrag(0x779a+row,float(start));djReset();}
        if(rightClick){manual=-1;djReset();}
        if(wheel){
            manual=std::max(0.,start+wheel*(shift?.005:p.locked?60./tempo:.1));wheel=0;djReset();
        }
    }
    if(active(0x779a+row)&&down&&live){
        double t=drag.value+(drag.from.x-mouse.x)*duration/g.w;
        if(p.locked&&!shift)t=d.anchor+std::round((t-d.anchor)*tempo/60.)*60./tempo;
        manual=std::max(0.,t);
    }
    unclip();
}
}

namespace ml::ui {
void Studio::djPanel(R r){
    if(dj.options){djOptions(r);return;}
    auto files=[this]{
        stopCue();
        choose(Pick::Open,tr("Аудио и видео","Audio and video"),mediaFilter(),prefs.mediaPath,true,[this](Files files){djFiles(std::move(files));});
    };
    auto& set=dj.set;
    auto& list=set.decks;
    int n=int(list.size());
    R top=r.top(31);
    if(button(top.left(126),ic::FolderOpen,tr("Файлы","Add files"),Fill,tr("Загрузить аудио или видео","Add audio or video files")))files();
    R chooseClip=top.sub(133,0,143,31);
    if(button(chooseClip,ic::AudioLines,tr("Из проекта","From project"),doc.tracks.empty()?Disabled:Fill))djSource(chooseClip);
    R order=top.sub(283,0,151,31);
    if(button(order,ic::WandSparkles,tr("Автопорядок","Auto order"),n>2?Fill:Disabled,
           tr("Оставить первый трек. Отсортировать остальные по темпу, тональности и громкости. Ручные точки будут сброшены.",
              "Keep the first track. Match the rest by tempo, key and loudness. This resets manual cues."),12)&&n>2){
        dj.undo=set;
        set.organize();djPair(0);dj.row=0;dj.offset=0;
    }
    auto key=[&](ImGuiKey code){return live&&!nextFocus&&ImGui::IsKeyPressed(code,false);};
    if(ctrl&&key(ImGuiKey_S)&&n){djSave();return;}
    if(ctrl&&key(ImGuiKey_O)){djOpen();return;}
    if(ctrl&&key(ImGuiKey_Z)){djRevert();return;}
    if(button(top.sub(440,0,62,31),ic::ListMusic,tr("Сет","Set"),dj.listing?Active:Fill,
              tr("Список треков, импорт и сохранение сета · Tab","Track list, import and save · Tab"),12)||key(ImGuiKey_Tab)){
        stopCue();dj.listing=!dj.listing;dj.row=dj.pair;dj.offset=std::max(0,dj.row-2);
    }
    if(dj.listing){djList(r);return;}
    if(n<2){
        if(button(top.end(435).left(160),ic::FolderOpen,tr("Открыть сет","Open set"),Fill,"Ctrl + O")){djOpen();return;}
        if(n&&button(top.end(262).left(170),ic::Save,tr("Сохранить сет","Save set"),Fill,"Ctrl + S")){djSave();return;}
        if(n&&icon(top.end(38),ic::Trash2,tr("Очистить список","Clear set"))){djClear();return;}
        R body=r.sub(0,47,r.w,r.h-105);
        box(body,pal.graph,7);outline(body,pal.line,7);
        float y=body.cy()-126;
        R center{body.cx()-336,y,672,252};
        if(n==1){
            auto& d=list.front();
            R line=center.top(66);
            box(line,pal.head,6);
            glyph(line.left(67),ic::Disc3,pal.mint,29);
            text(line.sub(67,0,302,66),d.clip.name,15,pal.ink,Strong);
            text(line.end(295).pad(17,0),d.keyName()+"    "+(d.detected?fmt("%.2f BPM",d.detected):"—")+"    "+fmt("%.1f LUFS",d.lufs),13,pal.mint,Mono,Right);
        }else{
            circ(center.cx()-19,y+34,30,alpha(pal.mint,40));
            circ(center.cx()+19,y+34,30,alpha(pal.accent,50));
            glyph({center.cx()-48,y+5,58,58},ic::Disc3,pal.mint,37);
            glyph({center.cx()-10,y+5,58,58},ic::Disc3,pal.accent,37);
        }
        text(center.sub(0,86,center.w,32),n?tr("Добавьте следующий трек","Add the next track"):
            tr("Перетащите сюда два трека или целый сет","Drop two tracks or a full set here"),20,pal.ink,Strong,Center);
        text(center.sub(0,128,center.w,24),tr("Подберём точки входа, совместим ритм и выровняем громкость.",
             "Find mix points, line up beats and match loudness."),14,pal.muted,Regular,Center);
        if(button({center.cx()-102,y+188,204,40},ic::Plus,tr("Добавить файлы","Add files"),Primary))files();
        text(r.foot(37),dj.warning.empty()?tr("Можно выбрать клипы прямо в аранжировке и нажать F12.","Select clips in the arrangement and press F12."):dj.warning,13,dj.warning.empty()?pal.muted:pal.gold);
        return;
    }
    int k=dj.pair;
    auto& settings=set.links[k];
    if(icon(top.sub(507,0,31,31),ic::ChevronLeft,tr("Предыдущий переход","Previous transition"),false,k?pal.text:pal.faint)&&k){djPair(k-1);return;}
    R pair=top.sub(542,0,199,31);
    if(select(pair,fmt(tr("Переход  %02d  /  %02d","Transition  %02d  /  %02d"),k+1,n-1))){
        Choices options;
        for(int i=0;i<n-1;++i)options.emplace_back(fmt("%02d   ",i+1)+list[i].clip.name+"  →  "+list[i+1].clip.name,
            [this,i]{djPair(i);},ic::Disc3,fmt("%.0f%%",deckAffinity(list[i],list[i+1])),i==k);
        pop(std::move(options),pair,376);
    }
    if(icon(top.sub(745,0,31,31),ic::ChevronRight,tr("Следующий переход","Next transition"),false,k<n-2?pal.text:pal.faint)&&k<n-2){djPair(k+1);return;}
    if(button(top.end(176),ic::ArrowUpDown,tr("Поменять A и B","Swap A and B"),Fill,{},12)){
        djMove(k,k+1);return;
    }
    auto p=set.plan(k);
    djRow(r.sub(0,44,r.w,91),0,p);
    djRow(r.sub(0,141,r.w,91),1,p);
    R summary=r.sub(0,235,r.w,30);
    glyph(summary.left(22),p.locked?ic::AudioLines:ic::Clock,p.locked?pal.mint:pal.gold,15);
    string sync=p.locked?fmt(tr("Синхронно    %.1f → %.1f BPM","Synced    %.1f → %.1f BPM"),p.bpmA,p.bpmB):
                settings.speed==DJSpeed::Free?tr("Без изменения скорости","Original speed"):tr("Свободный переход","Free transition");
    text(summary.sub(26,0,287,30),sync,12.5f,p.locked?pal.mint:pal.gold,Strong);
    string flow=fmt(tr("Переход  %.2f с    ·    %s","Transition  %.2f s    ·    %s"),p.duration,styles[int(p.style)].get());
    text(summary.sub(312,0,322,30),flow,12,pal.text,Strong,Center);
    if(button(summary.end(316).left(164).pad(0,1),ic::ScanSearch,tr("Варианты  ·  V","Find cues  ·  V"),Fill,
            tr("Сравнить точки и кривые перехода по ударам, басу и уровню","Compare cue pairs by accents, bass overlap and level"),12,pal.mint)||
            (!ctrl&&key(ImGuiKey_V))){djCompare(false);return;}
    if(button(summary.end(144).pad(0,1),ic::ListMusic,tr("Подобрать сет","Find for set"),n>2?Fill:Disabled,
            tr("Подобрать точки для всех пар. Ручные точки сохранятся. Ctrl + Z для отмены.","Improve transitions in the set. Keeps manual cues. Ctrl + Z to undo."),12)&&n>2){djCompare(true);return;}
    R types=r.sub(0,272,r.w,36);
    float tile=(types.w+7)/6;
    const char* symbols[]={ic::WandSparkles,ic::Blend,ic::AudioWaveform,ic::Filter,ic::Repeat2,ic::Scissors};
    for(int i=0;i<6;++i)if(button(types.sub(i*tile,0,tile-7,36),symbols[i],styles[i].get(),int(settings.style)==i?Active:Fill)){
        djReset();settings.style=DJStyle(i);
    }
    auto label=[&](float x,float w,const char* s){text(r.sub(x,319,w,21),s,11.5f,pal.muted,Strong);return r.sub(x,344,w,29);};
    R mode=label(0,157,tr("Темп","Tempo"));
    if(select(mode,speeds[int(settings.speed)].get()))options(mode,{speeds[0].get(),speeds[1].get(),speeds[2].get()},int(settings.speed),[this,k](int i){
        djReset();dj.set.links[k].speed=DJSpeed(i);
    });
    R duration=label(172,113,p.locked?tr("Такты","Bars"):tr("Длина, с","Length, s"));
    if(p.locked){
        if(select(duration,settings.bars==p.bars?fmt("%d",p.bars):fmt("%d → %d",settings.bars,p.bars),
            tr("Для коротких треков число тактов уменьшается","Short tracks use fewer bars"))){
            Choices opts;
            for(int i:{1,2,4,8,12,16,24,32,48,64})opts.emplace_back(std::to_string(i),[this,k,i]{
                djReset();dj.set.links[k].bars=i;
            },nullptr,"",settings.bars==i);
            pop(std::move(opts),duration);
        }
    }else if(field(duration,settings.seconds,valueParam(tr("Длина","Length"),.1f,120,8,.1f),false,{},pal.gold,false))djReset();
    R meter=label(300,94,tr("Размер","Meter"));
    if(select(meter,fmt("%d/4",settings.meter))){
        Choices opts;
        for(int i:{2,3,4,5,6,7})opts.emplace_back(fmt("%d/4",i),[this,i,k]{djReset();dj.set.links[k].meter=i;},nullptr,"",settings.meter==i);
        pop(std::move(opts),meter);
    }
    auto cross=label(411,237,tr("Смена ведущего трека","Handover point"));
    auto pos=valueParam(tr("Смена","Swap"),10,90,50,1,Unit::Percent);
    if(fader(cross.left(168),settings.cross,pos,pal.gold,false,false,false)||
       field(cross.end(60),settings.cross,pos,false,{},pal.gold,false))djReset();
    auto cutoff=label(665,120,tr("Граница баса","Bass crossover"));
    if(p.style==DJStyle::Bass){
        if(field(cutoff,settings.frequency,valueParam(tr("Граница баса","Bass crossover"),60,400,150,1,Unit::Hz),false,{},pal.mint,false))djReset();
    }else text(cutoff,"—",15,pal.faint,Regular,Center);
    if(button(r.sub(803,344,r.w-803,29),ic::CheckCheck,tr("Ко всем","Apply to all"),n>2?Fill:Disabled,
        tr("Повторить параметры этого перехода. Ручные точки соседних пар сохранятся.",
           "Reuse these settings for every transition, keeping each pair's manual cues."),12)&&n>2){
        for(auto& q:set.links){auto x=q.in,y=q.out;q=settings;q.in=x;q.out=y;}
    }
    R settingsRow=r.sub(0,393,r.w,34);
    if(toggle(settingsRow.left(188),tr("Свести громкость","Match loudness"),set.match))djReset();
    if(set.match&&field(settingsRow.sub(198,2,110,30),set.level,valueParam(tr("Цель","Target"),-30,-6,-16,.1f,Unit::LUFS),false,{},pal.mint,false))djReset();
    if(toggle(settingsRow.sub(329,0,205,34),tr("Убрать тишину","Skip silence"),set.skip))djReset();
    toggle(settingsRow.sub(550,0,149,34),tr("Маркеры","Markers"),set.markers);
    toggle(settingsRow.end(254),tr("Заглушить исходники","Mute source clips"),set.mute,
        tr("Только использованные клипы текущего проекта","Only used clips from this project"));
    R info=r.sub(0,433,r.w,25);
    bool unsure=!p.locked&&settings.speed!=DJSpeed::Free;
    string note=dj.warning;
    if(note.empty())note=unsure?tr("Темп неустойчив, слишком разный или мало тактов. Для ручной синхронизации задайте BPM и выберите «По битам».",
        "Uncertain tempo, large tempo gap or short clips. Set BPM and choose Beat sync to override."):
        tr("Тяните волну для сдвига точки. Shift — точно, правая кнопка — сброс. Сборка создаст группу с автоматизацией.",
           "Drag to adjust a cue. Shift for fine adjustment, right-click to reset. AutoMix creates an editable group.");
    text(info,note,12,unsure||!dj.warning.empty()?pal.gold:pal.muted);
    box(r.sub(0,469,r.w,1),pal.line);
    auto footer=r.foot(37);
    if(button(footer.left(172),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Прослушать","Preview"),cuePlay?Active:Fill,tr("Пробел","Space"))||
       (live&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(cuePlay)stopCue();
        else{djPreview();return;}
    }
    text(footer.sub(186,0,161,37),cuePlay?timecode(transport.position()):fmt(tr("Треков   %d","Tracks   %d"),n),13,pal.text,Mono);
    text(footer.sub(371,0,119,37),tr("Вставить","Insert at"),12,pal.muted,Strong,Right);
    R origin=footer.sub(502,2,196,33);
    const char* placements[]={tr("С начала","Start"),tr("У курсора","Playhead"),tr("В конец","End")};
    if(select(origin,placements[dj.place]))options(origin,{placements[0],placements[1],placements[2]},dj.place,[this](int v){dj.place=v;});
    if(button(footer.end(240),ic::Check,tr("Собрать автомикс","Create AutoMix"),Primary))djBuild(false);
}
}
