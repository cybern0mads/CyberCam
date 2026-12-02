#!/usr/bin/env python3
"""Sequential physical camera + audio benchmark. Retains every clip and log."""
import argparse, csv, datetime, json, os, pathlib, re, shutil, subprocess, sys
ROOT=pathlib.Path(__file__).resolve().parent
LOOKS=['NORMAL','MONO','GBOY','GREEN','HICON','GAMEBOY+','VHS1998','CYBERVISION','FILM1999','VIRTUALRED','C64RETRO','NEONEDGE','PIXELDREAM','CYBERGLITCH','PORTRA400','INFRARED','NOIR','CYANOTYPE','DISPOSABLE90','THERMAL','MARS','MAC1984','AMBER CRT','COMIC','CINEMA','PS1 RETRO']
SIZES=['640x480','960x720','1280x720','1280x960','1440x1080','1640x1232','1920x1080']
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--size',action='append',choices=SIZES);p.add_argument('--look',action='append',choices=LOOKS);p.add_argument('--duration',type=int,default=10);p.add_argument('--decode',action='store_true');a=p.parse_args()
    if not 5<=a.duration<=600:p.error('duration must be 5..600 seconds')
    sizes=a.size or ['1640x1232'];looks=a.look or LOOKS
    if not (ROOT/'build/cybercam-native').is_file():p.error('run ./build.sh first')
    for t in ['ffprobe','ffmpeg']:
        if not shutil.which(t):p.error('missing '+t)
    parent=pathlib.Path.home()/'Pictures';parent.mkdir(exist_ok=True);estimate=len(sizes)*len(looks)*(a.duration+3)*2_000_000+100_000_000
    if shutil.disk_usage(parent).free<estimate:p.error(f'need at least {estimate//1000000} MB free (conservative bound)')
    if os.environ.get('CC_BENCHMARK_SESSION') != '1':
        os.execv(str(ROOT/'run-ssh.sh'),[str(ROOT/'run-ssh.sh'),'--benchmark-session',*sys.argv[1:]])
    out=parent/('CyberCamNative081-benchmark-'+datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f'));out.mkdir(); print('Results:',out,flush=True)
    keys=['size','look','status','filter_avg_ms','filter_max_ms','encode_avg_ms','video_frames','queue_drops','audio_missing','audio_dropped','xruns','mic_start_ms','finalize_ms','duration','actual_fps','audio_codec','file','timestamp_status','queue_capacity','queue_peak','encode_max_ms','audio_drain_max_ms','worker_max_ms','audio_missing_before_finish','audio_missing_during_finish','live_blocks_max','audio_block_max_ms','audio_enqueue_max_ms','mux_peak_bytes','mux_peak_packets','mux_written','mux_write_max_ms','mux_submit_max_ms','error']
    failures=0
    with (out/'summary.csv').open('w',newline='') as f:
        w=csv.DictWriter(f,fieldnames=keys);w.writeheader();f.flush()
        for size in sizes:
            for look in looks:
                folder=out/size/look.replace(' ','_');folder.mkdir(parents=True);row={'size':size,'look':look,'status':'FAIL'}
                print(f'{size} {look} ...',flush=True)
                with (folder/'capture.log').open('w') as log:
                    try:
                        proc=subprocess.run([str(ROOT/'build/cybercam-native'),'--size',size,'--fps','20','--seconds',str(a.duration+12),'--record-seconds',str(a.duration),'--filter',look,'--output',str(folder)],cwd=ROOT,stdout=log,stderr=subprocess.STDOUT,timeout=a.duration+60)
                    except subprocess.TimeoutExpired:
                        log.write('\nBENCHMARK_CAPTURE_TIMEOUT\n');proc=subprocess.CompletedProcess([],124)
                s=(folder/'capture.log').read_text(errors='replace')
                for key,pat in {'filter_avg_ms':r'filter_avg_ms=([\d.]+)','filter_max_ms':r'filter_max_ms=([\d.]+)','encode_avg_ms':r'encode_avg_ms=([\d.]+)','video_frames':r'MP4_SAVED frames=(\d+)','queue_drops':r'MP4_SAVED .*?queue_drops=(\d+)','audio_missing':r'AUDIO_MUXED .*?missing_samples=(\d+)','audio_dropped':r'AUDIO_MUXED .*?dropped_samples=(\d+)','xruns':r'AUDIO_MUXED .*?xruns=(\d+)','mic_start_ms':r'MIC_ACTIVE startup_ms=([\d.]+)','finalize_ms':r'FINALIZE_MS ([\d.]+)'}.items():
                    m=re.search(pat,s);row[key]=m.group(1) if m else ''
                for key,pat in {'queue_capacity':r'QUEUE_DIAGNOSTICS capacity=(\d+)','queue_peak':r'QUEUE_DIAGNOSTICS .*?peak=(\d+)','encode_max_ms':r'encode_max_ms=([\d.]+)','audio_drain_max_ms':r'audio_drain_max_ms=([\d.]+)','worker_max_ms':r'worker_max_ms=([\d.]+)','audio_missing_before_finish':r'AUDIO_DIAGNOSTICS missing_before_finish=(\d+)','audio_missing_during_finish':r'AUDIO_DIAGNOSTICS .*?missing_during_finish=(\d+)','live_blocks_max':r'AUDIO_STAGE_TIMING live_blocks_max=(\d+)','audio_block_max_ms':r'AUDIO_STAGE_TIMING .*?block_max_ms=([\d.]+)','audio_enqueue_max_ms':r'AUDIO_STAGE_TIMING .*?enqueue_max_ms=([\d.]+)','mux_peak_bytes':r'MUX_WRITER .*?peak_bytes=(\d+)','mux_peak_packets':r'MUX_WRITER .*?peak_packets=(\d+)','mux_written':r'MUX_WRITER .*?written=(\d+)','mux_write_max_ms':r'MUX_WRITER .*?write_max_ms=([\d.]+)','mux_submit_max_ms':r'MUX_WRITER .*?submit_max_ms=([\d.]+)'}.items():
                    m=re.search(pat,s);row[key]=m.group(1) if m else ''
                files=list(folder.glob('CCN_VIDEO_*.mp4'))
                try:
                    if proc.returncode or len(files)!=1:
                        row['error']=f'capture failed (exit {proc.returncode}, {len(files)} clips); see {folder}/capture.log'
                        print(s[-3000:],flush=True)
                        w.writerow(row);f.flush()
                        print('Aborting on capture failure. Partial summary:',out/'summary.csv',flush=True)
                        return 1
                    clip=files[0];row['file']=str(clip);info=json.loads(subprocess.check_output(['ffprobe','-v','error','-show_streams','-of','json',str(clip)]));v=next(x for x in info['streams'] if x['codec_type']=='video');au=next(x for x in info['streams'] if x['codec_type']=='audio');row['duration']=v['duration'];row['actual_fps']=round(int(row['video_frames'])/float(v['duration']),3);row['audio_codec']=au['codec_name']
                    # Inspect source timestamps independently of the decoder's output time base.
                    packets=json.loads(subprocess.check_output(['ffprobe','-v','error','-show_packets','-show_entries','packet=stream_index,pts,dts','-of','json',str(clip)]))['packets']
                    last={}
                    for pkt in packets:
                        idx=pkt['stream_index'];dts=int(pkt['dts'])
                        if idx in last and dts<=last[idx]:raise ValueError(f'non-monotonic source DTS in stream {idx}: {last[idx]} >= {dts}')
                        last[idx]=dts
                    if len(last)!=2:raise ValueError('missing video or audio packets')
                    row['timestamp_status']='PASS'
                    if a.decode:
                        decode=subprocess.run(['ffmpeg','-v','error','-xerror','-i',str(clip),'-map','0:v:0','-map','0:a:0','-fps_mode','passthrough','-enc_time_base:v','1:1000000','-f','null','-'],capture_output=True,text=True)
                        (folder/'decode.log').write_text(decode.stderr)
                        if decode.returncode or decode.stderr.strip():raise ValueError('decode error or timestamp warning; see decode.log')
                    if (v['codec_name']!='h264' or f"{v['width']}x{v['height']}"!=size or au['codec_name']!='aac' or f'RECORD_LOOK {look}\n' not in s):raise ValueError('codec/size/look mismatch')
                    if not row['mux_written'] or int(row['mux_written']) != int(row['video_frames'])+int(re.search(r'AUDIO_MUXED .*?packets=(\d+)',s).group(1)):raise ValueError('async mux writer packet count mismatch')
                    counters=[f'{k}={row[k] or "missing"}' for k in ['queue_drops','audio_missing','audio_dropped','xruns'] if row[k]!='0']
                    if counters:raise ValueError(', '.join(counters))
                    row['status']='PASS'
                except (ValueError,KeyError,AttributeError,StopIteration,subprocess.CalledProcessError) as e: row['error']=str(e);print('  ',e,flush=True);failures+=1
                w.writerow(row);f.flush();print(f"  {row['status']} filter={row['filter_avg_ms']} ms drops={row['queue_drops']} fps={row.get('actual_fps','?')}",flush=True)
    print('Summary:',out/'summary.csv',f'Failures: {failures}',flush=True);return int(failures>0)
if __name__=='__main__':sys.exit(main())
