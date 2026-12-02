#include "async_writer.hpp"
#include <atomic>
#include <iostream>
#include <memory>
#include <vector>
using namespace std::chrono_literals;
void expect(bool b,const char *s){if(!b)throw std::runtime_error(s);}
int main(){
    using W=cc::AsyncWriter<std::unique_ptr<int>>;
    // Sink blocked, yet producer queues compressed packets in order.
    std::mutex gate;std::condition_variable cv;bool release=false;std::vector<int> seen;
    W w(12,3,[&](auto &p){std::unique_lock lock(gate);cv.wait(lock,[&]{return release;});seen.push_back(*p);});
    for(int i=0;i<3;++i)w.submit(std::make_unique<int>(i),4);
    bool saturated=false;try{w.submit(std::make_unique<int>(3),4,10ms);}catch(const std::runtime_error &e){saturated=std::string(e.what()).find("saturated")!=std::string::npos;}
    {std::lock_guard lock(gate);release=true;}cv.notify_all();auto s=w.finish();expect(saturated,"saturation reported");expect(seen==std::vector<int>({0,1,2}),"FIFO and drain");expect(s.written==3&&s.peak_bytes==12&&s.peak_items==3,"limits include in-flight write");
    bool failed=false;{W bad(64,4,[](auto &){throw std::runtime_error("simulated storage failure");});bad.submit(std::make_unique<int>(1),4);try{bad.finish();}catch(const std::runtime_error&e){failed=std::string(e.what())=="simulated storage failure";}}expect(failed,"sink failure propagated");
    bool large=false;{W small(3,2,[](auto &){});try{small.submit(std::make_unique<int>(1),4);}catch(const std::runtime_error&){large=true;}}expect(large,"oversized packet rejected");
    {W count(100,1,[](auto &){});for(int i=0;i<1000;++i)count.submit(std::make_unique<int>(i),4);auto r=count.finish();expect(r.written==1000&&r.peak_items==1&&r.peak_bytes==4,"bounded producer backpressure");}
    {W empty(8,2,[](auto &){});expect(empty.finish().written==0,"empty shutdown");}
    std::cout<<"Async writer FIFO, bounded capacity, stall, error, drain, and shutdown passed\n";
}
