#include "control/wire.hpp"
#include <future>
#include <vector>
#include <iostream>
#include <stdexcept>
#include <atomic>
#include <thread>
#include <cassert>
using namespace std::chrono;
#define CHECK(b) if(!(b))throw std::runtime_error(#b)
int main(){
    using namespace ml::ctl;
    try{
        auto name="qa-"+std::to_string(steady_clock::now().time_since_epoch().count());
        auto blocked=[&](auto fn){try{fn();}catch(...){return true;}return false;};
        CHECK(blocked([&]{ml::ctl::exchange("{}",name);}));
        CHECK(blocked([&]{Endpoint bad("../x");}));
        std::atomic<int> signals{};
        auto host=std::make_unique<Endpoint>(name,[&]{++signals;});
        CHECK(blocked([&]{Endpoint duplicate(name);}));
        CHECK(blocked([&]{ml::ctl::exchange(std::string(maxRequest+1,'z'),name);}));
        std::vector<std::future<void>> clients;
        int n=0;
        for(int i=0;i<5;++i){
            clients.push_back(std::async(std::launch::async,[&,i]{
                for(int j=0;j<7;++j){
                    std::string text=std::to_string(i)+" / Рабочий проект / "+std::to_string(j);
                    if(j==6)text.resize(maxRequest,'*');
                    auto result=ml::ctl::exchange(text,name);
                    CHECK(result==text+text);
                }
            }));
        }
        auto end=steady_clock::now()+seconds(15);
        for(;;){
            bool done=true;
            for(auto& c:clients)if(c.valid()){
                if(c.wait_for(seconds(0))==std::future_status::ready)c.get();
                else done=false;
            }
            if(done)break;
            if(steady_clock::now()>end)throw std::runtime_error("timeout waiting for local clients");
            if(!host->poll([&](std::string&& s){++n;return s+s;}))std::this_thread::sleep_for(milliseconds(1));
        }
        CHECK(n==35&&signals==35);
        auto stranded=std::async(std::launch::async,[&]{return blocked([&]{ml::ctl::exchange("{}",name);});});
        while(signals==35&&steady_clock::now()<end)std::this_thread::sleep_for(milliseconds(1));
        CHECK(signals==36);
        auto stop=steady_clock::now();
        host.reset();
        CHECK(stranded.get()&&steady_clock::now()-stop<seconds(2));
        CHECK(blocked([&]{ml::ctl::exchange("{}",name);}));
        {Endpoint again(name);}
        std::cout<<"Local account, concurrent clients, Unicode, 2 MiB input, 4 MiB output, immediate disconnect and restart OK\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
