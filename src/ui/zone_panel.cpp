#include "studio.hpp"
namespace ml::ui {
void Studio::zonePanel(R r){
    auto& d=zones;
    auto header=r.top(34);
    vector<string> names={tr("Из имён файлов","From names"),tr("По опорным нотам","Root ranges"),
        tr("По одной клавише","One key each"),tr("По силе нажатия","Velocity layers"),tr("Чередование","Round robin"),tr("Все вместе","Stack")};
    auto selectFiles=[this]{
        zoneStop();
        choose(Pick::Open,tr("Сэмплы и инструменты SFZ","Samples and SFZ instruments"),mediaFilter()+";sfz",prefs.mediaPath,true,
            [this](Files files){zoneLoad(std::move(files));});
    };
    if(button(header.left(172),ic::FolderOpen,tr("Сэмплы и SFZ","Samples and SFZ"),Active,
       tr("Добавить один SFZ или несколько файлов с выбранной раскладкой","Add one SFZ or multiple files using this layout"),13.8f))selectFiles();
    auto source=header.sub(181,0,142,34);
    if(button(source,ic::AudioWaveform,tr("Из проекта","From project"),d.bank.size()>=maxLayers?Disabled:Fill,
       tr("Взять клип, пэды или звук другого инструмента","Use a clip, pad bank or another instrument")))zoneFromSource(source);
    auto layout=header.sub(337,0,192,34);
    if(select(layout,names.at(d.layout),tr("Раскладка новых сэмплов. SFZ использует собственные зоны.",
      "New sample mapping. SFZ uses its own regions.")))options(layout,names,d.layout,[this](int v){zones.layout=v;});
    auto start=header.sub(536,0,91,34);
    if(select(start,noteName(int(d.first))+fmt("  %d",int(d.first)),tr("Первая клавиша или основная нота для новых сэмплов",
       "Starting key or default root for new samples"),pal.gold)){
        vector<string> keys;
        for(int i=0;i<128;++i)keys.push_back(noteName(i)+fmt("    %d",i));
        options(start,keys,int(d.first),[this](int v){zones.first=float(v);},150);
    }
    if(hot(start)&&wheel){d.first=clamp(d.first+(wheel>0?1:-1),0.f,127.f);wheel=0;}
    bool empty=d.bank.empty();
    if(button(header.sub(635,0,146,34),ic::Layers,tr("Распределить","Distribute"),empty?Disabled:Fill,
       tr("Заново распределить все загруженные зоны по выбранной схеме","Remap every loaded zone using the chosen layout")))zoneArrange();
    auto nameArea=header.end(header.w-794);
    text(nameArea,d.voice.name,13.7f,pal.text,Strong,Right);hint(nameArea,d.voice.name);
    auto body=r.sub(0,48,r.w,r.h-105);
    if(empty){
        box(body,pal.graph,7);
        glyph({body.cx()-26,body.cy()-118,52,54},ic::Piano,pal.accent,45);
        text({body.x,body.cy()-50,body.w,31},tr("Перетащите сэмплы или инструмент SFZ","Drop samples or an SFZ instrument"),19,pal.ink,Strong,Center);
        text({body.x,body.cy()-14,body.w,27},tr("В именах файлов можно указать ноту, силу удара и номер дубля","Names can specify the root key, velocity and take number"),14,pal.text,Regular,Center);
        text({body.x,body.cy()+19,body.w,26},"Cello_C3_v60_rr1.wav   ·   Cello_C3_v60_rr2.wav   ·   Cello_G3_v96.wav",13,pal.mint,Mono,Center);
        if(button({body.cx()-110,body.cy()+71,220,36},ic::Plus,tr("Загрузить сэмплы","Load samples"),Active))selectFiles();
    }else{
        auto list=body.left(clamp(r.w*.237f,232.f,267.f));
        auto target=body.end(body.w-list.w-14);
        auto top=target.top(32);
        auto content=target.foot(target.h-43);
        auto nav=[&](int i,R rect,const char* name,const char* sym){
            if(button(rect,sym,name,d.view==i?Active:Fill)){
                d.view=i;zoneChoose(d.choice);
            }
        };
        nav(0,top.left(114),tr("Клавиши","Keys"),ic::Piano);
        nav(1,top.sub(120,0,113,32),"Velocity",ic::SlidersVertical);
        nav(2,top.sub(239,0,110,32),tr("Сэмпл","Sample"),ic::AudioWaveform);
        bool edit=d.view==2;
        if(!edit){
            auto cross=top.end(138);
            if(button(cross,ic::UnfoldHorizontal,tr("Перекрыть","Overlap"),Fill,
               d.view?tr("Распределить зоны по динамике с фейдами","Space layers by velocity and crossfade"):
               tr("Поставить границы зон между опорными нотами и добавить фейды","Space zones between root keys and add fades")))zoneArrange(true);
            auto count=top.sub(top.w-207,0,62,32);
            field(count,d.fade,valueParam(tr("Длина фейда","Fade width"),0,64,4,1),false,{},pal.mint);
            text(top.sub(356,0,top.w-579,32),d.view?tr("Переход Vel","Vel fade"):tr("Переход, нот","Fade in keys"),12.6f,pal.muted,Strong,Right);
        }else{
            auto& row=d.bank.at(d.choice);
            text(top.end(top.w-362),utf8(row.file.filename()),13,pal.muted,Regular,Right);
        }
        box(list,pal.head,6);
        auto title=list.top(41).pad(11,5);
        text(title.left(title.w-82),fmt(tr("ЗОНЫ   /   %d","ZONES   /   %d"),int(d.bank.size())),12.1f,pal.text,Strong);
        auto actions=title.end(36);
        if(icon(actions,ic::Ellipsis,tr("Копировать, заменить или удалить зону","Copy, replace or remove a zone")))zoneMenu(actions);
        if(icon(title.end(72).left(32),ic::Plus,tr("Загрузить сэмплы","Load samples")))selectFiles();
        auto rows=list.sub(6,42,list.w-17,list.h-51);
        int visible=edit?int(rows.h/39):std::max(1,int((content.h-148-92)/21));
        if(live&&!nextFocus&&!menuOpen()&&!drag.key){
            int dir=int(ImGui::IsKeyPressed(ImGuiKey_DownArrow))-int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
            if(dir){
                zoneChoose(d.choice+dir);
                d.scroll=clamp(d.scroll,std::max(0,d.choice-visible+1),d.choice);
            }
        }
        scroll(rows,d.scroll,int(d.bank.size()),visible,2);
        scrollbar(list.end(8).sub(0,43,6,rows.h-1),d.scroll,int(d.bank.size()),visible);
        float h=std::min(57.f,rows.h/visible);
        for(int i=0;i<visible&&i+d.scroll<int(d.bank.size());++i){
            int index=i+d.scroll;
            auto& row=d.bank[index];auto& z=row.zone;
            R area=rows.sub(0,i*h,rows.w,h).pad(0,1.5f);
            C color=row.muted?pal.muted:colors[index%8];
            bool chosen=d.choice==index;
            if(chosen||hot(area))box(area,chosen?alpha(color,28):pal.control,5);
            if(chosen)box(area.left(3).pad(0,3),color,2);
            auto iconArea=area.sub(7,0,26,area.h);
            if(icon(iconArea,row.muted?ic::VolumeX:ic::Volume2,tr("Включить или отключить зону","Mute or unmute this zone"),false,color,15)){
                row.muted=!row.muted;d.refresh=true;
            }
            auto label=area.sub(40,0,area.w-43,area.h);
            if(hot(label)){pointer();hint(label,utf8(row.file)+"    ·    "+row.name);}
            if(hit(label))zoneChoose(index,false);
            if(context(area)){zoneChoose(index,false);zoneMenu({mouse.x,mouse.y,0,0});}
            if(hit(label)&&dbl){d.view=2;edit=true;}
            auto number=fmt("%02d",index+1);
            text(label.top(area.h*.54f).left(25),number,11.3f,color,Mono);
            text(label.top(area.h*.54f).end(label.w-28),row.name,12.7f,row.muted?pal.muted:pal.ink,Strong);
            string mapped=noteName(int(z.root))+fmt("   ·   V %d–%d",row.vel.lo,row.vel.hi);
            if(row.sequence>1)mapped+=fmt("    %d/%d",row.step,row.sequence);
            if(!row.src)mapped=tr("Нужен файл","File missing");
            else if(row.releaseKey)mapped+="    OFF";
            text(label.foot(area.h*.46f),mapped,11.3f,row.src?pal.muted:pal.gold,Mono);
        }
        if(d.view==2){
            auto& row=d.bank.at(d.choice);
            if(row.src)samplePanel(content.top(content.h-57),d.voice,row.zone,row.src,false,true);
            else{
                auto area=content.top(content.h-60);
                box(area,pal.graph,6);
                if(button({area.cx()-104,area.cy()-17,208,34},ic::FolderOpen,tr("Указать сэмпл","Relink sample"),Active))
                    choose(Pick::Open,tr("Сэмпл","Sample"),mediaFilter(),row.file.parent_path(),false,[this](Files f){zoneLoad(std::move(f),true);});
            }
            zoneKeyboard(content.foot(44));
        }else{
            zoneMap(content.top(content.h-148));
            zoneControls(content.foot(136));
        }
        auto& current=d.bank.at(d.choice);
        if(current.zone!=d.lastSettings){d.lastSettings=current.zone;d.refresh=true;}
    }
    auto footer=r.foot(37);
    box(footer.shift(0,-11).top(1),pal.line);
    auto play=footer.left(139);
    if(button(play,cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Проверить","Audition"),empty?Disabled:cuePlay?Active:Fill,
       tr("Прослушать ноту без эффектов канала · Пробел","Audition without channel effects · Space"))||
       (!empty&&live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(cuePlay)zoneStop();
        else zonePreview({0,144,uint8_t(d.previewKey),uint8_t(d.velocity)});
    }
    if(button(footer.sub(148,0,96,37),ic::Headphones,tr("Соло","Solo"),empty?Disabled:d.solo?Active:Fill,
       tr("При прослушивании игнорировать Mute и чередование выбранной зоны","Audition this zone regardless of mute or round robin"),13,d.solo?pal.gold:pal.text)){
        zoneStop();d.solo=!d.solo;d.refresh=true;
    }
    text(footer.sub(254,0,46,37),noteName(d.previewKey),13,pal.gold,Mono,Center);
    auto velocity=valueParam("Velocity",1,127,102,1);
    auto ctl=footer.sub(305,3,118,31);
    fader(ctl,d.velocity,velocity,pal.accent,false,false);
    hint(ctl,tr("Сила нажатия для экранной клавиатуры","Velocity of the on-screen keys"));
    field(footer.sub(434,3,54,31),d.velocity,velocity,false,{},pal.accent);
    auto note=footer.sub(500,0,r.w-714,37);
    if(!d.warning.empty()){
        text(note,d.warning,12.5f,pal.gold,Regular,Center);hint(note,d.warning);
    }else if(!d.messages.empty()){
        if(button(note,ic::TriangleAlert,fmt(tr("Замечания SFZ   ·   %d","SFZ import notes   ·   %d"),int(d.messages.size())),Subtle,{},12.5f,pal.gold)){
            zoneStop();
            string details=tr("Эти параметры не поддерживаются или ограничены. Условные зоны помечены muted и отключены.",
                "These parameters are unsupported or limited. Conditional regions marked muted were deactivated.");
            for(auto& text:d.messages)details+="\n"+text;
            info(tr("Импорт SFZ","SFZ import"),details);returnTo=Window::Zones;return;
        }
    }else text(note,d.target?tr("Изменения вступят в силу после применения","Apply to update the selected instrument"):
        tr("Будет создана новая MIDI-дорожка","A new MIDI track will be created"),12.5f,pal.muted,Strong,Center);
    if(button(footer.end(201),ic::Check,d.target?tr("Применить","Apply"):tr("Создать","Create instrument"),empty?Disabled:Primary,{},14)){
        zoneApply();return;
    }
    if(cuePlay&&d.refresh&&(!drag.key||clock-d.published>.05))zonePublish();
    if(cuePlay&&!d.sustain&&clock-d.last>9.2&&std::none_of(d.notes.begin(),d.notes.end(),[](bool on){return on;}))zoneStop();
}
}
