#include "studio.hpp"
namespace ml::ui {
void Studio::pluginEdits(){
    auto& w=writer;
    std::erase_if(w.turns,[&](auto& t){return clock-t.time>(t.grabbed?90.:.75);});
    bool allow=!busy()&&!picker&&modal==Window::None;
    bool write=allow&&writeReady()&&w.settings.devices;
    double position=write?transport.position():0;
    bool dropped=false,snapshot=false;
    doc.eachBus([&](Bus& bus){
        for(auto& slot:bus.fx){
            if(!slot.plugin)continue;
            auto& host=*slot.plugin;
            if(!allow||!host.healthy()){host.forgetEdits();continue;}
            if(host.lostEdits()){
                dropped=true;
                host.forgetEdits();
                for(auto& p:w.active)if(p.target.slot==slot.id&&p.editor){
                    p.ended=true;p.grabbed=false;
                }
                std::erase_if(w.turns,[&](auto& t){return t.slot==slot.id;});
                continue;
            }
            plug::EditorMove e;
            int budget=plug::EditorFeed::capacity;
            while(budget-->0&&host.editorMove(e)){
                if(e.index<0)continue;
                auto turn=std::find_if(w.turns.begin(),w.turns.end(),[&](auto& t){return t.slot==slot.id&&t.id==e.id;});
                if(e.phase!=plug::EditPhase::Value){
                    if(turn!=w.turns.end())w.turns.erase(turn);
                    if(e.phase==plug::EditPhase::End)for(auto& pass:w.active)
                        if(pass.target.slot==slot.id&&pass.target.arg==e.index&&pass.editor){
                            pass.grabbed=false;pass.ended=true;
                        }
                    continue;
                }
                if(e.before==e.value)continue;
                auto move=std::pair{slot.id,e.id};
                if(lastVstMoves.empty()||lastVstMoves.front()!=move){
                    std::erase(lastVstMoves,move);
                    lastVstMoves.insert(lastVstMoves.begin(),move);
                    if(lastVstMoves.size()>48)lastVstMoves.resize(48);
                }
                double stamp=std::isfinite(e.stamp)?clamp(e.stamp,clock-.35,clock):clock;
                if(turn==w.turns.end()||(!turn->grabbed&&clock-turn->time>.35)){
                    if(!snapshot){rememberChange(tr("Изменения в окне VST","VST editor gesture"));snapshot=true;}
                    history.parameter(slot.id,e.id,e.index,e.before);
                    if(turn==w.turns.end())turn=w.turns.emplace(w.turns.end(),WriterState::Native{slot.id,e.id});
                }
                turn->grabbed=e.held;turn->time=clock;
                Automation a{Target::Parameter,slot.id,e.index};
                if(write){
                    plug::Parameter param{};param.index=e.index;param.value=e.value;param.id=e.id;
                    plug::copy(param.name,plug::str(e.name));
                    double at=std::max(0.,position-(clock-stamp));
                    if(writeGesture(bus,a,e.before,e.value,false,&param,at)){
                        for(auto& pass:w.active)if(pass.target.slot==slot.id&&pass.target.arg==e.index){
                            pass.editor=true;pass.grabbed=e.held;pass.ended=false;break;
                        }
                    }
                }else if(w.settings.mode==WriteMode::Read){
                    if(auto* l=bus.lane(a.target,slot.id,e.index);l&&l->pluginId==e.id&&l->enabled&&!l->points.empty()){
                        l->enabled=false;envelopes[bus.id]=a;
                    }
                }
                refreshParams=true;updateProject();
            }
        }
    });
    if(dropped)message(tr("Слишком много событий VST. Проверьте записанную кривую.",
                          "VST editor event buffer full. Check the recorded curve."),true);
}
}
