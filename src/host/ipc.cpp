#include "protocol.hpp"
#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <semaphore.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace ml::plug {
struct Channel::Impl {
    string name;
    bool owner{};
    Wire* w{};
#ifdef _WIN32
    HANDLE map{},events[5]{},proc{};
    ~Impl() {
        for(auto h:events) if(h)CloseHandle(h);
        if(w)UnmapViewOfFile(w);
        if(map)CloseHandle(map);
        if(proc)CloseHandle(proc);
    }
#else
    int fd{-1};
    sem_t* sem[5]{};
    ~Impl(){
        for(int i=0;i<5;++i){
            if(sem[i] && sem[i]!=SEM_FAILED) {
                sem_close(sem[i]);
                if(owner)sem_unlink((name+char('a'+i)).c_str());
            }
        }
        if(w)munmap(w,sizeof(Wire));
        if(fd>=0){close(fd);if(owner)shm_unlink(name.c_str());}
    }
#endif
};
Channel::Channel(string existing):p(std::make_unique<Impl>()) {
    p->owner=existing.empty();
    token=p->owner?fmt("ml%016llx",static_cast<unsigned long long>(newId())):existing;
    if(token.size()!=18 || !token.starts_with("ml") || token.find_first_not_of("ml0123456789abcdef")!=string::npos)
        throw Error("Invalid channel name");
#ifdef _WIN32
    p->name="Local\\"+token;
    if(p->owner){
        p->map=CreateFileMappingA(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,sizeof(Wire),p->name.c_str());
        if(GetLastError()==ERROR_ALREADY_EXISTS)throw Error("Channel collision");
    }else p->map=OpenFileMappingA(FILE_MAP_ALL_ACCESS,FALSE,p->name.c_str());
    if(!p->map)throw Error("Cannot open plug-in shared memory");
    p->w=data=static_cast<Wire*>(MapViewOfFile(p->map,FILE_MAP_ALL_ACCESS,0,0,sizeof(Wire)));
    if(!data)throw Error("Cannot map plug-in channel");
    for(int i=0;i<5;++i) {
        auto name=p->name+char('a'+i);
        p->events[i]=p->owner?CreateEventA(nullptr,FALSE,FALSE,name.c_str()):
            OpenEventA(EVENT_MODIFY_STATE|SYNCHRONIZE,FALSE,name.c_str());
        if(!p->events[i])throw Error("Cannot open plug-in event");
    }
    if(!p->owner)p->proc=OpenProcess(SYNCHRONIZE,FALSE,data->owner);
    if(p->owner)data->owner=GetCurrentProcessId();
#else
    p->name="/"+token;
    const auto flags=p->owner?(O_CREAT|O_EXCL):0;
    p->fd=shm_open(p->name.c_str(),flags|O_RDWR,0600);
    if(p->fd<0||(p->owner&&ftruncate(p->fd,sizeof(Wire))))throw Error("Cannot open plug-in shared memory");
    struct stat status{};
    if(fstat(p->fd,&status)||status.st_size!=sizeof(Wire))throw Error("Invalid plug-in channel");
    auto* addr=mmap(nullptr,sizeof(Wire),PROT_READ|PROT_WRITE,MAP_SHARED,p->fd,0);
    if(addr==MAP_FAILED)throw Error("Cannot map plug-in channel");
    p->w=data=static_cast<Wire*>(addr);
    for(int i=0;i<5;++i){
        auto name=p->name+char('a'+i);
        p->sem[i]=sem_open(name.c_str(),flags,0600,0);
        if(p->sem[i]==SEM_FAILED)throw Error("Cannot open plug-in event");
    }
    if(p->owner)data->owner=uint32_t(getpid());
    else {
        // Unlink once both processes have opened the handles, also on a host crash.
        shm_unlink(p->name.c_str());
        for(int i=0;i<5;++i)sem_unlink((p->name+char('a'+i)).c_str());
    }
#endif
    if(p->owner){new (&data->edits) EditorFeed{};data->tag=version;data->bytes=sizeof(Wire);}
    else if(data->tag!=version||data->bytes!=sizeof(Wire)) throw Error("Incompatible plug-in host");
}
Channel::~Channel()=default;
void Channel::post(Signal s){
#ifdef _WIN32
    SetEvent(p->events[int(s)]);
#else
    sem_post(p->sem[int(s)]);
#endif
}
bool Channel::wait(Signal s,int timeout){
#ifdef _WIN32
    return WaitForSingleObject(p->events[int(s)],DWORD(timeout))==WAIT_OBJECT_0;
#else
    auto sem=p->sem[int(s)];
    if(sem_trywait(sem)==0)return true;
    if(!timeout)return false;
#ifdef __APPLE__
    auto until=Clock::now()+std::chrono::milliseconds(timeout);
    do {
        std::this_thread::sleep_for(std::chrono::microseconds(60));
        if(sem_trywait(sem)==0)return true;
    }while(Clock::now()<until);
    return false;
#else
    struct timespec deadline{};
    clock_gettime(CLOCK_REALTIME,&deadline);
    deadline.tv_nsec+=long(timeout%1000)*1000000;
    deadline.tv_sec+=timeout/1000+deadline.tv_nsec/1000000000;
    deadline.tv_nsec%=1000000000;
    int r;
    do r=sem_timedwait(sem,&deadline);while(r<0 && errno==EINTR);
    return r==0;
#endif
#endif
}
bool Channel::parentAlive(){
#ifdef _WIN32
    return p->proc && WaitForSingleObject(p->proc,0)==WAIT_TIMEOUT;
#else
    return kill(pid_t(data->owner),0)==0||errno==EPERM;
#endif
}
}
