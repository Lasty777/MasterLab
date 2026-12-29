#pragma once
#include "studio.hpp"
#include "control/session.hpp"

namespace ml::ui {
struct Studio::ControlState {
    using J=ctl::J;
    using Access=ctl::Access;
    struct Event {
        string name,detail,id;
        double when{};
        int status{}; // -1 error, 0 running, 1 complete
    };
    Studio& s;
    Access access{Access::Off};
    Id serial{newId()};
    std::unique_ptr<ctl::Endpoint> endpoint;
    string session;
    Path folder,binary;
    int tab{},scroll{},preset{},generation{};
    bool localFiles{};
    std::deque<Event> events;
    std::deque<std::pair<string,J>> results;
    string active,latest,checkVersion,lastCheck,selected,detail;
    std::set<string> privateJobs;
    std::deque<size_t> weights;
    struct Draft {
        string id,version,label;
        shared_ptr<ctl::Outcome> outcome;
        J ops;
        vector<Frame> peaks;
        int mode{1},scroll{};
        double head{};
        bool local{},match{true},listening{};
    } draft;
    void clearResults();
    void commit(ctl::Outcome& data,const string& label);
    void stopReview();
    void preview();
    void resetReview();
    void reviewPanel(R);
    J review(const J&,bool local);
    bool success{};
    int pendingHistory{-1};
    vector<char> editor;
    ControlState(Studio&);
    void updateAccess(Access);
    void setFolder(Path);
    string version()const;
    ctl::Context context(bool manual,bool withPlugins)const;
    J status()const;
    J request(const J&,bool manual=false);
    J live(const J&,const ctl::Context&);
    void start(const J&,ctl::Context,bool manual);
    void complete(const string& id,J result,string info);
    void log(string name,string detail,int code=1,string id={});
    void poll();
    void sample(int);
    void runEditor(string command);
    void setScript(string);
    void showResult(const string& id);
    string config(bool json)const;
};
}
