#include "studio.hpp"

namespace ml::ui {
// Negative indexes are the pattern list and the add-row menu. Other
// indexes address rows of the currently displayed pattern.
void Studio::patternMenu(R r,int index){
    auto* x=patterns::find(doc,board.selected);
    Choices choices;
    if(index==-2){
        choices.emplace_back(tr("Новый инструмент","New instrument"),[this]{patternAdd(2);},ic::Piano);
        choices.emplace_back(tr("Новая драм-машина","New drum kit"),[this]{patternAdd(1);},ic::Drum);
        if(!doc.tracks.empty())choices.emplace_back();
        for(auto& t:doc.tracks){
            bool drums=t.instrument==Instrument::Drums,pads=t.instrument==Instrument::Pads;
            if(drums||(pads&&!t.pads.empty()))
                choices.emplace_back(t.name+tr(" · все пэды"," · all pads"),[this,id=t.id]{patternAdd(6,id);},
                    ic::Grid2x2,"",false,t.frozen!=nullptr,colors[t.color%8]);
            int pitch=drums?36:pads&&!t.pads.empty()?t.pads.begin()->first:60;
            choices.emplace_back(t.name,[this,id=t.id,pitch]{patternAdd(2,id,pitch);},
                ic::Plus,noteName(pitch),false,t.frozen!=nullptr,colors[t.color%8]);
        }
    }else if(index<0){
        bool linked=current()&&patterns::linked(doc,edit.track,*current())!=0;
        choices.emplace_back(tr("Из выделенного MIDI-клипа","From selected MIDI clip"),[this]{patternAdd(3);},
            ic::FileInput,"",false,!current()||!current()->midi);
        choices.emplace_back(tr("Свой паттерн для повтора","Make this repeat unique"),[this]{patternAdd(5);},
            ic::CopyPlus,"",false,!linked);
        choices.emplace_back(tr("Отвязать выбранный клип","Detach selected clip"),[this]{
            if(patternAction([this](Project& p){
                if(auto* c=p.find(edit.clip).second)c->origin.reset();
            },tr("Отвязать клип","Detach clip")))patternInfo(tr("Клип стал независимым","Clip is independent"));
        },ic::Unlink2,"",false,!linked);
        choices.emplace_back();
        choices.emplace_back(tr("Переименовать паттерн","Rename pattern"),[this]{
            auto* p=patterns::find(doc,board.selected);if(!p)return;
            prompt(tr("Название паттерна","Pattern name"),p->name,[this](string value){
                if(auto* src=patterns::find(doc,board.selected);src&&!value.empty()){
                    auto x=*src;x.name=std::move(value);patternChange(std::move(x));
                }
            });
            returnTo=Window::Patterns;
        },ic::Pencil,"",false,!x);
        choices.emplace_back(tr("Сменить цвет","Change color"),[this]{
            if(auto* p=patterns::find(doc,board.selected)){auto x=*p;x.color=(x.color+1)%8;patternChange(std::move(x));}
        },ic::Circle,"",false,!x,x?colors[x->color]:pal.faint);
        choices.emplace_back(tr("Удалить из списка","Remove pattern"),[this]{patternDelete();},ic::Trash,"",false,!x,pal.red);
    }else if(x&&index<int(x->rows.size())){
        auto mutate=[this,index,id=x->id](auto edit){
            auto* p=patterns::find(doc,id);if(!p||index>=int(p->rows.size()))return;
            auto next=*p;
            edit(next.rows.edit(),index);
            patternChange(std::move(next));
        };
        choices.emplace_back(tr("Переименовать ряд","Rename row"),[this,index,mutate]{
            auto* x=patterns::find(doc,board.selected);if(!x||index>=int(x->rows.size()))return;
            prompt(tr("Название ряда","Row name"),x->rows[index].name,[mutate](string name){
                mutate([&](auto& rows,int k){rows[k].name=std::move(name);});
            });returnTo=Window::Patterns;
        },ic::Pencil);
        choices.emplace_back(tr("Копировать шаги","Copy steps"),[this,index]{
            auto* x=patterns::find(doc,board.selected);
            if(x&&index<int(x->rows.size())){board.copy=x->rows[index];patternInfo(tr("Шаги скопированы","Steps copied"));}
        },ic::Copy,"Ctrl C");
        choices.emplace_back(tr("Вставить шаги","Paste steps"),[this,mutate]{
            if(board.copy)mutate([&](auto& rows,int k){rows[k].steps=board.copy->steps;rows[k].cycle=board.copy->cycle;});
        },ic::Clipboard,"Ctrl V",false,!board.copy);
        choices.emplace_back(tr("Дублировать ряд","Duplicate row"),[this,mutate]{
            mutate([&](auto& rows,int k){auto row=rows[k];rows.insert(rows.begin()+k+1,row);board.row=k+1;});
        },ic::CopyPlus,"Ctrl D",false,x->rows.size()>=patterns::maxRows);
        for(int dir:{-1,1})choices.emplace_back(dir<0?tr("Выше","Move up"):tr("Ниже","Move down"),
            [this,dir,mutate]{mutate([&](auto& rows,int k){std::swap(rows[k],rows[k+dir]);board.row=k+dir;});},
            dir<0?ic::ArrowUp:ic::ArrowDown,"",false,index+dir<0||index+dir>=int(x->rows.size()));
        choices.emplace_back(tr("Очистить шаги","Clear steps"),[mutate]{mutate([](auto& rows,int k){rows[k].steps={};});},
            ic::Eraser,"Del");
        choices.emplace_back(tr("Удалить ряд","Remove row"),[mutate]{mutate([](auto& rows,int k){rows.erase(rows.begin()+k);});},
            ic::Trash,"",false,false,pal.red);
        choices.emplace_back();
        for(auto& t:doc.tracks)choices.emplace_back(t.name,[mutate,id=t.id]{
            mutate([&](auto& rows,int k){rows[k].track=id;});
        },ic::ArrowRight,"",x->rows[index].track==t.id,t.frozen!=nullptr,colors[t.color%8]);
    }
    pop(std::move(choices),r,index<0?259:236);
}
}
