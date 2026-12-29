#include "studio.hpp"
namespace ml::ui {
void Studio::curveStrip(R r){
    auto& d=curveDraft;
    bool midi=current()->midi;
    float w=(r.w+7)/clipTargets;
    for(int i=0;i<clipTargets;++i){
        R card=r.sub(i*w,0,w-7,r.h);
        auto& layer=d.edit.data.lanes[i];
        bool active=d.edit.lane==i,has=!layer.curve.points.empty();
        auto param=clipRange(midi,i);
        auto tint=colors[i];
        auto ink=has&&layer.active()?tint:pal.faint;
        box(card,active?blend(pal.graph,tint,.118f):hot(card)?pal.hot:pal.head,5);
        outline(card,active?alpha(tint,155):pal.line,5,active?1.3f:1);
        auto title=card.sub(10,4,card.w-20,21);
        circ(title.x+3,title.cy(),3.2f,active?tint:ink);
        text(title.sub(13,0,title.w-10,21),param.title.get(),13.2f,active?tint:pal.text,Strong);
        R lower=card.sub(9,27,card.w-18,20);
        if(has){
            auto& line=layer.curve;
            auto p=lower.left(60).pad(1,2);
            float lo=param.max,hi=param.min;
            std::array<float,49> v;
            for(int j=0;j<=48;++j){v[j]=line.rawAt(j/48.);lo=std::min(lo,v[j]);hi=std::max(hi,v[j]);}
            float span=std::max(param.step,hi-lo);
            auto pt=[&](int j){return ImVec2{p.x+p.w*j/48,p.cy()-p.h*(v[j]-(hi+lo)/2)/span};};
            for(int j=0;j<48;++j)dl->AddLine(pt(j),pt(j+1),ink,1.35f);
            auto desc=!line.enabled?string(tr("Выкл.","Off")):layer.period?fmt("%.2f",layer.period):tr("Связано","Linked");
            text(lower.end(lower.w-63),desc,11.8f,ink,Strong,Right);
        }else text(lower,tr("Нет точек","No points"),12.2f,pal.muted);
        if(hot(card)){
            pointer();hint(card,tr("Выбрать параметр · правая кнопка включает огибающую","Select a parameter · right click to toggle"));
            if(hit(card)&&!active)curveTarget(i);
            if(rightClick&&has){if(!active)curveTarget(i);curveTools(7);}
        }
    }
}
void Studio::curvePanel(R r){
    auto& d=curveDraft;auto* c=current();
    if(!c||c->id!=d.id||!track()||track()->frozen){close();return;}
    auto key=[&](ImGuiKey code){return live&&!nextFocus&&ImGui::IsKeyPressed(code,false);};
    if(!down)d.dragging=false;
    if(ctrl&&(key(ImGuiKey_Z)||key(ImGuiKey_Y)))curveHistory(shift||key(ImGuiKey_Y));
    if(ctrl&&key(ImGuiKey_C))curveTools(0);
    if(ctrl&&key(ImGuiKey_V))curveTools(1);
    if(key(ImGuiKey_Delete)||key(ImGuiKey_Backspace))curveRemove(d.edit.node);
    if(key(ImGuiKey_B))d.draw=!d.draw;
    if(key(ImGuiKey_F)){d.origin=0;d.span=1;}
    if(key(ImGuiKey_Space))curvePlay(true);
    if(ctrl&&key(ImGuiKey_Enter)){curveCommit(false);return;}
    for(int i=0;i<clipTargets;++i)if(key(ImGuiKey(int(ImGuiKey_1)+i)))curveTarget(i);
    auto top=r.top(31);
    if(button(top.left(41),cuePlay?ic::Square:ic::Play,{},cuePlay?Active:Bright,tr("Прослушать · Пробел","Preview · Space"),16))curvePlay(true);
    if(icon(top.sub(46,0,31,31),ic::SkipBack,tr("К началу клипа","Back to clip start"))){
        d.cue=0;if(cuePlay)transport.seek(c->start);
    }
    int mode=d.before?0:1;
    auto compare=top.sub(85,0,166,31);
    for(int i=0;i<2;++i){
        auto rect=compare.sub(i*86,0,80,31);
        if(button(rect,nullptr,i?tr("B   После","B   After"):tr("A   До","A   Before"),i==mode?Active:Subtle,
                  i?tr("Текущая правка","Current draft"):tr("Как в проекте","As in the project"))){
            d.before=!i;curvePlay(false);
        }
    }
    if(button(top.sub(261,0,104,31),ic::Headphones,d.solo?tr("Соло","Solo"):tr("В миксе","In mix"),
              d.solo?Active:Fill,tr("В соло клип повторяется как в сцене, в миксе зациклен его интервал","Solo loops as in Session. In mix loops the arrangement range."),12.8f,pal.mint)){
        d.solo=!d.solo;if(cuePlay){stopCue();curvePlay(true);}
    }
    glyph(top.sub(385,0,24,31),c->midi?ic::Piano:ic::AudioLines,colors[track()->color%8],16);
    text(top.sub(415,0,r.w-663,31),c->name,14,pal.ink,Strong);
    text(top.end(241).left(151),fmt(tr("%.2f четв.","%.2f beats"),d.length),12.6f,pal.muted,Mono,Right);
    if(button(top.end(69).left(32),ic::Undo2,{},d.undo.empty()?Disabled:Fill,tr("Отменить · Ctrl + Z","Undo · Ctrl + Z"),16))curveHistory(false);
    if(button(top.end(32),ic::Redo2,{},d.redo.empty()?Disabled:Fill,tr("Повторить · Ctrl + Y","Redo · Ctrl + Y"),16))curveHistory(true);
    curveStrip(r.sub(0,42,r.w,54));
    auto left=r.sub(0,109,r.w-281,r.h-168);
    auto edit=left.top(29);
    if(icon(edit.left(32),ic::MousePointer2,tr("Выбирать точки и двигать их","Select and move points"),!d.draw))d.draw=false;
    if(icon(edit.sub(36,0,32,29),ic::Pencil,tr("Рисовать · B","Draw · B"),d.draw))d.draw=!d.draw;
    box(edit.sub(79,4,1,21),pal.border);
    if(icon(edit.sub(92,0,32,29),ic::Magnet,tr("Привязка по времени · удерживайте Shift для обхода","Time snap · hold Shift to bypass"),d.snap))d.snap=!d.snap;
    auto grid=edit.sub(130,0,76,29);
    if(select(grid,fmt("1/%d",d.divisions),tr("Шаг сетки в нотах","Grid in note lengths"))){
        Choices list;
        for(int i:{1,2,3,4,6,8,12,16,24,32,48,64,96,128})list.emplace_back(fmt("1/%d",i),[this,i]{curveDraft.divisions=i;},nullptr,"",i==d.divisions);
        pop(std::move(list),grid,97);
    }
    auto& layer=d.active();
    bool has=!layer.curve.points.empty();
    auto tool=[&](float at,int id,const char* symbol,const char* tip,bool enabled){
        if(button(edit.sub(at,0,31,29),symbol,{},enabled?Plain:Disabled,tip,16))curveTools(id);
    };
    tool(221,0,ic::Copy,tr("Копировать кривую · Ctrl + C","Copy curve · Ctrl + C"),has);
    tool(254,1,ic::ClipboardPaste,tr("Вставить с пересчётом диапазона · Ctrl + V","Paste and rescale · Ctrl + V"),bool(curveClipboard));
    tool(295,5,ic::FlipVertical,tr("Отразить значения","Invert values"),has);
    tool(328,6,ic::FlipHorizontal,tr("Обратить по времени","Reverse in time"),has);
    tool(361,4,ic::Minimize2,tr("Упростить с сохранением формы","Simplify while preserving shape"),has);
    if(icon(edit.end(31),ic::Maximize2,tr("Вся кривая · F","Fit time · F"))){d.origin=0;d.span=1;}
    auto range=clipRange(c->midi,d.edit.lane);
    if(range.unit==Unit::dB||range.unit==Unit::Semitone){
        if(icon(edit.end(66).left(31),ic::FoldVertical,tr("Весь диапазон значений","Full value range"),d.full)){
            d.full=!d.full;curveScale();
        }
    }
    auto tag=fmt(tr("×%.1f   ·   точек %d","×%.1f   ·   %d points"),1./d.span,int(layer.curve.points.size()));
    text(edit.end(281).left(202),tag,12,pal.muted,Mono,Right);
    curveGraph(left.sub(0,38,left.w,left.h-105));
    auto shape=left.foot(57);
    box(shape,pal.head,6);
    auto pick=shape.sub(10,13,139,31);
    vector<string> names={tr("Рост","Rise"),tr("Спад","Fall"),tr("Треугольник","Triangle"),tr("Синус","Sine"),
                          tr("Импульс","Square"),tr("Пила","Saw"),tr("Ступени","Steps"),tr("Случайно","Random")};
    if(select(pick,names[d.shape],tr("Форма огибающей","Envelope shape")))options(pick,names,d.shape,[this](int i){curveDraft.shape=i;});
    text(shape.sub(163,0,15,57),"A",12,pal.muted,Mono);
    field(shape.sub(181,13,94,31),d.low,range,false,tr("Уровень A","Level A"),pal.text);
    text(shape.sub(288,0,15,57),"B",12,pal.muted,Mono);
    field(shape.sub(305,13,94,31),d.high,range,false,tr("Уровень B","Level B"),pal.text);
    auto repeat=valueParam(tr("Повторы","Cycles"),1,128,1,1);
    text(shape.sub(414,0,63,57),repeat.title.get(),12,pal.muted,Strong);
    field(shape.sub(477,13,51,31),d.cycles,repeat,false,{},pal.gold);
    if(button(shape.end(150).left(139).pad(0,13),ic::WandSparkles,tr("Заполнить","Generate"),Active,
              tr("Заменить кривую выбранной формой","Replace this curve with the selected shape"),13))curveTools(2);
    curveInspector(r.end(269).sub(0,109,269,left.h));
    if(modal!=Window::ClipCurves)return;
    auto foot=r.foot(38);
    if(!d.warning.empty())text(foot.left(r.w-448),d.warning,13,pal.gold);
    else{
        auto note=d.draw?tr("Ctrl — ступени   ·   Shift — без привязки","Ctrl for steps   ·   Shift to skip snap"):
                         tr("Alt — изгиб   ·   ПКМ — удалить   ·   Колесо — масштаб","Alt to bend   ·   Right click to delete   ·   Wheel to zoom");
        text(foot.left(r.w-448),note,12.7f,pal.muted);
    }
    bool any=d.edit.data.count(true)>0;
    if(button(foot.end(435).left(151),ic::ArrowDownToLine,c->midi?tr("В ноты","Print to notes"):tr("В аудио","Print to audio"),any?Fill:Disabled,
              c->midi?tr("Зафиксировать первый проход и убрать огибающие","Print the first pass to MIDI and remove the envelopes"):
              tr("Заменить клип новой копией WAV 32-bit float с уровнем и фейдами. Исходник останется на диске.","Replace with a new float WAV including gain and fades. The source remains on disk."))){
        curveCommit(true);return;
    }
    if(button(foot.end(265).left(107),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    if(button(foot.end(147),ic::Check,tr("Применить","Apply"),Primary,"Ctrl + Enter")){
        curveCommit(false);return;
    }
    if(d.refresh&&cuePlay&&(!down||clock-d.lastPublish>(prefs.eco?.19:.085)))curvePlay(false);
}
}
