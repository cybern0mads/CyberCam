#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <vector>
#include <string>
#include <map>
#include <string_view>
namespace cc {
struct Plane { const uint8_t *data; size_t len, stride; };
struct Yuv { unsigned w,h; Plane y,u,v; };
inline void check(const Yuv &f) {
    if (!f.w || !f.h || f.w%2 || f.h%2 || f.w>4096 || f.h>4096) throw std::runtime_error("invalid YUV dimensions");
    auto valid=[](Plane p,unsigned w,unsigned h){ return p.data && p.stride>=w && p.stride<=p.len && p.len>=w && (h-1)<=((p.len-w)/p.stride); };
    if (!valid(f.y,f.w,f.h)||!valid(f.u,f.w/2,f.h/2)||!valid(f.v,f.w/2,f.h/2)) throw std::runtime_error("short YUV plane or invalid stride");
}
struct RGB { uint8_t r,g,b; };
inline RGB rgb(const Yuv &f,unsigned x,unsigned y) {
    int l=f.y.data[y*f.y.stride+x], u=int(f.u.data[(y/2)*f.u.stride+x/2])-128, v=int(f.v.data[(y/2)*f.v.stride+x/2])-128;
    auto sat=[](int n){return static_cast<uint8_t>(std::clamp(n,0,255));};
    // Full-range BT.601/sYCC, integer coefficients.
    return {sat(l+(359*v)/256),sat(l-(88*u+183*v)/256),sat(l+(454*u)/256)};
}
inline uint16_t pack(RGB p){return uint16_t((p.r>>3)<<11 | (p.g>>2)<<5 | (p.b>>3));}
inline uint16_t color(unsigned r,unsigned g,unsigned b){return pack({uint8_t(r),uint8_t(g),uint8_t(b)});}
struct Rect {unsigned x,y,w,h;};
inline Rect fit(unsigned sw,unsigned sh,Rect dst){
    if(!sw||!sh||!dst.w||!dst.h) throw std::runtime_error("invalid fit dimensions");
    unsigned w=dst.w,h=std::max(1u,unsigned(uint64_t(w)*sh/sw));
    if(h>dst.h){h=dst.h;w=std::max(1u,unsigned(uint64_t(h)*sw/sh));}
    return {dst.x+(dst.w-w)/2,dst.y+(dst.h-h)/2,w,h};
}
struct Canvas {
    unsigned w,h; std::vector<uint16_t> pixels;
    Canvas(unsigned width,unsigned height):w(width),h(height),pixels(size_t(w)*h){}
    void rect(unsigned x,unsigned y,unsigned rw,unsigned rh,uint16_t c){
        if(x>=w||y>=h)return;
        rw=std::min(rw,w-x);rh=std::min(rh,h-y);
        for(unsigned i=y;i<y+rh;++i)std::fill_n(pixels.begin()+size_t(i)*w+x,rw,c);
    }
    void rounded(unsigned x,unsigned y,unsigned rw,unsigned rh,unsigned radius,uint16_t col,unsigned alpha=255){
        if(x>=w||y>=h)return;
        rw=std::min(rw,w-x);rh=std::min(rh,h-y);radius=std::min({radius,rw/2,rh/2});alpha=std::min(255u,alpha);
        for(unsigned j=0;j<rh;++j){unsigned inset=0;unsigned dy=j<radius?radius-1-j:j>=rh-radius?j-(rh-radius):0;
            if(dy)while(inset<radius&&(radius-1-inset)*(radius-1-inset)+dy*dy>radius*radius)++inset;
            if(alpha==255){rect(x+inset,y+j,rw-2*inset,1,col);continue;}
            for(unsigned k=inset;k<rw-inset;++k){auto &p=pixels[size_t(y+j)*w+x+k];unsigned inv=255-alpha;
                p=uint16_t((((((p>>11)&31)*inv+((col>>11)&31)*alpha)/255)<<11)|((((p>>5)&63)*inv+((col>>5)&63)*alpha)/255)<<5|(((p&31)*inv+(col&31)*alpha)/255));}
        }
    }
    static const std::map<int,std::string_view>& glyphs(){static const std::map<int,std::string_view> font={
#include "font.inc"
        };return font;
    }
    static unsigned text_width(std::string_view s){const auto &font=glyphs();unsigned total=0;for(unsigned char ch:s){auto it=font.find(ch);if(it==font.end())it=font.find('?');unsigned x=0,m=0;for(char b:it->second){if(b=='/'){m=std::max(m,x);x=0;}else ++x;}total+=std::max(x,m)+1;}return total;}
    void right_text(unsigned right,unsigned y,std::string_view s,uint16_t col){auto n=text_width(s);if(right>=n)text(right-n,y,s,col);}
    void text(unsigned x,unsigned y,std::string_view s,uint16_t c,unsigned scale=1){const auto &font=glyphs();
        for(unsigned char ch:s){auto it=font.find(ch);if(it==font.end())it=font.find('?');unsigned xx=0,yy=0,maxw=0;
            for(char b:it->second){if(b=='/'){maxw=std::max(maxw,xx);xx=0;++yy;}else{if(b=='1')rect(x+xx*scale,y+yy*scale,scale,scale,c);++xx;}}
            x+=(std::max(maxw,xx)+1)*scale;
        }
    }
    void view(const Yuv &f,Rect dst,bool rotate){
        check(f); if(dst.x>w||dst.y>h||dst.w>w-dst.x||dst.h>h-dst.y)throw std::runtime_error("view outside canvas");
        rect(dst.x,dst.y,dst.w,dst.h,0);auto r=fit(f.w,f.h,dst);
        for(unsigned y=0;y<r.h;++y)for(unsigned x=0;x<r.w;++x){unsigned sx=unsigned(uint64_t(x)*f.w/r.w),sy=unsigned(uint64_t(y)*f.h/r.h);if(rotate){sx=f.w-1-sx;sy=f.h-1-sy;}pixels[size_t(r.y+y)*w+r.x+x]=pack(rgb(f,sx,sy));}
    }
};
struct Owned {
    unsigned w,h; std::vector<uint8_t> bytes;
    Owned(unsigned width,unsigned height):w(width),h(height),bytes(size_t(w)*h*3/2){if(!w||!h||w%2||h%2||w>4096||h>4096)throw std::runtime_error("invalid owned size");}
    explicit Owned(const Yuv &f):w(f.w),h(f.h){check(f);bytes.resize(size_t(w)*h*3/2);size_t pos=0;for(auto p:{f.y,f.u,f.v}){unsigned pw=pos? w/2:w,ph=pos?h/2:h;for(unsigned row=0;row<ph;++row){std::memcpy(bytes.data()+pos,p.data+row*p.stride,pw);pos+=pw;}}}
    Yuv view()const{size_t n=size_t(w)*h;return {w,h,{bytes.data(),n,w},{bytes.data()+n,n/4,w/2},{bytes.data()+n+n/4,n/4,w/2}};}
};
void write_jpeg(const Owned&,const std::string&,bool,unsigned quality=90);
}
