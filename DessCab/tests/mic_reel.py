"""Verify and write a short private mic comparison from actual plug-in renders."""
from pathlib import Path
import io
import os
import sys
import numpy as np
import soundfile as sf
from scipy import signal
from audio_stats import wav,stats
from bank_files import NAMES

def build(qa,output):
    head=np.fromfile(qa/'head.f32',dtype='<f4').astype(float)[:419520]
    takes=np.fromfile(qa/'AU-poses.f32',dtype='<f4').astype(float).reshape(4,259200)
    if (qa/'VST3-poses.f32').exists():
        assert (qa/'AU-poses.f32').read_bytes()==(qa/'VST3-poses.f32').read_bytes()
    irs=np.fromfile(qa/'AU-grid.f32',dtype='<f4').astype(float).reshape(len(NAMES),5,6,-1)[0]
    fade=np.sin(np.linspace(0,np.pi/2,480))**2
    audio=np.zeros((4,288000))
    for idx,(y,(d,r,name)) in enumerate(zip(takes,[
            (2,2,'Home'),(2,0,'Cap'),(2,5,'Edge'),(4,2,'Pulled back')])):
        x=signal.fftconvolve(head,irs[d,r])[160320:419520]
        error=20*np.log10(np.linalg.norm(x-y)/np.linalg.norm(y))
        assert error<-110
        y[:480]*=fade
        y[-480:]*=fade[::-1]
        before,peak=stats(wav(y))
        correction=-20.-before
        # Bring the supplied probe to listening level regardless of the
        # input trim. Keep the difference between poses under 1 dB.
        if idx==0: home_trim=correction
        assert np.isfinite(before) and peak<-3 and abs(correction-home_trim)<1
        audio[idx,:len(y)]=y*10**(correction/20)
        level,peak=stats(wav(audio[idx,:len(y)]))
        assert abs(level+20)<.11 and peak<-3
        print('%2d s  %-12s  %+.1f dB trim, %.1f LUFS, %.1f dBTP, impulse check %.2f dB'%(
            6*idx,name,correction,level,peak,error))
    payload=wav(audio.flatten())
    if not output.exists():
        with output.open('xb') as f:f.write(payload)
    if output.read_bytes()!=payload:raise ValueError('Preserving different existing file')
    saved,rate=sf.read(io.BytesIO(payload))
    assert rate==48000 and np.max(np.abs(saved-audio.flatten()))<1.3e-7

if __name__=='__main__':
    os.umask(0o077)
    build(*map(Path,sys.argv[1:]))
