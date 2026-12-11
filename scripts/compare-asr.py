"""Offline decoding comparison; uses only public/synthetic fixtures."""
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

root = Path.cwd()
bench = Path("bench").resolve()
bench.mkdir(exist_ok=True)
os.chdir(bench)
windows = os.name == "nt"
suffix = ".exe" if windows else ""

def fetch(url, name):
    subprocess.run(["curl", "-fsSL", "--retry", "3", "-o", name, url], check=True)

def words(s):
    return re.findall(r"[^\W_]+", s.casefold())

def edits(a, b):
    row = list(range(len(b)+1))
    for i, x in enumerate(a, 1):
        nxt = [i]
        for j, y in enumerate(b, 1):
            nxt.append(min(row[j]+1, nxt[-1]+1, row[j-1]+(x != y)))
        row = nxt
    return row[-1]

kind = "windows-x86_64-cpu.zip" if windows else "macos-aarch64-metal.tar.gz"
archive = "nemo-speech-0.3.1-" + kind
url = "https://github.com/NVIDIA/NeMo-Speech.cpp/releases/download/v0.3.1/" + archive
fetch(url, archive)
fetch(url + ".sha256", "checksum")
assert hashlib.sha256(Path(archive).read_bytes()).hexdigest() in Path("checksum").read_text()
shutil.unpack_archive(archive, "nemo")
nemo = next(Path("nemo").rglob("nemo-speech" + suffix)).resolve()
nemo.chmod(0o755)
whisper = next((root / "benchbuild").rglob("whisper-cli" + suffix)).resolve()
refs = {"en": "And so my fellow Americans ask not what your country can do for you ask what you can do for your country",
        "bg": "Днес в Благоевград обсъждахме диклофенак и продуктите на Допелхерц",
        "mixed": "Помолих Hermes да провери PostgreSQL и Kubernetes в GitHub"}
par = "parakeet-tdt-0.6b-v3.q8_0.gguf"
models = ["ggml-small-q5_1.bin", "ggml-medium-q5_0.bin", par]
report = []
for m in models:
    base = ("nvidia/parakeet-tdt-0.6b-v3/resolve/541d1f99c6b0c3cd0b11a95167540bb8edefd82b" if m == par else "ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1")
    fetch("https://huggingface.co/"+base+"/"+m,m)
    for lang, ref in refs.items():
        wav = root / ("whisper.cpp/samples/jfk.wav" if lang=="en" else "fixtures/"+lang+".wav")
        cmd = [nemo,"transcribe",wav,"--model",Path(m).resolve()] if m==par else [whisper,"-f",wav,"-m",m,"-l","auto","-nt","-np"]
        start=time.perf_counter()
        p=subprocess.run(cmd,capture_output=True,encoding="utf-8",errors="replace",timeout=300)
        elapsed=time.perf_counter()-start
        if p.returncode: raise RuntimeError(p.stderr[-3000:])
        transcript=p.stdout.strip()
        if not transcript: raise RuntimeError("Missing transcript: "+p.stderr[-1000:])
        result=dict(os=platform.platform(), model=m,fixture=lang,seconds=round(elapsed,2),text=transcript,
                    errors=edits(words(ref),words(transcript)),reference_words=len(words(ref)))
        report.append(result)
        print(json.dumps(result,ensure_ascii=True),flush=True)
        Path("results.json").write_text(json.dumps(report,indent=2,ensure_ascii=False),encoding="utf8")
