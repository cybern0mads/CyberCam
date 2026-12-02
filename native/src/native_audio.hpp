#pragma once
#include "audio_dsp.hpp"
#include "audio_queue.hpp"
#include "recording_config.hpp"
#include <sys/resource.h>
#include <alsa/asoundlib.h>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/channel_layout.h>
}
#include <atomic>
#include <cerrno>
#include <string>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <functional>
#include <utility>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>
namespace cc {
inline int64_t native_clock_us(){return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline void audio_check(int n,const char *where){if(n<0){char b[AV_ERROR_MAX_STRING_SIZE]{};av_strerror(n,b,sizeof(b));throw std::runtime_error(std::string(where)+": "+b);}}
inline void alsa_check(int n,const char *where){if(n<0)throw std::runtime_error(std::string(where)+": "+snd_strerror(n));}
// A bounded FIFO of sample-indexed PCM blocks. Capture thread never touches FFmpeg.
class NativeMic {
    snd_pcm_t *pcm_=nullptr;std::thread worker_;AudioQueue queue_;
    std::atomic<bool> stop_{false};
    unsigned requested_ms_=0;
    void configure(unsigned ms){
        if(ms==120){alsa_check(snd_pcm_set_params(pcm_,SND_PCM_FORMAT_S16_LE,SND_PCM_ACCESS_RW_INTERLEAVED,1,48000,1,120000),"configure legacy capture");return;}
        snd_pcm_hw_params_t *hw;snd_pcm_hw_params_alloca(&hw);
        alsa_check(snd_pcm_hw_params_any(pcm_,hw),"capture hw params");
        alsa_check(snd_pcm_hw_params_set_rate_resample(pcm_,hw,1),"capture resample");
        alsa_check(snd_pcm_hw_params_set_access(pcm_,hw,SND_PCM_ACCESS_RW_INTERLEAVED),"capture access");
        alsa_check(snd_pcm_hw_params_set_format(pcm_,hw,SND_PCM_FORMAT_S16_LE),"capture format");
        alsa_check(snd_pcm_hw_params_set_channels(pcm_,hw,1),"capture channels");
        unsigned rate=48000;int dir=0;alsa_check(snd_pcm_hw_params_set_rate_near(pcm_,hw,&rate,&dir),"capture rate");if(rate!=48000)throw std::runtime_error("capture rate is not 48000");
        unsigned period=capture_period_us;dir=0;alsa_check(snd_pcm_hw_params_set_period_time_near(pcm_,hw,&period,&dir),"capture period");
        unsigned buffer=ms*1000;dir=0;alsa_check(snd_pcm_hw_params_set_buffer_time_near(pcm_,hw,&buffer,&dir),"capture buffer");
        alsa_check(snd_pcm_hw_params(pcm_,hw),"apply capture hw params");
        snd_pcm_uframes_t bf=0,pf=0;alsa_check(snd_pcm_get_params(pcm_,&bf,&pf),"negotiated capture params");
        if(!pf||bf<pf*2)throw std::runtime_error("invalid negotiated capture buffer");
        snd_pcm_sw_params_t *sw;snd_pcm_sw_params_alloca(&sw);
        alsa_check(snd_pcm_sw_params_current(pcm_,sw),"capture sw params");
        alsa_check(snd_pcm_sw_params_set_avail_min(pcm_,sw,pf),"capture avail min");
        alsa_check(snd_pcm_sw_params_set_start_threshold(pcm_,sw,1),"capture start threshold");
        alsa_check(snd_pcm_sw_params_set_stop_threshold(pcm_,sw,bf),"capture stop threshold");
        alsa_check(snd_pcm_sw_params(pcm_,sw),"apply capture sw params");
        alsa_check(snd_pcm_prepare(pcm_),"prepare capture");
    }
    void run()noexcept{try{
        const int requested=mic_nice_request();int priority_error=0;
        if(requested!=0&&setpriority(PRIO_PROCESS,0,requested)!=0)priority_error=errno;
        errno=0;int effective=getpriority(PRIO_PROCESS,0);int query_error=errno;
        std::cout<<(std::string("MIC_PRIORITY requested_nice=")+std::to_string(requested)+" effective_nice="+std::to_string(effective)+" set_errno="+std::to_string(priority_error)+" query_errno="+std::to_string(query_error)+"\n");
        auto last_read=native_clock_us();
        std::array<int16_t,480> buf{};int64_t next=0;bool discontinuity=false;
        while(!stop_){int r=snd_pcm_wait(pcm_,50);if(stop_)break;if(r==0)continue;
            if(r<0){if(r==-EINTR)continue;if(snd_pcm_recover(pcm_,r,1)<0)throw std::runtime_error(snd_strerror(r));if(snd_pcm_state(pcm_)==SND_PCM_STATE_PREPARED)alsa_check(snd_pcm_start(pcm_),"restart capture");++xruns;discontinuity=true;continue;}
            auto n=snd_pcm_readi(pcm_,buf.data(),buf.size());if(n==-EAGAIN||n==-EINTR)continue;
            if(n<0){if(snd_pcm_recover(pcm_,int(n),1)<0)throw std::runtime_error(snd_strerror(int(n)));if(snd_pcm_state(pcm_)==SND_PCM_STATE_PREPARED)alsa_check(snd_pcm_start(pcm_),"restart capture");++xruns;discontinuity=true;continue;}if(!n)continue;
            auto read_now=native_clock_us();read_gap_max_us=std::max(read_gap_max_us,read_now-last_read);last_read=read_now;
            // Capture timestamp estimate: subtract unread frames and this block from read-completion time.
            snd_pcm_sframes_t avail=0,delay=0;int ar=snd_pcm_avail_delay(pcm_,&avail,&delay);auto backlog=ar>=0?std::clamp<snd_pcm_sframes_t>(std::max(avail,delay),0,48000):0;
            backlog_max_frames=std::max(backlog_max_frames,int64_t(backlog));
            auto estimated=native_clock_us()-int64_t(n+backlog)*1000000/48000;
            if(first_us<0){first_us=estimated;next=0;}else if(discontinuity){next=std::max(next,audio_sample_index(estimated-first_us.load()));discontinuity=false;}
            dropped+=queue_.push(next,buf.data(),size_t(n));next+=n;received+=size_t(n);
            ready=true;
        }
    }catch(const std::exception &e){failed=true;std::cerr<<"MIC_CAPTURE_ERROR "<<e.what()<<"\n";}}
public:
    std::atomic<bool> ready{false},failed{false};std::atomic<int64_t> first_us{-1};std::atomic<size_t> received{0},dropped{0},xruns{0};
    int64_t read_gap_max_us=0,backlog_max_frames=0; // Read only after stop/join.
    NativeMic(){requested_ms_=capture_buffer_ms();const char *env=std::getenv("CCN_AUDIO_DEVICE");std::string dev=env&&*env?env:"plughw:CARD=ES8389Audio,DEV=0";
        int r=snd_pcm_open(&pcm_,dev.c_str(),SND_PCM_STREAM_CAPTURE,SND_PCM_NONBLOCK);
        if(r<0&&!(env&&*env)){dev="default";r=snd_pcm_open(&pcm_,dev.c_str(),SND_PCM_STREAM_CAPTURE,SND_PCM_NONBLOCK);}
        alsa_check(r,"open capture");try{try{configure(requested_ms_);}catch(const std::exception &e){if(requested_ms_==120)throw;std::cerr<<"MIC_BUFFER_FALLBACK "<<e.what()<<"; using 120 ms\n";snd_pcm_close(pcm_);pcm_=nullptr;alsa_check(snd_pcm_open(&pcm_,dev.c_str(),SND_PCM_STREAM_CAPTURE,SND_PCM_NONBLOCK),"reopen capture");configure(120);}snd_pcm_uframes_t buffer_frames=0,period_frames=0;alsa_check(snd_pcm_get_params(pcm_,&buffer_frames,&period_frames),"capture buffer params");std::cout<<"MIC_ALSA_PARAMS requested_latency_us="<<requested_ms_*1000<<" buffer_frames="<<buffer_frames<<" period_frames="<<period_frames<<"\n";alsa_check(snd_pcm_start(pcm_),"start capture");std::cout<<"MIC_ALSA_DEVICE "<<dev<<"\n";worker_=std::thread(&NativeMic::run,this);}catch(...){if(pcm_)snd_pcm_close(pcm_);pcm_=nullptr;throw;}}
    NativeMic(const NativeMic&)=delete;NativeMic& operator=(const NativeMic&)=delete;
    void stop(){stop_=true;if(worker_.joinable())worker_.join();if(pcm_){snd_pcm_drop(pcm_);snd_pcm_close(pcm_);pcm_=nullptr;}}
    ~NativeMic(){stop();}
    // Retrieve a timeline interval, zero-filling missing samples. Called only by recorder worker.
    size_t read_at(int64_t start,int16_t *out,size_t n){return queue_.read_at(start,out,n);}
    int64_t available_end(){return queue_.available_end();}
};
// AAC encoding runs on the recorder worker. A configured packet sink hands off
// compressed packets to the sole MP4 writer; tests can also use synchronous muxing.
class NativeAAC {
    AVCodecContext *enc_=nullptr;AVFrame *frame_=nullptr;AVPacket *packet_=nullptr;AVStream *stream_=nullptr;AVFormatContext *fmt_;AudioDSP dsp_;bool flushed_=false;std::function<void(const AVPacket*)> sink_;AVRational mux_time_base_{};int mux_stream_index_=0;
    void receive(){while(true){int r=avcodec_receive_packet(enc_,packet_);if(r==AVERROR(EAGAIN)||r==AVERROR_EOF)return;audio_check(r,"receive AAC");av_packet_rescale_ts(packet_,enc_->time_base,sink_?mux_time_base_:stream_->time_base);packet_->stream_index=sink_?mux_stream_index_:stream_->index;auto t=std::chrono::steady_clock::now();if(sink_)sink_(packet_);else audio_check(av_interleaved_write_frame(fmt_,packet_),"mux AAC");mux_max_ms=std::max(mux_max_ms,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count());av_packet_unref(packet_);++packets;}}
public:
    int64_t samples=0;unsigned packets=0,level=0;size_t missing=0;double block_max_ms=0,mux_max_ms=0;unsigned live_blocks_max=0;
    NativeAAC(AVFormatContext *fmt,unsigned profile,unsigned gain,bool limit):fmt_(fmt),dsp_(profile,gain,limit){try{
        const auto *codec=avcodec_find_encoder(AV_CODEC_ID_AAC);if(!codec)throw std::runtime_error("AAC encoder unavailable");enc_=avcodec_alloc_context3(codec);if(!enc_)throw std::bad_alloc();enc_->sample_rate=48000;enc_->sample_fmt=AV_SAMPLE_FMT_FLTP;enc_->time_base={1,48000};enc_->bit_rate=96000;av_channel_layout_default(&enc_->ch_layout,1);if(fmt_->oformat->flags&AVFMT_GLOBALHEADER)enc_->flags|=AV_CODEC_FLAG_GLOBAL_HEADER;audio_check(avcodec_open2(enc_,codec,nullptr),"open AAC");if(enc_->frame_size<=0)throw std::runtime_error("invalid AAC frame size");
        frame_=av_frame_alloc();packet_=av_packet_alloc();if(!frame_||!packet_)throw std::bad_alloc();frame_->nb_samples=enc_->frame_size;frame_->format=enc_->sample_fmt;frame_->sample_rate=enc_->sample_rate;audio_check(av_channel_layout_copy(&frame_->ch_layout,&enc_->ch_layout),"AAC layout");audio_check(av_frame_get_buffer(frame_,0),"AAC buffer");
        stream_=avformat_new_stream(fmt_,nullptr);if(!stream_)throw std::bad_alloc();stream_->time_base=enc_->time_base;audio_check(avcodec_parameters_from_context(stream_->codecpar,enc_),"AAC parameters");
    }catch(...){cleanup();throw;}}
    void cleanup(){av_packet_free(&packet_);av_frame_free(&frame_);avcodec_free_context(&enc_);}
    ~NativeAAC(){cleanup();}NativeAAC(const NativeAAC&)=delete;
    // Call after MP4 header and before the writer starts; mux stream metadata
    // is then read only by the writer thread.
    void set_packet_sink(std::function<void(const AVPacket*)> sink){mux_time_base_=stream_->time_base;mux_stream_index_=stream_->index;sink_=std::move(sink);}
    unsigned frame_size()const{return unsigned(enc_->frame_size);}
    void push(const int16_t *pcm,unsigned count){if(!count||count>frame_size())throw std::runtime_error("invalid AAC frame size");audio_check(av_frame_make_writable(frame_),"AAC writable");frame_->nb_samples=int(count);auto *out=reinterpret_cast<float*>(frame_->data[0]);dsp_.process(pcm,out,count);float peak=0;for(unsigned i=0;i<count;++i)peak=std::max(peak,std::abs(out[i]));level=audio_meter(peak);frame_->pts=samples;int r=avcodec_send_frame(enc_,frame_);if(r==AVERROR(EAGAIN)){receive();r=avcodec_send_frame(enc_,frame_);}audio_check(r,"send AAC");samples+=count;receive();}
    void flush(){if(flushed_)return;int r=avcodec_send_frame(enc_,nullptr);if(r==AVERROR(EAGAIN)){receive();r=avcodec_send_frame(enc_,nullptr);}if(r!=AVERROR_EOF)audio_check(r,"flush AAC");receive();flushed_=true;}
    template<class Mic> void drain(Mic &mic,int64_t base,int64_t target,bool final){int64_t source_start=audio_sample_index(base-mic.first_us.load());std::vector<int16_t> block(frame_size());unsigned blocks=0;while(samples<target&&audio_drain_allowed(final,blocks)){int64_t remaining=target-samples;if(!final&&(remaining<int64_t(frame_size())||source_start+samples+int64_t(frame_size())>mic.available_end()))break;unsigned n=unsigned(std::min<int64_t>(remaining,frame_size()));auto t=std::chrono::steady_clock::now();auto copied=mic.read_at(source_start+samples,block.data(),n);missing+=n-copied;push(block.data(),n);++blocks;block_max_ms=std::max(block_max_ms,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count());}if(!final)live_blocks_max=std::max(live_blocks_max,blocks);}
};
}
