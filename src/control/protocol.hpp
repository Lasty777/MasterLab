#pragma once
#include "wire.hpp"
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <cmath>

namespace ml::ctl {
using J=nlohmann::json;
using std::string;
using std::string_view;
enum class Access {Off,Read,Edit,Files};
inline const char* accessName(Access a){
    return std::array{"off","read","edit","files"}.at(int(a));
}
struct Fault:std::runtime_error{
    string code;
    Fault(string why,string reason="invalid"):std::runtime_error(std::move(why)),code(std::move(reason)){}
};
[[noreturn]] inline void reject(string reason){throw Fault(std::move(reason));}
inline void ensure(bool test,string reason){if(!test)reject(std::move(reason));}
J failure(const std::exception&);
J parse(string_view raw,size_t max=maxRequest);
string encode(const J&,int indent=-1);
void keys(const J&,string_view allowed);
string word(const J&,const char*,size_t length=256);
inline string word(const J& j,const char* key,const string& defaultValue,size_t length=256){
    return j.contains(key)?word(j,key,length):defaultValue;
}
double number(const J&,const char*,double low,double high);
inline double number(const J& j,const char* key,double low,double high,double defaultValue){
    return j.contains(key)?number(j,key,low,high):defaultValue;
}
int whole(const J&,const char*,int low,int high);
inline int whole(const J& j,const char* key,int low,int high,int defaultValue){
    return j.contains(key)?whole(j,key,low,high):defaultValue;
}
bool flag(const J&,const char*,bool defaultValue);
const J& rows(const J&,const char*,size_t min,size_t max);
int indexOf(string_view value,string_view options);
string optionAt(int index,string_view options);
inline int choice(const J& j,const char* key,string_view options,int def=-1){
    if(!j.contains(key)&&def>=0)return def;
    return indexOf(word(j,key,64),options);
}
struct Spec {
    const char* name;
    const char* fields;
    const char* description;
    Access access{Access::Edit};
};
std::span<const Spec> actions();
std::span<const Spec> operations();
const Spec& lookup(std::span<const Spec> specs,const string& name);
const Spec& authorize(const J& r,Access level);
J language(string_view op={});
J mcpTools();
class MCP {
    bool initialized{},legacy{};
public:
    using Execute=std::function<J(const J&)>;
    std::optional<J> handle(const J&,const Execute&);
};
}
