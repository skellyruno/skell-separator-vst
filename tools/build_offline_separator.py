#!/usr/bin/env python3
"""Build Skell Separator's existing native offline DSP runner for Skell Motion.

The classical runner uses the production Separator.cpp/MaskEstimator with the
repository's portable regression FFT shim. This is an estimated-voice backend,
not a validated neural singing separator or a VST3 binary. No downloads.
"""
from __future__ import annotations
import argparse,array,hashlib,json,math,os,struct,subprocess,sys,tempfile
from pathlib import Path


def sha(path):
    with Path(path).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()


def revision(root):
    def git(*args):return subprocess.check_output(['git','-C',str(root),*args],text=True).strip()
    commit=git('rev-parse','HEAD')
    if len(commit)!=40 or git('status','--porcelain','--untracked-files=normal'):raise ValueError('Use a clean exact source checkout')
    return commit


def verify_binary(binary,engine='classical'):
    latency={'classical':1024,'tiny-neural-experimental':2880}[engine];n=8192
    # Independent fixed-stereo fixture with impulses and steady tones. Verify
    # every sample of the complementary output, not just successful execution.
    source=[v for i in range(n) for v in (.15*math.sin(i*.031)+(.3 if i==1600 else 0),.12*math.cos(i*.023)-(.2 if i==700 else 0))]
    with tempfile.TemporaryDirectory() as td:
        p=Path(td);inp=p/'input.f32';outs=[p/(k+'.f32') for k in ('voice','ambience','reverb')]
        # The neural CLI drains its own fixed-latency tail; classical does not.
        payload=source if engine=='tiny-neural-experimental' else source+[0.0]*(latency*2)
        inp.write_bytes(struct.pack('<'+'f'*len(payload),*payload))
        cmd=[str(binary),str(inp),*map(str,outs)]
        if engine=='tiny-neural-experimental':cmd.append('.65')
        subprocess.run(cmd,check=True,timeout=120)
        data=[]
        for out in outs:
            raw=out.read_bytes();expected=(n+latency)*2*4
            if len(raw)!=expected:raise ValueError('offline output clock mismatch')
            values=struct.unpack('<'+'f'*(len(raw)//4),raw)
            if not all(math.isfinite(x) for x in values):raise ValueError('nonfinite offline output')
            data.append(values)
        peak=max(abs(sum(a[i+latency*2] for a in data)-v) for i,v in enumerate(source))
        if peak>1e-4:raise ValueError(f'complementary reconstruction error {peak}')
    return {'latency_samples':latency,'reconstruction_max_error':peak,'frames':n}


def build(root,destination,compiler='c++',engine='classical'):
    root=Path(root).resolve();dest=Path(destination).resolve()
    if root==dest or root in dest.parents:raise ValueError('Build outside the source checkout')
    commit=revision(root)
    if dest.exists():raise FileExistsError(dest)
    dest.mkdir(parents=True)
    binary=dest/('skell-separator-offline.exe' if os.name=='nt' else 'skell-separator-offline')
    sources=['Source/dsp/Separator.cpp','Source/dsp/SpectralAnalyzer.cpp']
    flags=['-std=c++17','-O3','-I'+str(root/'tests/shim'),'-I'+str(root/'Source')]
    if engine=='classical':sources.insert(0,'tests/render_classical.cpp')
    elif engine=='tiny-neural-experimental':
        sources.insert(0,'tests/render_tiny.cpp');sources+=['Source/dsp/TinyVocalNet.cpp','Source/dsp/StreamingNeural.cpp'];flags+=['-pthread','-DSKELL_WITH_TINY_VOCAL=1']
    else:raise ValueError('unknown offline engine')
    subprocess.run([compiler,*flags,*[str(root/s) for s in sources],'-o',str(binary)],check=True,timeout=600)
    proof=verify_binary(binary,engine)
    if revision(root)!=commit:raise ValueError('source changed during build')
    manifest={'version':1,'binary':binary.name,'sha256':sha(binary),'source_commit':commit,'engine':engine,'latency_samples':proof['latency_samples']}
    with (dest/'separator-manifest.json').open('x') as f:json.dump(manifest,f,indent=2)
    with (dest/'offline-validation.json').open('x') as f:json.dump({**proof,'source_commit':commit,'binary_sha256':manifest['sha256'],'fft_backend':'portable repository test shim','quality':'estimated voice; not validated singing isolation'},f,indent=2)
    return manifest


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('destination',type=Path);p.add_argument('--source',type=Path,default=Path(__file__).resolve().parent.parent);p.add_argument('--compiler',default='c++');p.add_argument('--engine',choices=['classical','tiny-neural-experimental'],default='classical');a=p.parse_args();print(json.dumps(build(a.source,a.destination,a.compiler,a.engine),indent=2))
if __name__=='__main__':main()
