#pragma once
#include "core.hpp"
#include <array>
#include <cstdlib>
namespace cc {
inline constexpr std::array<std::string_view,16> filter_names{"NORMAL","MONO","GBOY","GREEN","4TONE","PIXEL","HICON","GAMEBOY+","VHS1998","CYBERVISION","FILM1999","VIRTUALRED","C64RETRO","NEONEDGE","PIXELDREAM","CYBERGLITCH"};
inline unsigned filter_id(std::string_view s){for(unsigned i=0;i<filter_names.size();++i)if(filter_names[i]==s)return i;return 0;}
inline uint8_t sat(int x){return uint8_t(std::clamp(x,0,255));}
struct YCC {uint8_t y,u,v;};
inline YCC ycc(RGB c){return {sat((77*c.r+150*c.g+29*c.b+128)/256),sat(128+(-43*c.r-85*c.g+128*c.b)/256),sat(128+(128*c.r-107*c.g-21*c.b)/256)};}
inline constexpr std::array<RGB,4> green{{{15,56,15},{48,98,48},{139,172,15},{155,188,15}}},gameboy{{{12,31,27},{56,96,66},{142,177,107},{220,242,174}}};
inline constexpr std::array<RGB,6> cyber{{{5,12,27},{0,65,100},{0,215,230},{112,62,217},{243,74,184},{248,232,150}}};
inline constexpr std::array<RGB,16> c64{{{0,0,0},{255,255,255},{136,0,0},{170,255,238},{204,68,204},{0,204,85},{0,0,170},{238,238,119},{221,136,85},{102,68,0},{255,119,119},{51,51,51},{119,119,119},{170,255,102},{0,136,255},{187,187,187}}};
inline RGB from_ycc(int y,int u,int v){u-=128;v-=128;return {sat(y+359*v/256),sat(y-(88*u+183*v)/256),sat(y+454*u/256)};}
// Native approximations of the old RGB looks. Bounded in-place YUV420, no full RGB image.
inline void apply_filter(Owned &im,unsigned id){
    if(!id||id>=filter_names.size())return;
    unsigned w=im.w,h=im.h;size_t n=size_t(w)*h;auto *Y=im.bytes.data(),*U=Y+n,*V=U+n/4;
    if(id==1||id==2||id==4||id==6){if(id==2){for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){auto &l=Y[size_t(y)*w+x];l=l>(int((x%2+2*(y%2)))*32+80)?255:0;}}else if(id!=1){std::array<uint8_t,256> lut{};for(unsigned i=0;i<256;++i)lut[i]=id==4?uint8_t((i/64)*85):sat((int(i)-128)*2+128);for(size_t i=0;i<n;++i)Y[i]=lut[Y[i]];}std::fill_n(U,n/2,128);return;}
    unsigned block=id==5?8:id==12?6:id==14?10:2;
    if(block>2){for(unsigned y=0;y<h;y+=block)for(unsigned x=0;x<w;x+=block){auto l=Y[size_t(y)*w+x];auto u=U[size_t(y/2)*(w/2)+x/2],v=V[size_t(y/2)*(w/2)+x/2];if(id==12){auto p=from_ycc(l,u,v);int best=200000;RGB chosen{};for(auto c:c64){int r=int(p.r)-c.r,g=int(p.g)-c.g,b=int(p.b)-c.b;int d=r*r+g*g+b*b;if(d<best){best=d;chosen=c;}}auto c=ycc(chosen);l=c.y;u=c.u;v=c.v;}else{l=uint8_t((l/32)*36);u=sat(128+(int(u)-128)*(id==14?3:2)/2);v=sat(128+(int(v)-128)*(id==14?3:2)/2);}for(unsigned j=y;j<std::min(y+block,h);++j)std::fill_n(Y+size_t(j)*w+x,std::min(block,w-x),l);for(unsigned j=y/2;j<std::min((y+block)/2,h/2);++j){auto p=size_t(j)*(w/2)+x/2;std::fill_n(U+p,std::min(block,w-x)/2,u);std::fill_n(V+p,std::min(block,w-x)/2,v);}}return;}
    if(id==15||id==8){ // tape bands / deterministic horizontal glitch, chroma aligned
        for(unsigned y=0;y<h;y+=2){bool shift=id==15?(y%32<4):(y%8==0);if(shift){unsigned dx=std::min(w-2, id==15?unsigned(2*((y/2)%7+1)):4u);if(dx){for(unsigned j=y;j<y+2;++j){auto p=Y+size_t(j)*w;std::rotate(p,p+dx,p+w);}auto u=U+size_t(y/2)*(w/2),v=V+size_t(y/2)*(w/2);std::rotate(u,u+dx/2,u+w/2);std::rotate(v,v+dx/2,v+w/2);}}}
    }
    if(id==13){for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){size_t p=size_t(y)*w+x;int l=Y[p];int dx=x+1<w?std::abs(l-int(Y[p+1])):0,dy=y+1<h?std::abs(l-int(Y[p+w])):0;Y[p]=sat((dx+dy)*3);} }
    // Each palette maps only luma; compute its YUV once, not four times per block.
    if(id==3||id==7||id==9||id==11||id==13){
        std::array<YCC,256> lut{};for(unsigned l=0;l<256;++l){switch(id){case 3:lut[l]=ycc(green[l/64]);break;case 7:lut[l]=ycc(gameboy[std::clamp((int(l)-128)*3/2+128,0,255)/64]);break;case 9:lut[l]=ycc(cyber[std::min(5u,l/43)]);break;case 11:lut[l]=ycc({uint8_t((l/64)*85),uint8_t((l/64)*7),uint8_t((l/64)*4)});break;case 13:lut[l]=ycc({uint8_t(l/3),uint8_t(l),sat(65+int(l)/2)});break;}}
        for(unsigned y=0;y<h;y+=2){auto *a=Y+size_t(y)*w,*b=a+w;auto *u=U+size_t(y/2)*(w/2),*v=V+size_t(y/2)*(w/2);for(unsigned x=0;x<w;x+=2){auto c0=lut[a[x]],c1=lut[a[x+1]],c2=lut[b[x]],c3=lut[b[x+1]];a[x]=c0.y;a[x+1]=c1.y;b[x]=c2.y;b[x+1]=c3.y;u[x/2]=uint8_t((unsigned(c0.u)+c1.u+c2.u+c3.u)/4);v[x/2]=uint8_t((unsigned(c0.v)+c1.v+c2.v+c3.v)/4);}}return;
    }
    // Tape/glitch chroma is independent of luma. Film vignette is constant per 2x2 block.
    if(id==8||id==15){std::array<uint8_t,256> lut{};for(int i=0;i<256;++i)lut[i]=sat(128+(i-128)*3/(id==8?4:2));for(size_t i=0;i<n/2;++i)U[i]=lut[U[i]];if(id==8)for(unsigned y=0;y<h;y+=8)for(unsigned x=0;x<w;++x)Y[size_t(y)*w+x]/=3;return;}
    if(id==10){std::vector<int> xs(w/2);for(unsigned x=0;x<w;x+=2){int xx=int(x)*256/int(w)-128;xs[x/2]=xx*xx;}for(unsigned y=0;y<h;y+=2){int yy=int(y)*256/int(h)-128;auto *a=Y+size_t(y)*w,*b=a+w;for(unsigned x=0;x<w;x+=2){int f=255-(xs[x/2]+yy*yy)/192;a[x]=a[x]*f/255;a[x+1]=a[x+1]*f/255;b[x]=b[x]*f/255;b[x+1]=b[x+1]*f/255;}}for(size_t i=0;i<n/4;++i){U[i]=sat(int(U[i])-12);V[i]=sat(int(V[i])+9);}return;}

}
inline Owned preview_filter(const Yuv &f,unsigned w,unsigned h,unsigned id){check(f);w=std::max(2u,w&~1u);h=std::max(2u,h&~1u);if(w==f.w&&h==f.h){Owned out(f);apply_filter(out,id);return out;}Owned out(w,h);auto *dst=out.bytes.data();for(auto p:{f.y,f.u,f.v}){bool l=dst==out.bytes.data();unsigned dw=l?w:w/2,dh=l?h:h/2,sw=l?f.w:f.w/2,sh=l?f.h:f.h/2;for(unsigned y=0;y<dh;++y)for(unsigned x=0;x<dw;++x)*dst++=p.data[size_t(y*sh/dh)*p.stride+x*sw/dw];}apply_filter(out,id);return out;}
}
