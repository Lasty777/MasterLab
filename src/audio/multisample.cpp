#include "multisample.hpp"
#include "converter.hpp"
#include <charconv>
#include <cctype>
#include <numeric>

namespace ml {
float LayerRange::weight(int x)const{
    if(!contains(x))return 0;
    float f=1;
    if(fadeIn>0&&x<lo+fadeIn)f*=float(x-lo)/fadeIn;
    if(fadeOut>0&&x>hi-fadeOut)f*=float(hi-x)/fadeOut;
    return f>=1||linear?f:std::sqrt(std::max(0.f,f));
}
void LayerRange::constrain(int first){
    lo=clamp(lo,first,127);hi=clamp(hi,lo,127);
    fadeIn=clamp(fadeIn,0,hi-lo);fadeOut=clamp(fadeOut,0,hi-lo);
}
void SampleLayer::constrain(){
    zone.constrain();keys.constrain();vel.constrain(1);
    tracking=clamp(finite(tracking),-200.f,200.f);
    sequence=clamp(sequence,1,128);step=clamp(step,1,sequence);
    group=std::max(0,group);offBy=std::max(0,offBy);
}
namespace multisample {
namespace {
int integer(string_view s,int lo,int hi){
    int n{};
    auto [end,code]=std::from_chars(s.data(),s.data()+s.size(),n);
    return code==std::errc{}&&end==s.data()+s.size()&&n>=lo&&n<=hi?n:-10000;
}
bool letter(unsigned char c){return std::isalpha(c)||std::isdigit(c)||c>=128;}
struct Label {
    int note{-1},strength{-1},repeat{-1};
    explicit Label(string name){
        name=lower(name);
        for(size_t i=0;i<name.size();++i){
            if(i&&letter(name[i-1]))continue;
            string_view part(name.data()+i,name.size()-i);
            if(part[0]>='a'&&part[0]<='g'){
                for(size_t len:{4u,3u,2u}){
                    if(part.size()<len||(part.size()>len&&letter(part[len])))continue;
                    int key=pitch(part.substr(0,len),false);
                    if(key>=0){note=key;break;}
                }
            }
            auto check=[&](string_view prefix,int& out,int first){
                if(!part.starts_with(prefix))return;
                size_t pos=prefix.size();
                if(pos<part.size()&&(part[pos]=='-'||part[pos]=='_'))++pos;
                size_t end=pos;
                while(end<part.size()&&std::isdigit(static_cast<unsigned char>(part[end])))++end;
                if(pos==end||(end<part.size()&&letter(part[end])))return;
                int value=integer(part.substr(pos,end-pos),first,first?128:127);
                if(value>=0)out=value;
            };
            check("v",strength,1);check("vel",strength,1);check("rr",repeat,1);check("key",note,0);
        }
    }
};
[[noreturn]] void tooMany(){throw Error(tr("Слишком много зон для выбранной раскладки","Too many zones for this mapping"));}
void slice(LayerRange& a,int pos,int n,int first){
    a={first+pos*(128-first)/n,first+(pos+1)*(128-first)/n-1};
}
}
int pitch(string_view name,bool numeric){
    if(name.empty())return -1;
    int ch=std::tolower(static_cast<unsigned char>(name.front()));
    if(ch<'a'||ch>'g'){
        int value=numeric?integer(name,0,127):-1;
        return value>=0?value:-1;
    }
    static constexpr int chroma[]={9,11,0,2,4,5,7};
    int note=chroma[ch-'a'];
    name.remove_prefix(1);
    if(name.starts_with('#')){++note;name.remove_prefix(1);}
    else if(name.starts_with('b')||name.starts_with('B')){--note;name.remove_prefix(1);}
    if(name.empty())return -1;
    int key=(integer(name,-1,9)+1)*12+note;
    return key>=0&&key<128?key:-1;
}
int guessRoot(string_view label){return Label(string(label)).note;}
SampleLayer create(Pad pad,int root){
    SampleLayer layer;
    static_cast<Pad&>(layer)=std::move(pad);
    layer.zone.root=float(root);
    layer.constrain();return layer;
}
void spread(vector<SampleLayer>& layers,int width,bool velocity){
    if(layers.empty())return;
    if(velocity&&layers.size()>127)tooMany();
    width=clamp(width,0,64);
    if(velocity){
        int n=int(layers.size());
        for(int i=0;i<n;++i)slice(layers[i].vel,i,n,1);
        for(int i=1;i<n&&width;++i){
            auto& prev=layers[i-1].vel;auto& next=layers[i].vel;
            int edge=next.lo;
            int fade=std::min({width,prev.hi-prev.lo-prev.fadeIn,next.hi-next.lo});
            if(fade<1)continue;
            next.lo=edge-fade/2;
            prev.hi=next.lo+fade;
            prev.fadeOut=next.fadeIn=fade;
        }
        return;
    }
    // Duplicate roots share the same zone, preserving velocity layers and
    // round-robin groups, regardless of the order of the input files.
    std::map<int,LayerRange> bands;
    for(auto& row:layers)bands[int(row.zone.root)]={};
    for(auto it=bands.begin();it!=bands.end();++it){
        if(it==bands.begin())continue;
        auto& prev=*std::prev(it);
        int middle=(prev.first+it->first)/2;
        int fade=std::min(width,it->first-prev.first);
        prev.second.hi=fade?middle+(fade+1)/2:middle;
        it->second.lo=fade?prev.second.hi-fade:middle+1;
        prev.second.fadeOut=it->second.fadeIn=fade;
    }
    for(auto& layer:layers)layer.keys=bands.at(int(layer.zone.root));
}
void arrange(vector<SampleLayer>& layers,Layout layout,int first){
    int n=int(layers.size());
    if(!n)return;
    if(n>maxLayers||first<0||first>127)tooMany();
    if(layout==Layout::Root){spread(layers);return;}
    if(layout==Layout::Chromatic&&first+n>128)tooMany();
    if(layout==Layout::Velocity&&n>127)tooMany();
    if(layout==Layout::Alternate&&n>128)tooMany();
    if(layout==Layout::Auto){
        std::map<int,std::map<int,vector<int>>> groups;
        vector<Label> names;
        for(int i=0;i<n;++i){
            auto& label=names.emplace_back(layers[i].name);
            groups[label.note][label.strength].push_back(i);
        }
        if(groups.contains(-1)&&groups.size()>1)
            throw Error(tr("Опорная нота указана только у части файлов. Выберите другую раскладку.",
                           "Only some files have named roots. Select another layout."));
        for(auto& [key,levels]:groups){
            if(levels.size()>127)tooMany();
            int amount=0;
            for(auto& [strength,rows]:levels){
                if(rows.size()>128)tooMany();
                std::stable_sort(rows.begin(),rows.end(),[&](int a,int b){return names[a].repeat<names[b].repeat;});
                for(size_t i=0;i<rows.size();++i){
                    auto& row=layers[rows[i]];
                    row.zone.root=float(key<0?first:key);
                    slice(row.vel,amount,int(levels.size()),1);
                    row.sequence=int(rows.size());row.step=int(i)+1;
                }
                ++amount;
            }
        }
        spread(layers);return;
    }
    for(int i=0;i<n;++i){
        auto& row=layers[i];
        row.keys={};row.vel={1,127};row.sequence=row.step=1;
        if(layout==Layout::Chromatic){
            row.zone.root=float(first+i);row.keys={first+i,first+i};
        }else if(layout==Layout::Velocity)slice(row.vel,i,n,1);
        else if(layout==Layout::Alternate){row.sequence=n;row.step=i+1;}
    }
}
Bank import(const vector<Path>& files,Layout layout,int first,const Paths& paths,const Progress& cb){
    if(files.size()==1&&ext(files[0])==".sfz")return loadSfz(files[0],paths,cb);
    if(files.size()>maxLayers)tooMany();
    Bank bank;bank.layers.reserve(files.size());
    std::map<Path,shared_ptr<Source>> cache;
    for(auto& file:files){
        if(!supported(file))throw Error(tr("Выберите аудиофайлы или один инструмент SFZ","Select media files or one SFZ instrument"));
        auto& src=cache[file];
        if(!src)src=importMedia(file,paths,[&](float v){progress(cb,(bank.layers.size()+v)/files.size());});
        auto name=utf8(file.stem());int k=guessRoot(name);
        auto layer=create({file,src,{.gain=-3.f,.mode=SampleMode::Gate},name},k<0?first:k);
        bank.layers.push_back(std::move(layer));
    }
    arrange(bank.layers,layout,first);
    progress(cb,1);return bank;
}
}
}
