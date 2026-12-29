#include "offline.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif

namespace {
using namespace ml::ctl;
constexpr auto guide=R"(MasterLabCtl 2.0   Local project control
  MasterLabCtl status
  MasterLabCtl describe [operation]
  MasterLabCtl inspect tracks
  MasterLabCtl inspect '{"view":"devices","bus":"master"}'
  MasterLabCtl run < file.json
  MasterLabCtl run file.json
  MasterLabCtl --wait stage '{"version":"...","ops":[...]}'
  MasterLabCtl review '{"version":"...","id":"...","command":"show"}'
  MasterLabCtl --wait apply '{"version":"...","ops":[...]}'
  MasterLabCtl --mcp
  MasterLabCtl --project session.mlab inspect tracks
  MasterLabCtl --project new --folder exchange run batch.json
  MasterLabCtl --project session.mlab --track "#1" --clip "#1" run ops.json
  MasterLabCtl --project session.mlab --folder exchange --save Revision run ops.json
Use --compact for one-line JSON. Use --wait for a final job result.
Open AI & Scripts in MasterLab first for live access. IDs are strings.
--project processes a separate copy on disk without a window or IPC.
--folder selects an existing local directory for offline files only.
Offline --track, --clip and --device select by ID, exact name or "#1" for the
first item. A numbered clip requires a track. Devices default to the master.
An operation array is checked only. Use --save NAME with --folder to save
a new project copy. Add --collect to include media in the new folder.
Batch starter values for --project new: master beat poly mix vocals live speech picture.
)";
string read(std::istream& stream,bool single){
    string buffer;char c;bool overflow=false;
    while(stream.get(c)){
        if(single&&c=='\n')break;
        if(buffer.size()<maxRequest)buffer+=c;
        else overflow=true;
    }
    if(overflow)reject("Input exceeds 2 MiB");
    if(buffer.ends_with('\r'))buffer.pop_back();
    return buffer;
}
int mainImpl(std::vector<string> args){
    bool wait=false,compact=false,mcp=false,collect=false;
    string session="studio",project,folder,save;
    OfflineSelection selection;
    try{
        // Accept common output flags either before or after a command.
        // Leave named option values and a file passed to run untouched.
        auto tail=args.size();
        while(tail>2&&(args[tail-1]=="--compact"||args[tail-1]=="--wait")){
            if(args[tail-2].starts_with("--")||args[tail-2]=="run")break;
            if(args[tail-1]=="--compact")compact=true;else wait=true;
            --tail;
        }
        args.resize(tail);
        size_t next=1;
        while(next<args.size()&&args[next].starts_with("--")){
            auto flag=args[next++];
            if(flag=="--mcp")mcp=true;
            else if(flag=="--compact")compact=true;
            else if(flag=="--wait")wait=true;
            else if(flag=="--project"&&next<args.size())project=args[next++];
            else if(flag=="--collect")collect=true;
            else if(flag=="--track"||flag=="--clip"||flag=="--device"||flag=="--save"){
                ensure(next<args.size()&&!args[next].empty(),flag+" requires a value");
                auto& dest=flag=="--track"?selection.track:flag=="--clip"?selection.clip:flag=="--device"?selection.device:save;
                ensure(dest.empty(),"Duplicate "+flag);
                dest=args[next++];
            }
            else if(flag=="--folder"&&next<args.size())folder=args[next++];
            else if(flag=="--instance"&&next<args.size())session=args[next++];
            else if(flag=="--help"){std::cout<<guide;return 0;}
            else reject("Unknown argument "+flag);
        }
        auto send=[&](const J& j){
            return parse(ml::ctl::exchange(encode(j),session),maxReply);
        };
        ensure(!project.empty()||(selection.empty()&&folder.empty()&&save.empty()&&!collect),
            "Use --project with --track, --clip, --device, --folder, --save or --collect");
        ensure(save.empty()||!folder.empty(),"--save requires an existing --folder");
        ensure(!collect||!save.empty(),"--collect requires --save");
        if(mcp){
            if(!project.empty()||next<args.size()||wait){std::cerr<<"Invalid MCP arguments\n";return 2;}
            MCP server;
            while(std::cin.good()){
                try{
                    string line=read(std::cin,true);
                    if(line.empty())continue;
                    if(auto r=server.handle(parse(line),send))std::cout<<encode(*r)<<'\n'<<std::flush;
                }catch(const std::exception&){
                    std::cout<<R"({"jsonrpc":"2.0","id":null,"error":{"code":-32700,"message":"Parse error"}})"<<'\n'<<std::flush;
                }
            }
            return 0;
        }
        if(next>=args.size()){std::cout<<guide;return 0;}
        auto action=args[next++];
        J j=J::object();
        if(action=="run"){
            if(next>=args.size()||args[next]=="-"){
                if(next<args.size())++next;
                j=parse(read(std::cin,false));
            }else{
                auto filename=args[next++];
                std::ifstream in(std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(filename.data()),filename.size())),std::ios::binary);
                if(!in)reject("Cannot open JSON file");
                j=parse(read(in,false));
            }
        }else{
            if(next<args.size()){
                auto a=args[next++];
                if(a=="-")j=parse(read(std::cin,false));
                else if(a.starts_with('{'))j=parse(a);
                else if(action=="describe")j["op"]=a;
                else if(action=="inspect")j["view"]=a;
                else if(action=="job"||action=="cancel")j["id"]=a;
                else reject("Expected a JSON object or - for stdin");
            }
            ensure(j.is_object()&&!j.contains("action"),"Action already specified");
            j["action"]=action;
        }
        ensure(next==args.size(),"Unexpected extra arguments");
        J result;
        if(j.is_array()){
            ensure(!project.empty(),"Operation arrays require --project. Use check, stage or apply with a version for the live studio");
            J ops=std::move(j);
            if(save.empty())j={{"action","check"},{"ops",std::move(ops)}};
            else j={{"action","batch"},{"ops",std::move(ops)},{"save",{{"name",save},{"collect",collect}}}};
        }else ensure(save.empty(),"--save expects an array of operations. Batch files already declare their own outputs");
        ensure(j.is_object(),"Expected a command object or an offline operation array");
        if(!project.empty()&&j.value("action","")!="describe")result=offline(project,folder,j,selection);
        else{
            authorize(j,Access::Files);
            result=j.at("action")=="describe"?language(word(j,"op",string{})):send(j);
        }
        if(wait&&result.value("ok",false)&&result.contains("id")&&result.value("state","")=="running"){
            J query={{"action","job"},{"id",result.at("id")}};
            int tries=0;
            do{
                std::this_thread::sleep_for(std::chrono::milliseconds(tries++<15?80:400));
                result=send(query);
            }while(result.value("ok",false)&&result.value("state","")=="running");
        }
        std::cout<<encode(result,compact?-1:2)<<'\n';
        return result.value("ok",false)?0:1;
    }catch(const std::exception& e){
        if(mcp)std::cerr<<e.what()<<'\n';
        else std::cout<<encode(failure(e))<<'\n';
        return 2;
    }
}
}
#ifdef _WIN32
int wmain(int argc,wchar_t** argv){
    _setmode(_fileno(stdin),_O_BINARY);_setmode(_fileno(stdout),_O_BINARY);
    std::vector<std::string> args;
    for(int i=0;i<argc;++i){
        auto txt=std::filesystem::path(argv[i]).u8string();
        args.emplace_back(reinterpret_cast<const char*>(txt.data()),txt.size());
    }
    return mainImpl(std::move(args));
}
#else
int main(int argc,char** argv){return mainImpl(std::vector<std::string>(argv,argv+argc));}
#endif
