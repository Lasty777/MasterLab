#include "studio.hpp"

namespace ml::ui {
void Studio::openMidiOut(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    auto& form=outputEdit;form={};form.destinations=prefs.midiOutputs;
    for(int i=0;i<midiOutputCount;++i)form.enabled[i]=transport.midiOutput(i).open;
    if(!testing)form.devices=listMidiOutputs();
    for(auto& t:doc.tracks){
        if(t.id==edit.track)form.first=std::max(0,int(form.tracks.size())-2);
        auto& m=t.midiOut;
        form.tracks.push_back({t.id,m.port,m.channel,float(m.transpose),m.hardwareOnly,m.mpe});
    }
    show(Window::MidiOut);
}
void Studio::applyMidiOut(){
    auto& form=outputEdit;
    auto active=transport.playing();
    bool rebind=false;
    for(int i=0;i<midiOutputCount;++i){
        auto status=transport.midiOutput(i);
        if(status.open!=form.enabled[i]||(form.enabled[i]&&(status.failed||prefs.midiOutputs[i]!=form.destinations[i])))rebind=true;
    }
    if(rebind){
        if(active)pause();
        try{
            MidiConnect connect;
            if(testing)connect=[](string_view)->MidiSendMessage{return [](const MidiEvent&){return true;};};
            transport.outputs(form.destinations,form.enabled,connect);
        }catch(const std::exception& e){message(e.what(),true,8);return;}
        midiFailures={};
    }
    prefs.midiOutputs=form.destinations;
    bool touched=false,asleep=false;
    for(auto& item:form.tracks){
        auto* t=doc.track(item.track);if(!t)continue;
        MidiRoute next;
        if(item.port>=0)next={item.port,item.mpe?0:item.channel,clamp(int(std::lround(item.transpose)),-48,48),item.hardware,item.mpe};
        if(next.enabled()&&!form.enabled[next.port])asleep=true;
        if(t->midiOut==next)continue;
        if(!touched){rememberChange(tr("Выходы MIDI","MIDI outputs"));touched=true;}
        t->midiOut=next;
    }
    savePrefs();close();
    if(asleep)message(tr("Маршруты сохранены. Есть выключенные выходы MIDI.","Routes saved. Some MIDI outputs are off."),false,6);
}
void Studio::midiOutPanel(R r){
    auto& form=outputEdit;
    const auto off=tr("Выкл.","Off");
    auto heading=[&](float x,float y,float w,const char* s,Align a=Center){
        text(r.sub(x,y,w,24),s,12.5f,pal.muted,Strong,a);
    };
    heading(0,0,48,tr("Порт","Port"));heading(56,0,312,tr("Устройство вывода","Output device"),Left);
    heading(378,0,109,tr("Подключить","Connect"));
    heading(500,0,170,tr("Синхронизация","Sync"));
    heading(682,0,114,tr("Сдвиг","Delay"));
    heading(805,0,121,tr("Отправлено","Messages"));
    vector<string> modes{off,"Clock",tr("Clock и старт","Clock & Start"),tr("Clock и позиция","Clock & position")};
    const char* modeTips[]={
        tr("Без синхронизации. Ноты и контроллеры передаются.","No sync. Notes and controllers are still transmitted."),
        tr("24 импульса на четверть во время воспроизведения","Send 24 pulses per quarter during playback"),
        tr("Импульсы, запуск с начала и остановка","Send clock, Start from the beginning and Stop"),
        tr("Позиция в шестнадцатых долях, продолжение, запуск, остановка и переходы по циклу","Send song position in sixteenth notes, Continue, Start, Stop and loop jumps")};
    string warning;
    bool rebind=false;
    for(int i=0;i<midiOutputCount;++i){
        auto& out=form.destinations[i];auto& armed=form.enabled[i];
        auto status=transport.midiOutput(i);
        R row=r.sub(0,28+i*39,r.w,36);
        box(row,blend(pal.graph,pal.panel,armed?.12f:.55f),5);
        auto color=armed?pal.mint:pal.muted;
        text(row.left(48),fmt("%c",'A'+i),15,color,Mono,Center);
        auto dev=row.sub(56,3,312,30);
        auto choose=[this,i](string name){
            outputEdit.enabled[i]=!name.empty();
            outputEdit.destinations[i].name=std::move(name);
        };
        bool present=std::any_of(form.devices.begin(),form.devices.end(),[&](auto& device){return device.name==out.name;});
        if(select(dev,out.name.empty()?tr("Выбрать устройство","Select device"):out.name,out.name,
                  !out.name.empty()&&!present?pal.gold:0)){
            Choices list;list.emplace_back(off,[choose]{choose({});},ic::Unplug,"",out.name.empty());
            for(auto& d:form.devices)list.emplace_back(d.name,[choose,n=d.name]{choose(n);},ic::Cable,"",out.name==d.name);
            pop(std::move(list),dev);
        }
        if(button(row.sub(382,3,102,30),ic::Power,armed?tr("Вкл.","On"):off,out.name.empty()?Disabled:armed?Active:Subtle,
                  tr("Подключить на время этой сессии","Connect for this session")))armed=!armed;
        auto sync=row.sub(500,3,170,30);
        if(select(sync,modes[int(out.sync)],modeTips[int(out.sync)]))
            options(sync,modes,int(out.sync),[this,i](int mode){outputEdit.destinations[i].sync=SyncMode(mode);});
        field(row.sub(682,3,114,30),out.shift,valueParam(tr("Сдвиг выхода","Output delay"),-200,200,0,.1f,Unit::Ms),false,
              tr("Сдвиг нот и синхронизации относительно аудиовыхода","Shift notes and sync relative to the audio output"),armed?pal.gold:pal.muted);
        R count=row.end(106).left(91);
        bool applied=status.open&&out.name==prefs.midiOutputs[i].name;
        C lamp=applied?(status.failed||status.underruns?pal.red:clock-status.last<.18?pal.gold:pal.mint):pal.faint;
        circ(count.x+5,count.cy(),3.6f,lamp);
        text(count.end(74),applied?(status.failed?tr("Ошибка","Error"):std::to_string(status.sent)):"—",12.5f,lamp,Mono,Right);
        if(applied)hint(count,fmt(tr("В очереди %u    Переполнений %u","Queued %u    Overruns %u"),status.pending,status.underruns));
        if(armed&&!present)warning=tr("Устройство отключено. Обновите список или выключите порт.","Device disconnected. Refresh or switch the port off.");
        for(int j=0;j<i&&armed;++j)if(form.enabled[j]&&form.destinations[j].name==out.name)
            warning=tr("У каждого порта должно быть своё устройство.","Select different devices for each port.");
        if(status.open!=armed||(armed&&(status.failed||out!=prefs.midiOutputs[i])))rebind=true;
    }
    auto note=r.sub(0,191,r.w,25);
    glyph(note.left(26),ic::Info,pal.accent,15);
    text(note.sub(32,0,note.w-32,25),form.devices.empty()?
        tr("Нет доступных выходов. Подключите устройство и нажмите «Обновить».","No outputs detected. Connect a device and click Refresh."):
        tr("Подключение действует до выхода из программы. Порт и канал дорожки сохраняются в проекте.",
           "Connections last until you quit. Track ports and channels are saved with the project."),13,pal.muted);
    heading(14,223,236,tr("Дорожка","Track"),Left);heading(263,223,185,tr("Направить на","Send to"));
    heading(461,223,99,tr("Канал","Channel"));heading(573,223,111,tr("Полутоны","Semitones"));heading(697,223,207,tr("Инструмент","Instrument"));
    auto rows=r.sub(0,250,r.w,184);
    const int total=int(form.tracks.size());
    const int visible=5;
    std::array<std::array<bool,16>,midiOutputCount> used{};
    for(auto& item:form.tracks)if(item.port>=0){
        auto& taken=used[item.port];
        if(taken[item.channel]||(item.mpe&&std::any_of(taken.begin(),taken.end(),[](bool set){return set;})))
            warning=tr("Дорожке MPE нужен отдельный порт. Для обычных дорожек выберите разные каналы.","MPE requires a dedicated port. Use separate channels for regular tracks.");
        if(item.mpe)taken.fill(true);else taken[item.channel]=true;
    }
    if(!total)text(rows,tr("Добавьте дорожку, чтобы отправлять ноты и контроллеры","Add a track to send notes and controllers"),15,pal.muted,Regular,Center);
    form.first=clamp(form.first,0,std::max(0,total-visible));
    for(int i=form.first;i<std::min(total,form.first+visible);++i){
        auto& item=form.tracks[i];auto* t=doc.track(item.track);if(!t)continue;
        auto row=rows.sub(0,(i-form.first)*37,rows.w-14,34);
        box(row,t->id==edit.track?blend(pal.graph,pal.accent,.1f):pal.graph,4);
        box(row.left(3),colors[t->color%8],1);
        text(row.sub(15,0,230,row.h),t->name,13.5f,t->id==edit.track?pal.ink:pal.text,Strong);
        auto port=row.sub(263,3,185,28);
        bool send=item.port>=0;
        auto label=[&](int i){
            if(i<0)return string(off);
            auto& current=form.destinations[i];
            auto name=current.name.empty()?tr("Порт MIDI","MIDI port"):current.name;
            return fmt("%c   ",'A'+i)+name;
        };
        if(select(port,label(item.port),{},send&&!form.enabled[item.port]?pal.gold:0)){
            Choices list;
            for(int j=-1;j<midiOutputCount;++j)list.emplace_back(label(j),[this,i,j]{
                auto& row=outputEdit.tracks[i];row.port=j;
                if(j>=0&&!row.mpe){
                    for(int step=0;step<16;++step){
                        if(std::none_of(outputEdit.tracks.begin(),outputEdit.tracks.end(),[&](auto& other){
                            return other.track!=row.track&&other.port==j&&other.channel==row.channel;
                        }))break;
                        row.channel=(row.channel+1)%16;
                    }
                }
            },j<0?ic::Unplug:ic::Cable,"",item.port==j);
            pop(std::move(list),port,268);
        }
        if(!send){
            text(row.sub(465,0,420,34),tr("Только в проекте","Local instrument only"),13,pal.muted);
            continue;
        }
        auto ch=row.sub(461,3,99,28);
        if(select(ch,item.mpe?"MPE":fmt("CH %02d",item.channel+1))){
            Choices list;
            list.emplace_back(tr("MPE · весь порт","MPE · entire port"),[this,i]{
                outputEdit.tracks[i].channel=0;outputEdit.tracks[i].mpe=true;
            },ic::Waves,"",item.mpe);
            for(int j=0;j<16;++j)list.emplace_back(fmt("CH %02d",j+1),[this,i,j]{
                outputEdit.tracks[i].channel=j;outputEdit.tracks[i].mpe=false;
            },nullptr,"",!item.mpe&&j==item.channel,!item.mpe&&used[item.port][j]&&j!=item.channel);
            pop(std::move(list),ch,190);
        }
        field(row.sub(573,3,111,28),item.transpose,valueParam(tr("Транспозиция","Transpose"),-48,48,0,1),false,{},pal.gold);
        if(button(row.sub(697,3,207,28),item.hardware?ic::Cable:ic::Layers,
            item.hardware?tr("Только внешний","External only"):tr("Оба инструмента","External + local"),item.hardware?Active:Fill,
            tr("Влияет только на MIDI. Аудиоклипы продолжают звучать.","Only affects MIDI. Audio clips keep playing.")))item.hardware=!item.hardware;
    }
    scroll(rows,form.first,total,visible);
    scrollbar(rows.end(9),form.first,total,visible);
    text(r.sub(0,440,r.w,33),warning.empty()?
        tr("Для экспорта запишите звук устройства на аудиодорожку. Быстрый рендер не посылает MIDI.",
           "Record the device's audio onto a track for export. Offline rendering sends no MIDI."):warning,
        13,warning.empty()?pal.muted:pal.gold);
    auto foot=r.foot(35);
    if(button(foot.left(143),ic::RefreshCw,tr("Обновить","Refresh"),Fill)&&!testing)form.devices=listMidiOutputs();
    if(button(foot.sub(152,0,159,35),ic::Square,tr("Стоп и сброс","Stop & release"),Subtle)){
        stop();panic();
    }
    if(button(foot.end(386).left(123),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    bool pause=rebind&&transport.playing();
    if(button(foot.end(250),ic::Check,pause?tr("Остановить и применить","Stop and apply"):tr("Применить","Apply"),warning.empty()?Primary:Disabled)||
        (live&&warning.empty()&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Enter,false)))applyMidiOut();
}
}
