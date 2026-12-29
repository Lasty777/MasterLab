#include "check.hpp"
#include "audio/stems.hpp"
#include <SDL3/SDL.h>
#include <iostream>
using namespace ml;
int main(int argc,char** argv)try{
    bool neural=argc>1&&string_view(argv[1])=="--model";
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    int sr=44100,n=neural?sr*9:sr+113;
    vector<Frame> values(n);
    unsigned seed=9021;
    auto noise=[&](){seed=seed*1664525u+1013904223;return float(seed>>8)/8388608-1;};
    for(int i=0;i<n;++i){
        float low=.13f*std::sin(2*pi*65*i/sr);
        float high=i%6833<89?.12f*noise():0.f;
        values[i]={low+high+.025f*noise(),low-high+.025f*noise()};
    }
    auto src=Source::fromPCM(std::move(values),sr);
    auto clip=Clip::audio(src);
    vector<StemMode> modes=neural?vector<StemMode>{StemMode::Six}:vector<StemMode>{StemMode::MidSide,StemMode::Transients,StemMode::Bands};
    for(auto mode:modes){
        std::cout<<"Processing "<<int(mode)<<"..."<<std::endl;
        double before=now();
        auto result=separateClip(clip,dirs,{mode,true,3});
        CHECK(result.size()==stemNames(mode).size());
        for(auto& part:result){
            CHECK(part.src->count==n&&part.src->rate==sr);
            std::cout<<"Peak "<<part.src->peak<<std::endl;
            CHECK(part.src->peak>1e-8f&&part.src->peak<2.f);
        }
        if(neural&&argc>2){
            auto compare=string_view(argv[2])=="--compare";
            for(size_t k=0;k<result.size();++k){
                auto file=fs::current_path()/("synthetic-stem-"+std::to_string(k)+".bin");
                auto samples=result[k].src->samples;
                if(compare){
                    vector<Frame> reference(n);std::ifstream in(file,std::ios::binary);
                    CHECK(in.read(reinterpret_cast<char*>(reference.data()),n*sizeof(Frame)));
                    double energy=0,delta=0;float peak=0;
                    for(int i=0;i<n;++i){
                        auto x=reference[i],d=samples[i]-x;
                        energy+=x.l*x.l+x.r*x.r;delta+=d.l*d.l+d.r*d.r;peak=std::max(peak,d.peak());
                    }
                    std::cout<<"Reference "<<k<<", relative RMS error "<<std::sqrt(delta/energy)<<", peak error "<<peak<<std::endl;
                    CHECK(peak<.004f);
                }else if(string_view(argv[2])=="--dump"){
                    std::ofstream out(file,std::ios::binary);CHECK(out.write(reinterpret_cast<const char*>(samples),n*sizeof(Frame)));
                }
            }
        }
        float error=0;
        for(int i=0;i<n;++i){
            auto diff=(*src)[i];
            for(auto& stem:result)diff=diff-(*stem.src)[i];
            error=std::max(error,diff.peak());
        }
        std::cout<<"Total error "<<error<<", "<<(now()-before)<<"s"<<std::endl;
        CHECK(error<.000002f);
        if(mode==StemMode::Bands){
            double low=0,mid=0;
            for(int i=0;i<n;++i){low+=std::abs((*result[0].src)[i].mid());mid+=std::abs((*result[1].src)[i].mid());}
            CHECK(low>mid*4);
        }
    }
    if(!neural){
        clip.reverse=true;clip.offset=.025;clip.duration=.37;clip.speed=1.5;
        auto parts=separateClip(clip,dirs,{StemMode::MidSide});
        CHECK(parts[0].src->count==frames(.37,sr));
        try{separateClip(clip,dirs,{StemMode::Bands},[](float v){if(v>.2)throw Cancelled();});CHECK(false);}catch(const Cancelled&){}
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
