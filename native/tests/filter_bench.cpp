#include "video_filters.hpp"
#include "presets.hpp"
#include <chrono>
#include <iomanip>
#include <iostream>
#include <random>
using namespace cc;
int main(int argc,char **argv){try{
    bool video=false;unsigned reps=5;std::vector<const Preset*> sizes;
    for(int i=1;i<argc;++i){std::string a=argv[i];if(a=="--video"){video=true;}else if(a=="--reps"){if(++i==argc)throw std::runtime_error("missing reps");reps=std::stoul(argv[i]);if(!reps||reps>50)throw std::runtime_error("reps 1..50");}else{auto p=find_preset(a);if(!p)throw std::runtime_error("unknown size "+a);sizes.push_back(p);}}
    if(sizes.empty())for(const auto &p:presets)sizes.push_back(&p);
    std::cout<<"size,look,reps,mean_ms,median_ms,max_ms,checksum\n"<<std::fixed<<std::setprecision(4);
    for(auto p:sizes){Owned source(p->w,p->h),f(p->w,p->h);std::mt19937 rng(123456);for(auto &v:source.bytes)v=uint8_t(rng());
        for(unsigned id=0;id<filter_names.size();++id){if(!selectable_filter(id))continue;f.bytes=source.bytes;if(video)apply_video_filter(f,id);else apply_filter(f,id);std::vector<double> times;uint64_t sum=0;for(unsigned k=0;k<reps;++k){f.bytes=source.bytes;auto t=std::chrono::steady_clock::now();if(video)apply_video_filter(f,id);else apply_filter(f,id);times.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count());for(size_t j=0;j<f.bytes.size();j+=4093)sum+=f.bytes[j];}double mean=0;for(auto v:times)mean+=v;mean/=times.size();std::sort(times.begin(),times.end());double median=(times[(times.size()-1)/2]+times[times.size()/2])/2;std::cout<<p->name<<','<<filter_names[id]<<','<<reps<<','<<mean<<','<<median<<','<<times.back()<<','<<sum<<'\n';}
    }
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
