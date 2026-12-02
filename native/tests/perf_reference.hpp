#pragma once
#include "filters.hpp"
namespace cc {
inline void reference_dither_mono(Owned &im,unsigned maxw,unsigned maxh,int contrast){
    unsigned w=im.w,h=im.h,sw=std::min(w,maxw),sh=std::min(h,maxh);size_t n=size_t(w)*h;
    auto *Y=im.bytes.data();std::vector<uint8_t> small(size_t(sw)*sh);unsigned lo=255,hi=0;
    for(unsigned y=0;y<sh;++y)for(unsigned x=0;x<sw;++x){unsigned sum=0,count=0;for(unsigned j=y*h/sh;j<(y+1)*h/sh;++j)for(unsigned i=x*w/sw;i<(x+1)*w/sw;++i){sum+=Y[size_t(j)*w+i];++count;}unsigned v=(sum+count/2)/count;small[size_t(y)*sw+x]=v;lo=std::min(lo,v);hi=std::max(hi,v);}
    uint64_t sum=0;for(auto &v:small){if(hi>lo)v=uint8_t((unsigned(v)-lo)*255/(hi-lo));sum+=v;}int mean=int((sum+small.size()/2)/small.size());
    std::vector<int> row(sw+2),next(sw+2);for(unsigned y=0;y<sh;++y){for(unsigned x=0;x<sw;++x){auto &v=small[size_t(y)*sw+x];int l=std::clamp(mean+(int(v)-mean)*contrast/100,0,255);int a=std::clamp(l+row[x+1]/16,0,255),q=a>=128?255:0,e=a-q;v=uint8_t(q);row[x+2]+=7*e;next[x]+=3*e;next[x+1]+=5*e;next[x+2]+=e;}row.swap(next);std::fill(next.begin(),next.end(),0);}
    for(unsigned y=0;y<h;++y){for(unsigned x=0;x<w;++x)Y[size_t(y)*w+x]=small[size_t(y*sh/h)*sw+x*sw/w];}
    std::fill_n(Y+n,n/2,128);
}
inline void reference_new_look(Owned &im,unsigned id){
    if(id==23){reference_dither_mono(im,512,342,110);return;}
    unsigned w=im.w,h=im.h;size_t n=size_t(w)*h;auto *Y=im.bytes.data(),*U=Y+n,*V=U+n/4;
    if(id==26){ // CINEMA: dedicated LUT path, identical to original YUV math.
        std::array<uint8_t,256> luma{},ucold{},uwarm{},vcold{},vwarm{};
        for(int i=0;i<256;++i){
            luma[i]=sat((i-128)*11/10+128);
            ucold[i]=sat(i+15);uwarm[i]=sat(i-10);
            vcold[i]=sat(i-12);vwarm[i]=sat(i+15);
        }
        for(unsigned y=0;y<h;y+=2){
            auto *a=Y+size_t(y)*w,*b=a+w;
            auto *u=U+size_t(y/2)*(w/2),*v=V+size_t(y/2)*(w/2);
            for(unsigned x=0;x<w;x+=2){
                auto l=luma[a[x]];a[x]=l;a[x+1]=luma[a[x+1]];
                b[x]=luma[b[x]];b[x+1]=luma[b[x+1]];
                unsigned c=x/2;
                if(l<128){u[c]=ucold[u[c]];v[c]=vcold[v[c]];}
                else{u[c]=uwarm[u[c]];v[c]=vwarm[v[c]];}
            }
        }
        return;
    }
    if(id==18){for(size_t i=0;i<n;++i)Y[i]=sat((int(Y[i])-128)*3/2+128);std::fill_n(U,n/2,128);return;}
    // Precomputed brightness palettes for explicitly simulated effects.
    if(id==19||id==21||id==22||id==24){std::array<YCC,256> lut{};constexpr std::array<RGB,6> heat{{{0,0,35},{40,0,160},{190,0,120},{245,50,0},{255,205,0},{255,255,245}}};for(unsigned i=0;i<256;++i){RGB p{};switch(id){case 19:p={sat(int(i)*9/10-25),sat(int(i)*4/5+12),sat(int(i)*3/5+65)};break;case 21:p=heat[std::min(5u,i/43)];break;case 22:p={uint8_t(i),uint8_t(i*55/100),uint8_t(i/4)};break;default:p={uint8_t(i),uint8_t(i*72/100),uint8_t(i/10)};}lut[i]=ycc(p);}for(unsigned y=0;y<h;y+=2)for(unsigned x=0;x<w;x+=2){size_t a=size_t(y)*w+x,b=a+w,c=size_t(y/2)*(w/2)+x/2;auto p=lut[Y[a]],q=lut[Y[a+1]],r=lut[Y[b]],t=lut[Y[b+1]];Y[a]=p.y;Y[a+1]=q.y;Y[b]=r.y;Y[b+1]=t.y;U[c]=(unsigned(p.u)+q.u+r.u+t.u)/4;V[c]=(unsigned(p.v)+q.v+r.v+t.v)/4;}return;}
    for(unsigned y=0;y<h;y+=2)for(unsigned x=0;x<w;x+=2){size_t c=size_t(y/2)*(w/2)+x/2;int u=U[c]-128,v=V[c]-128;for(unsigned j=0;j<2;++j)for(unsigned k=0;k<2;++k){size_t i=size_t(y+j)*w+x+k;int l=Y[i];switch(id){case 16:l=20+l*215/255;break;case 17:l=sat(l+std::max(0,-v)/2);break;case 20:l=15+l*220/255+int((i*17+31)%13)-6;break;case 25:{int edge=x+k+1<w?std::abs(l-int(Y[i+1])):0;l=edge>36?15:(l/48)*48+12;break;}case 26:l=sat((l-128)*11/10+128);break;case 27:l=std::clamp((l+int(((x+k)%2+2*((y+j)%2))*3))/8*8,0,255);break;}Y[i]=sat(l);}switch(id){case 16:u=u*4/5-5;v=v*4/5+7;break;case 17:v=-v+std::max(0,-u);u=u/2+15;break;case 20:u=u*3/4-7;v=v*3/4+9;break;case 25:u=u*3/2;v=v*3/2;break;case 26:{int l=Y[size_t(y)*w+x];u+=l<128?15:-10;v+=l<128?-12:15;break;}case 27:u=u/8*8;v=v/8*8;break;}U[c]=sat(128+u);V[c]=sat(128+v);}
}
}
