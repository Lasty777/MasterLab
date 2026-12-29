#include "studio.hpp"

namespace ml::ui {
void Studio::mediaDetails(R rect){
    auto& d=filesView;
    auto& m=d.rows.at(d.selected);
    auto it=d.plan.find(m.key);
    const auto* repl=it==d.plan.end()?nullptr:&it->second;
    bool ok=repl&&repl->verified;
    bool after=repl&&d.after;
    auto& src=after?repl->src:m.src;
    auto& file=after?repl->to.file:m.key.file;
    auto& stamp=after?repl->stamp:m.stamp;
    auto found=d.possible.find(m.key);
    bool names=found!=d.possible.end()&&!found->second.empty();
    C tint=after?(ok?pal.mint:pal.gold):m.missing?pal.red:pal.blue;
    box(rect,pal.head,7);
    auto body=rect.pad(16,14);
    auto top=body.top(26);
    text(top.left(top.w-36),utf8(file.filename()),16.7f,pal.ink,Strong);
    hint(top.left(top.w-36),utf8(file));
    auto dir=file.parent_path();
    if(icon(top.end(32),ic::FolderOpen,tr("Открыть папку","Reveal folder"))){
        std::error_code ec;
        if(!fs::is_directory(dir,ec)||!SDL_OpenURL(fileUrl(dir).c_str()))d.summary=tr("Папка недоступна","Folder unavailable");
    }
    auto pathLine=body.sub(0,29,body.w,21);
    text(pathLine,utf8(dir),12.8f,pal.muted);
    hint(pathLine,utf8(dir));
    auto meta=body.sub(0,56,body.w,25);
    bool movie=isVideo(file);
    auto stream=after?repl->to.stream:m.key.stream;
    string details=stamp.rate?fmt("%.3g kHz   ·   %d ch   ·   ",stamp.rate*.001,stamp.channels)+timecode(stamp.duration()):
        m.key.cover?tr("Обложка альбома","Album cover"):tr("Нет данных","No saved data");
    if(stream||movie)details+=fmt(tr("   ·   Поток %d","   ·   Stream %d"),stream+1);
    text(meta,details,12.9f,tint,Strong);
    auto bar=body.foot(32);
    auto ref=body.foot(114).top(67);
    auto controls=body.foot(153).top(31);
    auto graph=body.sub(0,88,body.w,controls.y-body.y-100);
    box(graph,pal.graph,5);
    bool playing=cuePlay&&transport.playing();
    if(src){
        auto area=graph.pad(9,8);
        float mid=area.cy(),s=area.h*.46f/std::max(src->peak,.0001f);
        line(area.x,mid,area.right(),mid,pal.border);
        int n=std::max(1,int(area.w));
        auto& wave=waves[0];
        wave.update(src,n,0,double(src->count)/n);
        for(int i=0;i<n;++i){
            auto& w=wave.data[i];
            auto x=area.x+i;
            auto color=blend(tint,pal.accent,clamp(w.air,0.f,.67f));
            line(x,mid-std::max(.5f,w.hi*s),x,mid+std::max(.5f,-w.lo*s),color,1.1f);
        }
        double head=playing?transport.position():d.position;
        auto at=area.x+area.w*clamp(head/src->duration(),0.,1.);
        if(head>0)line(at,area.y,at,area.bottom(),pal.ink,1.6f);
        if(hot(area)){
            pointer();auto x=mouse.x;
            line(x,area.y,x,area.bottom(),alpha(pal.ink,140));
            hint(area,timecode(area.nx(x)*src->duration()));
            if(pressed){d.position=area.nx(x)*src->duration();mediaPreview(after);}
        }
    }else{
        glyph({graph.cx()-20,graph.cy()-27,40,26},m.key.cover?ic::FileImage:ic::Link2Off,pal.muted,20);
        text({graph.x,graph.cy(),graph.w,25},m.key.cover?tr("Обложка","Artwork"):
             tr("Выберите файл для сверки","Choose a candidate to preview"),13,pal.muted,Strong,Center);
    }
    auto listen=controls.left(40);
    if(button(listen,playing?ic::Square:ic::Play,{},!src?Disabled:playing?Active:Fill,
        tr("Прослушать · Пробел","Audition · Space"))||(src&&live&&!nextFocus&&!ImGui::GetIO().WantTextInput&&ImGui::IsKeyPressed(ImGuiKey_Space,false))){
        if(playing)stopCue();else mediaPreview(after);
    }
    auto listenTo=[&](R b,bool mode,const char* name,bool enabled){
        if(button(b,nullptr,name,enabled?(mode==after?Active:Fill):Disabled)){
            bool run=cuePlay;
            if(run){d.position=transport.position();stopCue();}
            d.after=mode;
            if(run)mediaPreview(mode);
        }
    };
    float le=(controls.w-54)*.5f;
    listenTo(controls.sub(47,0,le,31),false,tr("A  ·  Исходник","A  ·  Original"),m.src||m.key.cover||!repl);
    listenTo(controls.end(le),true,tr("B  ·  Замена","B  ·  Replace"),bool(repl));
    auto status=repl?(ok?tr("Данные совпадают","Content matches"):!m.stamp.code?tr("Нет данных для сверки","No fingerprint on file"):
        tr("Содержимое отличается","Content differs")):m.missing?
        (names?tr("Есть файлы с тем же именем","Same-name candidates"):tr("Источник недоступен","Original unavailable")):tr("Файл доступен","Original available");
    auto color=repl?(ok?pal.mint:pal.gold):m.missing?pal.red:pal.blue;
    box(ref,alpha(color,19),6);
    auto pad=ref.pad(12,9);
    glyph(pad.top(23).left(21),repl?(ok?ic::CircleCheck:ic::TriangleAlert):m.missing?ic::Link2Off:ic::Link,color,16);
    text(pad.top(23).end(pad.w-29),status,13.2f,color,Strong);
    auto second=repl?utf8(repl->to.file):m.missing?
        tr("Укажите файл или перетащите папку","Choose a file or drop a folder"):m.description();
    text(pad.foot(22),second,12.6f,pal.text);
    hint(ref,second);
    if(button(bar.left(bar.w-86),ic::FileSearch,tr("Указать файл","Choose file"),Fill,
            tr("Заменить во всех связанных объектах","Replace for all uses in this project"))){mediaChoose();return;}
    auto alt=bar.end(78).left(35);
    if(button(alt,ic::Ellipsis,{},Fill,tr("Варианты и звуковой поток","Candidates and audio stream"))){
        Choices options;
        if(names)for(auto& path:found->second)
            options.emplace_back(utf8(path),[this,path]{mediaChoose(path);},ic::FileAudio);
        options.emplace_back(tr("Сверить по прежнему пути","Check original path"),[this,file=m.key.file]{mediaChoose(file);},ic::RefreshCw);
        if(!m.key.cover){
            options.emplace_back(tr("Выбрать поток видео…","Choose audio stream…"),[this,stream]{
                prompt(tr("Номер звуковой дорожки","Audio stream"),std::to_string(stream+1),
                    [this](string value){
                        int n=0;try{n=std::stoi(value);}catch(...){}
                        if(n<1||n>128){filesView.summary=tr("Введите число от 1 до 128","Enter a number from 1 to 128");return;}
                        mediaChoose({},n-1);
                    },tr("1 — первая звуковая дорожка файла","1 selects the first audio stream"));
                returnTo=Window::Media;
            },ic::Video);
        }
        if(!m.key.cover&&stream)options.emplace_back(tr("Указать аудио без видео","Locate extracted audio"),[this]{mediaChoose({},0);},ic::FileMusic);
        pop(std::move(options),alt);
    }
    if(button(bar.end(35),ic::Undo2,{},repl?Fill:Disabled,tr("Сбросить замену","Clear replacement"))){
        stopCue();d.plan.erase(m.key);d.refresh=true;d.position=0;d.after=true;
    }
}
}
