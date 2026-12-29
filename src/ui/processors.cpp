#include "studio.hpp"
namespace ml::ui {
void Studio::dynamicCurve(R r,Slot& m){
    auto* p=m.p.data();
    if(r.w>544&&r.h>94){
        auto panel=r.end(std::min(r.w*.4f,416.f));r=r.left(r.w-panel.w-7);
        box(panel,pal.graph,6);
        auto top=panel.top(25).pad(11,0);
        text(top.left(82),tr("До / после","In / out"),12,pal.muted,Strong);
        text(top.end(top.w-84),fmt("%s  /  %s",level(toDb(meters.live.pre)).c_str(),level(toDb(meters.live.post)).c_str()),12.5f,pal.mint,Mono,Right);
        R g=panel.sub(9,30,panel.w-18,panel.h-54);
        const int n=int(meters.levels.size());
        for(float gain:{-12.f,-24.f,-36.f,-48.f}){
            float y=g.y-gain*g.h/60;
            line(g.x,y,g.right(),y,pal.line);
        }
        for(int i=0;i<n;++i){
            auto& d=meters.levels[(meters.nextLevel+i)%n];
            float x=g.x+g.w*i/n,w=std::max(1.f,g.w/n);
            auto draw=[&](float v,C c){
                if(v<.001f)return;
                float h=g.h*clamp(1+toDb(v)/60,0.f,1.f);
                box({x,g.bottom()-h,w,h},c);
            };
            draw(d.pre,alpha(pal.accent,150));draw(d.post,alpha(pal.mint,151));
            if(d.gr>.02f)box({x,g.y,w,g.h*clamp(d.gr/24,0.f,1.f)},alpha(pal.gold,161));
        }
        auto bottom=panel.foot(23).pad(10,0);
        text(bottom.left(88),"6.4 s",11.5f,pal.muted,Mono);
        if(m.type==Fx::Limiter||m.type==Fx::Comp||m.type==Fx::Gate)
            text(bottom.end(bottom.w-88),fmt("GR  %.1f dB",-meters.live.gr),12,pal.gold,Mono,Right);
        if(hot(g)){
            auto i=clamp(int(g.nx(mouse.x)*n),0,n-1);
            auto& d=meters.levels[(meters.nextLevel+i)%n];
            line(mouse.x,g.y,mouse.x,g.bottom(),pal.ink);
            hint(g,fmt("−%.2f s     %s / %s dB     GR %.1f dB",(n-i)*.025,level(toDb(d.pre)).c_str(),level(toDb(d.post)).c_str(),-d.gr));
        }
    }
    box(r,pal.graph,6);
    auto grid=r.pad(34,12);
    auto x=[&](float v){return grid.x+grid.w*(1+v/60);};
    auto y=[&](float v){return grid.y-grid.h*v/60;};
    for(float level:{-60,-48,-36,-24,-12,0}){
        float px=x(level),py=y(level);
        line(px,grid.y,px,grid.bottom(),pal.line);
        line(grid.x,py,grid.right(),py,pal.line);
        text({grid.x-31,py-8,25,16},fmt("%.0f",level),11.5f,pal.muted,Mono,Right);
    }
    line(grid.x,grid.bottom(),grid.right(),grid.y,pal.border);
    auto transfer=[&](float input){
        switch(m.type){
            case Fx::Comp:return input+transferDb(input,p[0],p[1],p[4])+p[5];
            case Fx::Gate:return input+(input<p[0]?p[1]:0);
            case Fx::Limiter:return std::min(p[1],input+p[0]);
            case Fx::Clipper:{
                float v=toGain(input+p[0]-p[1]),edge=p[2]*.01f,k=1-edge;
                auto out=v<=k?v:edge<.001f?1.f:k+edge*std::tanh((v-k)/edge);
                return toDb(out)+p[1];
            }
            case Fx::Saturate:{
                float bias=p[1]*.005f;
                return toDb(std::tanh(toGain(input+p[0])+bias)-std::tanh(bias))+p[2];
            }
            default:return input;
        }
    };
    clip(grid.inset(-3));
    std::array<V,321> data;
    for(int i=0;i<321;++i){
        float db=-60+60*i/320.f;data[i]={x(db),y(transfer(db))};
    }
    dl->AddPolyline(data.data(),int(data.size()),alpha(pal.accent,35),0,6);
    dl->AddPolyline(data.data(),int(data.size()),pal.accent,0,2.1f);
    if(m.type==Fx::Comp||m.type==Fx::Gate){
        float px=x(p[0]);line(px,grid.y,px,grid.bottom(),pal.gold);
        circ(px,y(transfer(p[0])),5,pal.gold);
        if(hot(grid))pointer(ImGuiMouseCursor_ResizeEW);
        if(hit(grid)){rememberChange(m.name());startDrag(712,p[0]);}
        if(active(712)&&down){p[0]=std::round(600*(grid.nx(mouse.x)-1))*.1f;updateProject();}
    }
    if(meters.live.pre>.001f){
        float v=clamp(toDb(meters.live.pre),-60.f,0.f);
        float out=clamp(toDb(meters.live.post),-60.f,0.f);
        line(x(v),grid.bottom(),x(v),y(out),alpha(pal.mint,133));
        line(grid.x,y(out),x(v),y(out),alpha(pal.mint,125));
        circ(x(v),y(out),7,alpha(pal.mint,48));circ(x(v),y(out),4,pal.mint);
    }
    unclip();
    if(hot(grid)){
        float v=(grid.nx(mouse.x)-1)*60;
        auto label=dbText(v)+"  →  "+dbText(transfer(v));
        auto tip=grid.sub(10,4,201,23);
        box(tip,pal.head,5);text(tip,label,12.5f,pal.text,Mono,Center);
    }else text(grid.sub(13,2,grid.w-28,20),tr("Вход / выход · дБ","Input / output · dB"),12,pal.muted,Strong);
}
void Studio::processor(R r,Slot& m){
    auto& d=device(m.type);
    int n=int(d.args.size());
    if(!n)return;
    const bool tall=r.h>=311;
    bool multiband=m.type==Fx::Multiband;
    int rows=multiband&&r.w<1110?2:1,cols=(n+rows-1)/rows;
    float h=clamp(r.h*(rows==2?.295f:.34f),65.f,106.f);
    float chartH=r.h-h*rows-10;
    auto chart=r.top(chartH);
    if(chartH>62){
        switch(m.type){
            case Fx::Comp:case Fx::Gate:case Fx::Saturate:case Fx::Clipper:case Fx::Limiter:dynamicCurve(chart,m);break;
            case Fx::Rotate:case Fx::Stereo:case Fx::Imager:case Fx::Bass:case Fx::Utility:{
                auto left=chart.left(std::min(chart.w*.33f,chart.h*1.6f));
                scope(left,true);spectrum(chart.end(chart.w-left.w-8));
            }break;
            default:spectrum(chart,&m);
        }
    }else h=r.h/rows;
    auto controls=r.foot(h*rows);
    float w=std::min(tall?164.f:132.f,(controls.w-5)/cols);
    float start=controls.cx()-cols*w*.5f;
    for(int i=0;i<n;++i){
        auto& param=d.args[i];
        R b{start+(i%cols)*w,controls.y+h*(i/cols),w,h};
        string display;
        if(m.type==Fx::Rotate&&i==3)display=channelName(int(m.p[3]));
        if(multiband&&i==11){
            const char* names[]={tr("Всё","All"),tr("Низ","Low"),tr("Середина","Mid"),tr("Верх","High")};display=names[clamp(int(m.p[i]),0,3)];
        }
        C tint=i<2?pal.accent:pal.mint;
        if(multiband&&i>=2&&i<=4)tint=dots[i];
        knob(b.pad(3,0),m.p[i],param,tint,true,display);mappedIndicator(b,m,i);
        if(context(b)&&!(m.type==Fx::Limiter&&i==3)){
            if(shift)quickMacro(m.id,i);else setAutomation(bus().id,{Target::Parameter,m.id,i});
        }
    }
}
}
