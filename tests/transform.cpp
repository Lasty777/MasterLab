#include "check.hpp"
#include "storage.hpp"
#include "audio/transform.hpp"
#include <set>
using namespace ml;
int main()try{
    for(int root=0;root<12;++root)for(int scale=0;scale<scaleCount;++scale){
        Tonality key{root,scale};
        for(int i=0;i<128;++i)for(int dir:{-1,0,1}){
            int k=key.nearest(i,dir);
            CHECK(k>=0&&k<=127&&key.contains(k));
            if(key.contains(i))CHECK(k==i);
            int next=key.transpose(k,dir);
            CHECK(next>=0&&next<=127&&key.contains(next));
            if(dir==1)CHECK(next>=k);
            if(dir==-1)CHECK(next<=k);
        }
    }
    Tonality major{0,1},minor{0,2};
    CHECK(major.transpose(60,2)==64&&minor.transpose(60,2)==63&&minor.transpose(60,-1)==58);
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;p.key={10,6,true,false,true};auto file=temp.dir/"key.mlab";
    saveProject(p,file);CHECK(loadProject(file,dirs,{}).project.key==p.key);
    Recipe r;r.select(Transform::Chord);r.key=minor;
    Note source{0,1,60,98,.71f};
    auto chord=transformNotes({source},r);
    CHECK(chord.size()==3&&chord[0].key==60&&chord[1].key==63&&chord[2].key==67);
    r.amount[0]=1;
    auto inversion=transformNotes({source},r);
    CHECK(inversion[0].key==63&&inversion[1].key==67&&inversion[2].key==72);
    r.select(Transform::Arpeggio);
    auto arped=transformNotes(chord,r);
    CHECK(arped.size()==4&&arped[0].key==60&&arped[1].key==63&&arped[2].key==67&&arped[3].key==60);
    r.style=2;
    arped=transformNotes(chord,r);
    CHECK(arped.back().key==63);
    r.select(Transform::Strum);
    auto strum=transformNotes(chord,r);
    CHECK(std::abs(strum[2].beat-.07)<.00001&&std::abs(strum[1].beat+strum[1].length-1)<.00001);
    r.select(Transform::Euclidean);
    auto circle=transformNotes({source},r);
    CHECK(circle.size()==5);
    for(size_t i=1;i<circle.size();++i){
        double dist=(circle[i].beat-circle[i-1].beat)*16;
        CHECK(dist==3||dist==4);
    }
    vector<Note> grid,pattern;
    for(int i=0;i<16;++i){
        grid.push_back({i*.25,.17,60,87});
        pattern.push_back({i*.25+(i%2?.054:0),.17,60,i%2?54:112});
    }
    r.select(Transform::Groove);r.amount[1]=r.amount[2]=100;
    auto after=transformNotes(grid,r,pattern);
    for(size_t i=0;i<after.size();++i){
        CHECK(std::abs(after[i].beat-pattern[i].beat)<1e-6&&after[i].velocity==pattern[i].velocity);
        CHECK(after[i].id==grid[i].id);
    }
    r.select(Transform::Velocity);
    auto vel=transformNotes(grid,r);
    CHECK(vel.front().velocity==65&&vel.back().velocity==115);
    r.select(Transform::Chance);auto chance=transformNotes(grid,r);
    CHECK(chance.front().chance==1&&std::abs(chance.back().chance-.55)<.001);
    r.select(Transform::Time);r.amount[0]=200;
    auto time=transformNotes(grid,r);
    CHECK(std::abs((time.back().beat+time.back().length)-2*(grid.back().beat+grid.back().length))<.00001);
    r.select(Transform::Human);
    auto h1=transformNotes(grid,r);auto h2=transformNotes(grid,r);
    CHECK(h1[3].velocity==h2[3].velocity&&h1[6].beat==h2[6].beat&&h1[6].beat!=grid[6].beat);
    grid.push_back({8,.11,127,1});grid.push_back({8,.8,0,126});grid.push_back({9,.0002,3,118});
    for(int i=0;i<int(Transform::Count);++i){
        auto op=Transform(i);auto& spec=transformSpec(op);
        for(int limit:{0,1,2})for(int kind=0;kind<std::max(1,int(spec.styles.size()));++kind){
            r.select(op);r.style=kind;
            if(limit)for(size_t j=0;j<spec.args.size();++j)r.amount[j]=limit==1?spec.args[j].max:spec.args[j].min;
            auto out=transformNotes(grid,r,pattern);
            CHECK(!out.empty());
            std::set<Id> ids;
            for(auto& n:out){
                CHECK(n.key>=0&&n.key<=127&&n.length>0&&n.beat>=0&&n.velocity>0&&n.velocity<=127&&n.chance>=0&&n.chance<=1);
                CHECK(ids.insert(n.id).second);
            }
        }
        std::cout<<spec.title.en<<" passed"<<std::endl;
    }
    r.select(Transform::Arpeggio);
    bool limit=false;
    try{auto out=transformNotes({Note{0,85000}},r);(void)out;}catch(const Error&){limit=true;}
    CHECK(limit);
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
