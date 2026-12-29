#include "check.hpp"
#include "storage.hpp"

using namespace ml;
int main()try{
    TestArea temp;
    Paths dirs{path(SDL_GetBasePath()),temp.dir,{},temp.dir};
    Project p;
    auto& l=*p.master.lane(Target::Volume,0,0,true);
    l.enabled=false;l.points={{0,-24,.875f},{1,-2,-.92f},{3,-19,0,true},{4,-8,.5f},{5,-4}};
    CHECK(l.at(.82,3)==3&&l.rawAt(.82)<-10&&l.rawAt(3.999)==-19&&l.rawAt(4)==-8);
    auto orig=l;
    auto eq=[&](double t,double from){CHECK(std::abs(l.rawAt(t)-orig.rawAt(from))<.00015f);};
    for(double t:{.125,.437,.549,.912,1.,1.35,2.52,2.92,3.35,4.55})l.split(t);
    for(int i=0;i<5000;++i)eq(i*.001,i*.001);
    auto piece=orig;piece.keep(.8,2.6);
    l.paste(2.85,1.8,piece.points);
    for(int i=0;i<5000;++i){
        double t=i*.001;
        if(i<2850||i>4650)eq(t,t);
        else eq(t,t-2.85+.8);
    }
    l=orig;l.insert(1.63,.65);
    for(int i=0;i<5000;++i){
        double t=i*.001;
        eq(t,i<1630?t:i<2280?1.63:(i-650)*.001);
    }
    l.trim(1.63,2.28,true);
    for(int i=0;i<5000;++i)eq(i*.001,i*.001);
    l.trim(.3,1.7,false);
    for(int i=0;i<5000;++i)if(i<=300||i>=1700)eq(i*.001,i*.001);
    l=orig;l.trim(0,1.5,true);
    for(int i=0;i<3500;++i)eq(i*.001,(i+1500)*.001);
    for(int mode=0;mode<8;++mode){
        l=orig;l.fill(.75,3.5,-18,-3,LaneShape(mode),4,14151u);
        CHECK(l.rawAt(.75)>=-18&&l.rawAt(3.5)<=-3);
        for(int i=1;i<5000;++i){
            double t=i*.001;
            if(i<750||i>3500)eq(t,t);
            else CHECK(l.rawAt(t)>=-18&&l.rawAt(t)<=-3);
        }
        for(size_t i=1;i<l.points.size();++i)CHECK(l.points[i-1].t<l.points[i].t);
    }
    l=orig; l.fill(.5,2,-20,0,LaneShape::Sine,3);
    for(int i=0;i<1500;++i)CHECK(std::abs(l.rawAt(.5+i*.001)+10+10*std::cos(i*2*pi/500))<.05);
    l.paint(1.8,-19,.8,-5,.1,true);
    CHECK(l.rawAt(.85)==-5&&l.rawAt(1.8)==-19);
    {
        LaneCursor cursor;cursor.bind(&orig);
        orig.enabled=true;cursor.bind(&orig);
        for(double at:{4.1,.1,3.8,2.,5.,4.999,1.3,1.4,1.8,2.1,2.99,7.,-1.})CHECK(cursor.read(at)==orig.rawAt(at));
        Project song;song.rate=48000;
        auto& t=song.addTrack("Automation");
        t.clips.push_back(Clip::audio(Source::fromPCM(vector<Frame>(48000,{.5f,.5f}),48000)));
        song.master.fx={Fx::Utility};auto& module=song.master.fx[0];module.p[4]=0;
        auto& ctrl=*song.master.lane(Target::Parameter,module.id,0,true);
        ctrl.points={{0,-6,0,true},{.0025,0,.8f},{.0125,-9}};
        auto& volume=*t.lane(Target::Volume,0,0,true);
        volume.points={{0,0},{.01,-20,-.5f},{.02,0}};
        MixGraph mix(song,{},true);AudioBlock buf;
        mix.render(0,1024,buf);
        float error=0;
        for(int i=1;i<1024;++i){
            auto time=double(i)/song.rate;
            float expected=.5f*toGain(ctrl.rawAt(time)+volume.rawAt(time));
            error=std::max(error,std::abs(buf.master[i].l-expected));
        }
        CHECK(error<.000005f);
        t.lanes.clear();song.master.lanes.clear();song.master.fx.clear();
        MixGraph before(song,{},false);before.render(0,256,buf);
        t.volume=-12;MixGraph after(song,{},false,&before);after.render(256,512,buf);
        CHECK(buf.master[0].l>.49f&&buf.master[239].l==buf.master[500].l&&std::abs(buf.master[500].l-.5f*toGain(-12))<.00001);
        for(int i=1;i<240;++i)CHECK(buf.master[i].l<buf.master[i-1].l);
        std::cout<<"Audio-rate Utility and fader max error "<<error<<", manual change ramp 240 samples OK\n";
    }
    auto dest=temp.dir/"Curves.mlab";saveProject(p,dest);
    auto q=loadProject(dest,dirs,{});
    CHECK(q.warnings.empty()&&q.project.master.lanes.size()==1);
    auto& lane=q.project.master.lanes.front();
    CHECK(!lane.enabled&&lane.points.size()==l.points.size());
    for(int i=0;i<5000;++i)CHECK(lane.rawAt(i*.001)==l.rawAt(i*.001));
    l.points.clear();
    for(int i=0;i<=100000;++i)l.points.push_back({i*.001,float(std::sin(i*.001))});
    l.points.edit()[48].bend=-.8;l.points.edit()[9000].hold=true;
    orig=l;
    auto a=now();
    auto n=l.simplify(.005);
    std::cout<<"100001-point envelope reduced to "<<100001-n<<" in "<<(now()-a)*1000<<" ms\n";
    CHECK(n>99000);
    for(int i=0;i<=100000;++i)CHECK(std::abs(l.rawAt(i*.001)-orig.rawAt(i*.001))<.005001);
    CHECK(l.rawAt(.0485)==orig.rawAt(.0485)&&l.rawAt(9.0005)==orig.rawAt(9.0005));
    std::cout<<"Curve splitting, trimming, insertion, eight shapes, reverse pencil, simplification and file round trip OK\n";
    return 0;
}catch(std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
