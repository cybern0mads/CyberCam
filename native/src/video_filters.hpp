#pragma once
#include "filters.hpp"
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif
namespace cc {
// Only normal video uses this path. Photos, GIF, preview and timelapse retain v0.7.6.
inline void video_dither(Owned &im,unsigned id){auto r=fit(im.w,im.h,{0,0,std::min(im.w,320u),std::min(im.h,240u)});if(id==2)gboy_classic(im,std::max(2u,r.w&~1u),std::max(2u,r.h&~1u));else dither_mono(im,std::max(2u,r.w&~1u),std::max(2u,r.h&~1u),110);}
inline uint8_t video_div255(unsigned v){return uint8_t((v+1+((v+1)>>8))>>8);}
#if defined(__aarch64__) && defined(__ARM_NEON)
inline uint8x8_t video_div255_neon(uint16x8_t v){v=vaddq_u16(v,vdupq_n_u16(1));return vshrn_n_u16(vaddq_u16(v,vshrq_n_u16(v,8)),8);}
#endif
inline void video_film(Owned &im){unsigned w=im.w,h=im.h;size_t n=size_t(w)*h;auto *Y=im.bytes.data(),*U=Y+n,*V=U+n/4;std::vector<int> xs(w/2);std::vector<uint8_t> factors(w);for(unsigned x=0;x<w;x+=2){int xx=int(x)*256/int(w)-128;xs[x/2]=xx*xx;}for(unsigned y=0;y<h;y+=2){int yy=int(y)*256/int(h)-128;for(unsigned x=0;x<w;x+=2)factors[x]=factors[x+1]=uint8_t(255-(xs[x/2]+yy*yy)/192);for(unsigned j=0;j<2;++j){auto *r=Y+size_t(y+j)*w;unsigned x=0;
#if defined(__aarch64__) && defined(__ARM_NEON)
for(;x+16<=w;x+=16){auto a=vld1q_u8(r+x),b=vld1q_u8(factors.data()+x);vst1q_u8(r+x,vcombine_u8(video_div255_neon(vmull_u8(vget_low_u8(a),vget_low_u8(b))),video_div255_neon(vmull_u8(vget_high_u8(a),vget_high_u8(b)))));}
#endif
for(;x<w;++x)r[x]=video_div255(unsigned(r[x])*factors[x]);}}for(size_t i=0;i<n/4;++i){U[i]=sat(int(U[i])-12);V[i]=sat(int(V[i])+9);}}
inline void video_disposable(Owned &im){size_t n=size_t(im.w)*im.h;auto *Y=im.bytes.data(),*U=Y+n,*V=U+n/4;std::array<std::array<uint8_t,256>,13> lut{};std::array<uint8_t,256> ul{},vl{};for(unsigned p=0;p<13;++p)for(int l=0;l<256;++l)lut[p][l]=sat(15+l*220/255+int((p*17+31)%13)-6);for(int i=0;i<256;++i){ul[i]=sat(128+(i-128)*3/4-7);vl[i]=sat(128+(i-128)*3/4+9);}size_t i=0;for(;i+13<=n;i+=13)for(unsigned p=0;p<13;++p)Y[i+p]=lut[p][Y[i+p]];for(;i<n;++i)Y[i]=lut[i%13][Y[i]];for(size_t c=0;c<n/4;++c){U[c]=ul[U[c]];V[c]=vl[V[c]];}}
inline void video_neon(Owned &im){unsigned w=im.w,h=im.h;size_t n=size_t(w)*h;auto *Y=im.bytes.data(),*U=Y+n,*V=U+n/4;for(unsigned y=0;y<h;++y){auto *r=Y+size_t(y)*w;auto *below=y+1<h?r+w:r;unsigned x=0;
#if defined(__aarch64__) && defined(__ARM_NEON)
for(;x+16<w;x+=16){auto a=vld1q_u8(r+x);auto dx=vabdq_u8(a,vld1q_u8(r+x+1));auto dy=vabdq_u8(a,vld1q_u8(below+x));auto s=vqaddq_u8(dx,dy);vst1q_u8(r+x,vqaddq_u8(vqaddq_u8(s,s),s));}
#endif
for(;x+1<w;++x){int l=r[x];r[x]=sat((std::abs(l-int(r[x+1]))+std::abs(l-int(below[x])))*3);}r[w-1]=sat(std::abs(int(r[w-1])-int(below[w-1]))*3);}std::array<YCC,256> lut{};for(unsigned l=0;l<256;++l)lut[l]=ycc({uint8_t(l/3),uint8_t(l),sat(65+int(l)/2)});for(unsigned y=0;y<h;y+=2){auto *a=Y+size_t(y)*w,*b=a+w;auto *u=U+size_t(y/2)*(w/2),*v=V+size_t(y/2)*(w/2);for(unsigned x=0;x<w;x+=2){auto p=lut[a[x]],q=lut[a[x+1]],r=lut[b[x]],s=lut[b[x+1]];a[x]=p.y;a[x+1]=q.y;b[x]=r.y;b[x+1]=s.y;u[x/2]=(unsigned(p.u)+q.u+r.u+s.u)/4;v[x/2]=(unsigned(p.v)+q.v+r.v+s.v)/4;}}}
inline void video_comic(Owned &im){unsigned w=im.w,h=im.h;size_t n=size_t(w)*h;auto *Y=im.bytes.data(),*U=Y+n;std::array<uint8_t,256> tone{},chroma{};for(int i=0;i<256;++i){tone[i]=sat((i/48)*48+12);chroma[i]=sat(128+(i-128)*3/2);}for(unsigned y=0;y<h;++y){auto *r=Y+size_t(y)*w;unsigned x=0;
#if defined(__aarch64__) && defined(__ARM_NEON)
for(;x+16<w;x+=16){auto a=vld1q_u8(r+x),b=vld1q_u8(r+x+1);auto t=vdupq_n_u8(12);for(unsigned k=1;k<=5;++k)t=vaddq_u8(t,vandq_u8(vcgeq_u8(a,vdupq_n_u8(k*48)),vdupq_n_u8(48)));vst1q_u8(r+x,vbslq_u8(vcgtq_u8(vabdq_u8(a,b),vdupq_n_u8(36)),vdupq_n_u8(15),t));}
#endif
for(;x+1<w;++x){int l=r[x];int mask=-(std::abs(l-int(r[x+1]))>36);r[x]=uint8_t((mask&15)|(~mask&tone[l]));}r[w-1]=tone[r[w-1]];}for(size_t i=0;i<n/2;++i)U[i]=chroma[U[i]];}
inline void video_c64(Owned &im){
    // Minimize |p-c|^2 by dropping the common |p|^2 term. Exact ties retain first palette entry.
    struct Palette {std::array<int,16> r{},g{},b{},norm{};std::array<YCC,16> out{};Palette(){for(unsigned k=0;k<16;++k){auto c=c64[k];r[k]=2*c.r;g[k]=2*c.g;b[k]=2*c.b;norm[k]=c.r*c.r+c.g*c.g+c.b*c.b;out[k]=ycc(c);}}};
    static const Palette palette;
    unsigned w=im.w,h=im.h;size_t n=size_t(w)*h;auto *Y=im.bytes.data(),*U=Y+n,*V=U+n/4;
    for(unsigned y=0;y<h;y+=6)for(unsigned x=0;x<w;x+=6){auto c=size_t(y/2)*(w/2)+x/2;auto p=from_ycc(Y[size_t(y)*w+x],U[c],V[c]);unsigned idx=0;
#if defined(__aarch64__) && defined(__ARM_NEON)
        alignas(16) int scores[16];int32x4_t bestv=vdupq_n_s32(200000);
        for(unsigned k=0;k<16;k+=4){auto d=vld1q_s32(palette.norm.data()+k);d=vmlsq_n_s32(d,vld1q_s32(palette.r.data()+k),p.r);d=vmlsq_n_s32(d,vld1q_s32(palette.g.data()+k),p.g);d=vmlsq_n_s32(d,vld1q_s32(palette.b.data()+k),p.b);vst1q_s32(scores+k,d);bestv=vminq_s32(bestv,d);}int best=vminvq_s32(bestv);while(idx<15&&scores[idx]!=best)++idx;
#else
        int best=200000;for(unsigned k=0;k<16;++k){int d=palette.norm[k]-p.r*palette.r[k]-p.g*palette.g[k]-p.b*palette.b[k];if(d<best){best=d;idx=k;}}
#endif
        auto q=palette.out[idx];unsigned bw=std::min(6u,w-x),bh=std::min(6u,h-y);
        if(bw==6&&bh==6){for(unsigned j=0;j<6;++j)std::memset(Y+size_t(y+j)*w+x,q.y,6);for(unsigned j=0;j<3;++j){auto k=size_t(y/2+j)*(w/2)+x/2;std::memset(U+k,q.u,3);std::memset(V+k,q.v,3);}}
        else {for(unsigned j=0;j<bh;++j)std::fill_n(Y+size_t(y+j)*w+x,bw,q.y);for(unsigned j=0;j<bh/2;++j){auto k=size_t(y/2+j)*(w/2)+x/2;std::fill_n(U+k,bw/2,q.u);std::fill_n(V+k,bw/2,q.v);}}
    }
}
inline void apply_video_filter(Owned &im,unsigned id){switch(id){case 2:case 23:video_dither(im,id);break;case 10:video_film(im);break;case 12:video_c64(im);break;case 13:video_neon(im);break;case 20:video_disposable(im);break;case 25:video_comic(im);break;default:apply_filter(im,id);}}
inline void apply_video_strength(Owned &im,unsigned id,unsigned strength=100){if(!id||!strength)return;if(strength>=100){apply_video_filter(im,id);return;}auto original=im.bytes;apply_video_filter(im,id);for(size_t i=0;i<im.bytes.size();++i)im.bytes[i]=uint8_t((unsigned(im.bytes[i])*strength+unsigned(original[i])*(100-strength)+50)/100);}
}
