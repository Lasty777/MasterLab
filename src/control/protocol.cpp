#include "protocol.hpp"
#include <set>
#include <limits>
#include <sstream>
#include <cctype>

namespace ml::ctl {
J failure(const std::exception& e){
    auto* specific=dynamic_cast<const Fault*>(&e);
    return J{{"ok",false},{"code",specific?specific->code:"failed"},{"error",e.what()}};
}
string encode(const J& j,int indent){return j.dump(indent,' ',false,J::error_handler_t::replace);}
J parse(string_view raw,size_t max){
    ensure(!raw.empty()&&raw.size()<=max,"Request or reply exceeds the message limit");
    std::array<std::set<string>,34> seen;
    size_t tokens=0;
    try{
        return J::parse(raw.begin(),raw.end(),[&](int depth,J::parse_event_t event,J& v){
            if(depth>32||++tokens>550000)reject("JSON too deep or complex");
            if(event==J::parse_event_t::object_start)seen[depth+1].clear();
            if(event==J::parse_event_t::key){
                const auto& s=v.get_ref<const string&>();
                if(s.size()>256||s.find('\0')!=string::npos||!seen[depth].insert(s).second)reject("Invalid or repeated JSON property");
            }
            if(event==J::parse_event_t::value&&v.is_string()&&v.get_ref<const string&>().find('\0')!=string::npos)reject("Unexpected null character");
            return true;
        });
    }catch(const J::exception& e){throw Fault(e.what(),"json");}
}
namespace {
bool includes(string_view list,string_view s){
    while(!list.empty()){
        auto n=list.find(' ');
        if(list.substr(0,n)==s)return true;
        if(n==string::npos)break;
        list.remove_prefix(n+1);
    }
    return false;
}
}
void keys(const J& j,string_view allowed){
    ensure(j.is_object(),"Expected an object");
    for(auto it=j.begin();it!=j.end();++it)if(!includes(allowed,it.key()))reject("Unknown field '"+it.key()+"'");
}
string word(const J& j,const char* key,size_t length){
    auto i=j.find(key);
    if(i==j.end()||!i->is_string())reject(string("Expected a string for '")+key+"'");
    const auto& s=i->get_ref<const string&>();
    if(s.empty()||s.size()>length||s.find_first_of("\t\r\n")!=string::npos)reject(string("Invalid length or line break in '")+key+"'");
    for(unsigned char c:s)if(c<32||c==127)reject("Unexpected control character");
    return s;
}
double number(const J& j,const char* key,double low,double high){
    auto i=j.find(key);
    if(i==j.end()||!i->is_number())reject(string("Expected a number for '")+key+"'");
    double v=i->get<double>();
    if(!std::isfinite(v)||v<low||v>high){
        std::ostringstream s;s<<key<<" must be in ["<<low<<", "<<high<<"]";reject(s.str());
    }
    return v;
}
int whole(const J& j,const char* key,int low,int high){
    auto n=number(j,key,low,high);
    if(n!=std::trunc(n))reject(string("Expected a whole number for '")+key+"'");
    return int(n);
}
bool flag(const J& j,const char* key,bool def){
    auto i=j.find(key);
    if(i==j.end())return def;
    if(!i->is_boolean())reject(string("Expected true or false for '")+key+"'");
    return i->get<bool>();
}
const J& rows(const J& j,const char* key,size_t min,size_t max){
    auto i=j.find(key);
    if(i==j.end()||!i->is_array()||i->size()<min||i->size()>max)reject(string("Expected '")+key+"' to have "+std::to_string(min)+" to "+std::to_string(max)+" items");
    return *i;
}
int indexOf(string_view s,string_view options){
    auto x=options;
    for(int i=0;!x.empty();++i){
        auto n=x.find(' ');
        if(x.substr(0,n)==s)return i;
        if(n==string::npos)break;
        x.remove_prefix(n+1);
    }
    reject("Unknown value '"+string(s)+"'. Choose one of "+string(options));
}
string optionAt(int i,string_view options){
    for(int k=0;!options.empty();++k){
        auto n=options.find(' ');
        if(k==i)return string(options.substr(0,n));
        if(n==string::npos)break;
        options.remove_prefix(n+1);
    }
    return "unknown";
}
const Spec& lookup(std::span<const Spec> all,const string& name){
    for(auto& spec:all)if(name==spec.name)return spec;
    reject("Unknown command '"+name+"'. See describe");
}
const Spec& authorize(const J& j,Access level){
    auto& a=lookup(actions(),word(j,"action",48));
    keys(j,string("action ")+a.fields);
    if(a.access>level)throw Fault("Required access: "+string(accessName(a.access)),"access");
    if(j.contains("ops")||a.name==string_view("apply")||a.name==string_view("check")||a.name==string_view("stage")){
        auto& ops=rows(j,"ops",1,256);
        int n=0;
        for(auto& op:ops){
            ++n;
            try{
                auto& s=lookup(operations(),word(op,"op",48));
                keys(op,string("op ")+s.fields);
                if(s.access==Access::Files&&level<Access::Files)throw Fault("File access is required for "+string(s.name),"access");
            }catch(const Fault& e){throw Fault("Operation "+std::to_string(n)+": "+e.what(),e.code);}
        }
    }
    return a;
}
}
