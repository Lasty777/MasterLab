#pragma once
#include "protocol.hpp"
#include <SDL3/SDL.h>
#include <unordered_map>

namespace ml::plug {
class Effect {
protected:
    struct EditorState {
        int32_t index{};
        float previous{};
        bool held{};
        string name;
    };
    Wire& w;
    std::unordered_map<uint32_t,EditorState> editable;
    bool quiet{};
    void nativeEdit(uint32_t id,EditPhase phase,float value=0);
    void updateEditorValue(uint32_t id,float value);
    SDL_Window* window{};
    void* nativeWindow(int width,int height);
    void show();
    void resize(int width,int height);
public:
    explicit Effect(Wire& wire):w(wire){}
    virtual ~Effect();
    virtual bool prepare()=0;
    virtual bool process()=0;
    virtual bool editor(bool open)=0;
    virtual void idle(){}
    virtual bool param(int i,Parameter& out)=0;
    virtual bool set(int i,float value)=0;
    virtual bool save()=0;
    virtual bool restore()=0;
    virtual void shutdown()=0;
    void closeWindow();
    bool control();
};
struct Module {
    SDL_SharedObject* handle{};
    void* bundle{};
    bool initialized{};
    bool vst3{};
    explicit Module(Wire&);
    ~Module();
    template<typename T>T find(const char* exportName) const {
        return reinterpret_cast<T>(SDL_LoadFunction(handle,exportName));
    }
};
std::unique_ptr<Effect> loadVst2(Module&,Wire&);
std::unique_ptr<Effect> loadVst3(Module&,Wire&);
}
