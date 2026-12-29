#include "studio.hpp"

namespace ml::ui {
void Studio::openArchive(bool all,Id selected){
    if(recording()){message(tr("Сначала завершите запись","End recording first"));return;}
    auto id=doc.master.id;
    auto current=archive::describe(doc);
    job(tr("Читаю историю проектов","Reading project history"),[this,id,current=std::move(current),all,selected](const Progress& cb){
        auto index=archive::list(paths,all?0:id,cb);
        return [this,all,current=std::move(current),index=std::move(index),selected]()mutable{
            archives={};auto& a=archives;
            a.all=all;a.current=std::move(current);a.index=std::move(index);
            if(selected)for(int i=0;i<int(a.index.items.size());++i)if(a.index.items[i].token==selected){
                a.row=i;a.scroll=std::max(0,i-2);break;
            }
            show(Window::Archive);
        };
    });
}
void Studio::pinProject(string title){
    auto snapshot=doc;
    job(tr("Запоминаю проект","Saving a checkpoint"),[this,title=std::move(title),data=std::move(snapshot),origin=document](const Progress& cb)mutable{
        progress(cb,.1f);
        auto e=archive::pin(paths,std::move(data),title,origin);
        return [this,token=e.token]{openArchive(false,token);};
    },false);
}
void Studio::keepProject(archive::Entry e,string title){
    bool all=archives.all;
    job(tr("Закрепляю версию","Keeping this version"),[this,e=std::move(e),title=std::move(title),all](const Progress&){
        auto item=archive::keep(paths,e,title);
        return [this,token=item.token,all]{openArchive(all,token);};
    },false);
}
void Studio::recallProject(archive::Entry e){
    stop();
    // Load into separate objects before the user decides whether to save the
    // current project. Saving it can rotate the selected automatic slot.
    job(tr("Открываю копию проекта","Opening a project copy"),[this,e=std::move(e)](const Progress& cb){
        auto result=std::make_shared<LoadResult>(archive::restore(e,paths,prefs,cb));
        return [this,result]{
            abandon([this,result]{
                setDocument(std::move(result->project),{},true);
                if(result->warnings.empty())message(tr("Открыта копия. Сохраните её под новым именем.","Copy opened. Save it under a new name."));
                else{
                    string warnings;
                    for(auto& text:result->warnings){if(warnings.size()>6000){warnings+="…";break;}warnings+=text+"\n";}
                    auto items=media::inventory(doc);
                    if(std::any_of(items.begin(),items.end(),[](auto& a){return a.missing;}))
                        ask(tr("Нужно проверить файлы","Review project media"),warnings,[this]{openMedia();},
                            tr("Найти файлы","Find files"),{},tr("Позже","Later"));
                    else info(tr("Версия открыта с предупреждениями","Copy opened with warnings"),warnings);
                }
            });
        };
    });
}
}
