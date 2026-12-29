#include "studio.hpp"
#include "shade.hpp"
namespace ml::ui {
namespace {
R axes(R r){return {r.x+39,r.y+13,r.w-66,r.h-36};}
float logX(R g,float f){return g.x+g.w*HistoryMeter::x(f);}
float responseY(R g,float gain){return g.cy()-g.h*gain/36.f;}

}
void Studio::drawSpectrum(R g,const HistoryMeter::Column& col,C color,float dbFloor,float slope,bool fill){
    std::array<V,HistoryMeter::bins> line;
    constexpr int n=HistoryMeter::bins;
    for(int i=0;i<n;++i){
        const float k=i/float(n-1);
        auto val=[&](int j){
            if(&col==&meters.reference){
                float pos=spectrumPosition(float(clamp(j,0,n-1))/(n-1))*(n-1);
                int ix=clamp(int(pos),0,n-1);
                return std::lerp(col[ix],col[std::min(n-1,ix+1)],pos-ix);
            }
            return col[clamp(j,0,n-1)];
        };
        float db=(val(i-2)+2*val(i-1)+4*val(i)+2*val(i+1)+val(i+2))*.1f;
        db+=slope*(9.96578f*spectrumPosition(k)-5.64386f);
        line[i]={g.x+g.w*k,g.y+clamp(db/dbFloor,0.f,1.f)*g.h};
    }
    if(fill)shade(dl,line.data(),n,g.bottom(),alpha(color,67),alpha(color,2));
    dl->AddPolyline(line.data(),n,color,0,fill?1.55f:1.2f);
}
void Studio::spectrum(R r,const Slot* slot){
    bool curve=slot&&(slot->type==Fx::Eq||slot->type==Fx::Graphic||slot->type==Fx::Filter||slot->type==Fx::Tilt);
    R g=axes(r);
    if(g.h<16)return;
    box(r,pal.graph,6);outline(r,alpha(pal.border,125),6);
    clip(r);
    const bool zoom=tabId==Tab::Spectrum;
    float lastMark=g.x-50;
    for(int f:{20,30,40,50,60,70,80,90,100,150,200,300,400,500,600,700,800,900,1000,1500,2000,3000,4000,5000,6000,7000,8000,9000,10000,15000,20000}){
        float x=std::round(g.x+spectrumCoord(HistoryMeter::x(float(f)))*g.w);
        if(x<g.x-.5f||x>g.right()+.5f)continue;
        bool mark=f==20||f==50||f==100||f==200||f==500||f==1000||f==2000||f==5000||f==10000||f==20000;
        if(zoom&&meters.viewEnd-meters.viewStart<.5f)mark=true;
        if(x-lastMark<43)mark=false;
        if(mark)lastMark=x;
        line(x,g.y,x,g.bottom(),mark?pal.line:alpha(pal.line,87));
        if(mark){
            string label=f<1000?std::to_string(f):f%1000?fmt("%.1fk",f*.001f):fmt("%dk",f/1000);
            text({x-21,g.bottom()+3,42,18},label,11.8f,pal.muted,Mono,Center);
        }
    }
    float floor=spectrumFloor(),slope=prefs.scopeTilt*1.5f;
    int rows=curve?6:int(-floor)/12;
    if(!curve&&g.h<rows*16&&rows%2==0)rows/=2;
    for(int i=0;i<=rows;++i){
        float y=std::round(g.y+g.h*i/rows);
        const int db=curve?18-i*6:int(std::round(floor*i/rows));
        bool main=curve?db==0:i==rows;
        line(g.x,y,g.right(),y,main?pal.faint:pal.line,main?1.15f:1.f);
        if(g.h>=rows*15||i%2==0||main)text({r.x+2,y-8,29,16},db==0?"0":fmt("%+d",db),11.5f,main?pal.text:pal.muted,Mono,Right);
    }
    clip(g);
    if(meters.traceData){
        if(meters.otherId){
            drawSpectrum(g,meters.other,alpha(pal.gold,223),floor,slope,false);
            if(prefs.scopeOverlap){
                int first=-1;
                for(int i=0;i<=HistoryMeter::bins;++i){
                    bool on=i<HistoryMeter::bins&&std::min(meters.other[i],meters.b[i])>-66&&std::abs(meters.other[i]-meters.b[i])<=6;
                    if(on&&first<0)first=i;
                    if(!on&&first>=0){
                        float step=g.w/(HistoryMeter::bins-1);
                        R area{g.x+step*first,g.y,step*(i-first),g.h};
                        box(area,alpha(pal.gold,22));box(area.foot(3),alpha(pal.gold,195));
                        first=-1;
                    }
                }
            }
        }
        if(meters.showPre)drawSpectrum(g,meters.a,alpha(pal.accent,204),floor,slope,true);
        if(meters.showPost)drawSpectrum(g,meters.b,alpha(pal.mint,curve?181:255),floor,slope,true);
        if(meters.peakHold&&!curve)drawSpectrum(g,meters.peak,alpha(pal.blue,158),floor,slope,false);
    }
    if(meters.showRef&&meters.hasReference)drawSpectrum(g,meters.reference,meters.otherId?pal.blue:pal.gold,floor,slope,false);
    if(curve){
        constexpr int count=420;
        std::array<V,count> line;
        std::array<V,count> single;
        bool show=slot->type==Fx::Eq;
        auto params=slot->p;
        if(!liveValues.empty())for(int i=0;i<maxParams;++i)params[i]=reading(slot->p[i]);
        const float* p=params.data()+band*eqStride;
        struct Cache {
            Fx type{};
            int rate{},selected{-1};
            std::array<float,maxParams> params{};
            std::array<float,count> total{},focus{};
        };
        // A running FFT does not invalidate a static filter response.
        static thread_local Cache cache;
        if(cache.type!=slot->type||cache.rate!=doc.rate||cache.selected!=band||cache.params!=params){
            cache.type=slot->type;cache.rate=doc.rate;cache.selected=band;cache.params=params;
            auto effective=*slot;effective.p=params;
            Coeff coeff;
            if(show)coeff=Coeff::design(FilterType(int(p[3])),p[0],p[1],p[2],doc.rate);
            for(int i=0;i<count;++i){
                float freq=HistoryMeter::freq(float(i)/(count-1));
                cache.total[i]=eqResponse(effective,freq,doc.rate,show?int(p[4]):0);
                if(show)cache.focus[i]=coeff.response(freq,doc.rate);
            }
        }
        for(int i=0;i<count;++i){
            line[i]={g.x+g.w*(float(i)/(count-1)),clamp(responseY(g,cache.total[i]),g.y-100,g.bottom()+100)};
            if(show)single[i]={line[i].x,clamp(responseY(g,cache.focus[i]),g.y-100,g.bottom()+100)};
        }
        if(show&&p[5]>=.5f){
            shade(dl,single.data(),count,g.cy(),alpha(dots[band],62),alpha(dots[band],5));
            dl->AddPolyline(single.data(),count,alpha(dots[band],95),0,1.3f);
        }
        auto col=slot->enabled?pal.accent:pal.faint;
        shade(dl,line.data(),count,g.cy(),alpha(col,48),alpha(col,0));
        if(!prefs.eco)dl->AddPolyline(line.data(),count,alpha(col,33),0,6.f);
        dl->AddPolyline(line.data(),count,blend(col,pal.ink,.28f),0,2.1f);
    }
    auditionBand(g,g.nx(mouse.x),zoom);
    if(hot(g)){
        line(mouse.x,g.y,mouse.x,g.bottom(),alpha(pal.muted,93));
        line(g.x,mouse.y,g.right(),mouse.y,alpha(pal.muted,75));
    }
    unclip();
    if(hot(g)&&!(slot&&slot->type==Fx::Eq&&(shift||peakCapture.locked||active(37912))&&!alt)){
        float f=HistoryMeter::freq(spectrumPosition(g.nx(mouse.x))),db=curve?(g.cy()-mouse.y)*36/g.h:meters.b[clamp(int(g.nx(mouse.x)*511),0,511)];
        auto label=hz(f)+"   "+dbText(db);
        if(auditionHz>0)label=fmt("%.1f Hz     Q %.2f",auditionHz,auditionQ);
        else if(!curve){
            int note=int(std::round(69+12*std::log2(f/440.f)));
            if(note>=0&&note<=127)label+="   "+noteName(note);
            if(meters.otherId){
                int bin=clamp(int(g.nx(mouse.x)*(HistoryMeter::bins-1)),0,HistoryMeter::bins-1);
                label+="   /   "+dbText(meters.other[bin]);
            }
        }
        auto w=width(label,12,Mono)+16;
        R tip{clamp(mouse.x-w*.5f,g.x,g.right()-w),mouse.y<g.cy()?g.bottom()-28:g.y+6,w,22};
        box(tip,alpha(pal.base,245),4);outline(tip,pal.border,4);text(tip,label,12,pal.ink,Mono,Center);
    }
    unclip();
}
void Studio::eq(R r,Slot& m){
    float h=clamp(r.h*.253f,72.f,103.f);
    auto chart=r.top(r.h-h-8);
    spectrum(chart,&m);
    R g=axes(chart);
    auto& args=device(Fx::Eq).args;
    int hover=-1;
    float dist=13;
    for(int i=0;i<bands;++i){
        auto* p=m.p.data()+i*6;
        float x=logX(g,reading(p[0])),y=responseY(g,int(reading(p[3]))<=2?reading(p[1]):0);
        float d=std::hypot(mouse.x-x,mouse.y-y);
        if(hot(chart)&&d<dist){dist=d;hover=i;}
    }
    bool capturing=resonancePlot(g,m);
    if(!capturing&&hover>=0&&!alt){
        auto idx=hover*6;
        auto& p=m.p;
        pointer(ImGuiMouseCursor_ResizeAll);
        if(hit(chart)){
            band=hover;
            if(dbl){rememberChange(tr("Сброс полосы","Reset band"));for(int j=0;j<6;++j)p[idx+j]=args[idx+j].initial;}
            else if(ctrl){rememberChange(tr("Обход полосы","Bypass band"));p[idx+5]=1-p[idx+5];}
            else startDrag(700,p[idx],tr("Полоса EQ","EQ band"));
        }
        if(wheel){
            rememberChange("EQ · Q");p[idx+2]=args[idx+2].safe(p[idx+2]*std::exp(.13f*wheel));band=hover;wheel=0;
        }
        if(rightClick){
            band=hover;
            Choices menus;
            for(int j=0;j<7;++j)menus.emplace_back(filterName(j),[this,idx,j]{
                if(auto* fx=effect()){rememberChange("EQ");fx->p[idx+3]=j;}
            },nullptr,"",int(p[idx+3])==j);
            popup(std::move(menus),mouse);
        }
        status=tr("Перетаскивание — частота и усиление   ·   Колесо — Q   ·   Ctrl — обход   ·   Правая кнопка — форма","Drag for frequency and gain   ·   Wheel for Q   ·   Ctrl to bypass   ·   Right-click for filter shape");
    }else if(!capturing&&!alt&&hot(g)&&dbl){
        int near=0;
        float best=1e6;
        for(int i=0;i<bands;++i){auto d=std::abs(mouse.x-logX(g,m.p[i*6]));if(d<best){best=d;near=i;}}
        rememberChange("EQ");band=near;
        m.p[band*6]=HistoryMeter::freq(g.nx(mouse.x));m.p[band*6+1]=(g.cy()-mouse.y)*36/g.h;m.p[band*6+5]=1;
    }
    if(active(700)&&down){
        if(std::hypot(mouse.x-drag.from.x,mouse.y-drag.from.y)>1){
            auto* p=m.p.data()+band*6;
            if(drag.pending){rememberChange("EQ");drag.pending=false;}
            p[0]=clamp(HistoryMeter::freq(g.nx(mouse.x)),20.f,20000.f);
            if(int(p[3])<=2)p[1]=std::round((.5f-g.ny(mouse.y))*360)*.1f;
            p[5]=1;pointer(ImGuiMouseCursor_ResizeAll);updateProject();
        }
    }
    for(int k=0;k<bands;++k){
        int i=k==bands-1?band:k>=band?k+1:k;
        const float* p=m.p.data()+i*6;
        float x=logX(g,reading(p[0])),y=responseY(g,int(reading(p[3]))<=2?reading(p[1]):0);
        bool on=reading(p[5])>=.5f,chosen=i==band;
        float rad=hover==i?10:chosen?9.5f:8;
        C col=on?dots[i]:pal.faint;
        if(chosen){circ(x,y,rad+5,alpha(col,38));circ(x,y,rad+3,col,1.f);}
        circ(x,y,rad+1.4f,pal.graph);circ(x,y,rad,col);
        text({x-10,y-9.5f,20,19},std::to_string(i+1),12.5f,pal.base,Bold,Center);
    }
    auto row=r.foot(h);
    C tint=dots[band];auto* p=m.p.data()+band*6;
    auto q=[&](int i)->const Param&{return args[band*6+i];};
    float step=clamp(row.w*.15f,80.f,122.f);
    float right=row.right();
    for(int i=2;i>=0;--i){
        right-=step;
        R dial{right,row.y,step,row.h};
        knob(dial,p[i],q(i),tint);mappedIndicator(dial,m,band*6+i);
        if(context(dial)){
            if(shift)quickMacro(m.id,band*6+i);else setAutomation(bus().id,{Target::Parameter,m.id,band*6+i});
        }
    }
    right-=10;box({right,row.y+6,1,h-12},pal.line);
    float available=right-row.x;
    float w=clamp(available*.45f,115.f,208.f);
    float dy=h>90?20:17;
    R title{row.x+3,row.cy()-dy-14,w-4,28};
    if(icon(title.left(27),ic::Power,tr("Включить полосу","Enable band"),false,p[5]>.5f?tint:pal.faint)){
        rememberChange("EQ");p[5]=1-p[5];
    }
    text(title.sub(31,0,w-32,28),fmt(tr("Полоса %d","Band %d"),band+1),14,tint,Strong);
    const float gap=clamp((w-10)/8,14.f,24.f);
    for(int i=0;i<bands;++i){
        R b{row.x+4+i*gap,row.cy()+dy-11,gap-1,22};
        if(button(b,nullptr,std::to_string(i+1),band==i?Active:Plain,{},12,dots[i]))band=i;
    }
    float labelSpace=available>325?64:0;
    for(int j=0;j<2;++j){
        R b{row.x+w+labelSpace,row.cy()+(j?dy:-dy)-13,available-w-labelSpace-14,26};
        if(labelSpace)text(b.shift(-labelSpace).left(labelSpace),j?tr("Канал","Channel"):tr("Форма","Type"),12,pal.muted);
        if(select(b,j?channelName(int(p[4])):filterName(int(p[3])))){
            vector<string> names;
            for(int n=0;n<(j?5:7);++n)names.push_back(j?channelName(n):filterName(n));
            options(b,names,int(p[3+j]),[this,j](int index){
                if(auto* fx=effect()){rememberChange("EQ");fx->p[band*6+3+j]=index;}
            },149);
        }
    }
}
void Studio::graphic(R r,Slot& m){
    float h=clamp(r.h*.47f,100.f,168.f);
    if(r.h>186)spectrum(r.top(r.h-h-7),&m);
    R controls=r.foot(r.h>186?h:r.h).pad(5,0);
    float w=controls.w/20;
    auto& args=device(Fx::Graphic).args;
    for(int i=0;i<20;++i){
        auto f=graphicHz[i];
        R b=controls.sub(i*w,0,w,controls.h);
        C col=blend(pal.mint,pal.accent,float(i)/19);
        text(b.top(17),fmt("%+.1f",reading(m.p[i])),11,col,Mono,Center);
        text(b.foot(17),f>=1000?fmt("%.1fk",f*.001):fmt("%.0f",f),11,pal.muted,Mono,Center);
        fader(b.pad(3,25),m.p[i],args[i],col,true);
        hint(b,hz(f)+" · "+dbText(m.p[i]));
    }
}
}
