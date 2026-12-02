#pragma once
#include "settings.hpp"
#include <vector>
#include <system_error>
#include <new>
namespace cc {
inline bool memory_failure(const std::exception &e){
    if(dynamic_cast<const std::bad_alloc*>(&e))return true;
    if(auto *se=dynamic_cast<const std::system_error*>(&e))return se->code()==std::errc::not_enough_memory;
    return std::string_view(e.what()).find("Cannot allocate memory")!=std::string_view::npos;
}
inline std::vector<std::string_view> recovery_sizes(Mode mode,std::string_view preferred){
    std::vector<std::string_view> out;
    auto add=[&](const auto &sizes){auto it=std::find(sizes.begin(),sizes.end(),preferred);if(it==sizes.end())throw std::invalid_argument("invalid recovery preset");for(;;){out.push_back(*it);if(it==sizes.begin())break;--it;}};
    if(mode==Mode::Gif){if(preferred!="320x240")throw std::invalid_argument("invalid GIF preset");out.push_back(preferred);}
    else if(mode==Mode::Photo)add(photo_sizes);else add(movie_sizes);
    return out;
}
template<class Open,class Failed> std::string_view recover_resolution(Mode mode,std::string_view preferred,Open open,Failed failed){
    const auto sizes=recovery_sizes(mode,preferred);
    for(auto size:sizes){
        unsigned attempts=mode==Mode::Photo&&needs_lowmem(*find_preset(size))?2:1;
        for(unsigned i=0;i<attempts;++i){try{open(size);return size;}catch(const std::exception &e){failed(size,i+1,e);if(!memory_failure(e)||(size==sizes.back()&&i+1==attempts))throw;}}
    }
    throw std::logic_error("recovery exhausted");
}
}
