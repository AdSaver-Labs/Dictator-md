"""Benchmark only. Replay PCM in real time; measure a Tk key-up event to editor readback."""
import array
import concurrent.futures
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import time
import tkinter as tk
import wave

cli, model, english, bulgarian, scratch = sys.argv[1:]
work = Path(scratch).resolve()
work.mkdir(exist_ok=True)
def pcm(path):
    with wave.open(path) as f:
        assert (f.getframerate(), f.getnchannels(), f.getsampwidth()) == (16000,1,2)
        return f.readframes(f.getnframes())
en,bg=map(pcm,(english,bulgarian))
def run():
    root=tk.Tk()
    root.title("Dictator-md timing fixture")
    editor=tk.Text(root,width=48,height=4)
    editor.pack()
    root.update()
    editor.focus_force()
    def now(): return time.perf_counter()
    for name,sound,lang in [('en',en+en,'en'),('bg',bg+bg,'bg'),('mixed',bg+en,'auto')]:
        for segmented in [False,True]:
            editor.delete('1.0','end')
            root.update()
            chunks=[]; jobs=[]; quiet=0; spoken=False; start=0
            pool=concurrent.futures.ThreadPoolExecutor(max_workers=1)
            def submit(data):
                idx=len(jobs)
                path=work/('part%d.wav'%idx)
                with wave.open(str(path),'wb') as f:
                    f.setparams((1,2,16000,0,'NONE','not compressed')); f.writeframes(data)
                def decode():
                    p=subprocess.run([cli,'-m',model,'-l',lang,'-nt','-np','-f',str(path)],capture_output=True,encoding='utf8',errors='replace',timeout=180,check=True)
                    return p.stdout.strip()
                jobs.append(pool.submit(decode))
            frame=640
            began=now()
            for pos in range(0,len(sound),frame):
                block=sound[pos:pos+frame]
                samples=array.array('h',block)
                loud=math.sqrt(sum(v*v for v in samples)/len(samples))>145
                quiet=0 if loud else quiet+1
                spoken |= loud
                end=pos+len(block)
                if segmented and spoken and quiet>=20 and end-start>=96000 and len(sound)-end>0:
                    submit(sound[start:end]); chunks.append(round(end/32000,2)); start=end;spoken=False;quiet=0
                root.update()
                time.sleep(max(0,began+end/32000-now()))
            release=[]
            editor.bind('<KeyRelease-F8>',lambda e:release.append(now()))
            editor.event_generate('<KeyRelease-F8>',when='now')
            assert len(release)==1
            if start<len(sound):submit(sound[start:])
            while not all(j.done() for j in jobs):root.update();time.sleep(.005)
            transcript=' '.join(j.result() for j in jobs).strip()
            assert transcript
            # Isolated fixture paste, not the production focus/clipboard manager.
            root.clipboard_clear();root.clipboard_append(transcript)
            editor.event_generate('<<Paste>>');root.update()
            assert editor.get('1.0','end-1c')==transcript
            print(json.dumps(dict(language=name,split=segmented,cuts=chunks,release_to_readback=round(now()-release[0],3),text=transcript),ensure_ascii=True),flush=True)
            pool.shutdown()
    root.destroy()
run()
