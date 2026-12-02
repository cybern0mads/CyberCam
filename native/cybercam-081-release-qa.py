#!/usr/bin/env python3
"""CyberCam 0.8.1 hardware release QA. Run from source directory on Cardputer Zero."""
import argparse, csv, datetime, json, os, pathlib, re, shutil, signal, struct, subprocess, sys, time
P=pathlib.Path
LOOKS=['NORMAL','MONO','GBOY','GREEN','HICON','GAMEBOY+','VHS1998','CYBERVISION','FILM1999','VIRTUALRED','C64RETRO','NEONEDGE','PIXELDREAM','CYBERGLITCH','PORTRA400','INFRARED','NOIR','CYANOTYPE','DISPOSABLE90','THERMAL','MARS','MAC1984','AMBER CRT','COMIC','CINEMA','PS1 RETRO']
SIZES=['640x480','960x720','1280x720','1280x960','1440x1080','1640x1232','1920x1080']
KEY={'1':2,'2':3,'3':4,'4':5,'5':6,'6':7,'7':8,'0':11,'E':18,'P':25,'G':34,'N':49,'Q':16,'X':45}

def need(ok, message):
    if not ok: raise RuntimeError(message)

def stop(p):
    if p.poll() is None:
        os.killpg(p.pid,signal.SIGTERM)
        try: p.wait(timeout=15)
        except subprocess.TimeoutExpired:
            os.killpg(p.pid,signal.SIGKILL);p.wait()

def command(args,log,timeout):
    with log.open('w') as f:
        p=subprocess.Popen([str(x) for x in args],stdout=f,stderr=subprocess.STDOUT,start_new_session=True)
        try: rc=p.wait(timeout=timeout)
        finally: stop(p)
    need(rc==0,f'exit {rc}; see {log.name}')
    return log.read_text(errors='replace')

def probe(f,packets=False):
    args=['ffprobe','-v','error','-show_streams']
    if packets: args+=['-show_packets','-show_entries','packet=stream_index,dts:stream']
    return json.loads(subprocess.check_output(args+['-of','json',str(f)],timeout=120))

def decode(f):
    p=subprocess.run(['ffmpeg','-nostdin','-v','error','-xerror','-threads','1','-i',str(f),'-map','0:v:0','-map','0:a?','-fps_mode','passthrough','-enc_time_base:v','1:1000000','-f','null','-'],capture_output=True,text=True,timeout=900)
    f.with_suffix(f.suffix+'.decode.log').write_text(p.stderr)
    need(p.returncode==0 and not p.stderr.strip(),'decode error: '+p.stderr[-300:])

def one(folder,pattern):
    files=list(folder.glob(pattern));need(len(files)==1,f'expected one {pattern}, got {len(files)}');return files[0]

def video_stream(info): return next(x for x in info['streams'] if x['codec_type']=='video')
def dimensions(v): return f"{v['width']}x{v['height']}"
def photo(f,size):
    v=video_stream(probe(f));need(v['codec_name']=='mjpeg' and dimensions(v)==size,f'JPEG mismatch {f.name}: {dimensions(v)}');decode(f)

def counter(s,pat):
    m=re.search(pat,s);need(m is not None,'missing telemetry: '+pat);return int(m.group(1))

