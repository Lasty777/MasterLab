#include "studio.hpp"
namespace ml::ui {
namespace {
constexpr int lengths[]={6,12,24,48};
C palette(int style,float t){
    static constexpr C shades[][8]={
        {rgb(0x0d1119),rgb(0x141d3c),rgb(0x273b71),rgb(0x6559bb),rgb(0xbb77dc),rgb(0xfa98b0),rgb(0xffc073),rgb(0xfffaeb)},
        {rgb(0x0b121a),rgb(0x13233a),rgb(0x194765),rgb(0x187585),rgb(0x31a898),rgb(0x67dfab),rgb(0xd9f38e),rgb(0xfffcc7)},
        {rgb(0x100d17),rgb(0x271336),rgb(0x55214a),rgb(0x933953),rgb(0xd74a4e),rgb(0xf68844),rgb(0xffce68),rgb(0xfffcd3)},
        {rgb(0x0b0d13),rgb(0x20232b),rgb(0x383c46),rgb(0x545b67),rgb(0x828995),rgb(0xadb5bd),rgb(0xd6dce1),rgb(0xffffff)}
    };
    float p=clamp(t,0.f,1.f)*7;
    int i=std::min(int(p),6);
    auto& colors=shades[style];
    return blend(colors[i],colors[i+1],p-i);
}
}
void Studio::timeControls(R rect){
    auto length=[](int n){return fmt(tr("%d с","%d s"),n);};
    if(rect.w<70)return;
    auto span=rect.left(73);
    if(select(span,length(meters.spanSec),tr("Время на горизонтальной шкале","Horizontal time range"))){
        vector<string> values;
        int choice=0;
        for(int n:lengths){
            if(n==meters.spanSec)choice=int(values.size());
            values.push_back(length(n));
        }
        options(span,values,choice,[this](int i){meters.setImageSpan(lengths[i]);heat.pin=-1;});
    }
    if(rect.w<126)return;
    auto paint=rect.sub(78,0,rect.w>249?130:44,rect.h);
    const vector<string> names={tr("Сирень","Lilac"),tr("Мята","Mint"),tr("Пламя","Flame"),tr("Графит","Graphite")};
    if(button(paint,ic::Palette,paint.w>60?names[heat.palette]:"",Fill,tr("Цветовая карта","Color map"),13,palette(heat.palette,.72f)))
        options(paint,names,heat.palette,[this](int v){heat.palette=v;},154);
    float start=paint.right()+5;
    if(rect.right()-start>=79){
        auto value=valueParam(tr("Яркость","Intensity"),-36,36,0,1,Unit::dB);
        field({start,rect.y,83,rect.h},heat.gain,value,false,tr("Сдвиг цветовой шкалы. На звук не влияет","Offset the color scale. Audio is unaffected"),pal.mint,false);
        start+=89;
    }
    if(rect.right()-start>116){
        float f0=HistoryMeter::freq(heat.first),f1=HistoryMeter::freq(heat.last);
        text(rect.end(rect.right()-start),hz(f0)+"  –  "+hz(f1),12.4f,pal.muted,Mono,Right);
    }
}
void Studio::waterfall(R r){
    constexpr int n=HistoryMeter::bins;
    const int count=int(meters.waterfall.size());
    if(!count)return;
    if(!spectrumTexture){
        spectrumTexture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,count,n);
        if(!spectrumTexture)return;
        SDL_SetTextureScaleMode(spectrumTexture,SDL_SCALEMODE_LINEAR);
        lastColumn=-1;
    }
    float range=-spectrumFloor();
    if(heat.lastPalette!=heat.palette||heat.previousGain!=heat.gain||heat.floor!=int(range)){
        heat.lastPalette=heat.palette;heat.previousGain=heat.gain;heat.floor=int(range);lastColumn=-1;
    }
    if(lastColumn!=meters.index){
        static const auto lut=[]{
            std::array<std::array<C,1025>,4> colors{};
            for(int s=0;s<4;++s)for(int j=0;j<=1024;++j)colors[s][j]=palette(s,j/1024.f);
            return colors;
        }();
        auto& colors=lut[heat.palette];
        auto& pixels=backend.waterfall;
        pixels.resize(count*n);
        auto update=[&](int from,int end){
            if(end<=from)return;
            float scale=1024.f/range,offset=1024+heat.gain*scale;
            for(int x=from;x<end;++x){
                const auto& col=meters.waterfall[x];
                for(int j=0;j<n;++j)pixels[(n-j-1)*count+x]=colors[col[j]<=-159?0:clamp(int(offset+col[j]*scale),0,1024)];
            }
            SDL_Rect patch{from,0,end-from,n};
            if(!backend.software)SDL_UpdateTexture(spectrumTexture,&patch,pixels.data()+from,count*sizeof(C));
        };
        if(lastColumn<0)update(0,count);
        else if(lastColumn>meters.index){update(lastColumn,count);update(0,meters.index);}
        else update(lastColumn,meters.index);
        lastColumn=meters.index;
    }
    box(r,pal.graph,6);
    R b{r.x+49,r.y+12,r.w-70,r.h-63};
    if(b.h<20)return;
    auto& first=heat.first;
    auto& last=heat.last;
    float span=last-first;
    constexpr Id panning=93770;
    if(hot(b)){
        status=tr("Колесо — масштаб частот   ·   Правая кнопка — сравнить две точки   ·   Двойной щелчок — сброс",
            "Wheel to zoom frequencies   ·   Right-click to compare points   ·   Double-click to reset");
        if(wheel){
            float next=clamp(span*std::exp(-.235f*wheel),.04f,1.f);
            first=clamp(first+(1-b.ny(mouse.y))*(span-next),0.f,1.f-next);
            last=first+next;wheel=0;
        }
        if(dbl){first=0;last=1;heat.pin=-1;}
        else if(pressed&&!drag.key&&span<1)startDrag(panning,first);
        if(span<1)pointer(ImGuiMouseCursor_ResizeNS);
    }
    if(active(panning)&&down){
        first=clamp(drag.value+(mouse.y-drag.from.y)*span/b.h,0.f,1.f-span);
        last=first+span;pointer(ImGuiMouseCursor_ResizeNS);
    }
    span=last-first;
    if(!meters.frozen)heat.pin=-1;
    auto image=ImTextureRef(ImTextureID(intptr_t(spectrumTexture)));
    float part=float(meters.index)/count;
    float pitch=b.w/count;
    float offset=float(meters.tick)/(meters.rate*meters.spanSec)*pitch;
    float split=b.right()-b.w*part-offset;
    clip(b);
    dl->AddImage(image,{b.x-offset,b.y},{split,b.bottom()},{part,1-last},{1,1-first});
    if(meters.index)dl->AddImage(image,{split,b.y},{b.right()-offset,b.bottom()},{0,1-last},{part,1-first});
    if(offset>.001f){
        float u=((meters.index+count-1)%count+.5f)/count;
        dl->AddImage(image,{b.right()-offset,b.y},b.b(),{u,1-last},{u,1-first});
    }
    unclip();
    auto atY=[&](float f){return b.bottom()-b.h*(HistoryMeter::x(f)-first)/span;};
    float prev=b.bottom()+77;
    for(int f:{20,25,30,40,50,60,70,80,90,100,125,150,175,200,250,300,350,400,450,500,600,700,800,900,
                 1000,1250,1500,1750,2000,2500,3000,3500,4000,4500,5000,6000,7000,8000,9000,10000,12000,14000,16000,18000,20000}){
        if(span>.55f&&f!=20&&f!=50&&f!=100&&f!=200&&f!=500&&f!=1000&&f!=2000&&f!=5000&&f!=10000&&f!=20000)continue;
        float y=atY(float(f));
        if(y>b.bottom()+.5f||y<b.y-.5f||prev-y<16)continue;
        prev=y;line(b.x,y,b.right(),y,alpha(pal.ink,33));
        string id=f<1000?fmt("%d",f):f%1000?fmt("%.3gk",f*.001f):fmt("%dk",f/1000);
        text({r.x+2,y-9,40,18},id,11.3f,pal.muted,Mono,Right);
    }
    int div=b.w<700?6:12;
    auto label=[&](float s){return fmt(tr("−%.3g с","−%.3g s"),s);};
    for(int i=0;i<=div;++i){
        float x=b.x+b.w*i/div;
        auto t=label(float(meters.spanSec)*(div-i)/div);
        line(x,b.y,x,b.bottom(),alpha(pal.ink,28));
        text({x-24,b.bottom()+3,48,17},i==div?"0":t,11.4f,pal.muted,Mono,Center);
    }
    float y=b.bottom()+32;
    int gradientWidth=b.w<790?94:140;
    for(int i=0;i<gradientWidth;++i)box({b.x+i,y,1,8},palette(heat.palette,i/float(gradientWidth-1)));
    text({b.x+gradientWidth+10,y-5,169,17},fmt("%.0f … %.0f dBFS",-range-heat.gain,heat.gain==0?0.:-heat.gain),11.8f,pal.muted,Mono);
    R info{b.x+gradientWidth+150,y-6,b.w-gradientWidth-150,20};
    auto frame=[&](float x){return clamp(int(((x+offset)-b.x)/pitch),0,count-1);};
    auto level=[&](int x,float f){
        int bin=clamp(int(std::round(HistoryMeter::x(f)*(n-1))),0,n-1);
        return meters.waterfall[(meters.index+x)%count][bin];
    };
    int x=frame(mouse.x);
    float f=HistoryMeter::freq(last-b.ny(mouse.y)*span);
    if(context(b)){
        if(heat.pin>=0)heat.pin=-1;
        else if(x>=count-meters.written){meters.frozen=true;heat.pin=x;heat.pinHz=f;}
    }
    if(heat.pin>=0){
        auto xx=b.x+(heat.pin+.5f)*pitch-offset,yy=atY(heat.pinHz);
        clip(b);
        line(xx,b.y,xx,b.bottom(),pal.gold);
        line(b.x,yy,b.right(),yy,pal.gold);
        circ(xx,yy,4,pal.gold,1.8f);
        unclip();
    }
    if(hot(b)){
        line(b.x,mouse.y,b.right(),mouse.y,alpha(pal.ink,163));line(mouse.x,b.y,mouse.x,b.bottom(),alpha(pal.ink,163));
        string value;
        if(x>=count-meters.written){
            float v=level(x,f);
            auto seconds=(count-x-.5f+offset/pitch)*meters.spanSec/count;
            if(heat.pin>=0){
                auto delta=float(x-heat.pin)*meters.spanSec/count;
                value=fmt("Δt %+.3f s    Δf %+.1f Hz    Δ %+.1f dB",delta,f-heat.pinHz,v-level(heat.pin,heat.pinHz));
            }else{
                int note=int(std::round(69+12*std::log2(f/440.f)));
                value=fmt("−%.3f s    %.1f Hz    ",seconds,f);
                if(note>=0&&note<=127)value+=noteName(note)+"    ";
                value+=dbText(v);
            }
        }else value=tr("Здесь ещё нет данных","No audio measured here yet");
        text(info,value,12.4f,pal.ink,Mono,Right);
    }else if(heat.pin>=0){
        text(info,hz(heat.pinHz)+"    ·    "+dbText(level(heat.pin,heat.pinHz)),12.5f,pal.gold,Mono,Right);
    }else text(info,tr("ПКМ по графику — сравнить точки","Right-click to measure between two points"),12.6f,pal.muted,Regular,Right);
}
}
