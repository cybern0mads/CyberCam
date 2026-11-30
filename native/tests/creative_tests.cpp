#include "creative.hpp"
#include "video_core.hpp"
#include "baseline_filters.hpp"
#include <iostream>
#include <thread>
static unsigned checks=0;static void require(bool b){++checks;if(!b)throw std::runtime_error("check "+std::to_string(checks));}
static void wait_picture(cc::Gallery &g){for(unsigned i=0;i<500&&!g.valid;++i){g.tick();std::this_thread::sleep_for(std::chrono::milliseconds(10));}require(g.valid);}
int main(int argc,char**argv){using namespace cc;
    for(auto k:{KEY_LEFT,KEY_UP,KEY_A,KEY_4})require(gallery_key(k)==GalleryKey::Previous);
    for(auto k:{KEY_RIGHT,KEY_DOWN,KEY_D,KEY_6})require(gallery_key(k)==GalleryKey::Next);
    for(auto k:{KEY_5,KEY_ENTER})require(gallery_key(k)==GalleryKey::Play);
    for(auto k:{KEY_ESC,KEY_0,KEY_G})require(gallery_key(k)==GalleryKey::Back);
    require(gallery_key(KEY_X)==GalleryKey::Delete);require(gallery_key(KEY_9)==GalleryKey::None);
    {Gallery empty(320,130,{});Canvas c(320,170);empty.action(gallery_key(KEY_6));empty.action(gallery_key(KEY_4));empty.action(gallery_key(KEY_X));require(!empty.confirm&&empty.files.empty());empty.draw(c);auto idle=c.pixels;empty.status="READY";empty.draw(c);require(std::equal(idle.begin()+153*320,idle.end(),c.pixels.begin()+153*320));for(unsigned i=0;i<4;++i)require(c.pixels[154*320+3+i*79]==color(27,36,49));}
    for(auto dims:{std::pair{2u,2u},std::pair{34u,26u},std::pair{640u,480u},std::pair{1640u,1232u}}){Owned im(dims.first,dims.second);for(size_t i=0;i<im.bytes.size();++i)im.bytes[i]=uint8_t((i*37+i/7)%256);for(unsigned id=0;id<16;++id){auto a=im,b=im;apply_filter(a,id);baseline::old_apply_filter(b,id);require(a.bytes==b.bytes);}}
    for(unsigned k:{219u,224u})for(unsigned i=0;i<256;++i){unsigned t=i*k+128;require(((t+(t>>8))>>8)==(i*k+127)/255);}
    char tmp[]="/tmp/ccn-test-XXXXXX";if(!mkdtemp(tmp))throw std::runtime_error("mkdtemp");fs::path root(tmp);
    try{Owned im(640,480);for(size_t i=0;i<im.bytes.size();++i)im.bytes[i]=uint8_t((i*7+i/17)%256);Creative gif(root,7,true);for(unsigned i=0;i<4;++i){std::fill_n(im.bytes.data(),size_t(im.w)*im.h,uint8_t(30+i*50));gif.add(im.view());}require(gif.count==4);require(fs::file_size(gif.raw)==4*gif.frame_bytes());
        if(argc>1){auto g=gif.finish();require(fs::is_regular_file(g));require(!fs::exists(gif.dir));auto p=root/"legacy-video.mp4";auto j=root/"photo.jpg";write_jpeg(im,j.string(),false,90);std::vector<std::string> args={"ffmpeg","-nostdin","-v","error","-f","lavfi","-i","testsrc2=size=640x480:rate=10","-t","0.6","-pix_fmt","yuv420p","-c:v",std::string_view(argv[1])=="hardware"?"h264_v4l2m2m":"libx264","-threads","1"};if(std::string_view(argv[1])=="hardware")args.insert(args.end(),{"-num_output_buffers","4","-num_capture_buffers","8"});args.push_back(p.string());require(wait_media(spawn_media(args))==0);
            for(auto f:{p,g,j})require(wait_media(spawn_media({"ffmpeg","-v","error","-xerror","-i",f.string(),"-f","null","-"}))==0);
            auto list=gallery_files({root});require(list.size()==3);Gallery gallery(320,130,list);Canvas c(320,170);for(unsigned i=0;i<3;++i){gallery.index=i;gallery.load();wait_picture(gallery);gallery.draw(c);if(gallery.files[i].extension()!=".jpg"){gallery.action(gallery_key(KEY_5));wait_picture(gallery);gallery.action(gallery_key(KEY_5));require(!gallery.playing);gallery.action(gallery_key(KEY_ENTER));require(gallery.playing);}gallery.close_reader();}gallery.index=0;gallery.load();gallery.action(gallery_key(KEY_4));require(gallery.index==2);wait_picture(gallery);gallery.action(gallery_key(KEY_D));require(gallery.index==0);wait_picture(gallery);gallery.action(gallery_key(KEY_6));require(gallery.index==1);wait_picture(gallery);gallery.action(gallery_key(KEY_X));require(gallery.confirm&&gallery.files.size()==3);gallery.action(gallery_key(KEY_A));require(!gallery.confirm&&gallery.index==0&&gallery.files.size()==3);gallery.action(gallery_key(KEY_X));gallery.action(gallery_key(KEY_X));require(gallery.files.size()==2);
        }else{gif.discard();require(!fs::exists(gif.dir));}fs::remove_all(root);
    }catch(...){fs::remove_all(root);throw;}std::cout<<checks<<" GIF, gallery and filter equivalence checks passed\n";
}
