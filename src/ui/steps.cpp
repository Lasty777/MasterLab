#include "studio.hpp"
namespace ml::ui {
void Studio::steps(R r){
    r=r.pad(9,6);
    if(noNotes(r,true))return;
    if(pressed&&live)notesVisible=over(r);
    auto& t=*track();auto& clip=*current();
    noteHeader(r.top(28),t,clip,true);
    auto foot=r.foot(28);
    float label=clamp(r.w*.16f,136.f,199.f);
    float cell=(r.w-label)/stepCount;
    float height=(r.h-93)/8;
    int keys[]={36,38,39,42,46,45,47,51};
    bool pads=t.instrument==Instrument::Pads;
    if(pads)for(int i=0;i<8;++i)keys[i]=stepBank+i;
    constexpr Text titles[]={{"Бочка","Kick"},{"Рабочий","Snare"},{"Хлопок","Clap"},{"Хэт","Closed hat"},
         {"Открытый","Open hat"},{"Том 1","Low tom"},{"Том 2","High tom"},{"Райд","Ride"}};
    const double step=1./rollGrid;
    int pages=std::max(1,int(std::ceil((doc.spanBeats(clip.start,clip.duration)-1.e-9)/(stepCount*step))));
    stepPage=clamp(stepPage,0,pages-1);
    auto x=[&](int i){return r.x+label+i*cell;};
    if(pads){
        auto bank=r.sub(0,31,label-7,22);
        if(icon(bank.left(24),ic::ChevronLeft,tr("Ниже","Lower")))stepBank=stepBank<=4?0:stepBank==120?116:stepBank-8;
        if(icon(bank.end(24),ic::ChevronRight,tr("Выше","Higher")))stepBank=stepBank==0?4:std::min(120,stepBank+8);
        text(bank.pad(20,0),noteName(stepBank)+" – "+noteName(stepBank+7),11.5f,pal.text,Mono,Center);
    }
    int tick=int(std::floor(doc.between(clip.start,cursor)/step))-stepPage*stepCount;
    bool running=cursor>=clip.start&&cursor<clip.end();
    for(int col=0;col<stepCount;++col){
        R row{x(col),r.y+32,cell,21};
        if(col==tick&&running)box(row.pad(3,1),pal.accent,4);
        text(row,std::to_string(1+col+stepPage*stepCount),11.5f,col==tick&&running?pal.base:col%4?pal.faint:pal.text,Mono,Center);
    }
    bool locked=t.frozen!=nullptr;
    std::array<std::array<const Note*,32>,8> page{};
    auto offset=stepPage*stepCount*step;
    notesFor(clip).visit(offset-step*.5,offset+stepCount*step,[&](const Note& note){
        int col=int(std::round((note.beat-offset)/step));
        if(col<0||col>=stepCount||std::abs(note.beat-(offset+col*step))>=step*.49)return;
        for(int i=0;i<8;++i)if(note.key==keys[i]&&!page[i][col])page[i][col]=&note;
    });
    for(int i=0;i<8;++i){
        R title{r.x,r.y+55+i*height,label-7,height-3};
        C color=colors[i];
        box(title,hot(title)?pal.hot:pal.head,4);
        box(title.left(3),color,2);
        text(title.sub(9,0,35,title.h),noteName(keys[i]),11,color,Mono);
        auto label=t.instrument==Instrument::Drums?string(titles[i].get()):noteName(keys[i]);
        if(pads){
            auto it=t.pads.find(keys[i]);
            label=it==t.pads.end()?tr("Пусто","Empty"):it->second.name;
            hint(title,tr("Правая кнопка — сэмплер","Right click to edit this pad"));
            if(context(title)&&!locked)openSampler(t.id,keys[i]);
        }
        text(title.sub(45,0,title.w-49,title.h),label,12.5f,pal.text,Strong);
        if(hot(title))pointer();
        if(hit(title)&&!locked){monitor.armed=t.id;graphDirty=true;key(keys[i],int(noteVelocity));lastKey=keys[i];}
        for(int col=0;col<stepCount;++col){
            double at=(stepPage*stepCount+col)*step;
            R b{x(col)+(col%4?1:4),title.y,cell-(col%4?3:6),title.h};
            auto* it=page[i][col];
            bool on=it!=nullptr,hover=hot(b);
            C bg=col/4%2?pal.head:pal.control;
            if(on)bg=blend(pal.panel,color,it->muted?.22f:.25f+.75f*it->velocity/127);
            box(b,hover?blend(bg,pal.ink,.21f):bg,4);
            if(on)box(b.foot(3).left(b.w*it->velocity/127.f),alpha(pal.ink,151),2);
            if(col==tick&&running)outline(b,alpha(pal.ink,124),4);
            if(hover&&!locked){
                pointer();
                status=on?fmt("Velocity  %d    ·    %.0f%%",it->velocity,it->chance*100):tr("Щелчок — включить шаг   ·   Колесо — сила удара   ·   Shift + колесо — вероятность","Click to enable   ·   Wheel for velocity   ·   Shift + wheel for probability");
                auto locate=[&]{return std::find_if(clip.notes.begin(),clip.notes.end(),[&](const Note& n){return n.id==it->id;});};
                if(on&&wheel){
                    rememberChange(shift?tr("Вероятность","Probability"):"Velocity");
                    size_t index=locate()-clip.notes.begin();
                    if(index>=clip.notes.size())continue;
                    auto& note=clip.notes.edit()[index];
                    if(shift)note.chance=clamp(note.chance+.05f*wheel,.05f,1.f);
                    else note.velocity=clamp(note.velocity+int(5*wheel),1,127);
                    wheel=0;
                }
                if(rightClick&&on){rememberChange(tr("Убрать шаг","Clear step"));if(auto pos=locate();pos!=clip.notes.end())clip.notes.erase(pos);continue;}
                if(pressed){rememberChange(tr("Шаги","Steps"));startDrag(784,on?0:1);lastDrum=-1;}
                if(active(784)&&down&&lastDrum!=i*stepCount+col){
                    lastDrum=i*stepCount+col;
                    if(on&&drag.value==0)if(auto pos=locate();pos!=clip.notes.end())clip.notes.erase(pos);
                    if(!on&&drag.value>0){
                        clip.notes.push_back({at,step*.82,keys[i],int(noteVelocity),noteChance*.01f});
                        clip.notes.edit().back().deviation=int8_t(noteDeviation);
                        clip.notes.edit().back().release=uint8_t(noteRelease);
                        clip.duration=std::max(clip.duration,doc.spanTime(clip.start,at+step));
                        if(!transport.playing()){monitor.armed=t.id;key(keys[i],int(noteVelocity));lastKey=keys[i];}
                    }
                    updateProject();
                }
            }
        }
    }
    if(button(foot.left(32),ic::ChevronLeft,{},stepPage>0?Fill:Disabled,{},15))--stepPage;
    text(foot.sub(34,0,84,28),fmt("%d / %d",stepPage+1,pages),13,pal.text,Mono,Center);
    if(button(foot.sub(119,0,32,28),ic::ChevronRight,{},stepPage<pages-1?Fill:Disabled,{},15))++stepPage;
    if(icon(foot.sub(159,0,28,28),ic::Plus,tr("Удлинить клип на страницу","Extend clip by a page"))&&!locked){
        rememberChange(tr("Длина клипа","Clip length"));clip.duration=doc.spanTime(clip.start,(pages+1)*step*stepCount);stepPage=pages;
    }
    if(button(foot.sub(199,0,108,28),nullptr,fmt(tr("%d шагов","%d steps"),stepCount),Fill))stepCount=stepCount==16?32:16;
    if(button(foot.sub(315,0,126,28),ic::Repeat2,tr("Зациклить","Loop clip"),doc.loop?Active:Fill)){
        edit.a=clip.start;edit.b=clip.end();toggleLoop();
    }
    if(button(foot.end(foot.w>=625?173:37),ic::Eraser,foot.w>=625?tr("Очистить шаги","Clear page"):"",Fill,tr("Очистить видимые шаги","Clear visible steps"))&&!locked){
        rememberChange(tr("Очистить шаги","Clear steps"));
        std::erase_if(clip.notes.edit(),[&](auto& n){return int(n.beat/step/stepCount)==stepPage&&std::find(std::begin(keys),std::end(keys),n.key)!=std::end(keys);});
    }
}
}
