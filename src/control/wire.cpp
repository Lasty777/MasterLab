#include "wire.hpp"
#include <algorithm>
#include <atomic>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#include <aclapi.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace ml::ctl {
namespace {
using namespace std::chrono;
using Clock=steady_clock;
using Deadline=Clock::time_point;
using std::string;
constexpr const char* unavailable="MasterLab is not connected. Open the AI & Scripts panel and enable local access.";
constexpr const char* inUse="Another MasterLab window is already accepting connections.";
constexpr const char* timeout="Connection interrupted. Read project status before retrying an edit.";
constexpr const char* limited=R"({"ok":false,"error":"Response too large. Request a smaller page."})";
constexpr const char* stalled=R"({"ok":false,"error":"The studio is not responding. No command was dispatched."})";
[[noreturn]] void fail(const char* reason){throw std::runtime_error(reason);}
void validate(const string& s){
    if(s.empty()||s.size()>32||s.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-")!=string::npos)
        fail("Invalid control session name");
}
#ifdef _WIN32
using Channel=HANDLE;
struct Handle {
    HANDLE value{INVALID_HANDLE_VALUE};
    explicit Handle(HANDLE h=INVALID_HANDLE_VALUE):value(h){}
    Handle(const Handle&)=delete;
    ~Handle(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);}
    operator HANDLE()const{return value;}
};
struct Alloc {
    void* data{};
    ~Alloc(){if(data)LocalFree(data);}
};
struct Identity {
    alignas(TOKEN_USER) unsigned char token[sizeof(TOKEN_USER)+SECURITY_MAX_SID_SIZE]{};
    PSID sid{};
    std::wstring name;
    Identity(const string& s){
        Handle me;
        DWORD bytes=0;
        if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&me.value)||
           !GetTokenInformation(me,TokenUser,token,sizeof(token),&bytes))fail("Cannot read local account");
        sid=reinterpret_cast<TOKEN_USER*>(token)->User.Sid;
        Alloc id;
        if(!ConvertSidToStringSidW(sid,reinterpret_cast<wchar_t**>(&id.data)))fail("Cannot read account identifier");
        name=static_cast<wchar_t*>(id.data);
    }
    std::wstring pipe(const string& s)const{
        return L"\\\\.\\pipe\\MasterLab-"+name+L"-v1-"+std::wstring(s.begin(),s.end());
    }
};
struct Stop {
    Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    Stop(){if(!event.value)fail("Cannot create control event");}
    bool quit()const{return WaitForSingleObject(event,0)==WAIT_OBJECT_0;}
    void signal(){SetEvent(event);}
};
struct Pending {
    Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    OVERLAPPED operation{};
    Pending(){
        if(!event.value)fail("Cannot allocate connection event");
        operation.hEvent=event;
    }
    DWORD wait(Channel c,Deadline end,const Stop& stop){
        HANDLE events[]{stop.event,event};
        auto left=end==Deadline::max()?INFINITE:DWORD(std::max<int64_t>(0,duration_cast<milliseconds>(end-Clock::now()).count()));
        DWORD n=0;
        if(WaitForMultipleObjects(2,events,FALSE,left)!=WAIT_OBJECT_0+1){
            CancelIoEx(c,&operation);
            GetOverlappedResult(c,&operation,&n,TRUE);
            fail(timeout);
        }
        if(!GetOverlappedResult(c,&operation,&n,FALSE))fail(timeout);
        return n;
    }
};
struct Listener {
    Handle pipe;
    explicit Listener(const string& instance){
        Identity account(instance);
        Alloc security;
        auto policy=L"O:"+account.name+L"D:P(A;;GA;;;"+account.name+L")";
        if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(policy.c_str(),SDDL_REVISION_1,&security.data,nullptr))
            fail("Cannot restrict the control channel to this account");
        SECURITY_ATTRIBUTES access{sizeof(access),security.data,FALSE};
        pipe.value=CreateNamedPipeW(account.pipe(instance).c_str(),PIPE_ACCESS_DUPLEX|FILE_FLAG_FIRST_PIPE_INSTANCE|FILE_FLAG_OVERLAPPED,
            PIPE_TYPE_BYTE|PIPE_READMODE_BYTE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,65536,65536,1000,&access);
        if(pipe.value==INVALID_HANDLE_VALUE)fail(inUse);
    }
    void serve(const Stop& stop,const std::function<void(Channel)>& service){
        Pending op;
        if(!ConnectNamedPipe(pipe,&op.operation)){
            auto code=GetLastError();
            if(code==ERROR_IO_PENDING)op.wait(pipe,Deadline::max(),stop);
            else if(code!=ERROR_PIPE_CONNECTED)fail("Pipe unavailable");
        }
        service(pipe);
    }
    void reset(){DisconnectNamedPipe(pipe);}
};
struct Client {
    Handle h;
    explicit Client(const string& instance){
        Identity account(instance);
        auto name=account.pipe(instance);
        auto end=Clock::now()+seconds(5);
        do{
            h.value=CreateFileW(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,
                FILE_FLAG_OVERLAPPED|SECURITY_SQOS_PRESENT|SECURITY_IDENTIFICATION,nullptr);
            if(h.value!=INVALID_HANDLE_VALUE)break;
            if(GetLastError()!=ERROR_PIPE_BUSY||Clock::now()>=end)fail(unavailable);
            WaitNamedPipeW(name.c_str(),250);
        }while(true);
        PSID owner=nullptr;Alloc descriptor;
        if(GetSecurityInfo(h,SE_KERNEL_OBJECT,OWNER_SECURITY_INFORMATION,&owner,nullptr,nullptr,nullptr,&descriptor.data)!=ERROR_SUCCESS||
           !owner||!EqualSid(owner,account.sid))fail("The endpoint is not owned by the current account");
    }
};
void transfer(Channel c,char* bytes,size_t size,bool writing,Deadline end,const Stop& stop){
    while(size){
        Pending p;
        DWORD n=0,chunk=DWORD(std::min<size_t>(size,65536));
        if(!(writing?WriteFile(c,bytes,chunk,&n,&p.operation):ReadFile(c,bytes,chunk,&n,&p.operation))){
            if(GetLastError()!=ERROR_IO_PENDING)fail(timeout);
            n=p.wait(c,end,stop);
        }
        if(!n||n>size||Clock::now()>end)fail(timeout);
        bytes+=n;size-=n;
    }
}
#else
using Channel=int;
struct Handle {
    int value=-1;
    explicit Handle(int fd=-1):value(fd){}
    Handle(const Handle&)=delete;
    ~Handle(){if(value>=0)::close(value);}
    operator int()const{return value;}
};
struct Stop {
    std::atomic<bool> done{};
    Handle reader,writer;
    Stop(){
        int fd[2];
        if(::pipe(fd)<0)fail("Cannot create control event");
        reader.value=fd[0];writer.value=fd[1];
        fcntl(reader,F_SETFD,FD_CLOEXEC);fcntl(writer,F_SETFD,FD_CLOEXEC);
    }
    bool quit()const{return done;}
    void signal(){
        if(!done.exchange(true)){
            char byte=0;
            while(::write(writer,&byte,1)<0&&errno==EINTR){}
        }
    }
};
void ready(int fd,short events,Deadline end,const Stop& stop){
    pollfd waits[]={{fd,events,0},{stop.reader,POLLIN,0}};
    while(!stop.quit()){
        auto ms=end==Deadline::max()?-1:int(std::max<int64_t>(0,duration_cast<milliseconds>(end-Clock::now()).count()));
        auto n=::poll(waits,2,ms);
        if(n<0&&errno==EINTR)continue;
        if(n<=0||stop.quit()||!(waits[0].revents&events))fail(timeout);
        return;
    }
    fail(timeout);
}
void setup(int fd){
    if(fd<0||fcntl(fd,F_SETFD,FD_CLOEXEC)<0||fcntl(fd,F_SETFL,fcntl(fd,F_GETFL)|O_NONBLOCK)<0)
        fail("Cannot configure the local socket");
#ifdef __APPLE__
    int v=1;
    if(setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&v,sizeof(v))<0)fail("Cannot configure local socket signals");
