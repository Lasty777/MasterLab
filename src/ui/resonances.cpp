#include "studio.hpp"
namespace ml::ui {
void Studio::placePeak(Slot& m,LocalPeak peak,float gain,int index){
    band=clamp(index,0,bands-1);
    auto* a=m.p.data()+eqStride*band;
    auto& args=device(Fx::Eq).args;
    a[0]=args[eqStride*band].safe(peak.hz);
    a[1]=args[eqStride*band+1].safe(gain);
    a[2]=args[eqStride*band+2].safe(peak.q);
    a[3]=int(FilterType::Bell);a[5]=1;
}
bool Studio::resonancePlot(R g,Slot& m){
    auto& d=peakCapture;
    constexpr Id handle=37912;
    bool held=active(handle);
    if(!held&&((!d.locked&&!(shift&&hot(g)))||alt||!meters.traceData||active(700))){
        d.seen=0;return false;
    }
    int frame=ImGui::GetFrameCount();
    if(!held&&(d.slot!=m.id||d.seen+1!=frame||d.values.empty())){
        d.values=meters.analyzer.resonances(meters.showPre?Analyzer::Pre:Analyzer::Post,18);
        d.slot=m.id;d.grab=-1;
    }
    d.seen=frame;
    if(d.values.empty()){
        if(hot(g))status=tr("Запустите звук для поиска пиков","Play audio to locate peaks");
        return false;
    }
    d.labels.assign(d.values.size(),{});
    bool block=false;
    int count=0;
    for(int i=0;i<int(d.values.size());++i){
        auto& p=d.values[i];
        float x=g.x+g.w*HistoryMeter::x(p.hz);
        float y=g.y+g.h*clamp((p.level+prefs.scopeTilt*1.5f*std::log2(p.hz/1000.f))/spectrumFloor(),0.f,1.f);
        if(x<g.x||x>g.right())continue;
        float w=81;
        R label{clamp(x-w*.5f,g.x+1,g.right()-w-1),g.y+4,w,22};
        auto overlap=[&]{
            for(int j=0;j<i;++j){
                auto& b=d.labels[j];
                if(b.w&&std::abs(b.x-label.x)<w+5&&std::abs(b.y-label.y)<24)return true;
            }
            return false;
        };
        if(overlap()&&g.h>=159)label.y+=26;
        if(overlap()||count>=std::min(8,int(g.w/92)))continue;
        d.labels[i]=label;++count;
        bool route=held&&d.grab==i;
        bool hover=hot(label)||(!held&&hot(g)&&std::hypot(mouse.x-x,mouse.y-y)<=9.f);
        C tint=route||hover?pal.gold:pal.mint;
        if(y>label.bottom()+3){
            for(float q=label.bottom();q<y-3;q+=6)line(x,q,x,q+3,alpha(tint,126));
            circ(x,y,4.6f,pal.base);
            circ(x,y,3.2f,tint);
        }
        box(label,blend(pal.graph,tint,route||hover?.23f:.1f),5);
        outline(label,alpha(tint,route||hover?238:105),5);
        text(label,fmt("%.1f Hz",p.hz),11.9f,tint,Mono,Center);
        if(!hover||held)continue;
        block=true;
        pointer(ImGuiMouseCursor_ResizeNS);
        status=fmt(tr("Полоса %d   ·   %.1f Гц   ·   %.1f дБ   ·   Тяните вверх или вниз   ·   ПКМ — выбрать полосу",
                    "Band %d   ·   %.1f Hz   ·   %.1f dB   ·   Drag vertically to adjust gain   ·   Right-click to choose a band"),
                    band+1,p.hz,p.level);
        if(pressed&&!drag.key){
            d.grab=i;
            startDrag(handle,0,tr("Коррекция пика","Adjust spectral peak"));
        }
        if(rightClick){
            Choices rows;
            for(int j=0;j<bands;++j){
                auto label=fmt(tr("Полоса %d   ·   %.1f Гц","Band %d   ·   %.1f Hz"),j+1,m.p[eqStride*j]);
                rows.emplace_back(label,[this,p,j,id=m.id]{
                    if(auto* slot=effect();slot&&id==slot->id){
                        rememberChange(tr("Подавление пика","Tame peak"));
                        placePeak(*slot,p,-3.f,j);
                    }
                },ic::AudioLines,"−3 dB",j==band,false,dots[j]);
            }
            popup(std::move(rows),mouse,209);
        }
    }
    if(held&&d.slot==m.id&&d.grab>=0&&d.grab<int(d.values.size())){
        auto& p=d.values[d.grab];
        if(down){
            float delta=drag.from.y-mouse.y;
            if(std::abs(delta)>1||!drag.pending){
                if(drag.pending){
                    rememberChange(tr("Коррекция пика","Adjust spectral peak"));drag.pending=false;
                }
                float gain=std::round(360.f*delta/g.h)*.1f;
                if(wheel){p.q=clamp(p.q*std::exp(.13f*wheel),.25f,16.f);wheel=0;}
                placePeak(m,p,gain,band);
                auto* v=m.p.data()+band*eqStride;
                updateProject();
                float x=g.x+g.w*HistoryMeter::x(v[0]);
                float y=clamp(g.cy()-v[1]*g.h/36,g.y,g.bottom());
                line(x,g.y,x,g.bottom(),alpha(pal.gold,150));
                R tip{clamp(x+17,g.x,g.right()-162),clamp(y-14,g.y,g.bottom()-27),162,26};
                box(tip,pal.base,4);outline(tip,pal.gold,4);
                text(tip,fmt("%+.1f dB    Q %.2f",v[1],v[2]),12.4f,pal.gold,Mono,Center);
                pointer(ImGuiMouseCursor_ResizeNS);
            }
        }
        block=true;
    }
    if(hot(g)&&!block)status=fmt(tr("Пики спектра   ·   Тяните частоту для настройки полосы %d",
                                     "Drag a frequency label to set band %d"),band+1);
    return block;
}
}
