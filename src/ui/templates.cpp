#include "studio.hpp"

namespace ml::ui {
namespace {
constexpr int factoryCount=int(Workspace::Count);
constexpr const char* symbols[]={ic::ChartSpline,ic::Drum,ic::Piano,ic::SlidersVertical,ic::Mic,ic::LayoutGrid,ic::Podcast,ic::Film};
}
void Studio::selectStarter(int i){
    starter.choice=i;starter.layout.reset();
    if(!starter.page&&i>=0&&i<factoryCount)starter.layout.emplace(createStarter(Workspace(i),prefs));
}
void Studio::openTemplates(){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    starter.files=userTemplates(paths);starter.scroll=starter.page=0;
    selectStarter(0);show(Window::Templates);
}
void Studio::startFromTemplate(int index){
    if(recording())return;
    if(starter.page){
        if(index<0||index>=int(starter.files.size()))return;
        auto file=starter.files[index];close();load(file);return;
    }
    if(index<0||index>=factoryCount)return;
    close();
    abandon([this,page=Workspace(index)]{
        setDocument(createStarter(page,prefs));
        if(page==Workspace::Beat||page==Workspace::Poly||page==Workspace::Live){
            selectClip(doc.tracks[0].clips[0].id,true);keyboard=page!=Workspace::Live;monitor.armed=edit.track;
            octave=page==Workspace::Poly?4:3;
            focusBus(edit.track,page==Workspace::Poly);
            if(page==Workspace::Poly){focusFx(doc.tracks[0].fx[1].id);polyPage=0;}
            if(page==Workspace::Live)session=true;
        }else if(page==Workspace::Vocals||page==Workspace::Speech){
            monitor.armed=edit.track;focusBus(edit.track,true);
        }else if(page==Workspace::Mix||page==Workspace::Picture){
            tabId=Tab::Mixer;
        }
        message(fmt(tr("Создан проект «%s»","Created project “%s”"),doc.title.c_str()));
    });
}
void Studio::saveTemplate(bool keep){
    if(recording())return;
    close();
    prompt(tr("Название шаблона","Template name"),doc.title,[this,keep](string title){
        if(title.empty())return;
        job(tr("Сохраняю шаблон","Saving template"),[this,keep,title,copy=doc](const Progress& cb)mutable{
            Path output=storeTemplate(std::move(copy),paths,title,keep,cb);
            return [this,output]{
                openTemplates();starter.page=1;
                auto& files=starter.files;
                selectStarter(int(std::find(files.begin(),files.end(),output)-files.begin()));
                starter.scroll=std::max(0,starter.choice-3);
                message(tr("Шаблон сохранён","Template saved"));
            };
        });
    },keep?tr("Клипы, дубли, референсы и сэмплы будут скопированы. Может понадобиться место на диске.",
        "Clips, takes, references and samples will be copied. This can require extra disk space."):
        tr("Сохранятся каналы, эффекты, инструменты с их сэмплами, группы и назначения MIDI.",
           "Keeps tracks, effects, instruments with their samples, groups and MIDI mappings."));
}
void Studio::templatePanel(R b){
    auto& view=starter;
    auto nav=b.top(32);
    if(button(nav.left(163),ic::Blocks,tr("Встроенные","Factory"),!view.page?Active:Fill)){
        view.page=view.scroll=0;selectStarter(0);
    }
    if(button(nav.sub(170,0,158,32),ic::FolderHeart,fmt(tr("Мои · %d","Mine · %d"),int(view.files.size())),view.page?Active:Fill)){
        view.page=1;view.scroll=0;selectStarter(view.files.empty()?-1:0);
    }
    auto save=nav.end(252);
    if(button(save,ic::Save,tr("Сохранить текущий как…","Save current as…"),Fill)){
        Choices rows;
        rows.emplace_back(tr("Шаблон без клипов","Layout without clips"),[this]{saveTemplate(false);},ic::SlidersHorizontal);
        rows.emplace_back(tr("Шаблон с клипами и медиа","Template with clips and media"),[this]{saveTemplate(true);},ic::FolderArchive);
        pop(std::move(rows),save,298);
    }
    auto body=b.sub(0,48,b.w,b.h-108);
    auto list=body.left(335);
    auto preview=body.end(body.w-list.w-16);
    int total=view.page?int(view.files.size()):factoryCount;
    int rows=std::max(1,int(list.h/45));
    float height=list.h/rows;
    if(live&&!nextFocus&&total&&(ImGui::IsKeyPressed(ImGuiKey_UpArrow)||ImGui::IsKeyPressed(ImGuiKey_DownArrow))){
        selectStarter(clamp(view.choice+(ImGui::IsKeyPressed(ImGuiKey_UpArrow)?-1:1),0,total-1));
        view.scroll=clamp(view.scroll,view.choice-rows+1,view.choice);
    }
    scroll(list,view.scroll,total,rows,2);
    for(int i=view.scroll;i<std::min(total,view.scroll+rows);++i){
        auto row=list.sub(0,(i-view.scroll)*height,list.w-7,height-4);
        bool on=i==view.choice;
        C tint=colors[i%8];
        box(row,on?blend(pal.panel,tint,.125f):hot(row)?pal.hot:pal.head,5);
        if(on){outline(row,alpha(tint,147),5);box(row.left(3).pad(0,6),tint,2);}
        auto title=row.sub(46,3,row.w-61,18);
        auto summary=row.sub(46,22,row.w-61,17);
        if(view.page){
            glyph(row.left(45),ic::LayoutTemplate,tint,19);
            text(title,utf8(view.files[i].stem()),14,pal.ink,Strong);
            text(summary,utf8(view.files[i].filename()),12.3f,pal.muted);
            hint(row,utf8(view.files[i]));
        }else{
            auto& data=starterInfo(Workspace(i));
            glyph(row.left(45),symbols[i],tint,19);
            text(title,data.title.get(),14,pal.ink,Strong);
            text(summary,data.summary.get(),12.3f,pal.muted);
        }
        if(hot(row))pointer();
        if(hit(row)){
            selectStarter(i);
            if(dbl){startFromTemplate(i);return;}
        }
    }
    scrollbar(list.end(4),view.scroll,total,rows);
    if(!total)text(list,tr("Нет своих шаблонов","No custom templates yet"),14,pal.muted,Strong,Center);
    box(preview,pal.graph,7);outline(preview,pal.line,7);
    R frame=preview.pad(18,13);
    if(view.layout){
        auto& p=*view.layout;
        auto& data=starterInfo(Workspace(view.choice));
        C tint=colors[data.color];
        text(frame.top(26),data.title.get(),19,pal.ink,Bold);
        text(frame.sub(0,31,frame.w,20),fmt("%.1f BPM     %d Hz     %.1f LUFS",p.bpm,p.rate,p.target),12.8f,tint,Mono);
        auto area=frame.sub(0,66,frame.w,frame.h-155);
        int n=p.tracks.empty()?int(p.master.fx.size()):int(p.tracks.size());
        float h=std::min(35.f,area.h/n);
        for(int i=0;i<n;++i){
            auto row=area.sub(0,i*h,area.w,h-3);
            box(row,pal.head,3);
            C col=p.tracks.empty()?tint:colors[p.tracks[i].color%8];
            box(row.left(3),col,2);
            if(p.tracks.empty()){
                auto& fx=p.master.fx[i];
                glyph(row.left(36),ic::Power,fx.enabled?col:pal.faint,13);
                text(row.sub(36,0,row.w-45,row.h),fx.name(),12.5f,fx.enabled?pal.text:pal.faint,Strong);
                if(fx.oversampling>1)text(row.end(55),"OS ×4",12,pal.muted,Mono);
            }else{
                auto& t=p.tracks[i];
                text(row.sub(10,0,23,row.h),fmt("%02d",i+1),11.5f,col,Mono);
                text(row.sub(39,0,142,row.h),t.name,13,pal.ink,Strong);
                string info=t.instrument==Instrument::Drums?tr("Ударные","Drums"):t.instrument==Instrument::Poly?"Poly":"";
                if(t.output&&p.group(t.output))info=p.group(t.output)->name;
                if(!t.fx.empty()){
                    if(!info.empty())info+="    ·    ";
                    info+=fmt(tr("%d устр.","%d devices"),int(t.fx.size()));
                }
                text(row.end(row.w-184).pad(8,0),info,12,pal.muted,Regular,Right);
            }
        }
        box(frame.foot(81).top(1),pal.line);
        paragraph(frame.foot(68),data.tip.get(),13.7f,pal.text);
    }else{
        glyph({frame.cx()-24,frame.y+37,48,53},ic::LayoutTemplate,pal.mint,33);
        text(frame.sub(0,103,frame.w,27),total&&view.choice>=0?utf8(view.files[view.choice].stem()):
            tr("Свой рабочий процесс","Your own workflow"),18,pal.ink,Strong,Center);
        paragraph(frame.sub(15,159,frame.w-30,frame.h-159),total?
            tr("Откроется новый проект без пути сохранения. Шаблон останется доступен в библиотеке. Сторонние плагины должны быть установлены на этом компьютере.",
               "A new project opens with no save path. The original template stays in the library. Third-party plug-ins must be installed locally."):
            tr("Подготовьте каналы, маршруты и инструменты. Затем вернитесь сюда и выберите «Сохранить текущий как…». Можно включить в шаблон все клипы или оставить только настройки.",
               "Prepare tracks, routing and instruments, then come back and choose Save current as. You can include all the clips or keep just the setup."),14,pal.text);
    }
    auto foot=b.foot(35);
    if(button(foot.left(192),ic::FilePlus,tr("Пустой проект","Blank project"),Fill)){
        close();abandon([this]{newDocument();});return;
    }
    if(button(foot.sub(200,0,187,35),ic::FolderOpen,tr("Открыть файл","Open project"),Fill)){close();load({});return;}
    if(button(foot.end(235),ic::Plus,tr("Создать проект","Create project"),total?Primary:Disabled,{},14)||
        (live&&!nextFocus&&total&&ImGui::IsKeyPressed(ImGuiKey_Enter,false)))startFromTemplate(view.choice);
}
}
