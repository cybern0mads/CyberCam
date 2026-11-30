#include "core.hpp"
#include <cstdio>
#include <csetjmp>
#include <jpeglib.h>
#include <unistd.h>
#include <filesystem>
namespace cc {
struct JpegError { jpeg_error_mgr base; jmp_buf jump; char message[JMSG_LENGTH_MAX]; };
static void on_error(j_common_ptr c){auto *e=reinterpret_cast<JpegError*>(c->err);(*c->err->format_message)(c,e->message);longjmp(e->jump,1);}
// POD only across setjmp. Allocate C++ containers before entering this function.
static int encode(FILE *out,const Yuv &f,bool rotate,unsigned quality,uint8_t *row,char *error){
    jpeg_compress_struct c{}; JpegError e{};c.err=jpeg_std_error(&e.base);e.base.error_exit=on_error;
    if(setjmp(e.jump)){jpeg_destroy_compress(&c);std::snprintf(error,JMSG_LENGTH_MAX,"%s",e.message);return -1;}
    jpeg_create_compress(&c);jpeg_stdio_dest(&c,out);c.image_width=f.w;c.image_height=f.h;c.input_components=3;c.in_color_space=JCS_RGB;jpeg_set_defaults(&c);jpeg_set_quality(&c,int(std::clamp(quality,1u,100u)),TRUE);jpeg_start_compress(&c,TRUE);
    while(c.next_scanline<c.image_height){unsigned y=c.next_scanline;for(unsigned x=0;x<f.w;++x){auto p=rgb(f,rotate?f.w-1-x:x,rotate?f.h-1-y:y);row[3*x]=p.r;row[3*x+1]=p.g;row[3*x+2]=p.b;}JSAMPROW rows[]={row};jpeg_write_scanlines(&c,rows,1);}
    jpeg_finish_compress(&c);jpeg_destroy_compress(&c);return 0;
}
void write_jpeg(const Owned &image,const std::string &path,bool rotate,unsigned quality){
    auto f=image.view();check(f);std::vector<uint8_t> row(size_t(f.w)*3);char error[JMSG_LENGTH_MAX]{};
    std::string tmp=path+".partial.XXXXXX";int fd=mkstemp(tmp.data());if(fd<0)throw std::runtime_error("mkstemp failed");FILE *out=fdopen(fd,"wb");if(!out){close(fd);unlink(tmp.c_str());throw std::runtime_error("fdopen failed");}
    int rc=encode(out,f,rotate,quality,row.data(),error);int end=fclose(out);if(rc||end){unlink(tmp.c_str());throw std::runtime_error(rc?error:"JPEG close failed");}
    // Never overwrite existing photos; publish only fully written images.
    if(link(tmp.c_str(),path.c_str())<0){unlink(tmp.c_str());throw std::runtime_error("JPEG publish failed (file exists or filesystem does not support hard links)");}unlink(tmp.c_str());
}
}
