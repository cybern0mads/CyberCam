#include "perf_reference.hpp"
#include "presets.hpp"
#include <random>
#include <iostream>
int main(){using namespace cc;unsigned checks=0;for(const auto &p:presets){Owned original(p.w,p.h);std::mt19937 rng(42);for(unsigned pattern=0;pattern<2;++pattern){for(auto &v:original.bytes)v=pattern?uint8_t(rng()):127;for(unsigned id:{2u,16u,17u,20u,23u,25u,26u,27u}){auto ref=original,got=original;if(id==2)reference_dither_mono(ref,820,616,135);else reference_new_look(ref,id);apply_filter(got,id);if(ref.bytes!=got.bytes)throw std::runtime_error(std::string(filter_names[id])+" differs at "+std::string(p.name));++checks;}}}std::cout<<checks<<" full-frame byte-identical comparisons passed\n";}
