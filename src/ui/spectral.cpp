#include "studio.hpp"
#include "audio/spectral.hpp"
#include "shade.hpp"

namespace ml::ui {
namespace sp=ml::spectral;
void Studio::spectralPanel(R r,Slot& m){
    auto& p=m.p;
    const auto& d=device(m.type);
    const auto& view=meters.spectral;
    int mode=clamp(int(p[sp::Mode]),0,int(sp::Count)-1);
    auto color=mode==sp::Lift?dots[3]:mode==sp::Unmask?dots[5]:pal.mint;
    bool small=r.w<725;
    float x=0;
    auto take=[&](float w){auto b=r.sub(x,0,w,25);x+=w+5;return b;};
    auto bind=[&](R b,int i){
        if(context(b)){if(shift)quickMacro(m.id,i);else setAutomation(bus().id,{Target::Parameter,m.id,i});}
    };
    auto choose=[&](R b,int param,const vector<string>& labels,const char* help){
        int index=clamp(int(p[param]),0,int(labels.size())-1);
        if(select(b,labels[index],help,param==sp::Mode?color:pal.text))
            options(b,labels,index,[this,param](int value){
                if(auto* slot=effect();slot&&slot->type==Fx::Spectral){rememberChange(slot->name());slot->p[param]=float(value);}
            },param==sp::Mode?205:150);
        bind(b,param);
    };
    vector<string> names;
    for(int i=0;i<sp::Count;++i)names.emplace_back(sp::title(i));
    choose(take(small?155:178),sp::Mode,names,sp::description(mode));
    names.clear();
    for(int i=0;i<5;++i)names.emplace_back(channelName(i));
    choose(take(small?82:101),sp::Channel,names,tr("Обрабатываемые каналы","Channels to process"));
    auto size=take(small?96:113);
    if(select(size,fmt("FFT %d",m.resolution),tr("Разрешение и задержка. При большом окне соседние низкие частоты различаются лучше.",
                                                "Resolution and latency. A longer window resolves low frequencies more precisely."))){
        Choices rows;
        for(int n:sp::sizes)rows.emplace_back(fmt("%d   ·   %.1f Hz",n,double(doc.rate)/n),[this,n]{
            if(auto* e=effect();e&&e->type==Fx::Spectral){
                rememberChange(e->name());e->resolution=n;meters.spectral={};
            }
        },nullptr,fmt(tr("%.1f мс","%.1f ms"),n*1000./doc.rate),m.resolution==n);
        pop(std::move(rows),size,245);
    }
    auto presets=take(small?32:104);
    if(button(presets,ic::SlidersHorizontal,small?"":tr("Пресеты","Presets"),Fill,tr("Исходные настройки обработки","Starting points"))){
        Choices rows;
        for(int i=0;i<sp::presets;++i)rows.emplace_back(sp::presetName(i),[this,i]{
            if(auto* e=effect();e&&e->type==Fx::Spectral){
                rememberChange(e->name());spectral::preset(*e,i);spectralPage=0;
            }
        },nullptr,i==3||i==4?"SC":"");
        pop(std::move(rows),presets,240);
    }
    if(icon(take(28),meters.frozen?ic::Play:ic::Pause,tr("Приостановить график","Freeze display"),meters.frozen))
        meters.frozen=!meters.frozen;
    auto w=std::min(106.f,(r.w-x-5)*.5f);
    x=r.w-2*w-5;
    for(int j=0;j<2;++j){
        auto label=j?tr("Детектор","Detector"):tr("Динамика","Dynamics");
        if(button(take(w),nullptr,label,spectralPage==j?Active:Fill,{},12.6f))spectralPage=j;
    }
    float h=clamp(r.h*.32f,58.f,103.f);
    auto chart=r.sub(0,32,r.w,std::max(32.f,r.h-38-h));
    box(chart,pal.graph,6);outline(chart,pal.line,6);
    auto knobs=r.foot(h);
    const int indices[][7]={{sp::Depth,sp::Threshold,sp::Range,sp::Attack,sp::Release,sp::Low,sp::High},
                            {sp::Precision,sp::Tilt,sp::Contrast,sp::FocusHz,sp::FocusGain,sp::FocusQ,sp::Link}};
    float span=std::min(152.f,knobs.w/7);
    for(int i=0;i<7;++i){
        auto arg=indices[spectralPage][i];
        auto b=knobs.sub((knobs.w-7*span)*.5f+span*i,0,span-2,h);
        auto tint=arg==sp::FocusGain||arg==sp::FocusQ||arg==sp::FocusHz||arg==sp::Threshold?pal.gold:color;
        string label=arg==sp::Tilt?fmt("%+.1f dB/oct",p[arg]):"";
        knob(b,p[arg],d.args[arg],tint,true,label);
        mappedIndicator(b,m,arg);bind(b,arg);
    }
    if(chart.h<48)return;
    clip(chart);
    auto top=chart.pad(10,2).top(18);
    bool tall=chart.h>=99;
    bool missing=mode==sp::Unmask&&!m.sidechain;
    if(tall){
        float left=0;
        auto legend=[&](const char* title,C ink){
            circ(top.x+left+4,top.cy(),2.7f,ink);
            float widthHere=width(title,12,Strong);
            text(top.sub(left+13,0,widthHere+5,18),title,12,pal.muted,Strong);
            left+=widthHere+34;
        };
        if(missing){
            glyph(top.left(22),ic::TriangleAlert,pal.gold,14);
            text(top.sub(24,0,top.w-130,top.h),tr("Выберите дорожку в Sidechain","Choose a sidechain track"),13,pal.gold,Strong);
        }else{
            legend(tr("Вход","Input"),pal.accent);legend(tr("Порог","Threshold"),pal.gold);
            legend(tr("Изменение","Gain change"),color);
            if(m.sidechain)legend("Sidechain",dots[7]);
            auto label=std::abs(view.peak)>.05f?hz(view.frequency)+fmt("   %+.1f dB",view.peak):
                fmt(tr("Задержка %.1f мс","Latency %.1f ms"),1000.*m.resolution/doc.rate);
            text(top.end(std::min(210.f,top.w-left+15)),label,12.4f,color,Mono,Right);
        }
    }
    float inset=tall?26:7;
    R g=chart.sub(37,inset,chart.w-82,chart.h-inset-19);
    auto hzX=[&](float hz){return g.x+g.w*clamp(HistoryMeter::x(hz),0.f,1.f);};
    auto dbY=[&](float db){return g.y+g.h*clamp(-db/96,0.f,1.f);};
    auto threshold=[&](float f){
        float distance=std::log2(f/p[sp::FocusHz])*1.6f*p[sp::FocusQ];
        return p[sp::Threshold]-p[sp::Tilt]*std::log2(f/1000.f)-p[sp::FocusGain]/(1+distance*distance);
    };
    for(int i=0;i<=4;++i){
        auto y=dbY(-24.f*i);
        line(g.x,y,g.right(),y,alpha(pal.border,106));
        if(g.h>=72||!(i&1))text({chart.x,y-8,30,16},std::to_string(-24*i),11.1f,pal.faint,Mono,Right);
    }
    bool boost=mode==sp::Lift;
    float grScale=std::max(2.f,p[sp::Range])*1.26f;
    for(int i=0;i<=(g.h>106?4:2);++i){
        float db=std::max(2.f,p[sp::Range])*i/(g.h>106?4.f:2.f);
        float y=g.y+g.h*(boost?1-db/grScale:db/grScale);
        auto label=i?fmt("%+.1f",boost?db:-db):"0";
        text({g.right()+4,y-8,39,16},label,11,alpha(color,202),Mono);
    }
    for(int f:{20,50,100,200,500,1000,2000,5000,10000,20000}){
        auto x=hzX(float(f));
        line(x,g.y,x,g.bottom(),alpha(pal.border,110));
        text({x-21,g.bottom()+1,42,16},f<1000?std::to_string(f):fmt("%dk",f/1000),11,pal.muted,Mono,Center);
    }
    clip(g);
    drawSpectrum(g,meters.a,alpha(pal.accent,165),-96,0,true);
    constexpr int n=SpectralTrace::bins;
    std::array<V,n> curve,key,sensitivity;
    float zero=boost?g.bottom():g.y;
    for(int i=0;i<n;++i){
        auto j=std::max(0,i-1),k=std::min(n-1,i+1);
        auto amount=(view.gain[j]+3*view.gain[i]+view.gain[k])*.2f;
        float t=float(i)/(n-1),v=grScale;
        float x=g.x+t*g.w;
        curve[i]={x,zero-g.h*amount/v};
        key[i]={x,dbY(toDb(view.key[i]))};
        sensitivity[i]={x,dbY(threshold(HistoryMeter::freq(t)))};
    }
    if(view.external&&m.sidechain)dl->AddPolyline(key.data(),n,alpha(dots[7],201),0,1.35f);
    shade(dl,curve.data(),n,zero,alpha(color,120),alpha(color,21));
    dl->AddPolyline(curve.data(),n,color,0,1.9f);
    for(int i=0;i<n-2;i+=3)line(sensitivity[i].x,sensitivity[i].y,sensitivity[i+2].x,sensitivity[i+2].y,alpha(pal.gold,183),1.25f);
    auto lo=hzX(std::min(p[sp::Low],p[sp::High])),hi=hzX(std::max(p[sp::Low],p[sp::High]));
    box(g.left(lo-g.x),alpha(pal.graph,147));box(g.end(g.right()-hi),alpha(pal.graph,147));
    unclip();
    if(!tall&&missing)text(g,tr("Выберите дорожку в Sidechain","Choose a sidechain track"),13,pal.gold,Strong,Center);
    for(float x:{lo,hi}){
        line(x,g.y,x,g.bottom(),alpha(color,171),1.25f);
        box({x-2.2f,g.cy()-7,4.4f,14},color,2);
    }
    auto fx=hzX(p[sp::FocusHz]),fy=dbY(threshold(p[sp::FocusHz]));
    circ(fx,fy,7,pal.graph);circ(fx,fy,5.7f,pal.gold,1.6f);circ(fx,fy,2,pal.gold);
    auto zone=g.pad(-6,-3);
    int which=std::abs(mouse.x-hzX(p[sp::Low]))<7?sp::Low:std::abs(mouse.x-hzX(p[sp::High]))<7?sp::High:sp::FocusHz;
    auto id=controlId(g,m.id);
    bool moving=active(id)&&live&&down;
    if(hit(zone)&&!alt){
        rememberChange(m.name());startDrag(id,float(which));moving=true;
    }
    if(moving){
        which=int(drag.value);
        auto f=std::round(HistoryMeter::freq(g.nx(mouse.x)));
        if(which==sp::Low)p[which]=std::min(f,std::max(20.f,p[sp::High]-1));
        else if(which==sp::High)p[which]=std::max(f,std::min(20000.f,p[sp::Low]+1));
        else{
            p[sp::FocusHz]=clamp(f,20.f,20000.f);
            auto value=p[sp::Threshold]-p[sp::Tilt]*std::log2(p[sp::FocusHz]/1000.f)+g.ny(mouse.y)*96;
            p[sp::FocusGain]=clamp(std::round(value*10)*.1f,-18.f,18.f);
        }
        updateProject();
    }
    if(hot(zone)||moving){
        pointer(which==sp::FocusHz?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_ResizeEW);
        hint(zone,tr("Края задают диапазон. Точка смещает фокус. Колесо меняет Q, Alt с кнопкой мыши слушает полосу.",
                     "Drag edges for range or move the focus dot. Wheel adjusts Q. Alt-drag to audition a band."));
        auto t=g.nx(mouse.x),f=HistoryMeter::freq(t);
        if(alt&&down&&!moving){auditionHz=f;auditionQ=p[sp::FocusQ];}
        if(wheel&&!alt){
            modify(zone,p[sp::FocusQ],d.args[sp::FocusQ],true,controlId(zone,m.id),false);
        }
        line(mouse.x,g.y,mouse.x,g.bottom(),alpha(pal.ink,103));
        auto label=hz(f)+fmt("   %+.2f dB",view.gain[clamp(int(t*(n-1)+.5f),0,n-1)]);
        if(moving&&which==sp::FocusHz)label=hz(f)+fmt("   %+.1f dB   Q %.2f",p[sp::FocusGain],p[sp::FocusQ]);
        auto widthHere=width(label,12,Mono)+16;
        R tip{clamp(mouse.x-widthHere*.5f,g.x,g.right()-widthHere),mouse.y<g.cy()?g.bottom()-24:g.y+3,widthHere,21};
        box(tip,pal.base,4);outline(tip,pal.border,4);text(tip,label,12,pal.text,Mono,Center);
    }
    unclip();
}
}
