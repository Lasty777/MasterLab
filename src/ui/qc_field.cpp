#include "studio.hpp"
#include "audio/field_scan.hpp"

namespace ml::ui {
void Studio::qcEqualize(int index){
    if(!report.field||scanIsExport||index<0||index>=int(report.field->peaks.size()))return;
    if(qc.serial!=revision){message(tr("Сначала обновите анализ","Analyze the edited project again"),true);return;}
    auto& fx=doc.master.fx;
    if(fx.size()>=maxSlots){message(tr("Мастер-цепь заполнена","Master rack is full"),true);return;}
    auto p=report.field->peaks[index];
    stopCue();close();
    Slot eq(Fx::Eq);
    for(int i=0;i<bands;++i)eq.p[i*eqStride+5]=0;
    int pos=int(fx.size());
    if(pos&&fx.back().type==Fx::Limiter&&!fx.back().parent)--pos;
    rememberChange(tr("Эквалайзер по отчёту","EQ from measurement"));
    placePeak(eq,p,-2,0);
    auto id=eq.id;
    fx.insert(fx.begin()+pos,std::move(eq));
    focusBus(0,true);focusFx(id);rackScroll=std::max(0,pos-4);
    seek(p.seconds);
    message(fmt(tr("Новый эквалайзер   ·   %.1f Гц   ·   −2 дБ   ·   Ctrl + Z для отмены",
                   "New EQ   ·   %.1f Hz   ·   −2 dB   ·   Ctrl + Z to undo"),p.hz));
}
void Studio::qcField(R b){
    auto& q=qc;
    auto& f=*report.field;
    auto& total=f.total;
    auto energy=[&](float v){return v<-120?string("−∞"):fmt("%.1f",v);};
    auto metric=[&](int i,const char* caption,string value,C c,string tip){
        float w=(b.w-32)/5;
        auto r=b.sub(i*(w+8),0,w,64);
        box(r,pal.head,6);
        text(r.sub(12,5,w-22,18),caption,12,pal.muted,Strong);
        text(r.sub(11,24,w-21,35),value,21,c,Mono);
        hint(r,tip);
    };
    float loss=total.monoDb();
    metric(0,tr("Корреляция","Correlation"),total.validPair()?fmt("%+.3f",total.correlation()):"—",
        total.correlation()<0?pal.red:pal.mint,tr("Корреляция левого и правого канала","Left/right correlation over the whole mix"));
    metric(1,tr("В моно, дБ","Mono, dB"),total.valid()?energy(loss):"—",loss<-6&&total.valid()?pal.gold:pal.blue,
        tr("Уровень (L + R) / 2 относительно стерео RMS","Level of (L + R) / 2 relative to stereo RMS"));
    metric(2,tr("Доля Side","Side energy"),total.valid()?fmt("%.1f%%",total.sidePercent()):"—",pal.accent,
        tr("Доля энергии разностной составляющей","Energy of the difference signal relative to the stereo total"));
    metric(3,"Mid RMS · dBFS",total.valid()?energy(toDb(total.mid())):"—",pal.text,"(L + R) / 2");
    metric(4,"Side RMS · dBFS",total.valid()?energy(toDb(total.side())):"—",pal.text,"(L − R) / 2");
    auto body=b.sub(0,75,b.w,b.h-75);
    auto left=body.left(std::round(body.w*.453f)),right=body.end(body.w-left.w-11);
    auto graph=left.top(left.h-112);
    auto events=left.foot(102);
    for(auto r:{graph,events,right})box(r,pal.graph,6);
    auto head=graph.top(37).pad(14,0);
    text(head.left(head.w-87),tr("КОРРЕЛЯЦИЯ ПО ЧАСТОТАМ","CORRELATION BY FREQUENCY"),12,pal.text,Strong);
    text(head.end(95),fmt("FFT %d",f.fftSize),11.8f,pal.muted,Mono,Right);
    auto plot=graph.sub(11,58,graph.w-22,graph.h-90);
    const char* centers[]={"35","85","170","340","675","1.3k","2.7k","5.4k","12k"};
    for(int i=0;i<int(f.bands.size());++i){
        auto& m=f.bands[i];
        float w=plot.w/9;
        auto col=plot.sub(i*w+1.5f,0,w-3,plot.h);
        auto area=col.sub(0,-20,col.w,col.h+42);
        float v=m.correlation();
        C tint=!m.validPair()?pal.muted:v<0?pal.red:v<.25f?pal.gold:pal.mint;
        box(col,pal.control,3);
        if(m.validPair()){
            auto height=std::abs(v)*col.h*.48f;
            auto bar=R{col.x+3,v>0?col.cy()-height:col.cy(),col.w-6,height};
            if(height>0){
                dl->AddRectFilledMultiColor(bar.a(),bar.b(),alpha(tint,v>0?218:80),alpha(tint,v>0?218:80),
                    alpha(tint,v<0?218:80),alpha(tint,v<0?218:80));
                float edge=v>0?bar.y:bar.bottom();
                line(bar.x,edge,bar.right(),edge,tint,1.5f);
            }
        }
        line(col.x,col.cy(),col.right(),col.cy(),pal.border);
        text(area.top(17),m.validPair()?fmt("%+.2f",v):"—",11.3f,tint,Mono,Center);
        text(area.foot(17),centers[i],11.4f,pal.muted,Mono,Center);
        if(hot(area)){
            auto tip=fmt("%d – %d Hz",phaseEdges[i],std::min(f.rate/2,phaseEdges[i+1]));
            if(m.valid())tip+="     "+fmt("RMS %.1f dBFS     Side %.1f%%     Mono %s dB",toDb(m.rms()),m.sidePercent(),energy(m.monoDb()).c_str());
            hint(area,tip);
        }
    }
    auto eh=events.top(32).pad(11,0);
    text(eh,tr("ПОТЕРИ В МОНО","MONO CANCELLATION"),11.8f,pal.text,Strong);
    text(eh,fmt(tr("%.2f с","%.2f s"),f.negativeSeconds),12,pal.gold,Mono,Right);
    hint(eh,tr("Окна по 200 мс, RMS выше −70 dBFS и корреляция ниже −0,15. Приведены два наиболее заметных участка.",
               "200 ms windows with RMS above −70 dBFS and correlation below −0.15. The two strongest events are shown."));
    if(f.events.empty())text(events.pad(12,12).foot(53),tr("Участков с сильной противофазой нет","No significant negative correlation"),13,pal.mint,Strong,Center);
    for(int i=0;i<std::min(2,int(f.events.size()));++i){
        auto& e=f.events[i];
        auto row=events.sub(6,32+i*32,events.w-12,30);
        if(hot(row)||q.fieldEvent==i)box(row,q.fieldEvent==i?blend(pal.graph,pal.red,.14f):pal.control,4);
        glyph(row.left(32),ic::AudioLines,pal.red,15);
        hint(row,tr("Выделить участок для прослушивания","Select for listening"));
        text(row.sub(36,0,124,row.h),timecode((e.begin+e.end)*.5),13,pal.text,Mono);
        text(row.end(227).left(80),fmt("%+.3f",e.value.correlation()),13,pal.red,Mono,Right);
        text(row.end(126).left(116),string("Mono ")+energy(e.value.monoDb())+" dB",12.5f,pal.gold,Mono,Right);
        if(hit(row)){
            q.fieldEvent=i;q.selected=q.fieldPeak=-1;
            qcFocus((e.begin+e.end)*.5,true);
        }
    }
    auto inner=right.pad(10,0),rh=inner.top(38);
    text(rh.pad(4,0).left(277),tr("ЗАМЕТНЫЕ ПИКИ","PROMINENT PEAKS"),12,pal.text,Strong);
    text(rh,fmt(tr("%d из 12","%d of 12"),int(f.peaks.size())),11.8f,pal.muted,Mono,Right);
    auto lineText=[&](R row,string hz,string level,string quality,string when,bool header,bool selected){
        C color=header?pal.muted:pal.text;
        float sz=header?11.8f:13;
        auto font=header?Strong:Mono;
        text(row.sub(9,0,101,row.h),hz,sz,header?color:pal.mint,font);
        text(row.sub(114,0,76,row.h),level,sz,color,font,Right);
        text(row.sub(193,0,71,row.h),quality,sz,color,font,Right);
        text(row.end(171).left(123),when,sz,selected?pal.accent:color,font,Right);
        if(!header)glyph(row.end(39),selected?ic::LocateFixed:ic::Crosshair,selected?pal.accent:pal.muted,15);
    };
    auto headings=inner.sub(0,35,inner.w,21);
    lineText(headings,tr("Частота","Frequency"),"dBFS","Q",tr("Максимум","Strongest at"),true,false);
    hint(headings,tr("Усреднённый уровень спектра и время наибольшей энергии в ближайшей частотной ячейке",
                     "Average spectral level and time of the highest energy in the nearest frequency bin"));
    float h=std::min(31.f,(right.h-111)/std::max(8,int(f.peaks.size())));
    if(f.peaks.empty())text(inner,tr("Выраженные пики не найдены","No prominent peaks"),14,pal.muted,Regular,Center);
    for(int i=0;i<int(f.peaks.size());++i){
        auto& p=f.peaks[i];
        auto row=inner.sub(0,58+i*h,inner.w,h);
        if(q.fieldPeak==i||hot(row))box(row,q.fieldPeak==i?blend(pal.graph,pal.accent,.15f):pal.control,3);
        else if(i%2==0)box(row,alpha(pal.head,145),3);
        lineText(row,fmt("%.1f Hz",p.hz),fmt("%.1f",p.level),fmt("%.2f",p.q),timecode(p.seconds),false,i==q.fieldPeak);
        if(hit(row)){
            q.fieldPeak=i;q.selected=q.fieldEvent=-1;
            qcFocus(p.seconds,true);
        }
    }
    auto bottom=inner.foot(45).top(34);
    bool enable=q.fieldPeak>=0&&q.serial==revision&&!scanIsExport&&doc.master.fx.size()<maxSlots;
    auto help=q.fieldPeak<0?tr("Выберите пик, затем нажмите пробел","Choose a peak, then press Space"):
        tr("Добавить отдельный фильтр на мастер","Add a separate master EQ");
    text(bottom.left(bottom.w-164),help,12.5f,pal.muted);
    if(button(bottom.end(155),ic::Plus,tr("В EQ  −2 дБ","EQ  −2 dB"),enable?Active:Disabled,
        tr("Добавить эквалайзер с одной полосой перед конечным лимитером","Insert a one-band EQ before the final limiter")))qcEqualize(q.fieldPeak);
}
}
