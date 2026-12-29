#include "control_state.hpp"
namespace ml::ui {
using ctl::J;
void Studio::ControlState::commit(ctl::Outcome& data,const string& label){
    if(data.pending&&!data.pending->intact())throw ctl::Fault("Generated media changed. Prepare another mix.","conflict");
    bool fitFirst=s.doc.tracks.empty();
    if(s.transport.playing()&&(!s.monitor.session.empty()||!data.project->sameTiming(s.doc)))s.pause();
    s.rememberChange(label);
    s.doc=std::move(*data.project);
    data.commit();
    s.normalizeSelection();s.waves.clear();s.miniatures.clear();
    s.refreshParams=true;s.envelopes.clear();s.pluginChanges.clear();
    s.selectedNotes.clear();s.selectedNote=0;
    if(auto [t,c]=s.doc.find(s.edit.clip);t&&c)s.edit.track=t->id;
    if(!s.edit.track&&!s.doc.tracks.empty())s.edit.track=s.doc.tracks.front().id;
    if(!s.current()&&(s.tabId==Tab::Piano||s.tabId==Tab::Steps||s.tabId==Tab::Clip))s.tabId=Tab::Devices;
    if(s.monitor.armed){
        auto* armed=s.doc.track(s.monitor.armed);
        if(!armed||armed->frozen)s.monitor.armed=0;
    }
    s.syncReference();
    if(fitFirst)s.fit();
    SDL_SetWindowTitle(s.window,(s.doc.title+" — MasterLab").c_str());
}

void Studio::ControlState::stopReview(){
    if(draft.listening&&s.cuePlay){
        draft.head=std::max(0.,s.transport.position());
        s.stopCue();
    }
    draft.listening=false;
}
void Studio::ControlState::resetReview(){
    stopReview();
    draft={};
}
void Studio::ControlState::preview(){
    auto& d=draft;
    if(!d.outcome||!d.outcome->draft)return;
    auto& v=*d.outcome->draft;
    if(s.recording())throw Error(tr("Сначала завершите запись","End recording first"));
    if(s.transport.playing()&&(!d.listening||!s.cuePlay))s.pause();
    Project test;test.rate=v.before->rate;test.master.fx.clear();test.loop=true;
    auto& lane=test.addTrack("A");
    auto& clip=lane.clips.emplace_back(Clip::audio(v.before));
    clip.fadeIn=clip.fadeOut=0;
    test.ref().src=v.after;test.loopEnd=clip.duration;
    if(d.match&&v.a.wet.valid()&&v.b.wet.valid()){
        float delta=v.a.wet.integrated-v.b.wet.integrated;
        clip.gain=clamp(-delta,-72.f,0.f);test.ref().gain=clamp(delta,-72.f,0.f);
    }
    Monitor listen;
    listen.mode=d.mode==0?Monitor::Mode::Master:d.mode==1?Monitor::Mode::Reference:Monitor::Mode::CodecDiff;
    listen.gainDb=s.monitor.gainDb;listen.dim=s.monitor.dim;listen.mute=s.monitor.mute;listen.channel=s.monitor.channel;
    s.transport.publish(test,listen);s.graphDirty=true;
    if(!d.listening||!s.transport.playing()||!s.cuePlay){
        if(d.head>=clip.duration)d.head=0;
        s.pauseAt=s.edit.cursor;s.cuePlay=true;s.transport.play(d.head);
    }
    d.listening=s.cuePlay;
}
J Studio::ControlState::review(const J& j,bool local){
    auto id=ctl::word(j,"id",80);
    if(!draft.outcome||id!=draft.id||(!local&&draft.local))throw ctl::Fault("No matching proposal","not_found");
    auto command=ctl::word(j,"command");
    int cmd=ctl::indexOf(command,"show a b difference stop accept discard");
    if(cmd==5){
        if(draft.version!=version())throw ctl::Fault("Project changed since preview. Discard and prepare a new proposal.","conflict");
        stopReview();
        commit(*draft.outcome,draft.label);
        detail=tr("Вариант принят. Ctrl + Z для отмены","Mix applied. Ctrl + Z to undo");
        success=true;
    }else if(cmd==6){
        detail=tr("Вариант удалён. Проект не изменён","Proposal discarded. Project unchanged");
        success=true;
    }
    if(cmd>=5){
        resetReview();
        if(tab==3)tab=local?1:2;
        if(s.modal!=Window::Control||!local)s.message(detail);
    }else if(cmd==4)stopReview();
    else{
        bool match=ctl::flag(j,"match",draft.match);
        if(s.modal!=Window::Control)s.show(Window::Control);
        tab=3;
        if(cmd>0){
            draft.match=match;
            draft.mode=cmd-1;preview();
        }
    }
    log("review",cmd>=5?detail:command);
    return {{"ok",true},{"proposal",id},{"command",command},{"committed",cmd==5},{"version",version()},
        {"listening",draft.listening&&s.cuePlay}};
}
namespace {
string glance(const J& op){
    string detail;
    for(auto key:{"name","kind","mode","bus","track","clip","target"}){
        if(!op.contains(key)||!op[key].is_string())continue;
        auto text=op[key].get<string>();
        if(text.size()>14&&text.find_first_not_of("0123456789")==string::npos)continue;
        if(!detail.empty())detail+=" · ";
        detail+=text;
    }
    for(auto key:{"hz","db","volume","pan","target","ceiling","value"})if(op.contains(key)&&op[key].is_number()){
        if(!detail.empty())detail+="  ";
        detail+=fmt("%.2f",op[key].get<double>());
        if(string_view(key)=="hz")detail+=" Hz";
        if(string_view(key)=="db"||string_view(key)=="volume")detail+=" dB";
        if(string_view(key)=="target")detail+=" LUFS";
        if(string_view(key)=="ceiling")detail+=" dBTP";
    }
    return detail;
}
}
void Studio::ControlState::reviewPanel(R r){
    auto& pal=s.pal;
    auto& d=draft;
    auto run=[&](string command){
        try{review({{"command",command},{"id",d.id}},true);}
        catch(const std::exception& e){s.message(e.what(),true);}
    };
    if(!d.outcome){
        auto panel=r.top(277);s.box(panel,pal.graph,7);
        s.glyph(panel.sub(0,40,panel.w,58),ic::AudioLines,pal.accent,35);
        s.text(panel.sub(0,114,panel.w,24),tr("Сравните правки до применения","Listen before committing"),18,pal.ink,Strong,Center);
        s.text(panel.sub(0,154,panel.w,25),tr("Выделите фрагмент на шкале времени или сравните первые 30 секунд.","Select an arrangement range or compare the first 30 seconds."),14,pal.text,Regular,Center);
        s.text(panel.sub(0,181,panel.w,25),tr("В редакторе нажмите «Сравнить A/B» либо попросите ИИ подготовить вариант.","Use Review A/B in Script or have an assistant stage a proposal."),13.5f,pal.muted,Regular,Center);
        if(s.button(r.sub((r.w-258)*.5f,309,258,37),ic::Braces,tr("Перейти к сценарию","Open script"),Primary))tab=1;
        return;
    }
    auto& p=*d.outcome->draft;
    bool valid=d.version==version();
    bool playing=d.listening&&s.cuePlay;
    auto len=p.before->duration();
    if(playing)d.head=clamp(s.transport.position(),0.,len);
    auto top=r.top(25);
    s.text(top.left(320),d.label,15.2f,pal.ink,Strong);s.hint(top.left(320),d.label);
    s.text(top.end(267),timecode(p.span.start)+"  –  "+timecode(p.span.end),12.8f,pal.muted,Mono,Right);
    auto graph=r.sub(0,34,r.w,112);
    s.box(graph,pal.graph,6);
    auto band=graph.sub(33,6,graph.w-46,100);
    int w=std::max(1,int(band.w));
    if(int(d.peaks.size())!=w){
        d.peaks.resize(w);
        auto peak=[&](const Source& v,int i){
            auto a=v.overview(i*v.count/w,(i+1)*v.count/w);
            return std::max(a.hi,-a.lo);
        };
        for(int i=0;i<w;++i)d.peaks[i]={peak(*p.before,i),peak(*p.after,i)};
    }
    auto scale=23.f/std::max({.05f,p.before->peak,p.after->peak});
    for(int lane=0;lane<2;++lane){
        C color=lane?pal.mint:pal.accent;
        auto y=band.y+25+50*lane;
        s.text({graph.x+11,y-10,20,20},lane?"B":"A",13.5f,color,Bold);
        s.line(band.x,y,band.right(),y,alpha(color,78));
        for(int i=0;i<w;++i){
            auto& item=d.peaks[i];
            float size=clamp((lane?item.r:item.l)*scale,.45f,23.f);
            s.box({band.x+i,y-size,1,size*2},alpha(color,d.mode==2||d.mode==lane?230:142));
        }
    }
    auto x=band.x+band.w*float(d.head/len);
    s.line(x,band.y,x,band.bottom(),pal.ink,1.5f);
    if(s.hot(band)){
        s.pointer(ImGuiMouseCursor_ResizeEW);
        double time=band.nx(s.mouse.x)*len;
        s.hint(band,timecode(p.span.start+time));
        s.line(s.mouse.x,band.y,s.mouse.x,band.bottom(),alpha(pal.ink,120));
        if(s.hit(band)){
            d.head=clamp(time,0.,std::max(0.,len-.01));
            if(playing)s.transport.seek(d.head);
        }
    }
    auto strip=r.sub(0,155,r.w,33);
    auto key=[&](ImGuiKey code){return s.live&&!s.nextFocus&&!s.ctrl&&!s.alt&&ImGui::IsKeyPressed(code,false);};
    if(s.button(strip.left(43),playing?ic::Pause:ic::Play,{},Primary,tr("Пробел","Space"),15)||key(ImGuiKey_Space)){
        if(playing)stopReview();else preview();
    }
    for(int i=0;i<3;++i){
        auto label=i==0?tr("A  Исходник","A  Original"):i==1?tr("B  Вариант","B  Proposal"):tr("D  Разница","D  Difference");
        C c=i==0?pal.accent:i==1?pal.mint:pal.gold;
        if(s.button(strip.sub(51+i*119,0,114,33),nullptr,label,d.mode==i?Active:Fill,{},12.6f,d.mode==i?c:pal.text)||
           key(i==0?ImGuiKey_A:i==1?ImGuiKey_B:ImGuiKey_D)){
            d.mode=i;if(d.listening)preview();
        }
    }
    if(s.toggle(strip.end(192),tr("Равная громкость","Level match"),d.match,
        tr("Приглушить более громкий вариант при прослушивании","Turn down the louder version for listening only"))&&d.listening)preview();
    auto panel=r.sub(0,200,r.w,155);
    s.box(panel.left(251),pal.graph,5);
    auto meter=panel.left(251).pad(11,7);
    auto row=[&](int i,const char* text,string left,string right,C tint=0){
        auto line=meter.sub(0,i*23,meter.w,23);
        s.text(line.left(100),text,12.4f,pal.muted,Strong);
        s.text(line.end(133).left(62),left,12.6f,i?pal.text:pal.accent,Mono,Right);
        s.text(line.end(65),right,12.6f,tint?tint:pal.mint,Mono,Right);
    };
    auto& a=p.a.wet;auto& b=p.b.wet;
    row(0,tr("Отрезок","Preview"),"A","B");
    row(1,"LUFS-I",level(a.integrated,2),level(b.integrated,2));
    row(2,"dBTP",level(a.truePeak,2),level(b.truePeak,2),b.truePeak>d.outcome->project->ceiling+.05f?pal.gold:0);
    row(3,"LRA",level(a.loudnessRange),level(b.loudnessRange));
    row(4,"RMS",level(a.rms),level(b.rms));
    row(5,tr("Коррел.","Correlation"),fmt("%+.2f",a.correlation),fmt("%+.2f",b.correlation),b.correlation<-.05?pal.red:0);
    auto list=panel.end(panel.w-264);s.box(list,pal.graph,5);
    auto head=list.pad(10,4).top(25);
    int n=int(d.ops.size());
    s.text(head.left(218),fmt(tr("Операции   %d","Operations   %d"),n),13.4f,pal.ink,Strong);
    if(s.button(head.end(109),ic::Copy,"JSON",Subtle)){
        if(SDL_SetClipboardText(ctl::encode(d.ops,2).c_str()))s.message(tr("Сценарий скопирован","Script copied"));
    }
    auto body=list.sub(10,31,list.w-17,120);
    s.scroll(body,d.scroll,n,5);
    for(int i=d.scroll;i<std::min(n,d.scroll+5);++i){
        auto cell=body.sub(0,24*(i-d.scroll),body.w-12,23);
        auto& op=d.ops[i];
        if(s.hot(cell))s.box(cell,pal.control,3);
        s.text(cell.left(155),op.at("op").get_ref<const string&>(),12.5f,pal.text,Mono);
        s.text(cell.end(cell.w-159),glance(op),12.3f,pal.muted,Regular,Right);
        if(s.hot(cell)){
            auto details=ctl::encode(op);
            s.hint(cell,s.shorten(details,576,12.5f,Regular));
        }
    }
    auto bottom=r.foot(37);
    s.text(bottom.left(272),valid?tr("Один шаг отмены · Ctrl + Z","One undo step · Ctrl + Z"):tr("Проект изменился. Обновите A/B","Project changed. Stage again."),12.8f,valid?pal.muted:pal.gold);
    if(s.button(bottom.end(340).left(147),ic::Trash2,tr("Отклонить","Discard"),Fill)){run("discard");return;}
    if(s.button(bottom.end(185),ic::Check,tr("Принять B","Apply B"),valid?Primary:Disabled))run("accept");
}
}
