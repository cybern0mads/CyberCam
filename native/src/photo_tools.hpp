#pragma once
#include "core.hpp"
#include <array>
#include <chrono>
#include <ctime>
namespace cc {
inline constexpr std::array<unsigned,4> zooms{100,150,200,300};
inline Yuv zoom_view(const Yuv &f,unsigned zoom){check(f);if(zoom<=100)return f;unsigned w=std::max(2u,(f.w*100/zoom)&~1u),h=std::max(2u,(f.h*100/zoom)&~1u),x=((f.w-w)/2)&~1u,y=((f.h-h)/2)&~1u;auto crop=[](Plane p,unsigned x,unsigned y){size_t i=size_t(y)*p.stride+x;return Plane{p.data+i,p.len-i,p.stride};};return {w,h,crop(f.y,x,y),crop(f.u,x/2,y/2),crop(f.v,x/2,y/2)};}
inline Owned zoom_frame(const Yuv &f,unsigned zoom){if(zoom<=100)return Owned(f);auto z=zoom_view(f,zoom);Owned out(f.w,f.h);auto *dest=out.bytes.data();for(auto p:{z.y,z.u,z.v}){bool l=dest==out.bytes.data();unsigned w=l?f.w:f.w/2,h=l?f.h:f.h/2,sw=l?z.w:z.w/2,sh=l?z.h:z.h/2;for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x)*dest++=p.data[size_t(y*sh/h)*p.stride+x*sw/w];}return out;}
inline void date_stamp(Owned &im,bool rotate,std::string_view stamp){unsigned scale=std::max(1u,im.w/320);unsigned tw=unsigned(stamp.size())*6+4,th=11;Canvas text(tw,th);text.text(2,2,stamp,65535);if(tw*scale+4>im.w||th*scale+4>im.h)return;auto *Y=im.bytes.data();size_t n=size_t(im.w)*im.h;for(unsigned y=0;y<th*scale;++y)for(unsigned x=0;x<tw*scale;++x){unsigned dx=im.w-tw*scale-4+x,dy=im.h-th*scale-4+y;if(rotate){dx=im.w-1-dx;dy=im.h-1-dy;}size_t p=size_t(dy)*im.w+dx,q=size_t(dy/2)*(im.w/2)+dx/2;bool lit=text.pixels[size_t(y/scale)*tw+x/scale]!=0;Y[p]=lit?240:16;im.bytes[n+q]=128;im.bytes[n+n/4+q]=128;}}
inline std::string local_stamp(){char buf[24]{};auto t=std::time(nullptr);std::tm tm{};localtime_r(&t,&tm);std::strftime(buf,sizeof(buf),"%Y-%m-%d %H:%M",&tm);return buf;}
}
