#pragma once
#include "core.hpp"
#include "photo_tools.hpp"
#include <array>
#include <cstdlib>
#include <filesystem>
namespace cc {
inline constexpr std::array<std::string_view,28> filter_names{"NORMAL","MONO","GBOY","GREEN","4TONE","PIXEL","HICON","GAMEBOY+","VHS1998","CYBERVISION","FILM1999","VIRTUALRED","C64RETRO","NEONEDGE","PIXELDREAM","CYBERGLITCH","PORTRA400","INFRARED","NOIR","CYANOTYPE","DISPOSABLE90","THERMAL","MARS","MAC1984","AMBER CRT","COMIC","CINEMA","PS1 RETRO"};
inline unsigned filter_id(std::string_view s){for(unsigned i=0;i<filter_names.size();++i)if(filter_names[i]==s)return i;return 0;}
// Preserve historical IDs and names for old media and reference tests.
inline constexpr bool selectable_filter(unsigned id){return id<filter_names.size()&&id!=4&&id!=5;}
inline constexpr unsigned selectable_filter_count=26;
inline bool selectable_filter_name(std::string_view name){return name=="NORMAL"||(filter_id(name)!=0&&selectable_filter(filter_id(name)));}
inline unsigned active_filter_id(std::string_view name){auto id=filter_id(name);return selectable_filter(id)?id:0;}
inline unsigned cycle_filter(unsigned id,bool backwards=false){if(!selectable_filter(id))id=0;do{id=backwards?(id+filter_names.size()-1)%filter_names.size():(id+1)%filter_names.size();}while(!selectable_filter(id));return id;}
inline uint8_t sat(int x){return uint8_t(std::clamp(x,0,255));}
struct YCC {uint8_t y,u,v;};
inline YCC ycc(RGB c){return {sat((77*c.r+150*c.g+29*c.b+128)/256),sat(128+(-43*c.r-85*c.g+128*c.b)/256),sat(128+(128*c.r-107*c.g-21*c.b)/256)};}
inline constexpr std::array<RGB,4> green{{{15,56,15},{48,98,48},{139,172,15},{155,188,15}}},gameboy{{{12,31,27},{56,96,66},{142,177,107},{220,242,174}}};
inline constexpr std::array<RGB,6> cyber{{{5,12,27},{0,65,100},{0,215,230},{112,62,217},{243,74,184},{248,232,150}}};
inline constexpr std::array<RGB,16> c64{{{0,0,0},{255,255,255},{136,0,0},{170,255,238},{204,68,204},{0,204,85},{0,0,170},{238,238,119},{221,136,85},{102,68,0},{255,119,119},{51,51,51},{119,119,119},{170,255,102},{0,136,255},{187,187,187}}};
inline RGB from_ycc(int y,int u,int v){u-=128;v-=128;return {sat(y+359*v/256),sat(y-(88*u+183*v)/256),sat(y+454*u/256)};}
// Bounded monochrome error diffusion. Box downsample, autocontrast, mean-centered
// contrast, Floyd-Steinberg, then nearest-neighbor enlargement, as in Python GBOY.
inline void dither_mono(Owned &im,unsigned maxw,unsigned maxh,int contrast){
    unsigned w=im.w,h=im.h,sw=std::min(w,maxw),sh=std::min(h,maxh);size_t n=size_t(w)*h;
    auto *Y=im.bytes.data();std::vector<uint8_t> small(size_t(sw)*sh);unsigned lo=255,hi=0;
    std::vector<unsigned> xs(sw+1),ys(sh+1),expand(w);for(unsigned x=0;x<=sw;++x)xs[x]=x*w/sw;for(unsigned y=0;y<=sh;++y)ys[y]=y*h/sh;for(unsigned x=0;x<w;++x)expand[x]=x*sw/w;
    for(unsigned y=0;y<sh;++y)for(unsigned x=0;x<sw;++x){unsigned sum=0;const unsigned count=(xs[x+1]-xs[x])*(ys[y+1]-ys[y]);for(unsigned j=ys[y];j<ys[y+1];++j){auto *src=Y+size_t(j)*w;for(unsigned i=xs[x];i<xs[x+1];++i)sum+=src[i];}unsigned v=(sum+count/2)/count;small[size_t(y)*sw+x]=v;lo=std::min(lo,v);hi=std::max(hi,v);}
    uint64_t sum=0;for(auto &v:small){if(hi>lo)v=uint8_t((unsigned(v)-lo)*255/(hi-lo));sum+=v;}int mean=int((sum+small.size()/2)/small.size());
    std::vector<int> row(sw+2),next(sw+2);for(unsigned y=0;y<sh;++y){for(unsigned x=0;x<sw;++x){auto &v=small[size_t(y)*sw+x];int l=std::clamp(mean+(int(v)-mean)*contrast/100,0,255);int a=std::clamp(l+row[x+1]/16,0,255),q=a>=128?255:0,e=a-q;v=uint8_t(q);row[x+2]+=7*e;next[x]+=3*e;next[x+1]+=5*e;next[x+2]+=e;}row.swap(next);std::fill(next.begin(),next.end(),0);}
    unsigned previous=sh;for(unsigned y=0;y<h;++y){unsigned row_index=y*sh/h;auto *dest=Y+size_t(y)*w;if(row_index==previous){std::memcpy(dest,dest-w,w);}else{auto *src=small.data()+size_t(row_index)*sw;for(unsigned x=0;x<w;++x)dest[x]=src[expand[x]];}previous=row_index;}
    std::fill_n(Y+n,n/2,128);
}
// Legacy v0.5.2/v0.5.3 GBOY: BOX reduction, autocontrast, 1.35x
// mean-centered contrast, Pillow-style 1-bit Floyd-Steinberg and nearest upscale.
// Work on native luma rather than allocating an entire RGB still image.
inline void gboy_classic(Owned &im,unsigned maxw=820,unsigned maxh=616){
    unsigned w=im.w,h=im.h,sw=std::min(w,maxw),sh=std::min(h,maxh);size_t n=size_t(w)*h;auto *Y=im.bytes.data();
    std::vector<unsigned> xs(sw+1),ys(sh+1);for(unsigned x=0;x<=sw;++x)xs[x]=(x*w+sw/2)/sw;for(unsigned y=0;y<=sh;++y)ys[y]=(y*h+sh/2)/sh;
    std::vector<uint8_t> small(size_t(sw)*sh);unsigned lo=255,hi=0;
    std::vector<unsigned> sums(sw);
    for(unsigned y=0;y<sh;++y){std::fill(sums.begin(),sums.end(),0);for(unsigned j=ys[y];j<ys[y+1];++j){auto *r=Y+size_t(j)*w;for(unsigned x=0;x<sw;++x){unsigned count=xs[x+1]-xs[x],sum=0;for(unsigned k=xs[x];k<xs[x+1];++k)sum+=r[k];sums[x]+=(sum+count/2)/count;}}unsigned rows=ys[y+1]-ys[y];for(unsigned x=0;x<sw;++x){unsigned v=(sums[x]+rows/2)/rows;small[size_t(y)*sw+x]=uint8_t(v);lo=std::min(lo,v);hi=std::max(hi,v);}}
    uint64_t total=0;std::array<uint8_t,256> lut{};for(unsigned i=0;i<256;++i)lut[i]=hi>lo?sat(int(i*(255.0/(hi-lo))-lo*(255.0/(hi-lo)))):uint8_t(i);
    for(auto &v:small){v=lut[v];total+=v;}int mean=int((total+small.size()/2)/small.size());
    for(unsigned i=0;i<256;++i)lut[i]=sat(int(mean+(int(i)-mean)*1.35));
    std::vector<int> row(sw+2),next(sw+2);for(unsigned y=0;y<sh;++y){for(unsigned x=0;x<sw;++x){auto &v=small[size_t(y)*sw+x];int a=std::clamp(int(lut[v])+row[x+1]/16,0,255),q=a>128?255:0,e=a-q;v=uint8_t(q);row[x+2]+=7*e;next[x]+=3*e;next[x+1]+=5*e;next[x+2]+=e;}row.swap(next);std::fill(next.begin(),next.end(),0);}
    std::vector<unsigned> expand(w);double dx=double(sw)/w,dy=double(sh)/h,fx=dx*0.5,fy=dy*0.5;for(unsigned x=0;x<w;++x,fx+=dx)expand[x]=std::min(sw-1,unsigned(fx));
    unsigned previous=sh;for(unsigned y=0;y<h;++y,fy+=dy){unsigned sy=std::min(sh-1,unsigned(fy));auto *dst=Y+size_t(y)*w;if(sy==previous)std::memcpy(dst,dst-w,w);else for(unsigned x=0;x<w;++x)dst[x]=small[size_t(sy)*sw+expand[x]];previous=sy;}
    std::fill_n(Y+n,n/2,128);
}
// Compile-time dispatch removes the per-pixel runtime filter selection.
template<unsigned id> inline void generic_new_look(Owned &im){
    unsigned w=im.w,h=im.h;size_t n=size_t(w)*h;auto *Y=im.bytes.data(),*U=Y+n,*V=U+n/4;
    for(unsigned y=0;y<h;y+=2)for(unsigned x=0;x<w;x+=2){size_t c=size_t(y/2)*(w/2)+x/2;int u=U[c]-128,v=V[c]-128;for(unsigned j=0;j<2;++j)for(unsigned k=0;k<2;++k){size_t i=size_t(y+j)*w+x+k;int l=Y[i];switch(id){case 16:l=20+l*215/255;break;case 17:l=sat(l+std::max(0,-v)/2);break;case 20:l=15+l*220/255+int((i*17+31)%13)-6;break;case 25:{int edge=x+k+1<w?std::abs(l-int(Y[i+1])):0;l=edge>36?15:(l/48)*48+12;break;}case 26:l=sat((l-128)*11/10+128);break;case 27:l=std::clamp((l+int(((x+k)%2+2*((y+j)%2))*3))/8*8,0,255);break;}Y[i]=sat(l);}switch(id){case 16:u=u*4/5-5;v=v*4/5+7;break;case 17:v=-v+std::max(0,-u);u=u/2+15;break;case 20:u=u*3/4-7;v=v*3/4+9;break;case 25:u=u*3/2;v=v*3/2;break;case 26:{int l=Y[size_t(y)*w+x];u+=l<128?15:-10;v+=l<128?-12:15;break;}case 27:u=u/8*8;v=v/8*8;break;}U[c]=sat(128+u);V[c]=sat(128+v);}
}
inline void new_look(Owned &im,unsigned id){
    if(id==23){dither_mono(im,512,342,110);return;}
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
    if(id==25){ // COMIC: separate independent rows and chroma planes.
        std::array<uint8_t,256> tone{},chroma{};for(int i=0;i<256;++i){tone[i]=sat((i/48)*48+12);chroma[i]=sat(128+(i-128)*3/2);}
        for(unsigned y=0;y<h;++y){auto *r=Y+size_t(y)*w;for(unsigned x=0;x+1<w;++x){int l=r[x];r[x]=std::abs(l-int(r[x+1]))>36?15:tone[l];}r[w-1]=tone[r[w-1]];}for(size_t i=0;i<n/2;++i)U[i]=chroma[U[i]];return;
    }
    if(id==16||id==20){ // Film looks: independent planes, no per-block dispatch.
        std::array<uint8_t,256> lut{},ulut{},vlut{};for(int i=0;i<256;++i){lut[i]=sat(20+i*215/255);ulut[i]=sat(128+(i-128)*(id==16?4:3)/(id==16?5:4)-(id==16?5:7));vlut[i]=sat(128+(i-128)*(id==16?4:3)/(id==16?5:4)+(id==16?7:9));}
        if(id==16){for(size_t i=0;i<n;++i)Y[i]=lut[Y[i]];}else{for(size_t i=0;i<n;++i)Y[i]=sat(15+int(Y[i])*220/255+int((i*17+31)%13)-6);}
        for(size_t i=0;i<n/4;++i){U[i]=ulut[U[i]];V[i]=vlut[V[i]];}return;
    }
    if(id==18){for(size_t i=0;i<n;++i)Y[i]=sat((int(Y[i])-128)*3/2+128);std::fill_n(U,n/2,128);return;}
    // Precomputed brightness palettes for explicitly simulated effects.
    if(id==19||id==21||id==22||id==24){std::array<YCC,256> lut{};constexpr std::array<RGB,6> heat{{{0,0,35},{40,0,160},{190,0,120},{245,50,0},{255,205,0},{255,255,245}}};for(unsigned i=0;i<256;++i){RGB p{};switch(id){case 19:p={sat(int(i)*9/10-25),sat(int(i)*4/5+12),sat(int(i)*3/5+65)};break;case 21:p=heat[std::min(5u,i/43)];break;case 22:p={uint8_t(i),uint8_t(i*55/100),uint8_t(i/4)};break;default:p={uint8_t(i),uint8_t(i*72/100),uint8_t(i/10)};}lut[i]=ycc(p);}for(unsigned y=0;y<h;y+=2)for(unsigned x=0;x<w;x+=2){size_t a=size_t(y)*w+x,b=a+w,c=size_t(y/2)*(w/2)+x/2;auto p=lut[Y[a]],q=lut[Y[a+1]],r=lut[Y[b]],t=lut[Y[b+1]];Y[a]=p.y;Y[a+1]=q.y;Y[b]=r.y;Y[b+1]=t.y;U[c]=(unsigned(p.u)+q.u+r.u+t.u)/4;V[c]=(unsigned(p.v)+q.v+r.v+t.v)/4;}return;}
    switch(id){case 17:generic_new_look<17>(im);break;case 27:generic_new_look<27>(im);break;default:break;}
}
// Native approximations of the old RGB looks. Bounded in-place YUV420, no full RGB image.
inline void apply_filter(Owned &im,unsigned id){
    if(!id||id>=filter_names.size())return;
    if(id>=16){new_look(im,id);return;}
    if(id==2){gboy_classic(im);return;}
    unsigned w=im.w,h=im.h;size_t n=size_t(w)*h;auto *Y=im.bytes.data(),*U=Y+n,*V=U+n/4;
    if(id==1||id==4||id==6){if(id!=1){std::array<uint8_t,256> lut{};for(unsigned i=0;i<256;++i)lut[i]=id==4?uint8_t((i/64)*85):sat((int(i)-128)*2+128);for(size_t i=0;i<n;++i)Y[i]=lut[Y[i]];}std::fill_n(U,n/2,128);return;}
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
inline void apply_strength(Owned &im,unsigned id,unsigned strength=100){if(!id||!strength)return;if(strength>=100){apply_filter(im,id);return;}auto original=im.bytes;apply_filter(im,id);for(size_t i=0;i<im.bytes.size();++i)im.bytes[i]=uint8_t((unsigned(im.bytes[i])*strength+unsigned(original[i])*(100-strength)+50)/100);}
inline Owned preview_filter(const Yuv &f,unsigned w,unsigned h,unsigned id,unsigned strength=100){check(f);w=std::max(2u,w&~1u);h=std::max(2u,h&~1u);if(w==f.w&&h==f.h){Owned out(f);apply_strength(out,id,strength);return out;}Owned out(w,h);auto *dst=out.bytes.data();for(auto p:{f.y,f.u,f.v}){bool l=dst==out.bytes.data();unsigned dw=l?w:w/2,dh=l?h:h/2,sw=l?f.w:f.w/2,sh=l?f.h:f.h/2;for(unsigned y=0;y<dh;++y)for(unsigned x=0;x<dw;++x)*dst++=p.data[size_t(y*sh/dh)*p.stride+x*sw/dw];}apply_strength(out,id,strength);return out;}
inline std::filesystem::path save_photo(Owned &im,const std::filesystem::path &name,bool rotate,unsigned quality,unsigned filter,bool original,unsigned strength,bool stamp=false){if(filter&&original){auto path=name.parent_path()/(name.stem().string()+"_NORMAL.jpg");write_jpeg(im,path.string(),rotate,quality);}apply_strength(im,filter,strength);if(stamp)date_stamp(im,rotate,local_stamp());auto out=name;if(filter){std::string suffix(filter_names.at(filter));std::replace(suffix.begin(),suffix.end(),' ','_');out=name.parent_path()/(name.stem().string()+"_"+suffix+".jpg");}write_jpeg(im,out.string(),rotate,quality);return out;}
}