def movie(f,size,s,duration,lapse=False,interval=500,playback=20,mic=True):
    info=probe(f,True);v=video_stream(info);audio=[x for x in info['streams'] if x['codec_type']=='audio'];need(v['codec_name']=='h264' and dimensions(v)==size,'H264 / resolution mismatch')
    frames=counter(s,r'(?:TIMELAPSE|MP4)_SAVED frames=(\d+)');drops=counter(s,r'(?:TIMELAPSE|MP4)_SAVED .*?queue_drops=(\d+)');errors=[]
    if drops: errors.append(f'queue drops={drops}')
    if counter(s,r'QUEUE_DIAGNOSTICS capacity=(\d+)')!=int(os.environ.get('CCN_VIDEO_QUEUE','4')): errors.append('unexpected queue capacity')
    writer_packets=counter(s,r'MUX_WRITER [^\n]*?written=(\d+)')
    expected_packets=frames+(counter(s,r'AUDIO_MUXED [^\n]*?packets=(\d+)') if mic and not lapse else 0)
    need(writer_packets==expected_packets,'async writer packet count mismatch')
    need(counter(s,r'MUX_WRITER [^\n]*?peak_bytes=(\d+)')<=4*1024*1024,'async writer byte limit exceeded')
    need(counter(s,r'MUX_WRITER [^\n]*?peak_packets=(\d+)')<=512,'async writer packet limit exceeded')
    last={};counts={}
    for pkt in info['packets']:
        idx=pkt['stream_index'];dts=int(pkt['dts']);need(idx not in last or dts>last[idx],f'nonmonotonic DTS stream {idx}');last[idx]=dts;counts[idx]=counts.get(idx,0)+1
    need(counts.get(v['index'])==frames,'H264 packet/frame count mismatch')
    vd=float(v['duration']);metrics=f'{frames} frames, {vd:.3f}s, {frames/vd:.3f} fps, queue drops={drops}'
    if lapse:
        need(not audio,'timelapse has audio');expected=duration*1000/interval
        if abs(frames-expected)>2: errors.append(f'expected about {expected:g} lapse frames')
        if abs(vd-frames/playback)>0.1: errors.append('lapse playback duration mismatch')
        if len(re.findall(r'LAPSE_SAMPLE \d+',s))!=frames+drops: errors.append('lapse sample count mismatch')
    else:
        if abs(vd-duration)>0.4: errors.append('recording duration mismatch')
        if mic:
            need(len(audio)==1,'AAC track missing');a=audio[0];need(a['codec_name']=='aac' and a['sample_rate']=='48000' and a['channels']==1 and counts.get(a['index'],0)>0,'AAC format/packets mismatch')
            delta=abs(float(a['duration'])-vd);metrics+=f', A/V duration delta={delta*1000:.1f}ms'
            if delta>0.1: errors.append('A/V duration delta >100ms')
            if not 1<=counter(s,r'AUDIO_STAGE_TIMING live_blocks_max=(\d+)')<=4: errors.append('live AAC block limit violated')
            requested=int(os.environ.get('CCN_AUDIO_BUFFER_MS','600'))
            alsa=re.search(r'MIC_ALSA_PARAMS requested_latency_us=(\d+) buffer_frames=(\d+) period_frames=(\d+)',s)
            if not alsa or int(alsa[1])!=requested*1000 or 'MIC_BUFFER_FALLBACK' in s: errors.append('requested ALSA profile not used')
            elif requested==600 and (int(alsa[2])<24000 or not 480<=int(alsa[3])<=2880): errors.append('600 ms profile negotiated insufficient buffer or unexpected period')
            priority=re.search(r'MIC_PRIORITY requested_nice=(-?\d+) effective_nice=(-?\d+) set_errno=(\d+) query_errno=(\d+)',s)
            if not priority or int(priority[1])!=int(os.environ.get('CCN_MIC_NICE','0')) or int(priority[4])!=0: errors.append('missing or invalid microphone priority telemetry')
            elif int(priority[1])==-5 and (int(priority[2])> -5 or int(priority[3])!=0): errors.append('elevated microphone priority not granted')
            need('MIC_CAPTURE_TIMING' in s and 'SCHED_DIAGNOSTICS' in s,'missing scheduling telemetry')
            tail=re.search(r'AUDIO_TAIL target=(-?\d+) available=(\d+)',s)
            if not tail or int(tail[2])<int(tail[1]): errors.append('final audio endpoint not reached')
            for key in ['missing_samples','dropped_samples','xruns']:
                n=counter(s,r'AUDIO_MUXED [^\n]*?'+key+r'=(\d+)');metrics+=f', {key}={n}'
                if n: errors.append(f'{key}={n}')
        else: need(not audio,'MIC OFF produced audio')
    decode(f);need(not errors,metrics+'; '+', '.join(errors));return metrics

