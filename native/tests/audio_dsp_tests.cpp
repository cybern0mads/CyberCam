#include "audio_dsp.hpp"
#include "recording_config.hpp"
#include "audio_queue.hpp"
#include "settings.hpp"
#include <iostream>
#include <sstream>
#include <vector>
static void expect(bool b,const char *why){if(!b)throw std::runtime_error(why);}
int main(){using namespace cc;
    expect(recording_value("buffer",nullptr,600,120)==600&&recording_value("buffer","120",600,120)==120,"buffer configuration");
    expect(recording_value("queue","6",4,6)==6&&recording_value("priority","-5",0,-5)==-5,"independent experiments");
    for(auto invalid:{"0","601","600x","-1","999999999999999"}){bool threw=false;try{recording_value("buffer",invalid,600,120);}catch(const std::runtime_error&){threw=true;}expect(threw,"reject invalid configuration");}
    expect(capture_period_us==30000,"capture period independent of buffer");
    expect(effective_gain(1,99)==12&&effective_gain(2,99)==18&&effective_gain(3,99)==6&&effective_gain(0,99)==0,"preset gains");expect(effective_gain(1,6)==6,"gain override");
    std::vector<int16_t> in(1024,1000);std::vector<float> out(in.size());AudioDSP raw(0,99,false);raw.process(in.data(),out.data(),out.size());expect(std::abs(out[0]-1000.f/32768.f)<1e-6,"raw identity");
    AudioDSP standard(1,99,true);standard.process(in.data(),out.data(),out.size());expect(std::abs(out[0]-1000.f/32768.f*std::pow(10.f,12.f/20))<1e-6,"12 dB gain");
    in[0]=32767;in[1]=-32768;standard.process(in.data(),out.data(),out.size());for(float x:out)expect(std::abs(x)<=0.891251f,"limiter ceiling");float before=out[2];in.assign(in.size(),1000);for(int i=0;i<30;++i)standard.process(in.data(),out.data(),out.size());expect(out[0]>before&&out[0]>0.11f,"limiter recovery");
    expect(audio_meter(0)==0&&audio_meter(1)==100&&audio_meter(.001f)<=1,"meter endpoints");expect(audio_sample_index(1000000)==48000&&audio_sample_index(-500000)==-24000&&audio_sample_index(60000)==2880,"timestamp conversion");
    expect(audio_source_end(1011,1000,11)==2&&audio_sample_index(22)==1,"separate rounding regression");
    for(unsigned i=0;i<10;++i)expect(audio_drain_allowed(false,i)==(i<4)&&audio_drain_allowed(true,i),"bounded live AAC, unbounded final drain");
    std::istringstream settings("audio_profile=2\naudio_gain=18\naudio_limiter=0\nplayback_volume=75\n");auto s=parse_settings(settings);expect(s.audio_profile==2&&s.audio_gain==18&&!s.audio_limiter&&s.playback_volume==75,"audio settings");std::istringstream invalid("audio_profile=9\naudio_gain=junk\nplayback_volume=99\n");s=parse_settings(invalid);expect(s.audio_profile==1&&s.audio_gain==99&&s.playback_volume==100,"invalid settings");
    AudioQueue q(12);int16_t a[]{1,2,3,4,5,6}, b[]{7,8,9,10};int16_t result[10]{};
    expect(q.push(0,a,6)==0&&q.push(8,b,4)==0,"queue push");expect(q.available_end()==12,"queue end");expect(q.read_at(2,result,6)==4&&result[0]==3&&result[3]==6&&result[4]==0&&result[5]==0,"trim preroll and fill gap");expect(q.read_at(8,result,2)==2&&result[0]==7&&result[1]==8,"partial block");expect(q.read_at(10,result,4)==2&&result[0]==9&&result[1]==10&&result[2]==0&&result[3]==0,"tail padding");
    AudioQueue bounded(8);bounded.push(0,a,6);expect(bounded.push(6,b,4)==6,"bounded queue drop");expect(bounded.read_at(0,result,10)==4&&result[0]==0&&result[6]==7&&result[9]==10,"overflow preserves timestamps");
    std::cout<<"Audio DSP, limiter, gain, dBFS and settings passed\n";
}
