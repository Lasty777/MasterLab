#include "studio.hpp"

namespace ml::ui {
namespace {
string cleanNumber(double n){
    auto s=fmt("%.6f",n);
    while(s.ends_with('0'))s.pop_back();
    if(s.ends_with('.'))s.pop_back();
    return s;
}
}
void Studio::curveValue(int which){
    auto& d=curveDraft;auto& layer=d.active();
    auto& pts=layer.curve.points;
    int index=d.edit.node;
    if(which>=2&&(index<0||index>=int(pts.size())))return;
    double span=layer.duration(d.length);
    auto range=clipRange(current()->midi,d.edit.lane);
    double v=0,lo=0,hi=0;string name;
    switch(which){
    case 0:name=tr("Длина огибающей в четвертях","Envelope period in quarter notes");
        v=span;lo=.0001;hi=864000;break;
    case 1:name=tr("Сдвиг в четвертях","Offset in quarter notes");
        v=layer.offset;lo=-864000;hi=864000;break;
    case 2:name=tr("Позиция в четвертях","Point position in quarter notes");
        v=pts[index].t*span;
        lo=index?(pts[index-1].t+1.e-9)*span:0;
        hi=index+1<int(pts.size())?(pts[index+1].t-1.e-9)*span:span;
        break;
    case 3:name=range.title.get();v=pts[index].value;lo=range.min;hi=range.max;break;
    default:name=tr("Кривизна сегмента, %","Segment curvature, %");v=pts[index].bend*100;lo=-98.5;hi=98.5;break;
    }
    stopCue();returnTo=Window::ClipCurves;
    prompt(name,cleanNumber(v),[this,which,index,span,lo,hi](string text){
        auto& d=curveDraft;auto& layer=d.active();
        std::replace(text.begin(),text.end(),',','.');
        double value;
        try{
            size_t end=0;
            value=std::stod(text,&end);
            if(end!=text.size()||!std::isfinite(value)||value<lo||value>hi)throw Error("");
        }catch(...){
            d.warning=tr("Значение вне диапазона","Value out of range");return;
        }
        curveChange();
        if(which==0)layer.period=value;
        else if(which==1)layer.offset=value;
        else{
            auto& p=layer.curve.points.edit()[index];
            if(which==2)p.t=clamp(value/span,0.,1.);
            else if(which==3)p.value=float(value);
            else {p.bend=float(value*.01);p.hold=false;}
        }
        curveScale();
    },cleanNumber(lo)+" … "+cleanNumber(hi));
}
void Studio::curveInspector(R r){
    auto& d=curveDraft;auto& layer=d.active();auto& points=layer.curve.points;
    auto& selected=d.edit.node;
    bool empty=points.empty(),linked=layer.period==0;
    auto ink=colors[d.edit.lane];
    auto param=clipRange(current()->midi,d.edit.lane);
    box(r,pal.head,7);
    auto b=r.pad(13,11);
    auto row=b.top(27);
    float w=(b.w-7)*.5f;
    text(row.left(b.w-78),param.title.get(),15.2f,pal.ink,Strong);
    if(button(row.end(69).left(32),ic::Power,{},empty?Disabled:layer.active()?Active:Fill,
              tr("Включить эту огибающую","Enable this envelope"),15,layer.active()?ink:pal.muted))curveTools(7);
    if(button(row.end(31),ic::Trash2,{},empty?Disabled:Plain,tr("Очистить огибающую","Clear envelope"),15,pal.red)){
        curveTools(3);return;
    }
    for(int k=0;k<2;++k){
        auto link=b.sub(k*(w+7),38,w,30);
        auto tip=k?tr("Задайте собственный цикл, короче или длиннее клипа","Choose an independent length, shorter or longer than the clip"):
                   tr("Длина меняется вместе с клипом","Follow the clip's duration");
        if(button(link,k?ic::Unlink:ic::Link2,k?tr("Свободно","Unlinked"):tr("С клипом","Linked"),
                  bool(k)==linked?Fill:Active,tip,12.5f)&&bool(k)==linked){
            curveChange();layer.period=k?d.length:0;
            if(!k)layer.offset=0;
        }
    }
    double length=layer.duration(d.length);
    auto label=[&](int i,float y,const char* s){text(b.sub(i*(w+7),y,w,20),s,12.1f,pal.muted,Strong);};
    label(0,77,tr("Длина, четв.","Length, beats"));label(1,77,tr("Сдвиг, четв.","Offset, beats"));
    auto positions=b.sub(0,101,b.w,29);
    if(button(positions.left(w),nullptr,cleanNumber(length),Fill,
              tr("Точная длина в четвертях. Ручной ввод отвяжет цикл от клипа.","Exact period in quarter notes. Typing a value unlinks the envelope."),13.2f)){
        curveValue(0);return;
    }
    if(button(positions.end(w),nullptr,cleanNumber(layer.offset),Fill,
              tr("Положительный сдвиг начинает чтение с более поздней точки","Positive offsets read from a later position"),13.2f)){
        curveValue(1);return;
    }
    auto loops=b.sub(0,137,b.w,28);
    if(button(loops.left(w),ic::Repeat2,tr("Цикл","Loop"),linked?Disabled:layer.loop?Active:Subtle,
              tr("Повторять огибающую по кругу","Loop the envelope"),12.6f)){
        curveChange();layer.loop=!layer.loop;
    }
    if(button(loops.end(w),ic::RotateCcw,tr("Сброс","Restart"),linked?Disabled:layer.restart?Active:Subtle,
              tr("Начинать огибающую заново с каждым повтором клипа в сцене","Restart with each repeat of the clip in Session"),12.6f)){
        curveChange();layer.restart=!layer.restart;
    }
    box(b.sub(0,175,b.w,1),pal.border);
    auto title=b.sub(0,185,b.w,27);
    int n=int(points.size());bool valid=selected>=0&&selected<n;
    text(title.left(b.w-87),valid?fmt(tr("Точка   %d / %d","Point   %d / %d"),selected+1,n):tr("Точка","Point"),13,pal.text,Strong);
    auto jump=[&](int pos){
        selected=clamp(pos,0,n-1);
        auto u=points[selected].t;
        if(u<d.origin||u>d.origin+d.span)d.origin=clamp(u-d.span*.5,0.,1.-d.span);
    };
    if(button(title.end(86).left(27),ic::ChevronLeft,{},valid&&selected>0?Plain:Disabled,tr("Назад","Previous"),15))jump(selected-1);
    if(button(title.end(57).left(27),ic::ChevronRight,{},selected+1<n?Plain:Disabled,tr("Дальше","Next"),15))jump(selected+1);
    if(button(title.end(27),ic::X,{},valid?Plain:Disabled,tr("Удалить точку · Del","Remove point · Del"),15,pal.red)){
        curveRemove(selected);return;
    }
    if(!valid){
        glyph(b.sub(0,222,b.w,42),ic::Spline,pal.faint,24);
        text(b.sub(0,270,b.w,20),tr("Выберите точку на графике","Pick a point on the graph"),13.5f,pal.muted,Strong,Center);
        text(b.sub(0,293,b.w,20),tr("для точного ввода","for precise entry"),13.5f,pal.muted,Regular,Center);
        return;
    }
    auto pt=points[selected];
    label(0,217,tr("Позиция","Position"));label(1,217,tr("Значение","Value"));
    auto details=b.sub(0,240,b.w,31);
    if(button(details.left(w),nullptr,cleanNumber(pt.t*length),Fill,tr("Ввести позицию","Type position"),13)){
        curveValue(2);return;
    }
    if(button(details.end(w),nullptr,param.value(pt.value),Fill,tr("Ввести значение","Type value"),13,ink)){
        curveValue(3);return;
    }
    auto shape=b.sub(0,282,b.w,31);
    bool next=selected+1<n;
    if(button(shape.left(w),pt.hold?ic::CornerDownRight:ic::Spline,pt.hold?tr("Ступень","Hold"):tr("Кривая","Curve"),
              next?pt.hold?Active:Fill:Disabled,tr("До следующей точки · двойной щелчок","Until next point · double click"),12.5f)){
        curveChange();points.edit()[selected].hold=!pt.hold;
    }
    auto bend=shape.end(w);
    float amount=pt.bend*100;
    bool adjust=next&&!pt.hold;
    if(adjust&&hot(bend)&&pressed&&ctrl){curveValue(4);return;}
    if(field(bend,amount,valueParam(tr("Кривизна","Bend"),-98.5f,98.5f,0,.5f,Unit::Percent),
             false,tr("Кривизна · Ctrl для точного ввода","Bend · Ctrl for exact entry"),adjust?pal.text:pal.faint,false)&&adjust){
        curveChange(down);points.edit()[selected].bend=amount*.01f;
    }
}
}
