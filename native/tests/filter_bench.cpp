#include "filters.hpp"
#include "baseline_filters.hpp"
#include <chrono>
#include <iostream>
using namespace cc;
int main(){Owned in(1640,1232);for(size_t i=0;i<in.bytes.size();++i)in.bytes[i]=(i*37+i/7)%256;unsigned sum=0;for(unsigned id:{3,7,8,9,10,11,13,15}){auto run=[&](bool old){double elapsed=0;for(int i=0;i<20;i++){Owned f=in;auto t=std::chrono::steady_clock::now();if(old)baseline::old_apply_filter(f,id);else apply_filter(f,id);elapsed+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();sum+=f.bytes[i];}return elapsed/20;};double a=run(true),b=run(false);std::cout<<filter_names[id]<<" old_ms="<<a<<" new_ms="<<b<<" ratio="<<a/b<<"\n";}std::cout<<"checksum="<<sum<<"\n";}
