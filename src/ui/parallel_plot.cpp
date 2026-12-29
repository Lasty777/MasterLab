#include "studio.hpp"
#include "audio/parallel.hpp"
#include "shade.hpp"
#include <signalsmith-linear/fft.h>

namespace ml::ui {
void Studio::parallelMeter(R place,Slot& m,int lane){
    auto peak=meters.bandsByDevice[m.id].levels[lane];
    float width=clamp((toDb(peak)+66)/72.f,0.f,1.f);
    box(place,pal.border,2);
    if(width>0)horizontal(place.left(width*place.w),alpha(colors[lane],134),peak>=1?pal.red:colors[lane]);
    hint(place,fmt(tr("Пик цепи %c   %.1f дБ","Chain %c peak   %.1f dB"),'A'+lane,toDb(peak)));
}
void Studio::parallelPlot(R r,Slot& m,bool full){
    if(r.h<48||r.w<128)return;
    auto layout=*m.split;layout.constrain(doc.rate);
    int count=layout.size();
    box(r,pal.graph,7);outline(r,alpha(pal.border,143),7);
    clip(r);
    const auto key=controlId(r,m.id);
    auto mark=[&]{
        if(drag.pending){rememberChange(m.name());drag.pending=false;}else updateProject();
    };
    if(layout.bands()){
        // Derive the plotted curves from the actual crossover taps. This
        // cache is rebuilt only for the split a user is currently moving.
        const int sr=doc.rate,taps=crossoverSize(sr),fftSize=8*(taps-1);
        auto& cache=branchPreview;
        if(cache.rate!=sr){cache.rate=sr;cache.cuts={};}
        for(int i=0;i<count-1;++i){
            if(cache.cuts[i]==layout.cuts[i])continue;
            cache.cuts[i]=layout.cuts[i];
            auto& out=cache.curve[i];
            auto values=lowpassTaps(sr,taps,layout.cuts[i]);
            vector<float> wave(fftSize);
            for(int j=0;j<taps;++j)wave[(j+fftSize-taps/2)%fftSize]=float(values[j]);
            signalsmith::linear::RealFFT<float> fft(fftSize);
            vector<std::complex<float>> bins(fftSize/2);
            fft.fft(wave.data(),bins.data());
            out.resize(fftSize/2+1);
            for(size_t j=0;j<bins.size();++j)out[j]=bins[j].real();
            out.back()=bins[0].imag();
        }
        R g=r.sub(32,full?35:18,r.w-50,r.h-(full?64:41));
        float maxHz=std::min<float>(22000,sr*.49f),lo=std::log(18.f),range=std::log(maxHz)-lo;
        auto fx=[&](float f){return g.x+(std::log(f)-lo)/range*g.w;};
        auto hzAt=[&](float k){return std::exp(lo+range*k);};
        for(float f:{30,60,120,250,500,1000,2000,4000,8000,16000})if(f<=maxHz){
            auto x=fx(f);line(x,g.y,x,g.bottom(),alpha(pal.border,104));
            if(g.w>=335||f==60||f==250||f==1000||f==4000||f==16000)text({x-20,g.bottom()+3,40,17},f<1000?fmt("%.0f",f):fmt("%.0fk",f*.001),11,pal.muted,Mono,Center);
        }
        for(int db=0;db<=48;db+=12){
            float y=g.y+db*g.h/48;
            line(g.x,y,g.right(),y,alpha(pal.border,125));
            if(g.h>=80||db%24==0)text({r.x+2,y-9,24,18},std::to_string(-db),11,pal.muted,Mono,Right);
        }
        constexpr int points=321;
        std::array<std::array<V,points>,4> curves;
        for(int k=0;k<points;++k){
            float fraction=float(k)/(points-1);
            float pos=hzAt(fraction)*fftSize/sr;
            int bin=std::min<int>(int(pos),fftSize/2-1);
            float prior=0;
            for(int j=0;j<count;++j){
                auto level=j==count-1?1.f:std::lerp(cache.curve[j][bin],cache.curve[j][bin+1],pos-bin);
                float db=toDb(std::abs(level-prior));prior=level;
                curves[j][k]={g.x+g.w*fraction,g.y+g.h*clamp(db/-48,0.f,1.f)};
            }
        }
        for(int i=0;i<count;++i){
            auto color=colors[i];
            shade(dl,curves[i].data(),points,g.bottom(),alpha(color,i==parallel.lane?99:59),alpha(color,3));
            dl->AddPolyline(curves[i].data(),points,alpha(color,i==parallel.lane?255:174),0,1.8f);
        }
        int nearest=-1;float distance=11;
        for(int i=0;i<count-1;++i){
            float x=fx(layout.cuts[i]);auto color=colors[i];
            auto d=std::abs(mouse.x-x);
            if(hot(r)&&d<distance){distance=d;nearest=i;}
            bool selected=active(key)&&parallel.handle==i;
            line(x,g.y-6,x,g.bottom(),alpha(color,156),1.25f);
            circ(x,g.y+g.h*.125f,selected?6.5f:5.5f,pal.graph);
            circ(x,g.y+g.h*.125f,selected?6.5f:5.5f,color,2);
            if(full)text({x-50,r.y+4,100,21},hz(layout.cuts[i]),12.5f,color,Mono,Center);
        }
        if(nearest>=0){
            pointer(ImGuiMouseCursor_ResizeEW);
            hint(r,hz(layout.cuts[nearest]));
            if(hit(r)){parallel.handle=nearest;startDrag(key,layout.cuts[nearest],m.name());}
        }else if(hit(r)){
            float f=hzAt(g.nx(mouse.x));int i=0;
            while(i<count-1&&f>layout.cuts[i])++i;
            parallel.lane=i;
        }
        if(active(key)&&down&&live&&!pressed){
            int i=parallel.handle;
            float frequency=std::round(drag.value*std::exp(range*(mouse.x-drag.from.x)*(shift?.1f:1.f)/g.w));
            float low=i==0?35.f:std::ceil(layout.cuts[i-1]*1.05f);
            float high=i==count-2?maxHz:std::floor(layout.cuts[i+1]/1.05f);
            frequency=clamp(frequency,low,std::max(low,high));
            if(layout.cuts[i]!=frequency){
                mark();layout.cuts[i]=frequency;layout.constrain(sr);m.split=make_shared<Branches>(layout);
            }
        }
    }else if(layout.mode==SplitMode::Zones){
        R g=r.sub(26,21,r.w-42,r.h-32);
        auto at=[&](float x){return g.x+x*g.w/127.f;};
        for(int i=0;i<=8;++i){
            int j=std::min(16*i,127);float x=at(float(j));
            line(x,g.y-1,x,g.bottom(),alpha(pal.border,140));
            if(g.w>260||!(i&1))text({x-16,r.y+2,32,17},std::to_string(j),11,pal.muted,Mono,Center);
        }
        float h=g.h/count;
        for(int i=0;i<count;++i){
            auto* p=m.p.data()+split::part(i);
            R row=g.sub(0,h*i+2,g.w,h-4);
            auto color=colors[i];
            text({r.x+1,row.y,24,row.h},fmt("%c",'A'+i),12,color,Strong,Center);
            if(parallel.lane==i)box(row,alpha(color,12),2);
            auto left=std::min(p[split::First],p[split::Last]),right=std::max(p[split::First],p[split::Last]);
            float a=at(left),b=at(right);
            float up=at(std::min(right,left+p[split::FadeIn])),fade=at(std::max(left,right-p[split::FadeOut]));
            std::array<V,130> v;
            int n=0;v[n++]={a,row.bottom()};
            for(int j=int(left);j<=int(right);++j){
                auto amount=split::weight(p,float(j));if(layout.power)amount=std::sqrt(amount);
                v[n++]={at(float(j)),row.bottom()-row.h*amount};
            }
            v[n++]={b,row.bottom()};
            shade(dl,v.data(),n,row.bottom(),alpha(color,126),alpha(color,31));
            dl->AddPolyline(v.data(),n,color,0,1.5f);
            for(float pos:{a,b})box({pos-1.6f,row.y+1,3.2f,row.h-1},color,1.5f);
            if(full)for(float pos:{up,fade})circ(pos,row.y+3,3.5f,color);
            if(hot(row)&&full){
                int handle=5;
                bool upper=mouse.y<=row.y+12;
                if(alt||(upper&&std::min(std::abs(mouse.x-up),std::abs(mouse.x-fade))<7))
                    handle=std::abs(mouse.x-up)<std::abs(mouse.x-fade)?2:3;
                else if(std::abs(mouse.x-a)<7)handle=0;
                else if(std::abs(mouse.x-b)<7)handle=1;
                else if(mouse.x>a&&mouse.x<b)handle=4;
                pointer(handle==4?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_ResizeEW);
                hint(row,tr("Края меняют зону. Верхние точки или Alt меняют затухание. Перетащите середину, чтобы сдвинуть зону.",
                            "Drag the edges to resize. Drag top handles or use Alt for fades. Drag the middle to move the zone."));
                if(pressed){
                    parallel.lane=i;parallel.handle=handle;parallel.start=left;parallel.end=right;
                    startDrag(key,m.p[split::selector],m.name());
                }
            }
        }
        auto x=at(m.p[split::selector]);
        line(x,g.y-1,x,g.bottom()+4,pal.ink,1.4f);
        dl->AddTriangleFilled({x-5,g.y-2},{x+5,g.y-2},{x,g.y+6},pal.ink);
        if(hit(r)&&!active(key)){
            parallel.handle=5;startDrag(key,m.p[split::selector],m.name());
        }
        if(live&&down&&active(key)){
            auto* p=m.p.data()+split::part(clamp(parallel.lane,0,count-1));
            float pos=g.nx(mouse.x)*127,point=std::round(pos);
            auto original=m.p;
            switch(parallel.handle){
                case 0:p[split::First]=std::min(point,p[split::Last]);break;
                case 1:p[split::Last]=std::max(p[split::First],point);break;
                case 2:p[split::FadeIn]=std::max(0.f,std::min(p[split::Last],point)-p[split::First]);break;
                case 3:p[split::FadeOut]=std::max(0.f,p[split::Last]-std::max(p[split::First],point));break;
                case 4:{
                    float delta=clamp(std::round((mouse.x-drag.from.x)*127/g.w),-parallel.start,127-parallel.end);
                    p[split::First]=parallel.start+delta;p[split::Last]=parallel.end+delta;
                }break;
                default:m.p[split::selector]=pos;break;
            }
            if(original!=m.p){auto changed=m.p;m.p=original;mark();m.p=changed;}
        }
    }else{
        R g=r.pad(12,9);
        float h=g.h/count,side=clamp(r.w*.13f,25.f,63.f);
        circ(g.x+6,g.cy(),5,pal.muted);circ(g.right()-6,g.cy(),5,pal.mint);
        for(int i=0;i<count;++i){
            auto color=colors[i];
            auto a=split::part(i);
            bool enabled=m.p[a+split::Active]>.5f;
            float y=g.y+(i+.5f)*h;
            R row{g.x+side,y-std::min(24.f,h*.425f),g.w-side*2,std::min(h*.85f,48.f)};
            auto draw=[&](float from,float to,bool outgoing){
                float bend=(from+to)*.5f,ya=outgoing?y:g.cy(),yb=outgoing?g.cy():y;
                auto level=meters.bandsByDevice[m.id].levels[i];
                dl->AddBezierCubic({from,ya},{bend,ya},{bend,yb},{to,yb},alpha(color,enabled?183:74),1.5f+(outgoing?std::min(2.f,level*3):0.f));
            };
            draw(g.x+6,row.x,false);draw(row.right(),g.right()-6,true);
            box(row,blend(pal.graph,color,parallel.lane==i?.15f:.07f),4);
            outline(row,alpha(color,parallel.lane==i?196:73),4);
            if(row.h>=16){
                string names;
                for(auto& child:bus().fx)if(child.parent==m.id&&child.branch==i){
                    if(!names.empty())names+="   →   ";
                    names+=child.name();
                }
                if(names.empty())names=tr("Без эффектов","Dry signal");
                text(row.left(32),fmt("%c",'A'+i),12.5f,color,Strong,Center);
                text(row.sub(34,0,row.w-42,row.h),names,13,enabled?pal.text:pal.muted,Strong);
                hint(row,names);
            }
            if(hot(row))pointer();
            if(hit(row))parallel.lane=i;
        }
    }
    unclip();
}
}
