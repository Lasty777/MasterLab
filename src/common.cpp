#include "common.hpp"
#include <SDL3/SDL.h>
#ifdef _WIN32
#include <windows.h>
#endif

namespace ml {
Paths Paths::discover() {
    Paths p;
    const auto* base = SDL_GetBasePath();
    p.binary = base ? path(base) : fs::current_path();
#ifdef __APPLE__
    if (p.binary.lexically_normal().string().find(".app/Contents/Resources")!=string::npos) {
        p.assets = p.binary / "assets";
        p.binary = (p.binary/".."/"MacOS").lexically_normal();
    }
#endif
    if(p.assets.empty()) p.assets = p.binary / "assets";
    if(!fs::exists(p.assets) && fs::exists(fs::current_path()/"assets")) p.assets=fs::current_path()/"assets";
    if(auto* dir=SDL_GetPrefPath("MasterLab","Studio")) {
        p.data=path(dir);
        SDL_free(dir);
    } else p.data=fs::temp_directory_path()/"MasterLab";
    p.cache=fs::temp_directory_path()/"MasterLabAudio";
    fs::create_directories(p.data);
    fs::create_directories(p.cache);
    for(auto leaf:{"Presets","Templates","Recordings"}){
        std::error_code ec;
        fs::create_directories(p.data/leaf,ec);
    }
    return p;
}

void replaceFile(const Path& from,const Path& to) {
#ifdef _WIN32
    if (!MoveFileExW(from.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw Error(tr("Не удалось заменить файл. Проверьте права доступа и закройте файл в других приложениях.","Could not replace the file. Check permissions and close it in other programs."));
#else
    std::error_code e;
    fs::rename(from,to,e);
    if(e) throw Error(string(tr("Не удалось заменить файл. ","Could not replace the file. "))+e.message());
#endif
}
void saveText(const Path& dest,string_view value) {
    auto tmp=dest;
    tmp+=path("."+std::to_string(newId())+".tmp");
    try {
        std::ofstream out(tmp,std::ios::binary);
        out.write(value.data(),std::streamsize(value.size()));
        out.close();
        if (!out) throw Error(string(tr("Не удалось записать файл ","Could not write file "))+utf8(dest));
        replaceFile(tmp,dest);
    } catch(...) {
        std::error_code ec;
        fs::remove(tmp,ec);
        throw;
    }
}
string readText(const Path& src,size_t limit) {
    std::ifstream in(src,std::ios::binary|std::ios::ate);
    if(!in) throw Error(string(tr("Файл недоступен — ","File unavailable — "))+utf8(src));
    auto size=in.tellg();
    if(size<0 || uint64_t(size)>limit) throw Error(string(tr("Слишком большой файл — ","File too large — "))+utf8(src.filename()));
    string bytes(size_t(size),'\0');
    in.seekg(0);
    if(!in.read(bytes.data(),size)) throw Error(string(tr("Не удалось прочитать файл — ","Could not read file — "))+utf8(src));
    return bytes;
}
string hex(std::span<const uint8_t> data) {
    static constexpr char digits[]="0123456789abcdef";
    string result(data.size()*2,'0');
    size_t i=0;
    for(uint8_t b:data){result[i++]=digits[b>>4];result[i++]=digits[b&15];}
    return result;
}
vector<uint8_t> unhex(string_view text) {
    auto digit=[](char x) {
        if(x>='0'&&x<='9') return x-'0';
        if(x>='a'&&x<='f') return 10+x-'a';
        if(x>='A'&&x<='F') return 10+x-'A';
        throw Error(tr("Некорректные данные плагина","Invalid plug-in data"));
    };
    if(text.size()%2) throw Error(tr("Неполные данные плагина","Incomplete plug-in data"));
    vector<uint8_t> out(text.size()/2);
    for(size_t i=0;i<out.size();++i) out[i]=uint8_t(16*digit(text[2*i])+digit(text[2*i+1]));
    return out;
}
}