class UI:
    def __init__(self,root,folder,settings):
        self.folder=folder;self.log=folder/'capture.log';self.fifo=folder/'keyboard.fifo';os.mkfifo(self.fifo,0o600);self.fd=os.open(self.fifo,os.O_RDWR|os.O_NONBLOCK);self.out=self.log.open('w')
        self.config=folder/'settings.conf';self.config.write_text(settings)
        self.p=subprocess.Popen([str(root/'build/cybercam-native'),'--keyboard',str(self.fifo),'--settings',str(self.config),'--output',str(folder),'--seconds','180'],stdout=self.out,stderr=subprocess.STDOUT,start_new_session=True)
    def text(self):return self.log.read_text(errors='replace')
    def wait(self,pat,timeout=30,after=0):
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            s=self.text();m=re.search(pat,s[after:]);
            if m:return m
            need(self.p.poll() is None,f'app exited {self.p.returncode} waiting for {pat}');time.sleep(.1)
        raise RuntimeError('timeout waiting for '+pat)
    def key(self,k):
        # native Linux input_event: two longs, two unsigned shorts, one int
        os.write(self.fd,struct.pack('@llHHi',0,0,1,KEY[k],1))
    def action(self,k,pat,timeout=30):
        n=len(self.text());self.key(k);return self.wait(pat,timeout,n)
    def finish(self):
        self.key('Q');need(self.p.wait(timeout=30)==0,'UI exit failed')
    def close(self):
        stop(self.p);self.out.close();os.close(self.fd);self.fifo.unlink(missing_ok=True)

def ui_pair(root,folder,size):
    u=UI(root,folder,f'photo={size}\nfilter=GBOY\nsave_original=1\nshutter=0\nburst=1\ntimer=0\n')
    try:
        u.wait(r'FIRST_FRAME_MS');u.action('6',r'JPEG_SAVED_MS [^\n]*_GBOY\.jpg',60);time.sleep(.6)
        original=one(folder,'*_NORMAL.jpg');filtered=one(folder,'*_GBOY.jpg');need(original.stem[:-7]==filtered.stem[:-5],'pair identifiers differ');photo(original,size);photo(filtered,size);need(original.read_bytes()!=filtered.read_bytes(),'identical pair')
        u.key('G');time.sleep(2);u.action('P',r'GALLERY_SELECTED [^\n]*file='+re.escape(original.name));u.action('P',r'GALLERY_SELECTED [^\n]*file='+re.escape(filtered.name));u.action('0',r'CAMERA_START_MS',30);time.sleep(1)
        u.action('N',r'SETTINGS_SAVED',15);need('filter=NORMAL\n' in u.config.read_text(),'settings not persisted');u.finish();need(not re.search(r'GALLERY_ERROR|CAPTURE_ERROR|SETTINGS_ERROR',u.text()),'UI reported error')
        if size=='3280x2464':
            streams=re.findall(r'^STREAM ([^\n]+)$',u.text(),re.M)
            need(len(streams)>=2 and all(x.startswith('3280x2464-') and x.endswith(' buffers=1') for x in streams),'8 MP single-buffer startup/restart mismatch')
            need('RESOLUTION_FALLBACK' not in u.text(),'8 MP resolution fallback')
        return f'{size} dual capture, pair toggle twice, camera restart, NORMAL setting persisted'
    finally:u.close()

def ui_gif(root,folder):
    u=UI(root,folder,'photo=640x480\nfilter=GBOY\nshutter=0\n')
    try:
        u.wait(r'FIRST_FRAME_MS');u.action('2',r'SWITCH_FIRST_FRAME_MS');u.action('6',r'CREATIVE_FRAME 20\b',30);u.wait(r'CREATIVE_SAVED_MS',90);time.sleep(.5)
        f=one(folder,'CCN_GIF_*.gif');v=video_stream(probe(f));need(v['codec_name']=='gif' and dimensions(v)=='320x240','GIF format mismatch');decode(f);need(not list(folder.glob('.ccn-creative-*')),'successful GIF spool retained')
        # Start another animation then cancel before auto-export.
        u.action('6',r'CREATIVE_FRAME 1\b');u.key('X');time.sleep(.6);need(len(list(folder.glob('*.gif')))==1 and not list(folder.glob('.ccn-creative-*')),'GIF cancel did not clean spool');u.finish();need(not re.search(r'CREATIVE_ERROR|CAPTURE_ERROR',u.text()),'GIF error in log');return '20 physical camera frames, 320x240 GIF, decode and spool cleanup, cancel'
    finally:u.close()

