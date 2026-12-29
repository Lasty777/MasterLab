#include "studio.hpp"

namespace ml::ui {
bool Studio::loopGesture(R ruler){
    if(recorder.active()||recordMidi||recordingSession)return false;
    using Part=LoopGesture::Part;
    auto& g=loopDrag;
    if(active(608)){
        if(!live||g.part==Part::None)return true;
        if(!g.changed&&std::abs(mouse.x-drag.from.x)<3)return true;
        double t=atX(mouse.x);
        if(g.part==Part::Move||g.part==Part::Start)t+=g.a-g.press;
        if(g.part==Part::End)t+=g.b-g.press;
        t=clamp(snap(t),0.,86400.);
        if(g.part==Part::Move)t=std::min(t,std::max(0.,86400.-(g.b-g.a)));
        auto [a,b]=g.range(t);
        if(b>a+.001&&b<=86400.&&(!doc.loop||doc.loopStart!=a||doc.loopEnd!=b)){
            if(!g.changed)rememberChange(tr("Границы цикла","Loop boundaries"));
            else updateProject();
            g.changed=true;doc.loop=true;doc.loopStart=a;doc.loopEnd=b;
        }
        status=timecode(doc.loopStart)+" – "+timecode(doc.loopEnd)+"    ·    "+timecode(doc.loopEnd-doc.loopStart);
        return true;
    }
    if(!hot(ruler)||drag.key)return false;
    Part part=ctrl?Part::Create:Part::None;
    if(part==Part::None&&doc.loop&&doc.loopEnd>doc.loopStart&&hot(ruler.top(10))){
        float l=xAt(doc.loopStart),r=xAt(doc.loopEnd);
        float dl=std::abs(l-mouse.x),dr=std::abs(r-mouse.x);
        if(std::min(dl,dr)<=7&&(r-l>17||mouse.x<l||mouse.x>r))
            part=dl<dr?Part::Start:Part::End;
        else if(mouse.x>=l&&mouse.x<=r)part=Part::Move;
    }
    if(part==Part::None){
        if(!doc.loop)hint(ruler,tr("Ctrl + протяжка — создать цикл","Ctrl + drag to draw a loop"));
        return false;
    }
    pointer(part==Part::Move?ImGuiMouseCursor_ResizeAll:ImGuiMouseCursor_ResizeEW);
    if(part==Part::Create)hint(ruler,tr("Задать цикл   ·   Alt — без сетки","Draw loop   ·   Alt for free movement"));
    else hint(ruler,timecode(doc.loopStart)+" — "+timecode(doc.loopEnd)+tr("    Alt — без сетки    ПКМ — функции","    Alt for free movement    Right click for options"));
    if(rightClick&&doc.loop){
        Choices list;
        list.emplace_back(Text{"Выделить цикл","Select loop"},[this]{edit.clear();edit.a=doc.loopStart;edit.b=doc.loopEnd;edit.allRows=true;seek(edit.a);},ic::ScanLine);
        list.emplace_back(Text{"Перейти к началу","Go to loop start"},[this]{seek(doc.loopStart);},ic::SkipBack);
        list.emplace_back(Text{"Удвоить цикл","Double loop length"},[this]{
            rememberChange(tr("Длина цикла","Loop length"));doc.loopEnd=std::min(86400.,doc.loopEnd+(doc.loopEnd-doc.loopStart));
        },ic::ChevronsRight);
        list.emplace_back(Text{"Сократить вдвое","Halve loop length"},[this]{
            rememberChange(tr("Длина цикла","Loop length"));doc.loopEnd=(doc.loopStart+doc.loopEnd)*.5;
        },ic::ChevronsLeft,"",false,doc.loopEnd-doc.loopStart<=.002);
        list.emplace_back(Text{"Выключить цикл","Turn off loop"},[this]{rememberChange(tr("Цикл","Loop"));doc.loop=false;},ic::Repeat2);
        popup(std::move(list),mouse,214);
    }else if(startDrag(608,0)){
        double t=atX(mouse.x);
        g={part,doc.loopStart,doc.loopEnd,part==Part::Create?clamp(snap(t),0.,86400.):t,false};
    }
    return true;
}
void Studio::paintLoop(R ruler){
    float a=xAt(doc.loopStart),b=xAt(doc.loopEnd);
    if(b<=a||b<ruler.x-6||a>ruler.right()+6)return;
    clip(ruler);
    R block{a,ruler.y,b-a,ruler.h};
    box(block,alpha(pal.accent,24));
    box(block.top(9),alpha(pal.accent,active(608)?168:98));
    box(block.top(2),pal.accent);
    for(float x:{a,b}){
        box({x-1,ruler.y,2,ruler.h},alpha(pal.accent,180));
        box({x-3,ruler.y,6,9},pal.accent,2);
        box({x-.5f,ruler.y+2,1,5},pal.head);
    }
    if(b-a>56){
        float center=(std::max(a,ruler.x)+std::min(b,ruler.right()))*.5f;
        for(int i=-1;i<=1;++i)box({center-1+i*3,ruler.y+3,1.5f,4},pal.accent);
    }
    unclip();
}
}
