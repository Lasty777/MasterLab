#include "studio.hpp"

namespace ml::ui {
void Studio::patternPanel(R r){
    auto& d=board;
    if(!down&&!ImGui::IsMouseDown(ImGuiMouseButton_Right)){d.stroke=0;d.changed=false;d.lastCell=-1;}
    auto key=[&](ImGuiKey k){return live&&!nextFocus&&ImGui::IsKeyPressed(k,false);};
    auto* currentPattern=patterns::find(doc,d.selected);
    if(!currentPattern&&!doc.patterns.empty()){patternSelect(doc.patterns.front().id);currentPattern=&doc.patterns.front();}
    Pattern x=currentPattern?*currentPattern:Pattern{};
    bool exists=bool(currentPattern),ready=exists&&!x.rows.empty();
    int count=int(x.rows.size());
    d.row=clamp(d.row,0,std::max(0,count-1));
    int pages=(x.steps+d.columns-1)/d.columns;
    d.page=clamp(d.page,0,pages-1);
    auto top=r.top(32);
    if(button(top.left(41),cuePlay?ic::Square:ic::Play,{},!ready?Disabled:cuePlay?Active:Bright,tr("Слушать по кругу · Пробел","Loop preview · Space"),16)
       ||(ready&&key(ImGuiKey_Space)))patternPlay(true);
    auto title=top.sub(50,0,clamp(r.w-841.f,155.f,225.f),32);
    if(select(title,exists?x.name:tr("Новый паттерн","New pattern"),
        tr("Переключить паттерн","Switch pattern"),exists?colors[x.color]:pal.text)){
        Choices rows;
        for(auto& a:doc.patterns)rows.emplace_back(a.name,[this,id=a.id]{patternSelect(id);},ic::Grid2x2,
            fmt("%d",a.steps),d.selected==a.id,false,colors[a.color]);
        if(exists)rows.emplace_back();
        rows.emplace_back(tr("Новый паттерн","New pattern"),[this]{patternAdd(0);},ic::Plus);
        pop(std::move(rows),title,249);
    }
    float right=title.right()+5;
    auto btn=[&](int i){return R{right+i*34,top.y,31,32};};
    if(icon(btn(0),ic::Plus,tr("Пустой паттерн","Empty pattern"))){patternAdd(0);return;}
    if(button(btn(1),ic::CopyPlus,{},exists?Plain:Disabled,tr("Скопировать паттерн","Duplicate pattern"),16)){patternAdd(4);return;}
    if(icon(btn(2),ic::Ellipsis,tr("Копия, название и связи","Versions, name and links")))patternMenu(btn(2),-1);
    auto undoButton=btn(3).shift(12),redoButton=btn(4).shift(12);
    line(right+107,top.y+6,right+107,top.bottom()-6,pal.line);
    bool back=button(undoButton,ic::Undo2,{},history.canUndo()?Plain:Disabled,tr("Отменить · Ctrl + Z","Undo · Ctrl + Z"),16)||(ctrl&&!shift&&key(ImGuiKey_Z));
    bool ahead=button(redoButton,ic::Redo2,{},history.canRedo()?Plain:Disabled,tr("Повторить · Ctrl + Shift + Z","Redo · Ctrl + Shift + Z"),16)||
        (ctrl&&(key(ImGuiKey_Y)||(shift&&key(ImGuiKey_Z))));
    if(back||ahead){
        stopCue();undo(ahead);d.changed=false;d.warning.clear();return;
    }
    bool resize=false;
    if(exists){
        auto steps=top.end(535).left(105);
        text(steps.left(51),tr("Шагов","Steps"),12.6f,pal.muted);
        float length=float(x.steps),swing=float(x.swing);
        if(field(steps.end(53),length,valueParam(tr("Длина в шагах","Length in steps"),1,128,16,1),false,
            tr("Колесо или перетаскивание · ПКМ — список","Scroll or drag · Right click for lengths"),pal.text,false)){
            x.steps=int(length);resize=true;
        }
        if(context(steps)){
            Choices rows;
            for(int n:{4,6,8,12,16,24,32,48,64,96,128})rows.emplace_back(std::to_string(n),[this,x,n]()mutable{
                x.steps=n;patternChange(x);
            },nullptr,"",n==x.steps);
            pop(std::move(rows),steps,108);
        }
        auto grid=top.end(420).left(78);
        if(select(grid,fmt("1/%d",x.grid*4),tr("Длительность шага","Step resolution"))){
            Choices rows;
            for(int n:{1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16})rows.emplace_back(fmt("1/%d",n*4),[this,x,n]()mutable{
                x.grid=n;patternChange(x);
            },nullptr,"",n==x.grid);
            pop(std::move(rows),grid,114);
        }
        auto sw=top.end(328).left(113);
        text(sw.left(49),"Swing",12.6f,pal.muted);
        if(field(sw.end(64),swing,valueParam("Swing",-49,49,0,1,Unit::Percent),false,{},pal.gold,false)){
            x.swing=int(swing);resize=true;
        }
        if(button(top.end(202).left(49),nullptr,std::to_string(d.columns),Fill,tr("16 или 32 шага на экране","Show 16 or 32 steps"))){
            int start=d.page*d.columns;d.columns=d.columns==16?32:16;d.page=start/d.columns;return;
        }
        if(button(top.end(146).left(29),ic::ChevronLeft,{},d.page?Subtle:Disabled,{},15)||key(ImGuiKey_PageUp)){
            d.page=std::max(0,d.page-1);d.follow=false;
        }
        if(button(top.end(115).left(84),nullptr,fmt("%d / %d",d.page+1,pages),d.follow?Active:Subtle,
            tr("Листать за курсором","Follow playhead")))d.follow=!d.follow;
        if(button(top.end(29),ic::ChevronRight,{},d.page+1<pages?Subtle:Disabled,{},15)||key(ImGuiKey_PageDown)){
            d.page=std::min(pages-1,d.page+1);d.follow=false;
        }
    }
    R grid=r.sub(0,44,r.w,r.h-97);
    if(ready){
        if(key(ImGuiKey_UpArrow)&&d.row>0){--d.row;d.scroll=std::min(d.scroll,d.row);}
        if(key(ImGuiKey_DownArrow)&&d.row<count-1){++d.row;d.scroll=std::max(d.scroll,d.row-6);}
        if(ctrl&&key(ImGuiKey_C)){d.copy=x.rows[d.row];patternInfo(tr("Шаги скопированы","Steps copied"));}
        if(ctrl&&key(ImGuiKey_V)&&d.copy){
            auto& target=x.rows.edit()[d.row];target.steps=d.copy->steps;target.cycle=d.copy->cycle;
            patternChange(x);return;
        }
        if(ctrl&&key(ImGuiKey_D)&&count<patterns::maxRows){
            auto copy=x.rows[d.row];auto& rows=x.rows.edit();rows.insert(rows.begin()+d.row+1,copy);d.row++;
            patternChange(x);return;
        }
        if(key(ImGuiKey_Delete)){x.rows.edit()[d.row].steps={};patternChange(x);return;}
        patternGrid(grid,x);
        if(d.refresh&&cuePlay&&(!down||clock-d.published>(prefs.eco?.125:.062)))patternPlay(false);
    }else{
        box(grid,pal.graph,8);outline(grid,pal.line,8);
        auto mid=R{grid.cx()-335,grid.cy()-126,670,252};
        auto emblem=mid.top(65).sub(285,2,100,58);
        for(int i=0;i<5;++i){
            auto col=i%2?pal.accent:pal.mint;
            float size=10,px=emblem.x+i*21;
            for(int j=0;j<3;++j)box({px,emblem.y+j*18,size+5,size+3},(i+2*j)%5==0||(i==2&&j==2)?col:blend(pal.graph,col,.17f),3);
        }
        text(mid.sub(0,67,670,32),tr("Соберите партии в одном паттерне","Build parts in a single pattern"),20,pal.ink,Strong,Center);
        text(mid.sub(0,105,670,23),tr("Добавьте инструмент, нарисуйте шаги и нажмите пробел для прослушивания.",
            "Add an instrument, draw steps and press Space to listen."),14,pal.text,Regular,Center);
        auto actions=mid.sub(19,159,632,39);
        if(button(actions.left(202),ic::Drum,tr("8 ударных","8 drum rows"),Primary,{},14)){patternAdd(1);return;}
        if(button(actions.sub(214,0,202,39),ic::Piano,tr("Инструмент","Instrument"),Fill,{},14))patternMenu(actions.sub(214,0,202,39),-2);
        if(button(actions.end(204),ic::FileInput,tr("Из клипа MIDI","From MIDI clip"),current()&&current()->midi?Fill:Disabled,
            tr("Выберите клип MIDI на шкале времени","Select a MIDI clip on the timeline"),14)){patternAdd(3);return;}
        text(mid.foot(23),tr("До 64 рядов   ·   Свой цикл для каждого ряда   ·   До 128 шагов",
             "64 rows   ·   Individual row lengths   ·   Up to 128 steps"),12.4f,pal.muted,Regular,Center);
    }
    patternTools(r.foot(35),x);
    if(resize)patternChange(x,down);
}

void Studio::patternTools(R r,Pattern& x){
    auto& d=board;
    bool ready=!x.rows.empty();
    R status=r.left(r.w-751);
    if(!d.warning.empty()||(!d.status.empty()&&clock<d.until)){
        const auto& textValue=d.warning.empty()?d.status:d.warning;
        text(status,textValue,13,d.warning.empty()?pal.mint:pal.red,Strong);
        hint(status,textValue);
    }else if(ready){
        int n=patterns::linkedCount(doc,x.id);
        int tracks=int(x.destinations().size());
        glyph(status.left(19),ic::Link2,n?pal.mint:pal.faint,16);
        text(status.sub(25,0,status.w-25,35),fmt(tr("Связей  %d    ·    Дорожек  %d","Linked  %d    ·    Tracks  %d"),n,tracks),
             13.2f,pal.text,Strong);
        hint(status,tr("Общие правки обновляют связанные клипы. Ручная правка нот отделяет клип",
                       "Shared edits update linked clips. Editing notes in a clip makes it independent"));
    }else text(status,tr("Шаги сохраняются в проекте","Steps are saved in the project"),12.6f,pal.muted);
    auto marker=r.end(740).left(160);
    auto step=[&](int direction){
        d.at=clamp(doc.advance(d.at,direction*x.beats()),0.,86400.);
        d.refresh=true;
    };
    if(button(marker.left(28),ic::ChevronLeft,{},d.at>0?Subtle:Disabled,tr("Назад на паттерн","One pattern back"),15))step(-1);
    auto q=doc.quarter(d.at);
    if(button(marker.sub(30,0,100,35),nullptr,doc.barAt(q).text(q),Fill,
         string(tr("Позиция вставки · Вернуть к курсору","Insertion point · Reset to cursor"))+"   "+timecode(d.at),13.4f,pal.text)){
        d.at=snap(cursor);d.refresh=true;
    }
    if(button(marker.end(28),ic::ChevronRight,{},Subtle,tr("Вперёд на паттерн","One pattern ahead"),15))step(1);
    if(icon(r.end(574).left(34),ic::SkipForward,tr("После вставки перейти к концу","Advance after insertion"),d.advance))d.advance=!d.advance;
    if(button(r.end(531).left(116),d.links?ic::Link2:ic::Unlink2,d.links?tr("Связать","Linked"):tr("Отдельно","Unlinked"),d.links?Active:Fill,
        tr("Изменения паттерна попадут во все связанные клипы","Pattern edits update all linked clips"),12.6f,d.links?pal.mint:pal.muted))d.links=!d.links;
    auto count=r.end(406).left(79);
    if(select(count,"× "+std::to_string(d.copies),tr("Сколько раз вставить в аранжировку","Arrangement repetitions"))){
        Choices list;
        for(int i=1;i<=64;++i)list.emplace_back("× "+std::to_string(i),[this,i]{board.copies=i;},nullptr,"",i==d.copies);
        pop(std::move(list),count,103);
    }
    if(button(r.end(316).left(128),ic::Grid2x2,tr("В сцену","To scene"),ready?Fill:Disabled,
            tr("Вставить один раз в первую свободную сцену","Insert once in the first free scene")))patternInsert(true);
    if(button(r.end(179),ic::Plus,tr("В аранжировку","To arrangement"),ready?Primary:Disabled,
            tr("Вставить на шкалу · Enter","Insert on the timeline · Enter"),13.4f)
       ||(ready&&live&&!nextFocus&&ImGui::IsKeyPressed(ImGuiKey_Enter,false)))patternInsert(false);
}
}