def ui_mute(root,folder):
    u=UI(root,folder,'photo=640x480\nvideo=640x480\nfilter=NORMAL\nmicrophone=0\n')
    try:
        u.wait(r'FIRST_FRAME_MS');u.action('3',r'SWITCH_FIRST_FRAME_MS|MODE_SWITCH_NO_RESTART');u.action('6',r'RECORDING_CLOCK_STARTED');time.sleep(5);u.action('6',r'MP4_SAVED',45);u.finish();return movie(one(folder,'CCN_VIDEO_*.mp4'),'640x480',u.text(),5,mic=False)
    finally:u.close()

def run_all(root,out,quick,photo_only=False,recording_only=False,short_only=False):
    rows=[];summary=out/'summary.csv';binary=root/'build/cybercam-native'
    def case(name,fn):
        folder=out/name;folder.mkdir();print(f'\n=== {name} ===',flush=True)
        try: detail=fn(folder);status='PASS'
        except Exception as e: detail=str(e);status='FAIL'
        rows.append((name,status,detail));print(status,detail,flush=True)
        with summary.open('w',newline='') as f:w=csv.writer(f);w.writerow(['test','status','detail']);w.writerows(rows)
    def still(folder,size,look):
        s=command([binary,'--size',size,'--fps','10' if size in ('2304x1728','3280x2464') else '15','--shots','1','--seconds','8','--filter',look,'--output',folder],folder/'capture.log',60)
        need('JPEG_SAVED_MS' in s and 'STOP ' in s,'photo not saved')
        if size=='3280x2464':need(re.search(r'^STREAM 3280x2464-.* buffers=1$',s,re.M),'8 MP single-buffer default not active')
        photo(one(folder,'*.jpg'),size);return size+' '+look+' JPEG decoded'
    def record(folder,size,look,seconds,lapse=False):
        args=[binary,'--size',size,'--fps','20','--seconds',str(seconds+12),'--filter',look,'--output',folder]
        args+=['--lapse-seconds',str(seconds),'--interval-ms','500','--playback-fps','20'] if lapse else ['--record-seconds',str(seconds)]
        s=command(args,folder/'capture.log',seconds+70);need(f'RECORD_LOOK {look}\n' in s,'recorded look mismatch');return movie(one(folder,'CCN_LAPSE_*.mp4' if lapse else 'CCN_VIDEO_*.mp4'),size,s,seconds,lapse)
    if recording_only or short_only:
        for n in (1,2,3):
            case('video_size_1920x1080_'+str(n),lambda f:record(f,'1920x1080','NORMAL',30))
            case('video_look_GBOY_'+str(n),lambda f:record(f,'1640x1232','GBOY',30))
        if not short_only:
            for n in (1,2):case('video_endurance_GBOY_'+str(n),lambda f:record(f,'1640x1232','GBOY',300))
    else:
        if not photo_only:
            case('01_ctest',lambda f: (need('100% tests passed, 0 tests failed out of 12' in command(['ctest','--test-dir',root/'build','--output-on-failure'],f/'ctest.log',600),'expected 12 passing suites') or '12/12 suites'))
            case('02_creative_hardware',lambda f: command([root/'build/creative_tests','hardware'],f/'test.log',240).strip().splitlines()[-1])
        for size in ['640x480','1640x1232','2304x1728','3280x2464']:
            for look in (['NORMAL','GBOY','CINEMA'] if size=='3280x2464' else ['NORMAL']):case('photo_'+size+'_'+look,lambda f,s=size,l=look:still(f,s,l))
        case('ui_pair_2mp',lambda f:ui_pair(root,f,'1640x1232'))
        case('ui_pair_8mp',lambda f:ui_pair(root,f,'3280x2464'))
        if not photo_only:
            case('ui_gif_capture_cancel',lambda f:ui_gif(root,f))
            case('ui_mic_off',lambda f:ui_mute(root,f))
            for size in (['1280x960'] if quick else ['1280x960','1640x1232','1920x1080']):case('lapse_'+size,lambda f,s=size:record(f,s,'NORMAL',20,True))
            for size in (['640x480','1920x1080'] if quick else SIZES):
                if size!='1640x1232':case('video_size_'+size,lambda f,s=size:record(f,s,'NORMAL',10))
            for look in (['NORMAL','GBOY','CINEMA','MAC1984'] if quick else LOOKS):case('video_look_'+look.replace(' ','_').replace('+','_plus'),lambda f,l=look:record(f,'1640x1232',l,10))
            case('video_endurance_GBOY',lambda f:record(f,'1640x1232','GBOY',30 if quick else 300))
    print('\n=== FINAL QA ===',flush=True)
    for n,s,d in rows:print(f'{s:4} {n}: {d}',flush=True)
    failed=sum(s!='PASS' for _,s,_ in rows);print(f'{len(rows)-failed}/{len(rows)} PASS; {failed} FAIL\nReport: {summary}',flush=True);return int(failed!=0)

