#include "studio.hpp"
namespace ml::ui {
void Studio::replayPanel(R area){
    auto& d=recall;
    auto& memory=transport.replay();
    const bool armed=memory.armed();
    auto header=area.top(34);
    auto tail=area.foot(37);
    auto seconds=[](int n){return fmt(tr("%d с","%d s"),n);};
    auto size=[&](int n){return fmt("%.1f MiB",double(doc.rate)*n*sizeof(Frame)/1048576.);};
    if(!d.clip.src||!d.index){
        text(header.left(595),tr("Сохраните импровизацию после игры","Keep an improvisation after playing"),21,pal.ink,Strong);
        text(header.end(268),armed?tr("Память включена","Audio history on"):tr("Память выключена","Audio history off"),13.4f,armed?pal.mint:pal.muted,Strong,Right);
        auto block=area.sub(0,52,area.w,167);
        box(block,pal.graph,7);
        auto row=block.pad(20,0).sub(0,18,block.w-40,35);
        text(row.left(180),tr("Источник","Source"),14,pal.text,Strong);
        if(!armed){
            if(button(row.sub(185,0,196,35),ic::AudioLines,tr("До мастера","Pre-master"),d.pre?Active:Fill))d.pre=true;
            if(button(row.sub(389,0,196,35),ic::SlidersHorizontal,tr("После мастера","Post-master"),!d.pre?Active:Fill))d.pre=false;
        }else text(row.sub(185,0,345,35),memory.preMaster()?tr("До мастера","Pre-master"):tr("После мастера","Post-master"),15,pal.mint,Strong);
        text(row.end(218),fmt("%.1f kHz   ·   Float32",doc.rate*.001),13,pal.muted,Mono,Right);
        row=row.shift(0,48);
        text(row.left(180),tr("Последние секунды","History length"),14,pal.text,Strong);
        if(!armed){
            int i=0,last=0;
            for(int n:{15,30,60,120}){
                n=std::min(n,Replay::limit(doc.rate));
                if(n==last)continue;
                if(button(row.sub(185+102*i,0,94,35),{},seconds(n),d.seconds==n?Active:Fill))d.seconds=n;
                ++i;last=n;
            }
        }else{
            float stored=float(memory.framesReady())/doc.rate;
            auto progress=row.sub(185,13,301,7);box(progress,pal.control,4);
            box(progress.left(progress.w*clamp(stored/memory.seconds(),0.f,1.f)),pal.mint,4);
            text(row.sub(509,0,155,row.h),fmt("%.1f / %d s",stored,memory.seconds()),13.5f,pal.text,Mono);
        }
        text(row.end(192),size(armed?memory.seconds():d.seconds),14,pal.mint,Mono,Right);
        auto clue=block.foot(55).pad(20,0);
        text(clue,d.pre?tr("Для дальнейшего сведения. Обработка мастера останется в проекте.",
                            "For further mixing. Keep the master processing in the project."):
                         tr("Для сэмплирования и готового звука. Громкость монитора и метроном исключены.",
                            "For resampling the processed sound. Monitor volume and metronome are excluded."),13.5f,pal.muted);
        auto instructions=area.sub(0,238,area.w,area.h-303);
        auto step=[&](int i,const char* sym,const char* title,const char* desc){
            auto r=instructions.sub(0,i*instructions.h/3,area.w,instructions.h/3);
            auto tile=R{r.x+5,r.cy()-19,38,38};
            box(tile,pal.control,7);glyph(tile,sym,i==1?pal.accent:pal.mint,18);
            text(r.sub(59,0,211,r.h),title,14,pal.text,Strong);
            text(r.sub(275,0,r.w-275,r.h),desc,13,pal.muted);
        };
        step(0,ic::Play,tr("Запустите проект","Play or perform"),
            tr("В память попадают дорожки, сцены и живые ноты. Вход записи пропускается.",
               "Tracks, scenes and live notes enter the buffer. Recording inputs are excluded."));
        step(1,ic::History,tr("Нажмите Ctrl + Alt + C","Press Ctrl + Alt + C"),
            tr("Воспроизведение остановится. Выберите проход или участок на волне.",
               "Playback will pause. Pick a pass or select a region on the waveform."));
        step(2,ic::Save,tr("Сохраните фрагмент","Keep the selection"),
            tr("Создайте WAV или новую дорожку. При смене проекта память очищается.",
               "Create a WAV file or a new track. Switching projects clears the history."));
        line(area.x,tail.y-14,area.right(),tail.y-14,pal.line);
        if(armed){
            if(button(tail.left(238),ic::Eraser,tr("Выключить и очистить","Disable and clear"),Fill,{},13,pal.red)){replayReset();return;}
            if(button(tail.end(188),ic::Check,tr("К проекту","Back to project"),Primary)){close();return;}
        }else{
            glyph(tail.left(27),ic::MicOff,pal.muted,17);
            text(tail.sub(34,0,620,37),tr("Микрофон не включается. Данные хранятся в оперативной памяти.",
                "The microphone stays off. Audio is held in memory."),13,pal.muted);
            if(button(tail.end(211),ic::MemoryStick,tr("Включить память","Enable history"),Primary)){replayStart();return;}
        }
        return;
    }
    const auto& parts=d.index->parts;
    int rate=d.clip.src->rate;
    const auto length=d.clip.duration;
    int part=d.index->locate(frames(d.a,rate));
    auto pass=[&](int k){
        if(k<0||k>=int(parts.size()))return;
        auto a=double(parts[k].first)/rate;
        auto b=k+1<int(parts.size())?double(parts[k+1].first)/rate:length;
        replayRange(a,b,true);
    };
    glyph(header.left(30),ic::MemoryStick,pal.mint,18);
    text(header.sub(36,0,208,34),d.index->pre?tr("До мастера","Pre-master"):tr("После мастера","Post-master"),14,pal.text,Strong);
    text(header.sub(208,0,323,34),fmt("%.3f s   ·   %.1f kHz   ·   Float32",length,rate*.001),13,pal.muted,Mono);
    if(button(header.end(225),ic::Eraser,tr("Выключить и очистить","Disable and clear"),Plain,{},13,pal.red)){
        stopCue();
        ask(tr("Очистить память аудио?","Clear audio history?"),
            tr("Несохранённые фрагменты будут удалены из памяти. Записанные WAV останутся на диске.",
               "Unsaved audio will be discarded. Saved WAV files will remain on disk."),
            [this]{replayReset();show(Window::Replay);},tr("Очистить","Clear"),[this]{show(Window::Replay);},tr("Отмена","Cancel"));
        return;
    }
    auto row=area.sub(0,46,area.w,31);
    auto index=std::max(0,part);
    if(button(row.left(31),ic::ChevronLeft,{},index>0?Fill:Disabled,tr("Предыдущий проход","Previous pass")))pass(index-1);
    auto passBox=row.sub(35,0,154,31);
    if(select(passBox,fmt(tr("Проход %d / %d","Pass %d / %d"),index+1,int(parts.size())))){
        Choices rows;
        int offset=std::max(0,index-32);
        for(int i=offset;i<std::min(int(parts.size()),offset+96);++i){
            auto label=parts[i].keys?tr("Клавиши","Keys"):timecode(double(parts[i].position)/rate);
            rows.emplace_back(fmt("%02d    ",i+1)+string(label),[this,i]{
                if(!recall.index||i>=int(recall.index->parts.size()))return;
                auto& a=recall.index->parts;
                auto rate=recall.index->rate;
                replayRange(double(a[i].first)/rate,i+1<int(a.size())?double(a[i+1].first)/rate:recall.clip.duration,true);
            },ic::History,"",i==index);
        }
        pop(std::move(rows),passBox,211);
    }
    if(button(row.sub(193,0,31,31),ic::ChevronRight,{},index+1<int(parts.size())?Fill:Disabled,tr("Следующий проход","Next pass")))pass(index+1);
    if(button(row.sub(239,0,68,31),{},tr("Всё","All"),Fill))replayRange(0,length,true);
    int x=313;
    for(int sec:{5,15,30}){
        if(button(row.sub(x,0,62,31),{},seconds(sec),length>=sec?Fill:Disabled,tr("С конца буфера","Select from the end")))
            replayRange(length-sec,length,true);
        x+=67;
    }
    int bars[]={1,4,8};
    for(int n:bars){
        auto t=parts.empty()?0.:double(parts.back().position)/rate;
        auto end=t+length-(parts.empty()?0.:double(parts.back().first)/rate);
        double time=end-doc.advance(end,-n*doc.meterAt(end).quarters());
        if(button(row.sub(x,0,78,31),{},n==1?tr("1 такт","1 bar"):n==4?tr("4 такта","4 bars"):tr("8 тактов","8 bars"),length+.001>=time?Fill:Disabled,
            tr("С конца, по темпу проекта","From the end, using project tempo")))replayRange(length-time,length,true);
        x+=83;
    }
    if(button(row.end(158).left(105),ic::Magnet,tr("По нулю","Zero"),d.snap?Active:Fill,tr("К ближайшему пересечению нуля","Snap to a nearby zero crossing")))d.snap=!d.snap;
    if(button(row.end(44),ic::ScanLine,{},Fill,tr("Весь буфер по ширине","Fit the whole buffer"))){d.left=0;d.span=length;}
    auto g=area.sub(0,88,area.w,area.h-233);
    replayGraph(g);
    auto data=area.foot(132).top(31);
    auto pos=d.index->timeline(frames(d.a,rate),frames(d.b,rate));
    text(data.left(507),timecode(d.a)+"   –   "+timecode(d.b)+"      "+timecode(d.b-d.a),13.6f,pal.text,Mono);
    if(d.index->missing)text(data.end(400),tr("Обнаружены пропущенные отсчёты","Missing samples detected"),13,pal.red,Strong,Right);
    else text(data.end(406),pos>=0?string(tr("В проекте   ","Timeline   "))+timecode(double(pos)/rate):
        tr("Несколько проходов или игра на клавишах","Multiple passes or keyboard playing"),12.9f,pos>=0?pal.mint:pal.muted,Strong,Right);
    auto opts=area.foot(91).top(32);
    if(toggle(opts.left(196),tr("Плавные края 3 мс","Soften edges 3 ms"),d.edges)&&cuePlay)stopCue();
    text(opts.sub(217,0,242,32),tr("Новая дорожка","New track"),13,pal.muted,Strong,Right);
    auto choice=[&](R box,int i,const char* name){
        if(button(box,{},name,i==0&&pos<0?Disabled:(d.placement==i||(pos<0&&!d.placement&&i==1))?Active:Fill))d.placement=i;
    };
    choice(opts.end(469).left(177),0,tr("На исходное место","Original position"));
    choice(opts.end(286).left(138),1,tr("У курсора","At cursor"));
    choice(opts.end(142),2,tr("В конец","At end"));
    line(area.x,tail.y-14,area.right(),tail.y-14,pal.line);
    auto focus=live&&!nextFocus&&!menuOpen()&&!ImGui::GetIO().WantTextInput;
    if(button(tail.left(139),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Слушать","Listen"),cuePlay?Active:Fill,"Space")||
        (focus&&ImGui::IsKeyPressed(ImGuiKey_Space,false)))replayListen();
    if(button(tail.sub(145,0,40,37),ic::Repeat,{},d.repeat?Active:Fill,tr("Повторять выделение","Loop selection"))){
        d.repeat=!d.repeat;if(cuePlay)stopCue();
    }
    text(tail.sub(201,0,320,37),tr("Дорожка добавится с выключенным звуком","The new track will be muted"),12.6f,pal.muted);
    if(button(tail.end(389).left(171),ic::Save,tr("Сохранить WAV","Save WAV"),Fill)){replaySave({},false);return;}
    if(button(tail.end(209),ic::Plus,tr("На дорожку","Add to track"),Primary)){replaySave();return;}
}
}
