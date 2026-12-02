#include "native_audio.hpp"
#include "packet_writer.hpp"
#include "creative.hpp"
#include <filesystem>
#include <iostream>
static void expect(bool b,const char* why){if(!b)throw std::runtime_error(why);}
// Software-only test of the production AAC encoder, interleaved with a pre-encoded video.
// Does not open ALSA or require the physical video encoder.
struct SyntheticMic {std::atomic<int64_t> first_us{0};cc::AudioQueue q;int64_t available_end(){return q.available_end();}size_t read_at(int64_t start,int16_t *out,size_t n){return q.read_at(start,out,n);}};
int main(){using namespace cc;char tmp[]="/tmp/ccn-native-audio-XXXXXX";if(!mkdtemp(tmp))throw std::runtime_error("mkdtemp");fs::path root(tmp);AVFormatContext *in=nullptr,*out=nullptr;AVPacket *p=nullptr;
    auto cleanup=[&]{av_packet_free(&p);avformat_close_input(&in);if(out){if(out->pb)avio_closep(&out->pb);avformat_free_context(out);out=nullptr;}fs::remove_all(root);};
    try{auto src=root/"source.mp4",dest=root/"muxed.mp4";expect(wait_media(spawn_media({"ffmpeg","-nostdin","-v","error","-f","lavfi","-i","testsrc2=size=160x120:rate=10","-t","1.0","-c:v","libx264","-threads","1","-bf","0",src.string()}))==0,"generate video");
        audio_check(avformat_open_input(&in,src.c_str(),nullptr,nullptr),"open source");audio_check(avformat_find_stream_info(in,nullptr),"read info");audio_check(avformat_alloc_output_context2(&out,nullptr,"mp4",dest.c_str()),"create mux");expect(out,"output context");auto *v=avformat_new_stream(out,nullptr);expect(v,"video stream");audio_check(avcodec_parameters_copy(v->codecpar,in->streams[0]->codecpar),"video parameters");v->time_base=in->streams[0]->time_base;v->codecpar->codec_tag=0;
        {NativeAAC aac(out,1,99,true);audio_check(avio_open(&out->pb,dest.c_str(),AVIO_FLAG_WRITE),"open output");audio_check(avformat_write_header(out,nullptr),"header");const auto video_tb=v->time_base;const auto video_index=v->index;std::unique_ptr<PacketWriter> writer;aac.set_packet_sink([&](const AVPacket *pkt){writer->submit(pkt);});writer=std::make_unique<PacketWriter>(out);p=av_packet_alloc();expect(p,"packet");SyntheticMic mic;std::vector<int16_t> pcm(48000);for(unsigned i=0;i<pcm.size();++i)pcm[i]=int16_t(2000*std::sin(2*3.141592653589793*440*i/48000.));expect(mic.q.push(0,pcm.data(),pcm.size())==0,"synthetic PCM queued");
        unsigned video_packets=0;while(av_read_frame(in,p)>=0){if(p->stream_index==0){int64_t target=av_rescale_q(p->pts,in->streams[0]->time_base,{1,48000});auto before=aac.samples;aac.drain(mic,0,target,false);expect(aac.samples-before<=int64_t(live_audio_block_limit*aac.frame_size()),"bounded live drain");av_packet_rescale_ts(p,in->streams[0]->time_base,video_tb);p->stream_index=video_index;writer->submit(p);++video_packets;}av_packet_unref(p);}
        aac.drain(mic,0,48000,true);aac.flush();expect(aac.samples==48000&&aac.packets>0&&aac.missing==0&&aac.live_blocks_max==live_audio_block_limit,"exact AAC tail / no sample loss / live limit");auto writer_stats=writer->finish();expect(video_packets>0&&writer_stats.written==video_packets+aac.packets,"all async AAC/H264 packets written");audio_check(av_write_trailer(out),"trailer");audio_check(avio_closep(&out->pb),"close");}
        expect(media_has_audio(dest),"audio stream exists");expect(wait_media(spawn_media({"ffmpeg","-v","error","-xerror","-i",dest.string(),"-f","null","-"}))==0,"decode both streams");
        AVFormatContext *check=nullptr;audio_check(avformat_open_input(&check,dest.c_str(),nullptr,nullptr),"open result");int rc=avformat_find_stream_info(check,nullptr);bool ok=rc>=0&&check->nb_streams==2&&check->streams[1]->codecpar->codec_id==AV_CODEC_ID_AAC&&check->streams[1]->codecpar->sample_rate==48000&&check->streams[1]->codecpar->ch_layout.nb_channels==1;avformat_close_input(&check);expect(ok,"native AAC metadata");cleanup();std::cout<<"Async Native AAC + H264 interleaving and decode passed\n";
    }catch(...){cleanup();throw;}
}