#endif
}
void verify(int fd){
#ifdef __APPLE__
    uid_t uid;gid_t gid;
    if(getpeereid(fd,&uid,&gid)<0||uid!=geteuid())fail("Local account mismatch");
#else
    ucred cred{};socklen_t n=sizeof(cred);
    if(getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&cred,&n)<0||cred.uid!=geteuid())fail("Local account mismatch");
#endif
}
sockaddr_un address(const string& instance,bool create){
    string dir="/tmp/masterlab-"+std::to_string(geteuid());
    if(create&&mkdir(dir.c_str(),0700)<0&&errno!=EEXIST)fail("Cannot create the control directory");
    struct stat s{};
    if(lstat(dir.c_str(),&s)<0)fail(unavailable);
    if(!S_ISDIR(s.st_mode)||s.st_uid!=geteuid()||(s.st_mode&0077))fail("Unsafe local socket directory");
    auto file=dir+"/v1-"+instance+".sock";
    sockaddr_un a{};a.sun_family=AF_UNIX;
#ifdef __APPLE__
    a.sun_len=sizeof(a);
#endif
    if(file.size()>=sizeof(a.sun_path))fail("Local socket name is too long");
    std::memcpy(a.sun_path,file.c_str(),file.size()+1);
    return a;
}
struct Listener {
    Handle listener,lock;
    sockaddr_un addr{};
    explicit Listener(const string& instance){
        addr=address(instance,true);
        auto lockfile=string(addr.sun_path)+".lock";
        lock.value=::open(lockfile.c_str(),O_WRONLY|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
        struct stat st{};
        if(lock.value<0||fstat(lock,&st)<0||!S_ISREG(st.st_mode)||st.st_uid!=geteuid()||
           (st.st_mode&0077)||flock(lock,LOCK_NB|LOCK_EX)<0)fail(inUse);
        if(!lstat(addr.sun_path,&st)){
            if(!S_ISSOCK(st.st_mode)||st.st_uid!=geteuid()||unlink(addr.sun_path)<0)fail(inUse);
        }
        listener.value=::socket(AF_UNIX,SOCK_STREAM,0);setup(listener);
        if(::bind(listener,reinterpret_cast<const sockaddr*>(&addr),sizeof(addr))<0||::listen(listener,8)<0)
            fail("Cannot open local control socket");
    }
    ~Listener(){unlink(addr.sun_path);}
    void serve(const Stop& stop,const std::function<void(Channel)>& service){
        ready(listener,POLLIN,Deadline::max(),stop);
        Handle conn(::accept(listener,nullptr,nullptr));
        setup(conn);verify(conn);
        service(conn);
    }
    void reset(){}
};
struct Client {
    Handle h{::socket(AF_UNIX,SOCK_STREAM,0)};
    explicit Client(const string& instance){
        auto a=address(instance,false);setup(h);
        if(::connect(h,reinterpret_cast<const sockaddr*>(&a),sizeof(a))<0)fail(unavailable);
        verify(h);
    }
};
void transfer(Channel c,char* bytes,size_t size,bool writing,Deadline end,const Stop& stop){
#ifdef MSG_NOSIGNAL
    constexpr int flags=MSG_NOSIGNAL;
#else
    constexpr int flags=0;
#endif
    while(size){
        ready(c,writing?POLLOUT:POLLIN,end,stop);
        auto n=writing ? ::send(c,bytes,size,flags) : ::recv(c,bytes,size,0);
        if(n<0&&(errno==EINTR||errno==EAGAIN||errno==EWOULDBLOCK))continue;
        if(n<=0||Clock::now()>end)fail(timeout);
        bytes+=n;size-=n;
    }
}
#endif
void sendBlock(Channel c,std::string_view s,Deadline end,const Stop& stop){
    char size[4]{};
    for(int k=0;k<4;++k)size[k]=char((s.size()>>(8*k))&255);
    transfer(c,size,4,true,end,stop);
    transfer(c,const_cast<char*>(s.data()),s.size(),true,end,stop);
}
string receiveBlock(Channel c,size_t limit,Deadline end,const Stop& stop){
    char size[4]{};
    transfer(c,size,4,false,end,stop);
    size_t count=0;
    for(int k=0;k<4;++k)count|=size_t(uint8_t(size[k]))<<(8*k);
    if(!count||count>limit)fail("Invalid control packet size");
    string s(count,0);
    transfer(c,s.data(),s.size(),false,end,stop);
    return s;
}
}
struct Endpoint::State {
    Stop stop;
    Listener listener;
    std::function<void()> wake;
    std::mutex mutex;
    std::condition_variable changed;
    std::atomic<bool> waiting{};
    bool done{};
    string data;
    std::thread worker;
    State(const string& name,std::function<void()> cb):listener(name),wake(std::move(cb)),worker([this]{
        while(!stop.quit()){
            try{listener.serve(stop,[this](Channel c){service(c);});}
            catch(...){/* Reject broken or abandoned connections without terminating the studio. */}
            listener.reset();
        }
    }){}
    ~State(){
        {std::lock_guard lock(mutex);stop.signal();}
        changed.notify_all();
        if(worker.joinable())worker.join();
    }
    void service(Channel c){
        auto input=receiveBlock(c,maxRequest,Clock::now()+seconds(5),stop);
        std::unique_lock lock(mutex);
        if(stop.quit())return;
        data=std::move(input);done=false;waiting=true;
        if(wake)wake();
        if(!changed.wait_for(lock,seconds(8),[this]{return done||stop.quit();})){
            waiting=false;data=stalled;
        }
        if(stop.quit())return;
        auto result=std::move(data);
        lock.unlock();
        sendBlock(c,result,Clock::now()+seconds(5),stop);
        // Keep a Windows byte pipe alive until the peer has drained the reply.
        char ack{};
        transfer(c,&ack,1,false,Clock::now()+seconds(1),stop);
    }
};
Endpoint::Endpoint(std::string name,std::function<void()> wake){
    validate(name);state=std::make_unique<State>(name,std::move(wake));
}
Endpoint::~Endpoint()=default;
bool Endpoint::poll(const std::function<std::string(std::string&&)>& handler){
    if(!state->waiting)return false;
    std::lock_guard lock(state->mutex);
    if(!state->waiting.exchange(false))return false;
    try{state->data=handler(std::move(state->data));}
    catch(...){state->data=R"({"ok":false,"error":"Command failed"})";}
    if(state->data.empty()||state->data.size()>maxReply)state->data=limited;
    state->done=true;state->changed.notify_one();
    return true;
}
std::string exchange(std::string_view message,std::string instance){
    if(message.empty()||message.size()>maxRequest)fail("A request must contain 1 byte to 2 MiB of UTF-8 JSON");
    validate(instance);
    Stop stop;
    Client client(instance);
    sendBlock(client.h,message,Clock::now()+seconds(5),stop);
    auto result=receiveBlock(client.h,maxReply,Clock::now()+seconds(12),stop);
    char ack='!';
    try{transfer(client.h,&ack,1,true,Clock::now()+seconds(1),stop);}catch(...){}
    return result;
}
}
