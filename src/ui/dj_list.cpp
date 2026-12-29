#include "studio.hpp"
namespace ml::ui {
void Studio::djMove(int from,int to){
    int n=int(dj.set.decks.size());
    if(from<0||from>=n||to>=n||to==from)return;
    dj.undo=dj.set;
    dj.set.move(from,to);
    dj.row=clamp(to<0?from:to,0,std::max(0,int(dj.set.decks.size())-1));
    djPair(dj.listing?dj.row:dj.pair);
}
void Studio::djRevert(){
    if(!dj.undo)return;
    std::swap(dj.set,*dj.undo);
    dj.file.clear();djPair(dj.pair);dj.row=dj.pair;
    if(dj.set.decks.empty())dj.offset=0;
}
void Studio::djClear(){
    dj.undo=std::move(dj.set);dj.set={};djPair(0);dj.row=dj.offset=0;
    dj.file.clear();
}
void Studio::djOpen(Path file){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    stopCue();
    if(file.empty()){
        choose(Pick::Open,tr("Сет или плейлист","Set or playlist"),"mldj;m3u8;m3u",prefs.mediaPath,false,
               [this](Files files){if(!files.empty())djOpen(files.front());});
        return;
    }
    if(transport.playing())pause();
    prefs.mediaPath=file.parent_path();
    job(tr("Автомикс · Проверяю файлы и обновляю анализ","AutoMix · Checking files and updating analysis"),
        [this,file,video=prefs.videoImport](const Progress& cb)->Action{
        try{
            auto set=readDJList(file,paths,video,cb);
            return [this,file,set=std::move(set)]()mutable{
                dj.undo=std::move(dj.set);dj.set=std::move(set);
                dj.file=file;dj.listing=true;dj.offset=dj.row=0;
                djPair(0);show(Window::AutoMix);
            };
        }catch(const Cancelled&){return [this]{show(Window::AutoMix);};}
        catch(const std::exception& e){return [this,error=string(e.what())]{
            dj.warning=error;dj.listing=true;show(Window::AutoMix);
        };}
    });
}
void Studio::djSave(bool playlist){
    if(dj.set.decks.empty())return;
    stopCue();
    Path file=dj.file.empty()?prefs.mediaPath/"AutoMix":dj.file;
    string suffix=playlist?"m3u8":"mldj";
    file.replace_extension("."+suffix);
    choose(Pick::Save,playlist?"M3U8":"MasterLab AutoMix",suffix,file,false,[this,playlist](Files files){
        if(files.empty())return;
        try{
            saveDJList(dj.set,files.front());
            if(!playlist)dj.file=files.front();
            dj.warning.clear();
            show(Window::AutoMix);
            message(tr("Сохранено · ","Saved · ")+utf8(files.front().filename()));
        }catch(const std::exception& e){dj.warning=e.what();show(Window::AutoMix);}
    });
}
void Studio::djList(R r){
    auto& set=dj.set;
    int n=int(set.decks.size());
    auto top=r.top(31);
    if(button(top.sub(517,0,108,31),ic::FolderOpen,tr("Открыть","Open"),Fill,tr("Сет MLDJ или локальный плейлист M3U / M3U8 · Ctrl + O","MLDJ or a local M3U / M3U8 playlist · Ctrl + O"),12.6f)){
        djOpen();return;
    }
    if(button(top.sub(631,0,125,31),ic::Save,tr("Сохранить","Save set"),n?Active:Disabled,
        tr("Сохранить ссылки на медиа, BPM, точки и параметры всех переходов · Ctrl + S","Save source paths, tempo, cues and transitions · Ctrl + S"),12.6f)){
        djSave();return;
    }
    if(button(top.sub(762,0,99,31),ic::FileDown,"M3U8",n?Fill:Disabled,tr("Сохранить порядок исходных файлов без обработки и переходов","Export original file order without processing or transitions"),12.4f)){
        djSave(true);return;
    }
    if(button(top.end(86).left(37),ic::Undo2,{},dj.undo?Fill:Disabled,tr("Вернуть предыдущий порядок или список · Ctrl + Z","Swap with previous order or list · Ctrl + Z"))){djRevert();return;}
    if(button(top.end(40),ic::Trash2,{},n?Fill:Disabled,tr("Очистить список","Clear set"))){djClear();return;}
    if(!n){
        box(r.sub(0,49,r.w,r.h-105),pal.graph,7);
        glyph({r.cx()-34,r.cy()-92,68,64},ic::ListMusic,pal.mint,49);
        text({r.x,r.cy()-11,r.w,30},tr("Начните с двух треков","Start with two tracks"),20,pal.ink,Strong,Center);
        text({r.x,r.cy()+25,r.w,28},tr("Перетащите аудио, видео или локальный плейлист M3U8.","Drop audio, video or a local M3U8 playlist."),14,pal.muted,Regular,Center);
        if(!dj.warning.empty()){text(r.foot(34),dj.warning,13,pal.gold);hint(r.foot(34),dj.warning);}
        return;
    }
    auto at=set.timeline();
    auto summary=r.sub(0,43,r.w,50);
    box(summary,pal.graph,6);
    auto info=summary.left(233).pad(14,0);
    text(info.top(26),dj.file.empty()?tr("Новый сет","New set"):utf8(dj.file.filename()),13.5f,pal.ink,Strong);
    text(info.foot(24),fmt(tr("Треков %d    ·    ","%d tracks    ·    "),n)+timecode(at.back(),false),12.3f,pal.mint,Mono);
    auto chart=summary.end(summary.w-243).pad(12,9);
    auto activate=[&](int row){
        dj.row=clamp(row,0,n-1);djPair(dj.row);
    };
    for(int i=0;i<n;++i){
        float x=chart.x+chart.w*float(at[i]/at.back()),right=chart.x+chart.w*float(at[i+1]/at.back());
        R rect{x,chart.y,std::max(1.f,right-x-2),chart.h};
        auto color=i==dj.row?pal.mint:dots[i%8];
        box(rect,alpha(color,i==dj.row?205:hot(rect)?119:66),3);
        if(rect.w>21)text(rect.pad(3,0),fmt("%02d",i+1),12.5f,i==dj.row?pal.graph:pal.ink,Mono,Center);
        hint(rect,timecode(at[i],false)+"   "+set.decks[i].clip.name);
        if(hit(rect)){activate(i);dj.offset=std::max(0,i-2);}
    }
    auto head=r.sub(0,101,r.w,29);
    auto header=[&](int x,int w,string s,Align align=Center){
        text(head.sub(float(x),0,float(w),head.h),s,11.8f,pal.muted,Strong,align);
    };
    header(26,35,"#");header(72,235,tr("Трек","Track"),Left);header(313,83,"BPM");
    header(405,103,tr("Тональность","Key"));header(515,73,"LUFS");
    header(593,91,tr("Старт","Start"));header(697,102,tr("К следующему","Next match"));
    auto rect=r.sub(0,132,r.w,r.h-220);
    constexpr int rows=7;
    const float h=rect.h/rows;
    scroll(rect,dj.offset,n,rows);
    if(n>rows)scrollbar(rect.end(6),dj.offset,n,rows);
    constexpr Id reorder=0x465577;
    int target=clamp(dj.offset+int(std::floor((mouse.y-rect.y)/h)),0,n-1);
    auto key=[&](ImGuiKey code){return live&&!nextFocus&&ImGui::IsKeyPressed(code,false);};
    if(key(ImGuiKey_UpArrow)||key(ImGuiKey_DownArrow)){
        int dest=clamp(dj.row+(key(ImGuiKey_UpArrow)?-1:1),0,n-1);
        if(shift)djMove(dj.row,dest);else activate(dest);
        dj.offset=clamp(dj.offset,std::max(0,dj.row-rows+1),dj.row);
    }
    if(key(ImGuiKey_Delete)){djMove(dj.row,-1);return;}
    for(int i=dj.offset;i<n&&i<dj.offset+rows;++i){
        auto row=rect.sub(0,(i-dj.offset)*h,rect.w-11,h-3);
        auto& deck=set.decks[i];
        bool on=i==dj.row;
        auto left=row.left(804);
        box(row,on?alpha(pal.accent,36):hot(left)?pal.hot:pal.head,5);
        if(on)box(row.left(3),pal.accent,2);
        glyph(row.left(28),ic::GripVertical,hot(left)?pal.text:pal.faint,15);
        text(row.sub(27,0,36,row.h),fmt("%02d",i+1),12.6f,on?pal.accent:pal.muted,Mono,Center);
        text(row.sub(72,0,232,row.h),deck.clip.name,13.3f,pal.ink,Strong);
        hint(left,utf8(deck.clip.file)+"   ·   "+timecode(deck.clip.duration,false));
        text(row.sub(313,0,83,row.h),deck.bpm?fmt("%.2f",deck.bpm):"—",12.5f,
            deck.confidence<.33f&&deck.bpm==deck.detected?pal.gold:pal.mint,Mono,Center);
        text(row.sub(405,0,103,row.h),deck.keyName(),12.5f,pal.text,Mono,Center);
        text(row.sub(515,0,73,row.h),fmt("%.1f",deck.lufs),12.5f,pal.text,Mono,Center);
        text(row.sub(593,0,91,row.h),timecode(at[i],false),12.5f,pal.text,Mono,Center);
        if(i+1<n){
            float score=deckAffinity(deck,set.decks[i+1]);
            auto c=score>74?pal.mint:score>54?pal.accent:pal.gold;
            auto gauge=row.sub(697,row.h*.5f-2,52,4);
            box(gauge,pal.base,2);box(gauge.left(gauge.w*score*.01f),c,2);
            text(row.sub(752,0,49,row.h),fmt("%.0f%%",score),12.5f,c,Mono,Right);
        }
        auto button=[&](int j){return row.sub(816.f+33*j,5,30,row.h-10);};
        if(icon(button(0),ic::ArrowUp,tr("Выше","Move up"),false,i?pal.muted:pal.faint)&&i){djMove(i,i-1);return;}
        if(icon(button(1),ic::ArrowDown,tr("Ниже","Move down"),false,i+1<n?pal.muted:pal.faint)&&i+1<n){djMove(i,i+1);return;}
        if(icon(button(2),ic::Trash2,tr("Убрать трек","Remove track"))){djMove(i,-1);return;}
        if(icon(button(3),ic::ChevronRight,tr("Настроить переход","Edit transition"),false,n>=2?pal.mint:pal.faint)&&n>=2){
            activate(i);dj.listing=false;return;
        }
        if(hot(left))pointer(ImGuiMouseCursor_ResizeNS);
        if(hit(left)){
            activate(i);
            if(dbl&&n>=2){dj.listing=false;return;}
            startDrag(reorder,float(i));
        }
    }
    if(active(reorder)&&std::abs(mouse.y-drag.from.y)>3){
        if(released){djMove(int(drag.value),target);return;}
        float y=clamp(rect.y+(target-dj.offset+(target>int(drag.value)))*h-1,rect.y,rect.bottom());
        line(rect.x,y,rect.right()-8,y,pal.mint,2);
    }
    text(r.foot(82).top(31),dj.warning.empty()?tr("Тяните строки или используйте Shift + ↑ / ↓. Совместимость учитывает темп, тональность и громкость.",
        "Drag rows or use Shift + ↑ / ↓. Match estimates use tempo, key and loudness."):dj.warning,12.5f,dj.warning.empty()?pal.muted:pal.gold);
    if(!dj.warning.empty())hint(r.foot(82).top(31),dj.warning);
    box(r.foot(48).top(1),pal.line);
    auto footer=r.foot(37);
    text(footer.left(708),n<2?tr("Добавьте второй трек для перехода.","Add a second track to create a transition."):
        fmt("%02d   ",dj.pair+1)+set.decks[dj.pair].clip.name+"    →    "+set.decks[dj.pair+1].clip.name,13.5f,pal.ink,Strong);
    if(button(footer.end(232),ic::AudioLines,tr("Настроить переход","Edit transition"),n<2?Disabled:Primary,"Enter")||
       (n>=2&&key(ImGuiKey_Enter)))dj.listing=false;
}
}
