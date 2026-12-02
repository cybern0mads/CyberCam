#pragma once
#include <chrono>
namespace cc {
// Coalesce changes for one second; cap the delay at five seconds while idle.
// Caller must flush on orderly exit. Failed saves remain pending for retry.
class SettingsDebounce {
public:
    using Clock=std::chrono::steady_clock;
    using Time=Clock::time_point;
    bool pending() const {return dirty_;}
    void mark(Time t){if(!dirty_)first_=t;last_=t;dirty_=true;}
    bool due(Time t) const {return dirty_&&t>=retry_&&(t-last_>=std::chrono::seconds(1)||t-first_>=std::chrono::seconds(5));}
    void saved(){dirty_=false;retry_=Time::min();}
    void failed(Time t){retry_=t+std::chrono::seconds(2);}
private:
    bool dirty_=false;Time first_{},last_{},retry_=Time::min();
};
}
