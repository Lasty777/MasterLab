#include "studio.hpp"

namespace ml::ui {
namespace {
string sizeText(uint64_t bytes){
    if(bytes>=1024ull*1024*1024)return fmt("%.2f GB",double(bytes)/(1024*1024*1024));
    if(bytes>=1024*1024)return fmt("%.1f MB",double(bytes)/(1024*1024));
    return bytes?fmt("%.0f KB",double(bytes)/1024):"—";
}
}
void Studio::mediaPanel(R r){
    auto& d=filesView;
    auto nav=r.top(35);
    auto filter=[&](int i,R part,const char* title,int n){
        if(button(part,nullptr,string(title)+"   "+std::to_string(n),d.filter==i?Active:Fill)){
            d.filter=i;d.refresh=true;
        }
    };
    filter(0,nav.left(90),tr("Все","All"),int(d.rows.size()));
    filter(1,nav.sub(97,0,154,35),tr("Без связи","Offline"),d.missing);
    filter(2,nav.sub(258,0,139,35),tr("К замене","Pending"),int(d.plan.size()));
    auto searchArea=nav.sub(412,0,nav.w-622,35);
    entry(searchArea,"##asset",d.search,sizeof d.search,tr("Имя файла или дорожки","File or track name"));
    if(d.search[0]&&icon(searchArea.end(32),ic::X,tr("Очистить","Clear")))d.search[0]=0;
    if(button(nav.end(197),ic::FolderSearch,tr("Поиск по папке","Search folder"),d.missing?Primary:Disabled,
        tr("Проверить выбранную папку и подпапки. Подставить только точные совпадения","Search the selected folder and its subfolders for exact matches"))){
        mediaScan();return;
    }
    if(d.refresh||d.search!=d.query){
        d.visible.clear();d.query=d.search;d.refresh=false;
        for(int i=0;i<int(d.rows.size());++i){
            auto& a=d.rows[i];
            if(d.filter==1&&!a.missing)continue;
            if(d.filter==2&&!d.plan.contains(a.key))continue;
            if(*d.search&&!SDL_strcasestr(utf8(a.key.file).c_str(),d.search)&&!SDL_strcasestr(a.owner.c_str(),d.search)&&
                !SDL_strcasestr(a.description().c_str(),d.search))continue;
            d.visible.push_back(i);
        }
        auto it=std::find(d.visible.begin(),d.visible.end(),d.selected);
        if(it==d.visible.end()){d.selected=d.visible.empty()?0:d.visible.front();stopCue();d.position=0;d.scroll=0;d.after=true;}
        else d.scroll=clamp(d.scroll,std::max(0,int(it-d.visible.begin())-3),int(it-d.visible.begin()));
    }
    R body=r.sub(0,49,r.w,r.h-100);
    if(d.visible.empty()){
        box(body,pal.graph,7);
        glyph({body.cx()-22,body.cy()-72,44,55},d.rows.empty()?ic::Files:ic::FolderCheck,pal.mint,36);
        auto info=d.rows.empty()?tr("В проекте ещё нет файлов","No media in this project yet"):
            *d.search?tr("Ничего не найдено","No matches"):d.filter==1?tr("Все файлы доступны","All media is available"):
            tr("Замены не выбраны","No replacements selected");
        text({body.x,body.cy()-6,body.w,29},info,18,pal.ink,Strong,Center);
        if(!d.rows.empty()&&button({body.cx()-90,body.cy()+39,180,33},ic::List,tr("Все файлы","All files"),Fill)){
            d.search[0]=0;d.filter=0;d.refresh=true;
        }
    }else{
        float right=clamp(body.w*.392f,352.f,437.f);
        mediaTable(body.left(body.w-right-14));
        mediaDetails(body.end(right));
        if(modal!=Window::Media||busy()||picker)return;
    }
    auto footer=r.foot(35);
    if(button(footer.left(192),ic::FolderArchive,tr("Собрать копию","Collect a copy"),
        !d.missing&&d.plan.empty()?Fill:Disabled,tr("Сохранить новый проект с копиями исходников","Save a new project with copies of its source files"))){
        close();defer([this]{save(true,true);});return;
    }
    auto summary=d.summary.empty()?fmt(tr("Ссылок  %d   ·   Файлов  %d","References  %d   ·   Files  %d"),d.uses,int(d.rows.size())):d.summary;
    auto label=footer.sub(208,0,footer.w-513,35);
    text(label,summary,13,pal.muted);hint(label,summary);
    if(button(footer.end(286).left(105),nullptr,tr("Отмена","Cancel"),Fill)){close();return;}
    if(button(footer.end(172),ic::Check,fmt(tr("Применить  ·  %d","Apply  ·  %d"),int(d.plan.size())),
        !d.plan.empty()&&d.serial==revision?Primary:Disabled,tr("Один шаг отмены для всей замены","Undo the entire change in a single step")))mediaApprove();
}
void Studio::mediaTable(R rect){
    auto& d=filesView;
    box(rect,pal.graph,7);
    R b=rect.pad(8,7);
    auto header=b.top(31);
    text(header.sub(11,0,header.w-248,31),tr("ИСТОЧНИК","SOURCE"),12,pal.muted,Strong);
    text(header.end(242).left(87),tr("ДЛИНА","LENGTH"),12,pal.muted,Strong,Center);
    text(header.end(155).left(50),tr("СВЯЗИ","USES"),12,pal.muted,Strong,Center);
    text(header.end(101),tr("СТАТУС","STATUS"),12,pal.muted,Strong,Center);
    R list=b.foot(b.h-35);
    int visible=std::max(1,int(list.h/54));
    float h=std::min(67.f,list.h/visible);
    auto activate=[&](int index){
        if(index==d.selected)return;
        stopCue();d.selected=index;d.after=true;d.position=0;
    };
    if(live&&!nextFocus&&!menuOpen()&&!ImGui::GetIO().WantTextInput){
        int dir=int(ImGui::IsKeyPressed(ImGuiKey_DownArrow))-int(ImGui::IsKeyPressed(ImGuiKey_UpArrow));
        if(dir){
            int pos=int(std::find(d.visible.begin(),d.visible.end(),d.selected)-d.visible.begin());
            int next=clamp(pos+dir,0,int(d.visible.size())-1);
            activate(d.visible[next]);d.scroll=clamp(d.scroll,std::max(0,next-visible+1),next);
        }
    }
    scroll(list,d.scroll,int(d.visible.size()),visible,2);
    scrollbar(rect.end(7).sub(0,42,6,list.h),d.scroll,int(d.visible.size()),visible);
    for(int i=0;i<visible&&d.scroll+i<int(d.visible.size());++i){
        int k=d.visible[d.scroll+i];
        auto& m=d.rows[k];
        R row=list.sub(0,h*i,list.w-3,h).pad(0,2);
        auto it=d.plan.find(m.key);
        bool has=it!=d.plan.end(),match=has&&it->second.verified;
        auto tag=has?(match?tr("Найден","Matched"):tr("Сверить","Review")):m.missing?tr("Нет файла","Missing"):tr("На месте","Online");
        C c=has?(match?pal.mint:pal.gold):m.missing?pal.red:pal.blue;
        if(hit(row))activate(k);
        if(hot(row))pointer();
        bool picked=d.selected==k;
        box(row,picked?alpha(pal.accent,35):hot(row)?pal.hot:pal.head,5);
        if(picked)box(row.left(3).pad(0,6),pal.accent,2);
        auto sym=m.key.cover?ic::FileImage:m.missing&&!has?ic::FileQuestion:isVideo(m.key.file)?ic::Video:ic::FileAudio;
        glyph(row.left(42),sym,c,18);
        auto label=row.sub(42,0,row.w-288,row.h);
        text(label.top(row.h*.54f).shift(0,2),utf8(m.key.file.filename()),14,pal.ink,Strong);
        text(label.foot(row.h*.46f).shift(0,-2),m.owner+"   /   "+m.description(),12,pal.muted);
        hint(label,utf8(m.key.file));
        text(row.end(239).left(87),m.stamp.rate?timecode(m.stamp.duration(),false):sizeText(m.stamp.bytes),12.8f,pal.text,Mono,Center);
        text(row.end(152).left(50),std::to_string(m.uses),13,pal.text,Mono,Center);
        auto chip=row.end(96).top(25).shift(0,(row.h-25)*.5f).pad(4,0);
        box(chip,alpha(c,26),5);
        text(chip,tag,12.4f,c,Strong,Center);
    }
}
}
