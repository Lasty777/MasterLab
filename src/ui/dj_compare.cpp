#include "studio.hpp"

namespace ml::ui {
void Studio::djPick(int which){
    stopCue();dj.prepared.reset();dj.cue=0;dj.warning.clear();
    dj.choice=dj.options?clamp(which,0,int(dj.options->best.size())):0;
}
void Studio::djCompare(bool all){
    djReset();
    if(dj.set.decks.size()<2)return;
    if(!all){
        try{
            dj.options=suggestCues(dj.set,dj.pair);
            djPick(1);
        }catch(const std::exception& e){dj.warning=e.what();}
        return;
    }
    job(tr("Подбираю переходы","Finding transitions"),[this,set=dj.set](const Progress& cb)mutable->Action{
        try{
            int n=improveCues(set,true,cb);
            return [this,n,set=std::move(set)]()mutable{
                if(n){dj.undo=std::move(dj.set);dj.set=std::move(set);djPair(dj.pair);}
                dj.warning=n?fmt(tr("Обновлено переходов · %d. Ручные точки сохранены. Для отмены нажмите Ctrl + Z.",
                    "Improved %d transitions. Manual cues preserved. Ctrl + Z to undo."),n):
                    tr("Изменения не нужны. Для ручного выбора нажмите «Варианты».","No automatic changes. Use Find cues to choose another version.");
                show(Window::AutoMix);
            };
        }catch(const Cancelled&){return [this]{show(Window::AutoMix);};}
        catch(const std::exception& e){return [this,s=string(e.what())]{dj.warning=s;show(Window::AutoMix);};}
    });
}
void Studio::djOptions(R r){
    const int k=dj.pair;
    auto& set=dj.set;
    auto& options=*dj.options;
    auto& list=options.best;
    auto key=[&](ImGuiKey code){return live&&!nextFocus&&!ctrl&&ImGui::IsKeyPressed(code,false);};
    auto row=[&](int i)->const DJCue&{return i?list.at(i-1):options.current;};
    if(key(ImGuiKey_UpArrow))djPick(dj.choice-1);
    if(key(ImGuiKey_DownArrow))djPick(dj.choice+1);
    for(int i=0;i<=int(list.size());++i)if(key(ImGuiKey(ImGuiKey_0+i)))djPick(i);
    auto top=r.top(31);
    if(button(top.left(143),ic::ArrowLeft,tr("К переходу","Back to mix"),Fill,"Esc")||key(ImGuiKey_V)){djReset();return;}
    glyph(top.sub(161,0,26,31),ic::ScanSearch,pal.mint,18);
    text(top.sub(194,0,282,31),tr("Выбор точек перехода","Find mix points"),15,pal.ink,Strong);
    text(top.end(438),fmt(tr("Пара %02d    ·    Проверено сочетаний  %d","Pair %02d    ·    %d combinations checked"),k+1,options.scanned),12,pal.muted,Strong,Right);
    auto p=set.plan(k);
    auto& q=row(dj.choice);
    p.a=q.out;p.b=q.in;p.swap=clamp(q.cross*.01f,.001f,.999f);
    // Keep an identical time scale while auditioning. Editing is done in the main view.
    auto old=live;live=false;
    djRow(r.sub(0,42,r.w,91),0,p);
    djRow(r.sub(0,138,r.w,91),1,p);
    live=old;
    auto main=r.sub(0,242,r.w,201);
    auto table=main.left(563);
    auto right=main.end(main.w-576);
    box(table,pal.graph,7);outline(table,pal.line,7);
    box(right,pal.graph,7);outline(right,pal.line,7);
    const int xs[]={12,110,220,326,407,492,557};
    const char* labels[]={tr("Вариант","Version"),tr("Выход A","Out A"),tr("Вход B","In B"),tr("Смена","Swap"),tr("Срезано","Trim"),tr("Балл","Score")};
    auto cell=[&](R bar,int j){return bar.sub(xs[j],0,xs[j+1]-xs[j]-6,bar.h);};
    for(int j=0;j<6;++j)text(cell(table.top(28),j),labels[j],11.5f,pal.muted,Strong);
    for(int i=0;i<=int(list.size());++i){
        auto& item=row(i);
        auto bar=table.sub(0,28+i*28,table.w,26);
        bool sel=i==dj.choice;
        if(sel||hot(bar))box(bar.pad(4,0),sel?alpha(pal.accent,35):pal.head,4);
        if(sel)box(bar.sub(4,4,3,18),pal.accent,1.5f);
        text(cell(bar,0),i?fmt("%d   ",i)+(i==1?tr("Лучший","Best"):""):tr("0   Текущий","0   Current"),12,sel?pal.ink:i?pal.text:pal.muted,Strong);
        text(cell(bar,1),timecode(item.out),12,pal.mint,Mono);
        text(cell(bar,2),timecode(item.in),12,pal.accent,Mono);
        text(cell(bar,3),fmt("%.1f%%",item.cross),12,pal.text,Mono);
        text(cell(bar,4),fmt("%.1f s",item.trim),12,pal.text,Mono);
        text(cell(bar,5),fmt("%.1f",item.score),12,sel?pal.ink:pal.text,Mono);
        float w=15*item.score*.01f;
        box(bar.end(27).sub(0,11,15,4),pal.control,2);
        if(w>=1)box(bar.end(27).sub(0,11,w,4),sel?pal.mint:pal.muted,2);
        if(hot(bar)){
            pointer(ImGuiMouseCursor_Hand);
            if(pressed){djPick(i);if(dbl)djPreview();return;}
        }
    }
    if(list.size()<5){
        auto blank=table.foot(28*(5-list.size())+3).pad(14,0);
        text(blank,tr("Доступно мало места. Сократите переход.","For more options, shorten the transition."),11.5f,pal.muted);
    }
    text(right.sub(13,0,218,30),tr("Прогноз уровня","Estimated level"),13,pal.ink,Strong);
    for(int i=0;i<3;++i){
        auto col=i==0?pal.mint:i==1?pal.accent:pal.ink;
        R mark=right.end(153).sub(43*i,0,51,30);
        line(mark.x,mark.cy(),mark.x+11,mark.cy(),col,2);
        text(mark.sub(15,0,34,30),i==0?"A":i==1?"B":tr("Микс","Mix"),11.5f,col,Strong);
    }
    R g=right.sub(37,34,right.w-55,95);
    auto height=[&](float d){return g.y+g.h*clamp((6.f-d)/24,0.f,1.f);};
    for(int j:{6,0,-6,-12,-18}){
        float y=height(float(j));
        text({right.x+1,y-9,28,18},j?fmt("%+d",j):"0",10.5f,pal.muted,Mono,Right);
        line(g.x,y,g.right(),y,j==0?pal.border:pal.line);
    }
    clip(g.inset(-2));
    if(p.locked)for(int bar=1;bar<p.bars;++bar){
        float x=g.x+g.w*float(p.clock(bar*p.meter)/p.duration);
        line(x,g.y,x,g.bottom(),pal.line);
    }
    auto curve=[&](auto& samples,C c,int thick){
        V last{};
        for(int i=0;i<DJCue::bins;++i){
            V next{g.x+g.w*i/(DJCue::bins-1),height(samples[i])};
            if(i){
                if(thick==1){
                    V corners[]={last,next,{next.x,g.bottom()},{last.x,g.bottom()}};
                    dl->AddConvexPolyFilled(corners,4,alpha(c,17));
                }
                dl->AddLine(last,next,c,float(thick)+.35f);
            }
            last=next;
        }
    };
    curve(q.a,pal.mint,1);curve(q.b,pal.accent,1);curve(q.mix,pal.ink,2);
    auto head=[&](float u,C c){float x=g.x+g.w*u;line(x,g.y,x,g.bottom(),c,1.5f);};
    head(p.swap,pal.gold);
    if(cuePlay&&dj.prepared)head(float((transport.position()-dj.prepared->start)/p.duration),pal.blue);
    unclip();
    if(hot(g)){
        float u=clamp((mouse.x-g.x)/g.w,0.f,1.f);
        int i=int(std::round(u*(DJCue::bins-1)));
        auto db=[&](float x){return x< -60?string("< −60"):fmt("%+.1f",x);};
        hint(g,fmt("%.2f s    A %s    B %s    %s %s dB",u*p.duration,db(q.a[i]).c_str(),db(q.b[i]).c_str(),tr("Микс","Mix"),db(q.mix[i]).c_str()));
        head(u,pal.muted);
        if(pressed&&dj.prepared){
            dj.cue=dj.prepared->start+p.duration*u;
            if(cuePlay)transport.seek(dj.cue);else djPreview();
        }
    }
    const char* scores[]={tr("Уровень","Level"),tr("Удары","Beats"),tr("Бас","Bass")};
    float points[]={q.continuity,q.rhythm,q.bass};
    for(int i=0;i<3;++i){
        R part=right.foot(57).sub(10+(right.w-18)*i/3,0,(right.w-18)/3-10,46);
        auto c=i==0?pal.mint:i==1?pal.accent:pal.gold;
        text(part.top(29),scores[i],11.5f,pal.text,Strong);
        text(part.top(29),fmt("%.0f",points[i]),12,c,Mono,Right);
        box(part.sub(0,33,part.w,4),pal.control,2);
        if(points[i]>1)box(part.sub(0,33,part.w*points[i]*.01f,4),c,2);
    }
    auto info=r.sub(0,445,r.w,32);
    text(info,dj.warning.empty()?tr("0 — текущий вариант. ↑ ↓ — выбор. Двойной щелчок — прослушать. График в дБ относительно среднего уровня треков.",
        "0 restores the current version. ↑ ↓ to select. Double-click to preview. Graph in dB relative to the average track level."):dj.warning,12,dj.warning.empty()?pal.muted:pal.gold);
    auto bottom=r.foot(37);
    if(button(bottom.left(172),cuePlay?ic::Square:ic::Play,cuePlay?tr("Стоп","Stop"):tr("Прослушать","Preview"),cuePlay?Active:Fill,tr("Пробел","Space"))||
       key(ImGuiKey_Space)){
        if(cuePlay)stopCue();else{djPreview();return;}
    }
    text(bottom.sub(191,0,329,37),fmt(tr("Длина %.2f с    ·    Разница %+.1f дБ","Length %.2f s    ·    Difference %+.1f dB"),p.duration,q.delta),12.5f,pal.text,Strong);
    if(button(bottom.end(399).left(160),ic::RotateCcw,tr("Текущий","Current"),!dj.choice?Active:Fill,"0")){djPick(0);return;}
    if((button(bottom.end(226),ic::Check,tr("Выбрать переход","Use transition"),dj.choice?Primary:Disabled,"Enter")||key(ImGuiKey_Enter))&&dj.choice){
        dj.undo=set;
        q.assign(set.links[k]);
        djReset();
    }
}
}
