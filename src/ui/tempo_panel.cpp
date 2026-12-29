#include "studio.hpp"

namespace ml::ui {
namespace {
string beatText(double q){
    auto s=fmt("%.5f",q);
    while(s.ends_with('0'))s.pop_back();
    if(s.ends_with('.'))s.pop_back();
    return s;
}
}
void Studio::tempoInspect(R r){
    auto& d=conductor;
    auto& p=d.timing;
    box(r,pal.head,7);
    auto b=r.pad(14,11);
    auto top=b.top(30);
    auto n=int(d.marks.size());
    text(top.left(b.w-100),fmt(tr("Точка   %d / %d","Point   %d / %d"),d.index+1,n),15,pal.ink,Strong);
    if(icon(top.end(97).left(30),ic::ChevronLeft,tr("Назад","Previous")))tempoSelect(d.index-1);
    if(icon(top.end(65).left(30),ic::ChevronRight,tr("Дальше","Next")))tempoSelect(d.index+1);
    if(button(top.end(30),ic::Trash2,{},d.index?Plain:Disabled,tr("Удалить точку · Del","Remove point · Del"),16,pal.red)){
        tempoRemove();return;
    }
    auto& m=d.marks[d.index];
    auto pos=p.barAt(m.beat);
    auto bpm=b.sub(0,43,b.w,53);
    R value=bpm.sub(43,0,b.w-86,bpm.h);
    box(bpm,pal.graph,5);
    bool minus=icon(bpm.left(39),ic::Minus,tr("Убавить BPM","Lower BPM"));
    bool plus=icon(bpm.end(39),ic::Plus,tr("Прибавить BPM","Raise BPM"));
    if(minus||plus){
        tempoChange();m.bpm=clamp(m.bpm+(minus?-1:1)*(shift?.1:1.),30.,320.);tempoUpdate();
    }
    if(hot(value)&&wheel){
        tempoChange();m.bpm=clamp(m.bpm+wheel*(shift?.1:1.),30.,320.);wheel=0;tempoUpdate();
    }
    if(hot(value))pointer();
    if(hit(value)){
        stopCue();returnTo=Window::Conductor;
        prompt(tr("Темп точки","Point tempo"),beatText(m.bpm),[this](string v){
            std::replace(v.begin(),v.end(),',','.');
            auto tempo=std::stod(v);
            if(!std::isfinite(tempo)||tempo<30||tempo>320){conductor.warning=tr("Введите от 30 до 320 BPM","Enter 30 to 320 BPM");return;}
            tempoChange();conductor.marks[conductor.index].bpm=tempo;tempoUpdate();
        },"30 – 320 BPM");return;
    }
    text(value.left(value.w-15),fmt("%.2f",m.bpm),26,hot(value)?pal.ink:pal.mint,Mono,Center);
    text(value.end(30),"BPM",11,pal.muted,Strong);
    hint(value,tr("Введите точный BPM или вращайте колесо","Type an exact tempo or scroll"));
    auto line=b.sub(0,107,b.w,21);
    text(line.left(117),tr("Четверть","Quarter"),12.6f,pal.muted,Strong);
    text(line.end(123),tr("Размер такта","Time signature"),12.6f,pal.muted,Strong);
    R beat=b.sub(0,132,b.w-135,32),meter=b.sub(b.w-123,132,123,32);
    if(button(beat,nullptr,beatText(m.beat),d.index?Fill:Disabled,tr("Четверти от начала проекта, начиная с нуля","Quarter notes from project start, counting from zero"),14)){
        stopCue();returnTo=Window::Conductor;
        prompt(tr("Положение в четвертях","Quarter-note position"),beatText(m.beat),[this](string v){
            std::replace(v.begin(),v.end(),',','.');
            auto q=std::stod(v);
            auto& d=conductor;
            if(!std::isfinite(q)||q<1.e-7||q>500000){d.warning=tr("Укажите положительную четверть","Enter a positive quarter position");return;}
            for(int i=0;i<int(d.marks.size());++i)if(i!=d.index&&std::abs(d.marks[i].beat-q)<1.e-7){
                d.warning=tr("Эта позиция занята","That position is occupied");return;
            }
            tempoChange();
            d.marks[d.index].beat=q;
            std::sort(d.marks.begin(),d.marks.end(),[](auto& a,auto& b){return a.beat<b.beat;});
            d.index=int(std::find_if(d.marks.begin(),d.marks.end(),[&](auto& m){return m.beat==q;})-d.marks.begin());
            tempoUpdate();tempoSelect(d.index);
        },tr("Например, 16 в размере 4/4 — начало пятого такта.","In 4/4, quarter 16 starts the fifth bar."));return;
    }
    auto inherited=tr("Без смены","Continue");
    if(select(meter,m.meter.valid()?m.meter.text():inherited,
              tr("Смена размера начинает новый такт","A time signature starts a new bar"),m.meter.valid()?pal.gold:pal.text)){
        auto apply=[this](Signature sig){
            auto& d=conductor;
            if(!sig.valid()&&(!d.index||sig!=Signature{0,0})){
                d.warning=tr("Размер от 1 до 32 долей. Знаменатель 1, 2, 4, 8, 16 или 32.",
                             "Use 1 to 32 beats and a denominator of 1, 2, 4, 8, 16 or 32.");return;
            }
            tempoChange();d.marks[d.index].meter=sig;tempoUpdate();
        };
        Choices rows;
        if(d.index)rows.emplace_back(inherited,[apply]{apply({0,0});},ic::MoveRight,"",!m.meter.valid());
        for(auto sig:{Signature{2,2},Signature{2,4},Signature{3,4},Signature{4,4},Signature{5,4},Signature{6,4},
                      Signature{5,8},Signature{6,8},Signature{7,8},Signature{9,8},Signature{12,8}}){
            rows.emplace_back(sig.text(),[apply,sig]{apply(sig);},nullptr,"",sig==m.meter);
        }
        rows.emplace_back(tr("Другой…","Custom…"),[this,apply,s=pos.meter.text()]{
            stopCue();returnTo=Window::Conductor;
            prompt(tr("Размер такта","Time signature"),s,[apply](string v){
                auto slash=v.find('/');
                if(slash==string::npos)throw Error(tr("Введите размер, например 7/8","Enter a signature, for example 7/8"));
                apply({std::stoi(v.substr(0,slash)),std::stoi(v.substr(slash+1))});
            });
        },ic::Pencil);
        pop(std::move(rows),meter,152);
    }
    auto status=b.sub(0,171,b.w,23);
    text(status.left(b.w*.49f),tr("Такт ","Bar ")+pos.text(m.beat),12,pal.muted,Strong);
    text(status.end(b.w*.51f),timecode(p.seconds(m.beat)),12.5f,pal.muted,Mono,Right);
    text(b.sub(0,205,b.w,20),tr("До следующей точки","Until the next point"),12.6f,pal.muted,Strong);
    for(int k=0;k<2;++k){
        float w=(b.w-7)*.5f;
        R area=b.sub(k*(w+7),231,w,33);
        if(button(area,k?ic::ArrowUpRight:ic::CornerDownRight,k?tr("Плавно","Ramp"):tr("Скачок","Step"),
                  m.ramp==bool(k)?Active:Fill,k?tr("Линейное изменение BPM во времени","Linear change in BPM over time"):
                  tr("Сохранять BPM до новой точки","Hold this BPM until the next point"),13)){
            if(m.ramp!=bool(k)){
                int i=d.index;
                if(k&&i+1==n){
                    double end=pos.next;
                    if(end>500000)return;
                    tempoInsert(end,m.bpm);tempoSelect(i);
                    if(i+1==int(d.marks.size()))return;
                }else tempoChange();
                d.marks[i].ramp=k!=0;tempoUpdate();
            }
            return;
        }
    }
}
void Studio::tempoList(R r){
    auto& d=conductor;auto& p=d.timing;
    box(r,pal.graph,7);
    auto inner=r.pad(12,5);
    auto header=inner.top(23);
    const float a=inner.w*.126f,b=inner.w*.314f,c=inner.w*.574f,e=inner.w*.746f;
    text(header.left(a),"#",11.5f,pal.muted,Mono);
    text(header.sub(a,0,b-a,23),tr("Такт","Bar"),12,pal.muted,Strong);
    text(header.sub(b,0,c-b,23),tr("Время","Time"),12,pal.muted,Strong);
    text(header.sub(c,0,e-c,23),"BPM",12,pal.muted,Strong);
    text(header.end(inner.w-e),tr("Размер","Meter"),12,pal.muted,Strong);
    int total=int(d.marks.size());
    scroll(r,d.scroll,total,4);
    float h=(inner.h-25)/4;
    for(int i=d.scroll;i<std::min(total,d.scroll+4);++i){
        R row=inner.sub(0,25+h*(i-d.scroll),inner.w-6,h);
        auto& m=d.marks[i];bool active=d.index==i;
        C ink=active?pal.accent:pal.text;
        if(active||hot(row))box(row.pad(-6,1),active?alpha(pal.accent,30):pal.head,4);
        text(row.left(a),fmt("%02d",i+1),12.4f,active?ink:pal.faint,Mono);
        text(row.sub(a,0,b-a,h),p.barAt(m.beat).text(m.beat),12.8f,ink,Mono);
        text(row.sub(b,0,c-b,h),timecode(p.seconds(m.beat)),12.8f,ink,Mono);
        text(row.sub(c,0,e-c,h),fmt("%.2f",m.bpm),12.8f,active?ink:pal.mint,Mono);
        text(row.sub(e,0,66,h),m.meter.valid()?m.meter.text():"—",12.5f,m.meter.valid()?pal.gold:pal.faint,Mono);
        glyph(row.end(33),m.ramp?ic::ArrowUpRight:ic::CornerDownRight,m.ramp?pal.mint:pal.muted,15);
        if(hit(row))tempoSelect(i);
    }
    if(total>4)scrollbar(r.end(6).pad(0,7),d.scroll,total,4);
    if(total==1){
        auto empty=inner.foot(h*2.7f);
        text(empty,tr("Щёлкните на графике, чтобы добавить смену темпа.","Click the graph to add a tempo change."),13.5f,pal.muted,Regular,Center);
    }
}
void Studio::tempoPanel(R r){
    auto& d=conductor;if(d.marks.empty()){close();return;}
    if(!down)d.dragging=false;
    auto key=[&](ImGuiKey k){return live&&!nextFocus&&ImGui::IsKeyPressed(k,false);};
    if(ctrl&&(key(ImGuiKey_Z)||key(ImGuiKey_Y)))tempoUndo(shift||key(ImGuiKey_Y));
    if(key(ImGuiKey_Delete)||key(ImGuiKey_Backspace))tempoRemove();
    if(key(ImGuiKey_LeftArrow))tempoSelect(d.index-1);
    if(key(ImGuiKey_RightArrow))tempoSelect(d.index+1);
    if(key(ImGuiKey_F))tempoFit();
    if(key(ImGuiKey_Space)){tempoCommit(true);return;}
    if(ctrl&&key(ImGuiKey_Enter)){tempoCommit(false);return;}
    auto head=r.top(32).left(r.w-299);
    if(button(head.left(95),ic::Magnet,tr("Сетка","Snap"),d.snap?Active:Fill,
              tr("Alt временно выключает привязку","Hold Alt to bypass snap")))d.snap=!d.snap;
    auto resolution=head.sub(102,0,81,32);
    if(select(resolution,fmt("1/%d",d.grid))){
        static constexpr int values[]={1,2,3,4,6,8,12,16,24,32};
        int pos=0;vector<string> names;
        for(auto v:values){if(v==d.grid)pos=int(names.size());names.push_back("1/"+std::to_string(v));}
        options(resolution,names,pos,[this](int i){conductor.grid=values[i];});
    }
    if(button(head.sub(195,0,115,32),ic::Plus,tr("Точка","Point"),Fill,
              tr("Добавить точку на курсоре или на следующем такте","Insert a point at the playhead or the next bar"))){
        auto q=cuePlay?d.timing.quarter(transport.position()):d.cue;
        auto& m=d.marks[d.index];
        if(std::abs(m.beat-q)<.00001)q=d.timing.barAt(q).next;
        tempoInsert(q,d.timing.tempoAt(d.timing.seconds(q)));
    }
    auto source=head.sub(317,0,128,32);
    if(button(source,ic::FileMusic,tr("Импорт","Import"),Fill,
              tr("Извлечь темп из MIDI или из меток активного клипа Warp","Read tempo from MIDI or the selected clip's Warp markers"))){
        Choices options;
        options.emplace_back(tr("Карта из MIDI…","Tempo from MIDI…"),[this]{
            stopCue();
            choose(Pick::Open,"MIDI","mid;midi",prefs.mediaPath,false,[this](Files files){
                if(files.empty())return;
                auto state=std::move(conductor);
                job(tr("Читаю карту темпа","Reading tempo map"),[this,file=files.front(),d=std::move(state)](const Progress& cb)mutable->Action{
                    try{
                        auto data=readMidi(file,0,true);progress(cb,1);
                        if(!data.explicitTempo&&!data.tempoMap)throw Error(tr("В MIDI нет карты темпа","MIDI contains no tempo map"));
                        auto timing=Timebase(data);
                        return [this,d=std::move(d),timing=std::move(timing)]()mutable{
                            conductor=std::move(d);tempoChange();
                            conductor.timing=std::move(timing);conductor.marks=conductor.timing.tempoPoints();
                            tempoSelect(0);tempoFit();show(Window::Conductor);
                        };
                    }catch(const std::exception& e){d.warning=e.what();}
                    return [this,d=std::move(d)]()mutable{conductor=std::move(d);show(Window::Conductor);};
                },false);
            });
        },ic::FileMusic);
        auto* c=current();bool ready=c&&c->warp&&!c->warp->markers.empty();
        options.emplace_back(tr("Из меток Warp","From Warp markers"),[this]{tempoSource();},ic::AudioLines,"",false,!ready);
        options.emplace_back();
        options.emplace_back(tr("Постоянный темп","Set constant tempo"),[this]{
            auto& d=conductor;tempoChange();
            d.timing=Timebase(d.marks[d.index].bpm,d.timing.barAt(d.marks[d.index].beat).meter);
            d.marks=d.timing.tempoPoints();tempoSelect(0);tempoFit();
        },ic::MoveRight);
        pop(std::move(options),source,228);
    }
    auto pivot=clamp(float((d.cue-d.origin)/d.span),0.f,1.f);
    auto controls=head.end(194);
    if(button(controls.left(31),ic::Undo2,{},d.undo.empty()?Disabled:Plain,tr("Отменить · Ctrl + Z","Undo · Ctrl + Z"),16))tempoUndo(false);
    if(button(controls.sub(33,0,31,32),ic::Redo2,{},d.redo.empty()?Disabled:Plain,tr("Повторить · Ctrl + Y","Redo · Ctrl + Y"),16))tempoUndo(true);
    box(controls.sub(72,6,1,20),pal.line);
    if(icon(controls.sub(83,0,33,32),ic::ZoomOut,tr("Отдалить","Zoom out")))tempoZoom(1.6,pivot);
    if(icon(controls.sub(121,0,33,32),ic::ZoomIn,tr("Приблизить","Zoom in")))tempoZoom(.625,pivot);
    if(button(controls.end(34),ic::Maximize2,{},Fill,tr("Весь проект · F","Fit song · F"),16))tempoFit();

    tempoPlot(r.sub(0,44,head.w,r.h-281));
    tempoList(r.sub(0,r.h-224,head.w,166));
    tempoInspect(r.end(285).top(294));
    if(modal!=Window::Conductor)return;
    auto moves=r.end(285).sub(0,307,285,r.h-365);
    box(moves,pal.head,7);
    auto inside=moves.pad(14,9);
    text(inside.top(23),tr("Сдвигать вместе с темпом","Follow the tempo map"),13.4f,pal.ink,Strong);
    const char* labels[]={tr("Старт аудиоклипов","Audio clip starts"),tr("Автоматизацию","Automation"),
                          tr("Маркеры","Markers"),tr("Границы цикла","Loop boundaries")};
    bool* values[]={&d.move.audio,&d.move.automation,&d.move.markers,&d.move.loop};
    float h=(inside.h-24)/4;
    for(int i=0;i<4;++i){
        if(toggle(inside.sub(0,24+h*i,inside.w,h),labels[i],*values[i],
                  i?tr("Сохранить положение в долях","Keep positions in beats"):
                    tr("MIDI и связанный Warp всегда следуют за темпом","MIDI and linked Warp clips always follow the tempo")))stopCue();
    }
    auto bottom=r.foot(37);
    box(r.foot(48).top(1),pal.line);
    if(button(bottom.left(117),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Слушать","Preview"),cuePlay?Active:Fill,
              tr("Предпрослушивание от курсора · Пробел","Preview from cursor · Space"))){tempoCommit(true);return;}
    if(icon(bottom.sub(123,0,34,37),ic::Timer,tr("Метроном","Metronome"),d.previewClick)){
        d.previewClick=!d.previewClick;
        if(cuePlay){stopCue();tempoCommit(true);return;}
    }
    auto at=cuePlay?transport.position():d.timing.seconds(d.cue);
    text(bottom.sub(169,0,111,37),timecode(at),13.3f,pal.mint,Mono);
    auto status=bottom.sub(282,0,bottom.w-523,37);
    string tip=tr("Щелчок — точка · ПКМ — удалить · Колесо — масштаб",
                  "Click to add · Right-click to remove · Scroll to zoom");
    if(!d.warning.empty())tip=d.warning;
    else if(cuePlay)tip=fmt("%.2f BPM     ·     %s     ·     %s",d.timing.tempoAt(at),
        d.timing.meterAt(at).text().c_str(),d.timing.location(at).c_str());
    text(status,tip,12.5f,d.warning.empty()?pal.muted:pal.gold,Regular,Center);hint(status,tip);
    if(button(bottom.end(223).left(94),nullptr,tr("Отмена","Cancel"),Plain)){close();return;}
    if(button(bottom.end(123),ic::Check,tr("Применить","Apply"),Primary,
              tr("Применить · Ctrl + Enter","Apply · Ctrl + Enter")))tempoCommit(false);
}
}
