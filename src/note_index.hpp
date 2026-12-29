#pragma once
#include "model.hpp"

namespace ml {
struct NoteIndex {
    // Each leaf spans 32 notes in onset order. An internal node stores the
    // latest release in both children. This keeps long held notes discoverable
    // without scanning an entire MIDI file on each audio callback.
    static constexpr int block=32;
    int base{};
    vector<double> until;
    Series<Note> source,ordered;
    int low{127},high{};
    bool expressive{};
    std::array<bool,128> keys{};
    explicit NoteIndex(const Series<Note>& list):source(list),ordered(list){
        for(const auto& n:list){
            expressive|=bool(n.gesture);
            low=std::min(low,n.key);high=std::max(high,n.key);
            keys[clamp(n.key,0,127)]=true;
        }
        if(list.size()<=block)return;
        auto earlier=[](const Note& a,const Note& b){return a.beat<b.beat;};
        if(!std::is_sorted(list.begin(),list.end(),earlier)){
            auto& dst=ordered.edit();
            std::stable_sort(dst.begin(),dst.end(),earlier);
        }
        const auto& notes=ordered.read();
        base=1;while(size_t(base)*block<notes.size())base*=2;
        until.assign(base*2,0.);
        for(size_t i=0;i<notes.size();++i){
            auto& target=until[base+i/block];
            target=std::max(target,notes[i].beat+notes[i].length);
        }
        for(int i=base-1;i>0;--i)until[i]=std::max(until[2*i],until[2*i+1]);
    }
    template<class Fn> void scan(const vector<Note>& notes,double lo,double hi,int node,int first,int count,const Fn& emit)const{
        if(first>=int(notes.size())||notes[first].beat>hi||until[node]<lo)return;
        if(count==block){
            int end=std::min(first+count,int(notes.size()));
            for(int i=first;i<end&&notes[i].beat<=hi;++i)if(notes[i].beat+notes[i].length>=lo)emit(notes[i]);
            return;
        }
        scan(notes,lo,hi,node*2,first,count/2,emit);
        scan(notes,lo,hi,node*2+1,first+count/2,count/2,emit);
    }
    template<class Fn> void visit(double lo,double hi,const Fn& emit)const{
        const auto& notes=ordered.read();
        if(base)scan(notes,lo,hi,1,0,base*block,emit);
        else for(auto& note:notes)if(note.beat<=hi&&note.beat+note.length>=lo)emit(note);
    }
};
}
