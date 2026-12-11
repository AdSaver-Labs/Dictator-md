"""Local Dictator-md model comparison. Deliberately separate from live insertion."""
import os
import sys
import subprocess
import queue
import tempfile
import threading
from pathlib import Path

root = Path.home() / "Library/Application Support/Dictator-md/ModelLab"
os.environ.update(HF_HUB_OFFLINE="1", TRANSFORMERS_OFFLINE="1", PYTORCH_ENABLE_MPS_FALLBACK="1")
whisper = "Whisper Large v3"
bulgarian = "BGmASR"
recognizer = None

def decode(name, wav):
    global recognizer
    if name == whisper:
        p = subprocess.run(["/opt/homebrew/bin/whisper-cli","-m",str(root/"ggml-large-v3.bin"),"-l","auto","-nt","-np","-f",str(wav)],capture_output=True,text=True,check=True)
        return p.stdout.strip()
    sys.path.insert(0,str(root/"bgmasr"))
    from bgmasr import BgASR
    if recognizer is None: recognizer=BgASR.from_pretrained(str(root/"bgmasr"),device="cpu")
    return recognizer.transcribe(str(wav))["text"]

def main():
    import tkinter as tk
    from tkinter import ttk, filedialog
    import numpy as np
    import sounddevice as sd
    import soundfile as sf
    window=tk.Tk();window.title("Dictator-md · Model Lab");window.geometry("680x410")
    frame=ttk.Frame(window,padding=16);frame.pack(fill="both",expand=True)
    controls=ttk.Frame(frame);controls.pack(fill="x")
    status=tk.StringVar(value="Record or open a WAV file.")
    ttk.Label(frame,textvariable=status).pack(anchor="w",pady=8)
    panel=ttk.Notebook(frame);panel.pack(fill="both",expand=True)
    outputs={}
    for model in (whisper,bulgarian):
        area=tk.Text(panel,wrap="word",padx=12,pady=10);panel.add(area,text=model);outputs[model]=area
    events=queue.Queue();stream=None; blocks=[]; clip=None
    temp=tempfile.TemporaryDirectory()
    def lock(b):
        for btn in (record,openbtn,runbtn): btn.configure(state="disabled" if b else "normal")
    def record_toggle():
        nonlocal stream,blocks,clip
        try:
            if stream is None:
                blocks=[];stream=sd.InputStream(samplerate=16000,channels=1,dtype="float32",callback=lambda data,*_:blocks.append(data.copy()))
                stream.start();record.configure(text="Stop");runbtn.configure(state="disabled");openbtn.configure(state="disabled");status.set("Recording…")
            else:
                stream.stop();stream.close();stream=None;lock(False);record.configure(text="Record")
                if blocks:
                    clip=Path(temp.name)/"recording.wav";sf.write(clip,np.concatenate(blocks),16000);status.set("Recording ready. Choose a tab and press Transcribe.")
        except Exception as e:
            if stream is not None: stream.close();stream=None
            lock(False);record.configure(text="Record");status.set(str(e))
    def browse():
        nonlocal clip
        selected=filedialog.askopenfilename(filetypes=[("16 kHz mono WAV","*.wav")])
        if selected:clip=Path(selected);status.set(clip.name)
    def start():
        if clip is None:return
        model=panel.tab(panel.select(),"text");lock(True);status.set("Transcribing locally…")
        def worker():
            try:events.put((model,decode(model,clip),None))
            except Exception as e:events.put((model,"",str(e)))
        threading.Thread(target=worker,daemon=True).start()
    def tick():
        try:
            model,result,error=events.get_nowait();lock(False);status.set(error or "Done")
            if not error:outputs[model].delete("1.0","end");outputs[model].insert("1.0",result)
        except queue.Empty:pass
        window.after(100,tick)
    record=ttk.Button(controls,text="Record",command=record_toggle);openbtn=ttk.Button(controls,text="Open WAV",command=browse);runbtn=ttk.Button(controls,text="Transcribe",command=start)
    for btn in (record,openbtn,runbtn):btn.pack(side="left",padx=3)
    tick();window.mainloop()
    if stream is not None:stream.close()
    temp.cleanup()

if __name__=="__main__":
    if len(sys.argv)==3:print(decode(sys.argv[1],sys.argv[2]))
    else:main()
