#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <functional>
#include <cstddef>

namespace ml::ctl {
// A single local client at a time. Connections never carry native pointers,
// process handles or scripting code, only length-prefixed UTF-8 documents.
inline constexpr std::size_t maxRequest=2*1024*1024,maxReply=4*1024*1024;
struct Endpoint {
    explicit Endpoint(std::string instance="studio",std::function<void()> wake={});
    Endpoint(const Endpoint&)=delete;
    ~Endpoint();
    // Call only from the owner thread. The handler must return promptly.
    bool poll(const std::function<std::string(std::string&&)>& handler);
private:
    struct State;
    std::unique_ptr<State> state;
};
std::string exchange(std::string_view message,std::string instance="studio");
}
