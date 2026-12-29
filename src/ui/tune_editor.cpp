#include "studio.hpp"

namespace ml::ui {
void Studio::tunePanel(R r){
    auto& s=tune;
    auto& p=*s.study;
    auto& m=p.map;auto& o=m.opt;
    auto& notes=m.notes;
    auto key=[&](ImGuiKey code,bool repeat=false){return live&&!nextFocus&&ImGui::IsKeyPressed(code,repeat);};
    auto top=r.top(31);
    auto at=[&](R bar,float x,float w){return bar.sub(x,0,w,bar.h);};
    auto name=top.left(180);
    if(auto* c=current()){text(name,c->name,14,pal.ink,Strong);hint(name,utf8(c->file));}
    auto root=at(top,190,67);
    if(select(root,pitchName(o.key.root),tr("Тоника","Root"))){
        vector<string> keys;for(int i=0;i<12;++i)keys.emplace_back(pitchName(i));
        options(root,keys,o.key.root,[this](int v){tuneRemember();tune.study->map.opt.key.root=v;tuneUpdate();},140);
    }
    auto scale=at(top,264,180);
    if(select(scale,scaleName(o.key.scale),tr("Сетка коррекции","Pitch scale"))){
        vector<string> scales;for(int i=0;i<scaleCount;++i)scales.emplace_back(scaleName(i));
        options(scale,scales,o.key.scale,[this](int v){tuneRemember();tune.study->map.opt.key.scale=v;tuneUpdate();},212);
    }
    if(button(at(top,451,111),ic::WandSparkles,tr("К ладу","Snap all"),Fill,tr("Сбросить ручные правки и настроить все ноты по ладу","Clear manual overrides and tune every note to the scale"))){
        tuneRemember();p.snap(true);tuneUpdate();
    }
    auto guide=at(top,569,118);
    if(button(guide,ic::Piano,tr("По MIDI","MIDI guide"),Fill,tr("Подстроить к нотам другой дорожки","Align to overlapping notes from another track")))tuneGuide(guide);
    if(button(at(top,704,34),ic::Undo2,{},s.past.empty()?Disabled:Fill,"Ctrl Z")||(ctrl&&!shift&&key(ImGuiKey_Z)))tuneHistory(false);
    if(button(at(top,744,34),ic::Redo2,{},s.future.empty()?Disabled:Fill,"Ctrl Shift Z")||(ctrl&&((shift&&key(ImGuiKey_Z))||key(ImGuiKey_Y))))tuneHistory(true);
    auto zoom=[&](double factor){
        s.length=clamp(s.length*factor,std::min(m.duration,.36),m.duration);
        s.left=clamp(s.head-s.length*.38,0.,m.duration-s.length);
    };
    if(icon(at(top,792,34),ic::ZoomOut,tr("Отдалить","Zoom out")))zoom(1.7);
    if(icon(at(top,831,34),ic::ZoomIn,tr("Приблизить","Zoom in")))zoom(1/1.7);
    if(button(top.end(106),ic::ScanSearch,tr("Весь клип","Fit clip"),Subtle))tuneFit(true);
    tuneGraph(r.sub(0,42,r.w,240));
    auto nav=r.sub(0,290,r.w,30);
    int dir=int(key(ImGuiKey_RightArrow,true))-int(key(ImGuiKey_LeftArrow,true));
    if(icon(nav.left(28),ic::ChevronLeft,tr("Предыдущая нота","Previous note")))dir=-1;
    if(icon(at(nav,116,28),ic::ChevronRight,tr("Следующая нота","Next note")))dir=1;
    if(dir)tuneSelect(s.selected+dir,true);
    text(at(nav,29,86),fmt("%d / %d",s.selected+1,int(notes.size())),12.5f,pal.text,Mono,Center);
    if(s.selected>=0&&s.selected<int(notes.size())){
        auto& n=notes[s.selected];
        auto pitchText=[&](float v){
            auto nearest=int(std::round(v-o.offset()));
            return noteName(nearest)+fmt(" %+.0f ct",(v-o.offset()-nearest)*100);
        };
        auto source=at(nav,161,111),target=at(nav,305,118);
        circ(source.x+3,source.cy(),3,pal.gold);
        text(source.pad(12,0),pitchText(n.center),13,pal.gold,Mono);
        glyph(at(nav,270,24),ic::ArrowRight,pal.muted,15);
        circ(target.x+3,target.cy(),3,pal.mint);
        auto corrected=n.bypass?n.center:std::lerp(n.center,n.target,o.strength*.01f)+o.transpose;
        text(target.pad(12,0),pitchText(corrected),13,pal.mint,Mono);
        int step=int(key(ImGuiKey_UpArrow,true))-int(key(ImGuiKey_DownArrow,true));
        if(step){
            tuneRemember();
            auto next=alt?n.target+.01f*step:std::round(n.target-o.offset())+o.offset()+step*(shift?12:1);
            p.move(s.selected,next);tuneUpdate();
        }
        auto pos=cuePlay?s.preview.start+transport.position():s.head;
        text(at(nav,424,191),timecode(pos)+fmt("   %.0f%%",n.confidence*100),12.5f,pal.muted,Mono);
        hint(at(nav,424,191),tr("Курсор и уверенность определения высоты","Playhead and pitch confidence"));
        auto bypass=at(nav,624,104);
        if(button(bypass,ic::Power,tr("Обход","Bypass"),n.bypass?Active:Fill,tr("Оставить исходную ноту · Delete","Keep original pitch · Delete"))||key(ImGuiKey_Delete)){
            tuneRemember();n.bypass=!n.bypass;tuneUpdate();
        }
        bool canSplit=pos>=n.start()+.025&&pos<n.end()-.024;
        if(button(at(nav,734,115),ic::Scissors,tr("Разделить","Split"),canSplit?Fill:Disabled,tr("Разделить у курсора · S","Split at cursor · S"))||(canSplit&&key(ImGuiKey_S))){
            tuneRemember();
            if(p.split(s.selected,pos)){++s.selected;tuneUpdate();}
            else s.past.pop_back();
        }
        bool canJoin=s.selected+1<int(notes.size());
        if(button(nav.end(120),ic::Combine,tr("Соединить","Join next"),canJoin?Fill:Disabled,tr("Объединить со следующей нотой · J","Join with next note · J"))||(canJoin&&key(ImGuiKey_J))){
            tuneRemember();
            if(p.join(s.selected))tuneUpdate();else s.past.pop_back();
        }
    }
    auto modes=r.sub(0,332,146,69);
    if(button(modes.top(31),ic::SlidersHorizontal,tr("Коррекция","Correction"),s.tab==0?Active:Fill))s.tab=0;
    if(button(modes.foot(31),ic::ScanLine,tr("Поиск нот","Detection"),s.tab==1?Active:Fill))s.tab=1;
    auto settings=r.sub(155,332,r.w-155,69);
    auto col=[&](int i,int n=6){float w=(settings.w+6)/n;return settings.sub(i*w,0,w-6,settings.h);};
    auto param=[&](int i,float& v,const Param& def,string tip={},int count=6){
        auto b=col(i,count);
        text(b.top(26),def.title.get(),12.4f,pal.muted,Strong,Center);
        auto old=v;
        bool begin=!down||drag.pending;
        if(field(b.foot(36),v,def,false,tip,pal.text,false)&&!s.tab){
            if(begin){auto next=v;v=old;tuneRemember();v=next;}
            tuneUpdate();
        }
        hint(b,tip);
    };
    if(s.tab==0){
        param(0,o.strength,valueParam(tr("Сила","Amount"),0,100,100,1,Unit::Percent),tr("Насколько приблизить исходные ноты к целям","How far each voice moves towards its target"));
        param(1,o.flatten,valueParam(tr("Сглаживание","Flatten"),0,100,15,1,Unit::Percent),tr("0% сохраняет вибрато. 100% выравнивает колебания внутри ноты.","0% keeps vibrato. 100% levels deviations within the note."));
        param(2,o.glide,valueParam(tr("Переход","Glide"),0,300,45,1,Unit::Ms));
        param(3,o.transpose,valueParam(tr("Транспозиция","Transpose"),-12,12,0,.1f,Unit::Semitone));
        param(4,o.formants,valueParam(tr("Форманты","Formants"),-12,12,0,.1f,Unit::Semitone));
        param(5,o.reference,valueParam("A4",400,480,440,1,Unit::Hz));
    }else{
        auto& opt=s.scan;
        auto choose=[&](int i,const char* label,int& v,vector<string> names){
            auto b=col(i,5);
            text(b.top(26),label,12.4f,pal.muted,Strong,Center);
            if(select(b.foot(36),names[v]))options(b.foot(36),names,v,[&v](int x){v=x;},189);
        };
        choose(0,tr("Диапазон","Pitch range"),opt.range,{tr("Авто","Auto"),tr("Голос","Voice"),tr("Бас","Bass"),tr("Высокий","High")});
        choose(1,tr("Канал","Channel"),opt.channel,{tr("Авто","Auto"),"L","R","Side"});
        param(2,opt.gate,valueParam(tr("Порог","Gate"),-84,-18,-54,1,Unit::dB),{},5);
        param(3,opt.certainty,valueParam(tr("Уверенность","Confidence"),50,95,70,1,Unit::Percent),{},5);
        param(4,opt.minimum,valueParam(tr("Длина от","Min duration"),30,350,70,5,Unit::Ms),{},5);
    }
    auto flags=r.sub(0,417,r.w,36);
    if(s.tab==0){
        bool keep=o.preserve;
        if(toggle(flags.left(218),tr("Сохранить форманты","Preserve formants"),keep)){
            tuneRemember();o.preserve=keep;tuneUpdate();
        }
        toggle(at(flags,242,219),tr("Вибрато в MIDI","MIDI pitch bends"),s.expression,tr("Добавлять Pitch Bend в пределах ±2 полутонов","Include pitch bend over a ±2 semitone range"));
        if(!s.warning.empty())text(flags.end(494),s.warning,13,pal.gold,Strong,Right);
        else text(flags.end(494),tr("Потяните ноту вверх или вниз   ·   Alt для центов   ·   ПКМ для обхода","Drag notes to tune   ·   Alt for cents   ·   Right-click to bypass"),12.6f,pal.muted,Regular,Right);
    }else{
        if(button(flags.left(166),ic::RefreshCw,tr("Найти заново","Detect again"),Active)){
            s.scan.key=o.key;s.scan.strength=o.strength;s.scan.flatten=o.flatten;s.scan.glide=o.glide;
            s.scan.reference=o.reference;s.scan.transpose=o.transpose;s.scan.formants=o.formants;s.scan.preserve=o.preserve;
            tuneJob(TuneTask::Rescan);return;
        }
        text(flags.end(flags.w-181),s.warning.empty()?tr("Повторный поиск сбрасывает ручные правки. Используйте сольный голос или инструмент.","Re-detection resets manual edits. Use a single voice or instrument."):s.warning,13,s.warning.empty()?pal.muted:pal.gold);
    }
    auto footer=r.foot(37);
    line(r.x,footer.y-13,r.right(),footer.y-13,pal.line);
    if(button(footer.left(122),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Слушать","Listen"),notes.empty()?Disabled:cuePlay?Active:Fill,tr("Фрагмент до 12 секунд · Пробел","Loop up to 12 seconds · Space"))||(!notes.empty()&&key(ImGuiKey_Space))){
        if(cuePlay){s.head=s.preview.start+transport.position();stopCue();}
        else tunePlay();
        return;
    }
    for(int i=0;i<3;++i){
        auto label=i==0?tr("A · До","A · Dry"):i==1?tr("B · После","B · Wet"):"Δ";
        auto b=i==0?at(footer,129,84):i==1?at(footer,219,107):at(footer,332,43);
        if(button(b,nullptr,label,s.compare==i?Active:Fill,i==2?tr("Разница · D","Difference · D"):"")||key(i==0?ImGuiKey_A:i==1?ImGuiKey_B:ImGuiKey_D)){
            s.compare=i;if(cuePlay){tunePlay();return;}
        }
    }
    if(auto* c=current();c&&c->tuning&&c->tuning->src&&c->tuning->fits(*c)){
        if(button(at(footer,396,153),ic::RotateCcw,tr("Вернуть звук","Restore source"),Subtle,tr("Восстановить исходный клип в проекте","Restore the original clip in the project"))){tuneOriginal();return;}
    }
    if(button(footer.end(398).left(126),ic::Piano,tr("В MIDI","To MIDI"),notes.empty()?Disabled:Active,tr("Новая заглушённая дорожка с нотами","Create a muted MIDI track"))){tuneMIDI();return;}
    if(button(footer.end(261).left(105),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    if(button(footer.end(145),ic::Check,tr("Применить","Apply"),notes.empty()?Disabled:Primary))tuneJob(TuneTask::Apply);
}
}
