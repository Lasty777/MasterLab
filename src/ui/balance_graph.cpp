#include "studio.hpp"
#include <numeric>
namespace ml::ui {
void Studio::balanceTable(R r){
    auto& d=balancing;
    const auto& channels=d.study->channels;
    int total=int(channels.size());
    box(r,pal.graph,7);
    auto top=r.top(32);
    box(top,pal.head,6);box(top.foot(6),pal.head);
    auto body=r.foot(r.h-35);
    int visible=std::max(1,int(body.h/32));
    float h=std::min(body.h/std::min(total,visible),42.f);
    auto selectRow=[&](int i){
        if(i==d.selected)return;
        d.selected=i;
        bool playingSolo=d.solo&&cuePlay;
        if(!channels[i].audible||channels[i].role==ChannelRole::Return)d.solo=false;
        if(playingSolo)balancePlay();
    };
    float name=std::min(r.w*.26f,224.f);
    float meter=r.w-name-365;
    auto header=[&](R area,const char* label,int key,const char* tip,Align align=Center){
        bool on=d.sort==key&&key;
        if(hot(area)){hint(area,tip);pointer();}
        if(hit(area)){
            d.sort=on?0:key;d.scroll=0;
        }
        C tint=on?pal.mint:hot(area)?pal.ink:pal.muted;
        if(on)glyph(area.end(11),ic::ArrowDown,tint,11);
        text(area.left(area.w-(on?9:0)),label,11.9f,tint,Strong,align);
    };
    header(top.sub(13,0,name-18,32),tr("Канал","Channel"),0,tr("Исходный порядок каналов","Original channel order"),Left);
    header(top.sub(name,0,meter,32),tr("Уровень и пик","Level and peak"),1,
       tr("RMS и истинный пик от −60 до 0 дБ. Сортировать по RMS.","RMS and true peak from −60 to 0 dB. Sort by RMS."));
    header(top.sub(name+meter,0,76,32),"LUFS I",2,tr("Сортировать по громкости","Sort by loudness"));
    header(top.sub(name+meter+76,0,76,32),"dBTP",3,tr("Сортировать по истинному пику","Sort by true peak"));
    header(top.sub(name+meter+152,0,77,32),tr("Фаза","Phase"),4,tr("Сначала каналы с низкой стереокорреляцией","Show low stereo correlation first"));
    header(top.sub(name+meter+229,0,119,32),tr("Поправка","Adjustment"),5,tr("Показать самые большие поправки","Show largest adjustments first"));
    vector<int> order(total);
    std::iota(order.begin(),order.end(),0);
    if(d.sort){
        auto score=[&](int i){
            const auto& s=channels[i].sound;
            if(d.sort==1)return s.rms;
            if(d.sort==2)return s.integrated;
            if(d.sort==3)return s.truePeak;
            if(d.sort==4)return s.truePeak>-120?-s.correlation:-10.f;
            return std::abs(d.plan.moves[i].db);
        };
        std::stable_sort(order.begin(),order.end(),[&](int a,int b){return score(a)>score(b);});
    }
    scroll(body,d.scroll,total,visible,2);
    if(live&&!nextFocus&&!menuOpen()&&!drag.key){
        int step=int(ImGui::IsKeyPressed(ImGuiKey_DownArrow))-int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
        if(step){
            int pos=int(std::find(order.begin(),order.end(),d.selected)-order.begin());
            int next=clamp(pos+step,0,total-1);selectRow(order[next]);
            d.scroll=clamp(d.scroll,std::max(0,next-visible+1),next);
        }
    }
    scrollbar(body.end(7).pad(1,2),d.scroll,total,visible);
    for(int k=0;k<visible&&k+d.scroll<total;++k){
        int i=order[d.scroll+k];
        const auto& c=channels[i];const auto& s=c.sound;const auto& m=d.plan.moves[i];
        auto row=body.sub(3,h*k,r.w-12,h).pad(0,1.5f);
        C tint=colors[c.color%8];
        bool active=c.audible&&s.samplePeak>-130,selected=d.selected==i;
        if(selected||hot(row))box(row,selected?alpha(tint,29):pal.head,5);
        if(hot(row))pointer();
        if(selected)box(row.left(3).pad(0,3),tint,2);
        auto mark=row.sub(5,0,28,row.h);
        bool enabled=m.block==BalanceBlock::None,excluded=m.block==BalanceBlock::Excluded;
        if(enabled||excluded){
            if(icon(mark,enabled?ic::SquareCheck:ic::Square,
                enabled?tr("Оставить исходный уровень","Keep the original level"):tr("Включить в расчёт","Include in adjustment"),
                false,enabled?tint:pal.muted,17)){
                if(enabled)d.config.exclude.insert(c.id);else d.config.exclude.erase(c.id);
            }
        }else glyph(mark,m.block==BalanceBlock::Focus?ic::Crosshair:ic::LockKeyhole,m.block==BalanceBlock::Focus?pal.gold:pal.faint,14);
        if(hit(row)&&!mark.has(mouse))selectRow(i);
        auto tag=row.sub(35,0,26,row.h);
        if(c.role==ChannelRole::Track)text(tag,fmt("%02d",c.index+1),11.8f,active?tint:pal.faint,Mono,Center);
        else glyph(tag,c.role==ChannelRole::Group?ic::FolderTree:ic::CornerDownRight,active?tint:pal.faint,14);
        auto label=row.sub(66,0,name-76,row.h);
        text(label,c.name,13,active?pal.ink:pal.muted,Strong);
        hint(label,c.name+"   ·   "+balanceReason(m.block));
        auto bar=row.sub(name+2,(row.h-8)*.5f,meter-10,8);
        box(bar,pal.control,2);
        auto x=[&](float v){return clamp((v+60.f)/60,0.f,1.f)*bar.w;};
        if(active){
            horizontal(bar.left(x(s.rms)),alpha(tint,110),tint);
            float peak=x(s.truePeak);
            line(bar.x+peak,bar.y-2,bar.x+peak,bar.bottom()+2,s.truePeak>0?pal.red:tint,1.8f);
        }
        for(int db=1;db<5;++db)box(bar.sub(std::floor(bar.w*db/5),0,1,8),alpha(pal.base,165));
        hint(bar.pad(0,-7),fmt("RMS   %s dBFS     ·     Peak   %s dBTP",level(s.rms).c_str(),level(s.truePeak).c_str()));
        auto at=[&](float left,float w){return row.sub(name+meter-3+left,0,w,row.h);};
        text(at(0,76),level(s.integrated),13,active?pal.ink:pal.faint,Mono,Center);
        text(at(76,76),level(s.truePeak),13,s.truePeak>0?pal.red:s.truePeak>-1?pal.gold:active?pal.text:pal.faint,Mono,Center);
        text(at(152,77),active?fmt("%+.2f",s.correlation):"–",12.6f,!active?pal.faint:s.correlation<0?pal.gold:pal.muted,Mono,Center);
        auto change=at(229,119);
        if(enabled){
            C col=m.db>0?pal.mint:m.db<0?pal.blue:pal.muted;
            if(m.change())box(change.pad(15,(row.h-23)*.5f),alpha(col,24),5);
            text(change,fmt("%+.1f dB",m.db),12.8f,col,Mono,Center);
            if(m.capped)circ(change.right()-9,row.cy(),2.5f,pal.gold);
            hint(change,m.capped?tr("Поправку ограничил пик или предел изменения","Adjustment limited by peak margin or trim range"):
                fmt("Trim   %+.1f   →   %+.1f dB",c.trim,c.trim+m.db));
        }else text(change,balanceReason(m.block),12.3f,m.block==BalanceBlock::Focus?pal.gold:pal.muted,Strong,Center);
    }
}
void Studio::balanceDetail(R area){
    auto& d=balancing;auto& scan=*d.study;
    auto& c=scan.channels.at(d.selected);auto& m=d.plan.moves.at(d.selected);
    C tint=colors[c.color%8];
    box(area,pal.head,7);
    R r=area.pad(13,10);
    auto top=r.top(26);
    auto name=top.left(r.w*.25f);
    text(name,c.name,14.4f,tint,Bold);
    auto peaks=top.end(160);
    if(button(peaks,ic::MapPin,timecode(c.peakPosition),c.sound.samplePeak>-120?Subtle:Disabled,
        tr("Перейти к наибольшему пику канала","Seek to the highest channel peak"),12.6f)){
        d.head=clamp(c.peakPosition,scan.from,scan.to-.002);
        if(cuePlay)transport.seek(d.head);
    }
    auto info=top.sub(name.w+4,0,r.w-name.w-169,26);
    auto label=fmt(tr("Активность  %.0f%%     ·     Крест-фактор  %.1f dB","Activity  %.0f%%     ·     Crest factor  %.1f dB"),c.activity*100,c.sound.crest);
    text(info,label,12.3f,pal.text,Regular,Center);
    hint(info,tr("Доля участков по 100 мс с RMS выше −55 дБ и разница между пиком и RMS",
       "Share of 100 ms intervals above −55 dB RMS and peak-to-RMS ratio"));
    auto scope=r.sub(0,34,r.w,r.h-74);
    auto curve=scope.left(scope.w*.548f);
    auto bands=scope.end(scope.w-curve.w-10);
    box(curve,pal.graph,5);box(bands,pal.graph,5);
    auto view=curve.pad(8,5);auto bottom=view.foot(15);
    auto graph=view.top(view.h-18);
    float w=graph.w/float(c.envelope.size());
    auto y=[&](float db){return graph.bottom()-graph.h*clamp((db+60)/63.f,0.f,1.f);};
    for(float v:{-48.f,-24.f,-6.f})line(graph.x,y(v),graph.right(),y(v),pal.line);
    for(int i=0;i<int(c.envelope.size());++i){
        float db=c.envelope[i];
        if(db<=-60)continue;
        float x=graph.x+i*w,top=y(db);
        gradient({x,top,std::max(1.f,w-.6f),graph.bottom()-top},alpha(tint,205),alpha(tint,39));
        if(m.change())box({x,y(db+m.db),w,1.5f},pal.ink);
    }
    auto time=[&](double t){return graph.x+graph.w*float((t-scan.from)/(scan.to-scan.from));};
    float pos=clamp(time(cuePlay?transport.position():d.head),graph.x,graph.right());
    line(pos,graph.y,pos,graph.bottom(),pal.gold,1.5f);
    circ(pos,graph.y+1,2.4f,pal.gold);
    text(bottom.left(84),timecode(scan.from,false),11,pal.muted,Mono);
    text(bottom.end(84),timecode(scan.to,false),11,pal.muted,Mono,Right);
    text(bottom,tr("Пики · B белым","Peaks · B in white"),11.3f,pal.text,Strong,Center);
    if(hot(curve)){
        pointer();
        float fraction=graph.nx(mouse.x);
        double x=std::lerp(scan.from,scan.to,double(fraction));
        int bin=std::min(127,int(fraction*128));
        line(time(x),graph.y,time(x),graph.bottom(),alpha(pal.ink,110));
        hint(curve,timecode(x)+"   ·   "+level(c.envelope[bin])+" dBFS");
        if(hit(curve)){d.head=clamp(x,scan.from,scan.to-.002);if(cuePlay)transport.seek(d.head);}
    }
    auto plot=bands.pad(5,5);
    auto space=plot.w/10;
    const char* labels[]={"20","60","120","240","480","950","1.9k","3.8k","7.6k","15k"};
    for(int i=0;i<10;++i){
        auto column=plot.sub(i*space,0,space,plot.h);
        auto graph=column.top(plot.h-18).pad(3,0);
        float fraction=clamp((toDb(std::sqrt(c.energy[i]))+54)/54.f,0.f,1.f);
        C col=blend(pal.mint,pal.accent,i/9.f);
        box(graph,alpha(pal.line,119),2);
        if(fraction>0){
            auto fill=graph.foot(graph.h*fraction);
            gradient(fill,alpha(col,hot(column)?230:178),alpha(col,30));
            box(fill.top(2),col);
        }
        text(column.foot(15),labels[i],11,pal.muted,Mono,Center);
        hint(column,fmt("%d – %d Hz   ·   %.2f%%",mixBands[i],mixBands[i+1],c.energy[i]*100));
    }
    auto bottomRow=r.foot(30);
    auto gain=bottomRow.left(r.w*.47f);
    text(gain,fmt("Trim    %+.1f   →   %+.1f dB",c.trim,c.trim+m.db),13.1f,pal.text,Mono);
    if(m.block==BalanceBlock::None){
        auto fine=bottomRow.end(r.w*.53f);
        auto title=tr("Вручную","Fine trim");
        text(fine.left(80),title,12.7f,pal.text,Strong);
        auto param=valueParam(title,-12,12,0,.1f,Unit::dB);
        if(!d.config.fine.contains(c.id))d.computed.fine.try_emplace(c.id,0.f);
        auto& offset=d.config.fine[c.id];
        fader(fine.sub(80,0,fine.w-173,30),offset,param,tint,false,false);
        field(fine.end(81),offset,param,false,tr("Добавить к расчёту. Предел и защита пиков сохранятся.",
              "Add a manual offset within the range and peak limits."),tint);
    }else text(bottomRow.end(r.w*.53f),balanceReason(m.block),13,pal.muted,Strong,Right);
}
}
