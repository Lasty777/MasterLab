#pragma once
#include "../note_index.hpp"

namespace ml::ui {
// Merged runs of equal intensity for a miniature clip. X positions are
// relative to the beginning of the visible area, independent of lane height.
struct NoteOverview {
    struct Run {int start,end;uint8_t key,opacity;};
    std::shared_ptr<const NoteIndex> index;
    vector<Run> runs;
    int seen{},width{};
    double origin{},pixels{},offset{};
    shared_ptr<const TempoMap> map;
    const NoteIndex& sync(const Series<Note>& notes,int frame){
        seen=frame;
        if(!index||!index->source.shares(notes)){
            index=make_shared<const NoteIndex>(notes);
            runs.clear();width=0;
        }
        return *index;
    }
    void prepare(int columns,double beat,double scale,const Timebase& clock={},double start=0){
        if(columns==width&&origin==beat&&scale==pixels&&map==clock.tempoMap&&offset==start)return;
        map=clock.tempoMap;offset=start;
        width=columns;origin=beat;pixels=scale;runs.clear();
        if(columns<=0||columns>32768||pixels<=0||index->source.empty())return;
        const int low=index->low,rows=index->high-low+1;
        vector<uint8_t> density(size_t(columns)*rows);
        // A non-uniform beat grid is rasterized in seconds.
        auto from=[&](double x){return map?clock.between(start,beat+x/scale):beat+x/scale;};
        auto pixel=[&](double q){return ((map?clock.advance(start,q):q)-beat)*scale;};
        index->visit(from(-2),from(columns),[&](const Note& n){
            double x=pixel(n.beat);
            int first=int(clamp(std::floor(x),0.,double(columns)));
            int last=int(clamp(std::ceil(x+std::max(1.,pixel(n.beat+n.length)-x-.5)),0.,double(columns)));
            uint8_t level=n.muted?58:std::min(255,111+32*(n.velocity/16));
            auto* row=density.data()+(n.key-low)*columns;
            for(int i=first;i<last;++i)row[i]=std::max(row[i],level);
        });
        for(int k=0;k<rows;++k){
            const auto* row=density.data()+k*width;
            for(int i=0;i<width;){
                int first=i++;
                while(i<width&&row[i]==row[first])++i;
                if(row[first])runs.push_back({first,i,uint8_t(k+low),row[first]});
            }
        }
    }
};

// At very low zoom, hundreds of onsets may land on the same display pixel.
// Use a fixed-width intensity map instead of drawing each overlapping note
// and velocity bar. Picking still uses the original time and pitch.
struct PianoPixels {
    int width{},rows{};
    vector<uint16_t> levels,velocity;
    void start(int w,int h){
        width=w;rows=h;levels.assign(size_t(w)*h,0);velocity.assign(w,0);
    }
    void add(float x,float w,int row,int value,int weight,int state){
        int first=int(clamp(std::floor(x),0.f,float(width)));
        int last=int(clamp(std::ceil(x+w),0.f,float(width)));
        uint16_t peak=(state<<8)|value;
        for(int j=first;j<last&&j<first+2;++j)velocity[j]=std::max(velocity[j],peak);
        if(row<0||row>=rows)return;
        auto* line=levels.data()+row*width;
        uint16_t v=(state<<8)|weight;
        for(int j=first;j<last;++j)line[j]=std::max(line[j],v);
    }
    template<class Fn> void draw(const Fn& fn)const{
        for(int r=0;r<rows;++r){
            auto* line=levels.data()+r*width;
            for(int i=0;i<width;){
                int first=i++;
                while(i<width&&line[i]==line[first])++i;
                if(line[first])fn(r,first,i-first,line[first]>>8,line[first]&255);
            }
        }
    }
};
}