def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--quick',action='store_true',help='reduced coverage, not full release gate');ap.add_argument('--photo-only',action='store_true',help='run six still and two dual capture tests only');ap.add_argument('--recording-only',action='store_true',help='six short recordings and two five-minute GBOY runs');ap.add_argument('--short-only',action='store_true',help='six short recordings only');ap.add_argument('--inside',action='store_true',help=argparse.SUPPRESS);ap.add_argument('--out',type=P,help=argparse.SUPPRESS);a=ap.parse_args();root=P.cwd()
    need(sum([a.photo_only,a.recording_only,a.short_only,a.quick])<=1,'choose one targeted mode');need((root/'CMakeLists.txt').is_file() and 'VERSION 0.8.1' in (root/'CMakeLists.txt').read_text(),'run inside CyberCam-0.8.1-Native');need((root/'build/cybercam-native').is_file(),'run ./build.sh first')
    if a.inside:
        need(os.environ.get('CC_QA_INSIDE')=='1' and a.out is not None,'must enter via display wrapper');return run_all(root,a.out,a.quick,a.photo_only,a.recording_only,a.short_only)
    for key,values in {'CCN_AUDIO_BUFFER_MS':('600','120'),'CCN_VIDEO_QUEUE':('4','6'),'CCN_MIC_NICE':('0','-5')}.items():
        need(os.environ.get(key,values[0]) in values,f'invalid {key}')
    print('Recording profile:', ' '.join(f'{k}={os.environ.get(k,v)}' for k,v in [('CCN_AUDIO_BUFFER_MS','600'),('CCN_VIDEO_QUEUE','4'),('CCN_MIC_NICE','0')]),flush=True)
    for tool in ['ffmpeg','ffprobe','ctest','sudo','bash']:need(shutil.which(tool),f'missing {tool}')
    need(os.uname().machine=='aarch64','requires ARM64 device');parent=P.home()/'Pictures';parent.mkdir(exist_ok=True);need(shutil.disk_usage(parent).free> (800_000_000 if (a.quick or a.photo_only or a.short_only) else 3_000_000_000),'insufficient free space for retained QA clips')
    out=parent/('CyberCam081-release-QA-'+datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f'));out.mkdir();print('QA results:',out,flush=True)
    # Reuse the shipped service/brightness/lock management verbatim. Replace only its
    # final native-binary dispatch in memory; no changes to run-ssh.sh or app source.
    wrapper=(root/'run-ssh.sh').read_text();old='    ./build/cybercam-native "$@"';need(wrapper.count(old)==1,'unexpected wrapper source')
    wrapper=wrapper.replace(old,'    CC_QA_INSIDE=1 python3 "$CC_QA_SCRIPT" --inside "$@"');env=dict(os.environ,CC_QA_SCRIPT=str(P(__file__).resolve()));args=['bash','-c',wrapper,str(root/'run-ssh.sh'),'--out',str(out)]+(['--quick'] if a.quick else [])+(['--photo-only'] if a.photo_only else [])+(['--recording-only'] if a.recording_only else [])+(['--short-only'] if a.short_only else [])
    rc=subprocess.call(args,env=env);print('Wrapper exit:',rc,'Report:',out/'summary.csv',flush=True);return rc
if __name__=='__main__':
    try:sys.exit(main())
    except (RuntimeError,OSError,subprocess.SubprocessError) as e:print('QA ERROR:',e,file=sys.stderr);sys.exit(1)
