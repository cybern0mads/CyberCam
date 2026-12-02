#pragma once
#include "async_writer.hpp"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
}
#include <cstring>
#include <memory>
#include <limits>
#include <string>
namespace cc {
inline void packet_check(int r,const char *what){if(r<0){char msg[AV_ERROR_MAX_STRING_SIZE]{};av_strerror(r,msg,sizeof(msg));throw std::runtime_error(std::string(what)+": "+msg);}}
struct PacketDeleter {void operator()(AVPacket *p)const noexcept{av_packet_free(&p);}};
using PacketPtr=std::unique_ptr<AVPacket,PacketDeleter>;
// Deep copy compressed packets: retaining hardware AVBufferRefs could pin V4L2
// capture buffers and starve the encoder during an SD stall.
class PacketWriter {
    AsyncWriter<PacketPtr> writer_;
public:
    static constexpr size_t max_bytes=4*1024*1024,max_packets=512;
    explicit PacketWriter(AVFormatContext *fmt):writer_(max_bytes,max_packets,[fmt](PacketPtr &p){packet_check(av_interleaved_write_frame(fmt,p.get()),"write MP4 packet (async)");}){}
    void submit(const AVPacket *source){
        if(source->size<0)throw std::runtime_error("negative packet size");
        size_t bytes=size_t(source->size)+sizeof(AVPacket)+AV_INPUT_BUFFER_PADDING_SIZE;
        if(bytes>max_bytes)throw std::runtime_error("MP4 packet too large");
        for(int i=0;i<source->side_data_elems;++i){auto n=source->side_data[i].size;if(n>max_bytes-bytes||sizeof(AVPacketSideData)>max_bytes-bytes-n)throw std::runtime_error("MP4 side data too large");bytes+=n+sizeof(AVPacketSideData);}
        PacketPtr copy(av_packet_alloc());if(!copy)throw std::bad_alloc();
        packet_check(av_new_packet(copy.get(),source->size),"allocate compressed packet");
        if(source->size)std::memcpy(copy->data,source->data,size_t(source->size));
        packet_check(av_packet_copy_props(copy.get(),source),"copy packet properties");
        // Never retain an encoder-owned opaque reference in the asynchronous queue.
        av_buffer_unref(&copy->opaque_ref);copy->opaque=nullptr;
        writer_.submit(std::move(copy),bytes);
    }
    auto finish(){return writer_.finish();}
};
}
