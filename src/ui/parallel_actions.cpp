#include "studio.hpp"

namespace ml::ui {
void Studio::openParallel(Id requested,bool wrap){
    auto& fx=bus().fx;
    auto* choice=findSlot(fx,requested?requested:selectedSlot);
    auto* header=choice&&choice->parent?findSlot(fx,choice->parent):
        choice&&choice->type==Fx::Parallel?choice:nullptr;
    if(!header&&!wrap)for(auto& m:fx)if(m.type==Fx::Parallel){header=&m;break;}
    if(!header){
        if(!wrap||!choice||!choice->branchable()){
            insertFx(Slot(Fx::Parallel));return;
        }
        if(fx.size()>=maxSlots)throw Error(tr("Цепочка заполнена","Rack is full"));
        rememberChange(tr("Параллельная обработка","Parallel processing"));
        Slot root(Fx::Parallel);auto index=choice-fx.data();
        choice->parent=root.id;choice->branch=1;
        fx.insert(fx.begin()+index,std::move(root));
        choice=&fx[index+1];header=&fx[index];
    }
    parallel={};
    if(choice&&choice->parent==header->id){
        parallel.lane=choice->branch;parallel.selected=choice->id;
    }
    int row=0;
    for(auto& slot:fx)if(slot.branchable()){
        if(slot.id==parallel.selected||(!parallel.selected&&slot.parent==header->id)){
            parallel.offset=std::max(0,row-1);break;
        }
        ++row;
    }
    focusFx(header->id);tabId=Tab::Devices;show(Window::Parallel);
}
void Studio::parallelOptions(Id child,V where){
    auto& chain=bus().fx;auto* m=findSlot(chain,child);if(!m)return;
    Choices list;
    auto assign=[&](string name,Id id,int k,bool before=false){
        list.emplace_back(name,[this,id,k,before,child]{
            rememberChange(tr("Маршрут эффекта","Effect routing"));
            split::assign(bus().fx,child,id,k,before);
            focusFx(child);
        },k<0?ic::ArrowRight:ic::GitFork,"",k>=0&&m->parent==id&&m->branch==k,false,k<0?0:colors[k]);
    };
    if(m->parent){
        assign(tr("Перед цепями","Before rack"),m->parent,-1,true);
        assign(tr("После цепей","After rack"),m->parent,-1);
    }
    int n=0;
    for(auto& h:chain)if(h.split){
        if(!list.empty())list.emplace_back();
        ++n;
        for(int i=0;i<h.split->size();++i)
            assign(fmt("%02d   %c   ",n,'A'+i)+h.split->name(i),h.id,i);
    }
    if(!m->parent)list.emplace_back(tr("Новая параллельная цепь","New parallel rack"),[this,child]{openParallel(child,true);},ic::Plus);
    popup(std::move(list),where,235);
}
void Studio::parallelLayout(Id id,Branches options,bool zoneReset){
    auto* m=findSlot(bus().fx,id);if(!m||!m->split)return;
    options.constrain(doc.rate);
    for(auto& child:bus().fx)if(child.parent==id&&child.branch>=options.size()){
        message(fmt(tr("Сначала перенесите эффекты из цепи %c","First move the devices out of chain %c"),'A'+child.branch),true,5);
        return;
    }
    if(options==*m->split&&!zoneReset)return;
    rememberChange(m->name());
    if(zoneReset)split::zones(*m,options.size());
    m->split=make_shared<Branches>(options);
    parallel.lane=clamp(parallel.lane,0,options.size()-1);
}
void Studio::parallelModes(R r,Slot& m){
    auto& opt=*m.split;
    if(!select(r,split::title(opt.mode)))return;
    Choices list;
    for(int i=0;i<int(SplitMode::Count);++i){
        auto mode=SplitMode(i);
        list.emplace_back(split::title(mode),[this,id=m.id,mode]{
            if(auto* h=findSlot(bus().fx,id);h&&h->split){
                auto next=*h->split;next.mode=mode;
                parallelLayout(id,next);
            }
        },mode>=SplitMode::Bands2?ic::ChartSpline:mode==SplitMode::Zones?ic::SlidersHorizontal:ic::GitFork,
            i>=int(SplitMode::Bands2)?"FIR":"",mode==opt.mode);
    }
    pop(std::move(list),r,222);
}
void Studio::parallelAdd(R r,Id id,int lane){
    Choices choices;
    auto& chain=bus().fx;
    bool full=chain.size()>=maxSlots;
    for(int i=0;i<int(Fx::Plugin);++i){
        auto type=Fx(i);
        if(type==Fx::Parallel||type==Fx::Arp||type==Fx::Poly)continue;
        choices.emplace_back(device(type).name,[this,id,lane,type]{
            Slot m(type);m.parent=id;m.branch=lane;auto child=m.id;
            insertFx(std::move(m));openParallel(child);
        },ic::AudioLines,"",false,full,colors[lane]);
    }
    if(!prefs.plugins.empty()){
        choices.emplace_back();
        for(auto& p:prefs.plugins)if(!p.instrument)
            choices.emplace_back(p.name,[this,id,lane,p]{close();addPlugin(p,id,lane);},ic::Plug,p.label(),false,full);
    }
    pop(std::move(choices),r,243);
}
void Studio::parallelControl(R r,Slot& m,int parameter){
    mappedIndicator(r,m,parameter);
    if(!context(r))return;
    if(modal==Window::Parallel)close();
    if(shift||parameter<0)quickMacro(m.id,parameter);
    else setAutomation(bus().id,{Target::Parameter,m.id,parameter});
}
void Studio::parallelPreset(int type){
    // Always create a separate group. No existing processors are replaced.
    auto& chain=bus().fx;
    Slot rack(Fx::Parallel);
    auto spec=make_shared<Branches>();
    Chain group;
    auto add=[&](Fx f,int lane)->Slot&{
        auto& m=group.emplace_back(f);
        m.parent=rack.id;m.branch=lane;
        return m;
    };
    if(type==0){
        auto& comp=add(Fx::Comp,1);
        comp.p[0]=-26;comp.p[1]=7;comp.p[2]=6;comp.p[3]=90;comp.p[5]=7;
        spec->names[0]=tr("Чистый","Clean");spec->names[1]=tr("Компрессия","Compressed");
        rack.p[split::part(0)]=2.5f;rack.p[split::part(1)]=-3.5f;
    }else if(type==1){
        spec->mode=SplitMode::MidSide;
        auto& tilt=add(Fx::Tilt,1);tilt.p[0]=1.7f;tilt.p[1]=2300;
        auto& hp=add(Fx::Filter,1);hp.p[0]=95;hp.p[1]=21000;
    }else if(type==2){
        spec->mode=SplitMode::Bands3;spec->cuts={170,3800,7600};
        auto& comp=add(Fx::Comp,0);comp.p[0]=-23;comp.p[1]=2.2f;comp.p[2]=35;
        auto& sat=add(Fx::Saturate,1);sat.p[0]=3; sat.mix=.18f;sat.oversampling=2;
        auto& dynamics=add(Fx::DeEss,2);dynamics.p[0]=6500;dynamics.p[2]=2;
    }else{
        spec->count=3;spec->mode=SplitMode::Zones;
        split::zones(rack,3);
        spec->names[0]=tr("Чистый","Clean");spec->names[1]=tr("Комната","Room");spec->names[2]=tr("Эхо","Echo");
        auto& room=add(Fx::Room,1);room.mix=.39f;
        auto& echo=add(Fx::Echo,2);echo.mix=.42f;
    }
    rack.split=spec;
    const auto id=rack.id;
    if(chain.size()+group.size()+1>maxSlots)throw Error(tr("Недостаточно места в цепи","Not enough space in the rack"));
    rememberChange(rack.name());
    auto at=chain.size();
    if(at&&chain.back().type==Fx::Limiter&&!chain.back().parent)--at;
    group.insert(group.begin(),std::move(rack));
    chain.insert(chain.begin()+at,std::make_move_iterator(group.begin()),std::make_move_iterator(group.end()));
    rackScroll=std::max(0,int(at)-3);
    openParallel(id);
}
}
