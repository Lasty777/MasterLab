#include "studio.hpp"
namespace ml::ui {
void Studio::openTakes(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    auto* t=track();
    if(!t||t->frozen){message(tr("Выберите дорожку для монтажа","Select an unfrozen track to comp"));return;}
    if(t->takes.empty()&&(!current()||current()->sessionOnly)){
        message(tr("Выберите клип или запишите несколько дублей","Select a clip or record some takes first"));return;
    }
    if(transport.playing())pause();
    takes={};takes.snap=prefs.snap;
    if(!t->takes.empty()){
        int i=int(t->takes.size())-1;
        if(current())for(int k=0;k<int(t->takes.size());++k)
            if(t->takes[k].name==current()->name&&std::abs(t->takes[k].start-current()->start)<.00001)i=k;
        takes.selected=i;takes.scroll=std::max(0,i-3);
    }
    const auto& c=t->takes.empty()?*current():t->takes[takes.selected];
    takes.from=1.e10;takes.to=0;
    for(const auto& item:t->takes){
        takes.from=std::min(takes.from,item.start);takes.to=std::max(takes.to,item.end());
    }
    takes.a=c.start;takes.b=c.end();
    if(edit.range()&&edit.a<c.end()&&edit.b>c.start){
        takes.a=std::max(c.start,edit.a);takes.b=std::min(c.end(),edit.b);
    }
    takes.from=std::min(takes.from,c.start);takes.to=std::max(takes.to,c.end());
    show(Window::Takes);
}
void Studio::listenTake(int index){
    auto* t=track();auto& d=takes;
    bool same=cuePlay&&d.listen==index;
    if(cuePlay)stopCue();
    d.listen=-2;
    if(same||index==-2||!t||index>=int(t->takes.size()))return;
    auto test=doc;
    linked::audition(test,t->id,index,d.mix);
    test.master.mute=false;
    for(auto& g:test.groups)g.solo=g.mute=false;
    for(auto& c:test.tracks)c.solo=false;
    test.loop=true;test.loopStart=d.a;test.loopEnd=d.b;
    if(test.loopEnd-test.loopStart<.012||test.duration()<=d.a)return;
    Monitor listen;listen.gainDb=monitor.gainDb;listen.dim=monitor.dim;listen.mute=monitor.mute;
    transport.publish(test,listen);
    pauseAt=edit.cursor;cuePlay=graphDirty=true;d.listen=index;
    transport.play(d.a);
}
void Studio::takesPanel(R r){
    auto* t=track();
    if(!t){close();return;}
    auto& d=takes;
    auto count=int(t->takes.size());
    d.selected=clamp(d.selected,0,std::max(0,count-1));
    if(!cuePlay)d.listen=-2;
    auto* sel=count?&t->takes[d.selected]:nullptr;
    auto selectPass=[&](int i,bool whole){
        bool listening=d.listen!=-2;
        if(listening)listenTake(-2);
        d.selected=i;sel=&t->takes[i];
        if(whole||d.b<=sel->start||d.a>=sel->end()){
            d.a=sel->start;d.b=sel->end();
        }else{d.a=std::max(d.a,sel->start);d.b=std::min(d.b,sel->end());}
        if(listening)listenTake(i);
    };
    bool apply=false;
    if(live&&!nextFocus){
        auto pressed=[](ImGuiKey key){return ImGui::IsKeyPressed(key,false);};
        if(ctrl&&pressed(ImGuiKey_Z)){close();undo(shift);return;}
        if(sel&&pressed(ImGuiKey_DownArrow)){selectPass(std::min(count-1,d.selected+1),false);d.scroll=std::max(d.scroll,d.selected-3);}
        if(sel&&pressed(ImGuiKey_UpArrow)){selectPass(std::max(0,d.selected-1),false);d.scroll=std::min(d.scroll,d.selected);}
        if(sel&&pressed(ImGuiKey_Space))listenTake(shift?-1:d.selected);
        if(pressed(ImGuiKey_Enter))apply=true;
    }
    auto nav=r.top(32);
    glyph(nav.left(24),ic::AudioLines,colors[t->color%8],19);
    auto* linkedTakes=linked::group(doc,t->id,linked::Scope::Takes);
    text(nav.sub(32,0,linkedTakes?141:196,32),t->name,15,pal.ink,Strong);
    if(linkedTakes){
        auto badge=nav.sub(179,0,45,32);
        glyph(badge.left(21),ic::Link2,pal.mint,16);
        text(badge.end(22),std::to_string(linkedTakes->tracks.size()),13,pal.mint,Mono);
        hint(badge,linkedTakes->name+tr(" · Общее прослушивание и монтаж дублей"," · Linked take audition and editing"));
    }
    if(toggle(nav.sub(233,0,132,32),tr("В миксе","In context"),d.mix)&&d.listen!=-2){
        int current=d.listen;listenTake(-2);listenTake(current);
    }
    toggle(nav.sub(386,0,118,32),tr("Сетка","Snap"),d.snap);
    if(button(nav.end(376).left(160),ic::Plus,tr("Клип в дубли","Store clip"),current()&&!current()->sessionOnly&&count<int(takeLimit)?Fill:Disabled)){
        listenTake(-2);
        rememberChange(tr("Сохранить дубль","Store take"));
        linked::storeTake(doc,t->id,current()->id);
        d.from=std::min(d.from,current()->start);d.to=std::max(d.to,current()->end());
        selectPass(count,true);d.scroll=std::max(0,count-3);return;
    }
    if(button(nav.end(207).left(98),ic::ZoomIn,tr("Ближе","Zoom"),d.b-d.a>.005?Fill:Disabled)){
        d.from=d.a;d.to=d.b;
    }
    if(button(nav.end(91),ic::Maximize2,tr("Все","Fit"),Fill)){
        d.from=d.a;d.to=d.b;
        for(auto& item:t->takes){d.from=std::min(d.from,item.start);d.to=std::max(d.to,item.end());}
    }
    const float labelW=174;
    R meter=r.sub(labelW,42,r.w-labelW-14,24);
    auto length=std::max(.0001,d.to-d.from);
    auto X=[&](double v){return meter.x+meter.w*float((v-d.from)/length);};
    auto at=[&]{
        double value=d.from+meter.nx(mouse.x)*length;
        if(d.snap&&!alt)value=doc.snapTime(value,grid/4.);
        return clamp(value,d.from,d.to);
    };
    auto paint=[&](R row,const Clip& clip,C col){
        if(clip.end()<d.from||clip.start>d.to)return;
        float x=X(clip.start),end=X(clip.end());
        R wave{x,row.y+2,std::max(1.f,end-x),row.h-4};
        box(wave,blend(pal.graph,col,.13f),3);
        if(clip.midi){
            int lo=127,hi=0;
            for(auto& n:clip.notes){lo=std::min(lo,n.key);hi=std::max(hi,n.key);}
            auto dy=(wave.h-6)/std::max(5,hi-lo+1);
            for(auto& n:clip.notes){
                auto a=doc.advance(clip.start,n.beat),b=doc.advance(clip.start,n.beat+n.length);
                if(b<d.from||a>d.to)continue;
                box({X(a),wave.y+3+dy*(hi-n.key),std::max(1.f,X(b)-X(a)-1),clamp(dy-.5f,1.5f,4.f)},col,1);
            }
        }else waveform(wave,clip,col,true);
        line(x,wave.y+2,x,wave.bottom()-2,alpha(col,200),1.4f);
    };
    double unit=60./doc.tempoAt(d.from);
    while(length/unit>11)unit*=2;
    while(length/unit<4)unit*=.5;
    for(double p=std::ceil(d.from/unit)*unit;p<d.to;p+=unit){
        auto x=X(p);
        if(x<meter.right()-70)text({x+3,meter.y,99,23},timecode(p),11.5f,pal.muted,Mono);
        line(x,meter.bottom()-6,x,meter.bottom(),pal.line);
    }
    auto row=[&](int i,R rect){
        bool result=i<0,active=!result&&i==d.selected;
        C col=result?pal.mint:colors[(i+2)%8];
        auto data=rect.sub(labelW,0,meter.w,rect.h);
        box(rect,active?blend(pal.graph,col,.12f):pal.graph,5);
        auto action=rect.sub(8,rect.h*.5f-15,30,30);
        auto item=result?nullptr:&t->takes[i];
        if(icon(action,d.listen==i?ic::Square:ic::Play,tr("Слушать","Audition"),d.listen==i,col,16)){
            if(!result&&!active){listenTake(-2);selectPass(i,false);}
            listenTake(i);
        }
        auto label=rect.sub(46,0,labelW-51,rect.h);
        text(label,result?tr("Монтаж","Comp"):item->name,13,result||active?col:pal.text,Strong);
        if(!result){
            hint(label,item->name);
            if(hit(label))selectPass(i,true);
        }
        clip(data);
        if(result){
            for(auto& c:t->clips)if(!c.sessionOnly&&!c.muted)paint(data,c,col);
        }else paint(data,*item,col);
        for(double p=std::ceil(d.from/unit)*unit;p<d.to;p+=unit)line(X(p),data.y,X(p),data.bottom(),alpha(pal.text,24));
        if((result||active)&&d.b>d.a){
            auto a=X(d.a),b=X(d.b);
            box({a,data.y,b-a,data.h},alpha(col,result?19:45));
            line(a,data.y,a,data.bottom(),col,1.5f);line(b,data.y,b,data.bottom(),col,1.5f);
        }
        if(d.listen==i&&cuePlay){
            float head=X(transport.position());line(head,data.y,head,data.bottom(),pal.ink,1.7f);
        }
        unclip();
        if(!result&&hit(data)){
            listenTake(-2);selectPass(i,true);
            d.drag=!dbl;d.anchor=clamp(at(),item->start,item->end());
        }
        if(!result&&context(data)){selectPass(i,true);}
        if(active)outline(rect,alpha(col,160),5);
    };
    row(-1,r.sub(0,68,r.w-14,63));
    R list=r.sub(0,140,r.w,r.h-252);
    int visible=4;
    scroll(list,d.scroll,count,visible);
    d.scroll=clamp(d.scroll,0,std::max(0,count-visible));
    float h=list.h/visible;
    for(int i=0;i<visible&&i+d.scroll<count;++i)row(i+d.scroll,list.sub(0,h*i,list.w-14,h-4));
    if(!sel)text(list,tr("Добавьте выбранный клип в дубли или запишите несколько проходов в цикле.","Store a clip as a take or record a loop with multiple passes."),14,pal.muted,Regular,Center);
    if(d.drag&&sel){
        auto b=clamp(at(),sel->start,sel->end());
        if(std::abs(b-d.anchor)>.0001){
            d.a=std::min(b,d.anchor);d.b=std::max(b,d.anchor);
        }
        if(!down)d.drag=false;
    }
    auto tools=r.foot(104).top(31);
    text(tools.left(232),timecode(d.a)+"   —   "+timecode(d.b),13,pal.ink,Mono);
    text(tools.sub(262,0,100,31),tr("Кроссфейд","Crossfade"),13,pal.muted);
    field(tools.sub(362,0,114,31),d.crossfade,valueParam("ms",0,100,5,.5f,Unit::Ms),false,{},pal.gold,false);
    text(tools.end(356).left(164),fmt(tr("Дубль   %d / %d","Take   %d / %d"),count?d.selected+1:0,count),13,pal.text,Mono,Right);
    if(button(tools.end(167),ic::Trash2,tr("Убрать дубль","Remove take"),sel?Fill:Disabled)){
        listenTake(-2);
        rememberChange(tr("Удаление дубля","Delete take"));linked::discardTake(doc,t->id,d.selected);
        if(!t->takes.empty())selectPass(std::min(int(t->takes.size())-1,d.selected),true);
        return;
    }
    auto foot=r.foot(48);
    paragraph(foot.left(r.w-340),tr("Выделите фразу мышью. ↑ и ↓ меняют дубль, Пробел включает прослушивание. Shift + Пробел — текущий монтаж.",
        "Drag across a phrase. ↑ and ↓ switch takes. Space auditions a take. Shift + Space plays the comp."),13,pal.muted);
    if(button(foot.end(332).left(119).pad(0,6),ic::Check,tr("Готово","Done"),Fill)){close();return;}
    bool ready=sel&&(sel->src||sel->midi)&&d.b-d.a>minSpan;
    apply|=button(foot.end(201).pad(0,6),ic::ArrowUpToLine,tr("В монтаж    Enter","Promote    Enter"),ready?Primary:Disabled);
    if(apply&&ready){
        listenTake(-2);
        rememberChange(tr("Монтаж дублей","Promote take selection"));
        if(auto id=linked::promote(doc,t->id,d.selected,d.a,d.b,d.crossfade*.001)){
            edit.clip=id;edit.a=d.a;edit.b=d.b;
        }
    }
}
}
