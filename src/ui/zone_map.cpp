#include "studio.hpp"
namespace ml::ui {
void Studio::zoneMap(R bounds){
    auto& d=zones;
    auto& activeRow=d.bank[d.choice];
    bool velocity=d.view==1;
    auto base=velocity?1:0;
    auto n=128-base;
    auto field=bounds.top(bounds.h-62);
    box(field,pal.graph,6);
    auto grid=field.pad(6,5);
    float numberWidth=d.bank.size()>999?36.f:27.f;
    grid=grid.end(grid.w-numberWidth);
    auto top=grid.top(16);
    grid=grid.foot(grid.h-20);
    float step=grid.w/n;
    auto x=[&](int i){return grid.x+(i-base)*step;};
    auto index=[&]{return clamp(base+int((mouse.x-grid.x)/step),base,127);};
    auto visible=std::max(1,int(grid.h/21));
    scroll(field,d.scroll,int(d.bank.size()),visible,2);
    auto rowHeight=grid.h/visible;
    auto keyName=[&](int key){return velocity?std::to_string(key):noteName(key);};
    int target=velocity?int(d.velocity):d.previewKey;
    auto tint=velocity?pal.accent:pal.mint;
    for(int k=base;k<128;++k){
        int div=velocity?16:12;
        bool strong=k%div==0;
        if(!velocity){
            int note=k%12;
            if(note==1||note==3||note==6||note==8||note==10)box({x(k),grid.y,step,grid.h},alpha(pal.base,145));
        }
        if(k==base||strong){
            line(x(k),grid.y,x(k),grid.bottom(),pal.line);
            text({x(k)+2,top.y,50,top.h},keyName(k),10.8f,pal.muted,Mono);
        }
        if(!velocity&&d.notes[k])box({x(k),grid.y,step,grid.h},alpha(tint,65));
    }
    if(velocity)text(top.end(39),"127",10.8f,pal.muted,Mono,Right);
    float cur=x(target)+step*.5f;
    box({cur-1,grid.y,2,grid.h},alpha(pal.gold,78));
    for(int i=0;i<visible;++i){
        int idx=i+d.scroll;
        auto slot=grid.sub(0,rowHeight*i,grid.w,rowHeight);
        if(i)box(slot.top(1),alpha(pal.line,119));
        if(idx>=int(d.bank.size()))continue;
        auto& row=d.bank[idx];auto& range=velocity?row.vel:row.keys;
        bool chosen=d.choice==idx;
        auto c=row.muted?pal.muted:colors[idx%8];
        text(slot.shift(-numberWidth).left(numberWidth-2),fmt("%02d",idx+1),10.8f,c,Mono,Center);
        if(chosen||hot(slot))box(slot,alpha(c,chosen?23:16),3);
        auto zone=slot.pad(0,3);
        zone.x=x(range.lo);zone.w=(range.hi-range.lo+1)*step;
        auto solid=zone;
        solid.x+=range.fadeIn*step;
        solid.w-=step*(range.fadeIn+range.fadeOut);
        C paint=alpha(c,row.muted?40:chosen?146:88);
        if(solid.w>0)box(solid,paint);
        if(range.fadeIn)horizontal(zone.left(range.fadeIn*step),alpha(c,14),paint);
        if(range.fadeOut)horizontal(zone.end(range.fadeOut*step),paint,alpha(c,14));
        if(chosen||hot(slot)){
            outline(zone,alpha(c,chosen?230:152),2);
            if(zone.w>13){
                box(zone.left(3).pad(0,2),c,1);
                box(zone.end(3).pad(0,2),c,1);
            }
        }
        if(!velocity){
            auto px=x(int(row.zone.root))+.5f*step;
            if(chosen||row.keys.contains(int(row.zone.root))){
                line(px,zone.y-1,px,zone.bottom(),pal.gold,1.8f);
                if(chosen)circ(px,zone.y+1,2.5f,pal.gold);
            }
        }
        if(zone.w>88){
            string tail=row.sequence>1?fmt("   ·   %d/%d",row.step,row.sequence):"";
            text(zone.pad(8,0),keyName(range.lo)+" – "+keyName(range.hi)+tail,
                 std::min(12.f,zone.h-1),row.muted?pal.muted:pal.ink,Strong,Center);
        }
        if(hot(slot)&&!drag.key){
            int key=index();
            int part=0;
            if(std::abs(mouse.x-zone.x)<=4)part=1;
            else if(std::abs(mouse.x-zone.right())<=4)part=2;
            else if(mouse.x<zone.x||mouse.x>zone.right())part=3;
            pointer(part==1||part==2?ImGuiMouseCursor_ResizeEW:part==0?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_Hand);
            hint(slot,row.name+"   ·   "+keyName(key)+tr("   ·   Тяните края, центр или пустое место. Правая кнопка задаёт опорную ноту или Velocity.",
                "   ·   Drag edges, body or empty space. Right-click for root or velocity."));
            if(hit(slot)||context(slot))zoneChoose(idx,false);
            if(context(slot)){
                if(velocity)d.velocity=float(key);
                else{row.zone.root=float(key);d.previewKey=key;}
                d.refresh=true;
            }
            if(hit(slot)){
                startDrag(0x584911,0);d.anchor=key;d.original=range;d.dragPart=part;d.dragRow=idx;
            }
        }
    }
    if(active(0x584911)&&down&&d.dragRow>=0&&d.dragRow<int(d.bank.size())){
        auto& row=d.bank[d.dragRow];
        auto& region=velocity?row.vel:row.keys;
        int now=index();
        auto a=d.original;
        if(d.dragPart==1)a.lo=std::min(now,a.hi);
        if(d.dragPart==2)a.hi=std::max(now,a.lo);
        if(d.dragPart==3){a.lo=std::min(now,d.anchor);a.hi=std::max(now,d.anchor);}
        if(!d.dragPart){
            int shift=clamp(now-d.anchor,base-a.lo,127-a.hi);
            a.hi+=shift;a.lo+=shift;
        }
        a.constrain(base);
        if(region.lo!=a.lo||region.hi!=a.hi){region=a;d.refresh=true;}
    }
    const auto& focus=velocity?activeRow.vel:activeRow.keys;
    box({x(focus.lo),grid.y-3,step*(focus.hi-focus.lo+1),2},tint,1);
    zoneKeyboard(bounds.foot(53).pad(6,0).end(grid.w));
}
}
