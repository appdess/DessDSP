"""Private motion stress test. Only own synthesized responses and guitar takes.
Print a diagnostic least-squares level estimate. No coefficient export."""
import sys
import numpy as np
from pathlib import Path
import soundfile as sf
from scipy import signal
from bank_files import NAMES
def db(x):return 10*np.log10(np.maximum(1e-16,x))
def analyse(folder,head,second):
    n=8192
    fir=np.fromfile(folder/'bank.f32',dtype='<f4').reshape((len(NAMES),9,11,4608))
    def weights(x):
        y=signal.lfilter([1,-2,1],[1,-1.99004745483398,.99007225036621],
              signal.lfilter([1.53512485958697,-2.69169618940638,1.19839281085285],[1,-1.69065929318241,.73248077421585],x))
        return signal.welch(y,48000,nperseg=n,noverlap=n//2)[1]
    inputs=[sf.read(head)[0],np.fromfile(second,dtype='<f4').astype(float)]
    power=np.array([weights(q[160320:419520]) for q in inputs])
    d=np.array([1.,2.,3.8,5.1,7.,10.,14.,17.,20.])[:,None]/100
    r=np.array([0.,10.,20.,27.,35.,44.,55.,70.,82.,91.,100.])[None,:]/100
    freq=np.fft.rfftfreq(n,1./48000)
    for i,name in enumerate(NAMES):
        p=((.56+.44*r)*r-(.56+.44*.35)*.35)*(.087/(.036+d))**.35
        p*= [1,1.02,1.18][i]
        far=np.log((d+.016)/.067)+0*p
        terms=np.stack([p,far,p**2,p*far,far**2,p**3,p**2*far,p*far**2],axis=2).reshape((-1,8))
        shape=abs(np.fft.rfft(fir[i],n=n))**2
        full=db(shape@power.T)
        relative=full-full[3,4,:]
        mix=.75*relative[:,:,0]+.25*relative[:,:,1]
        delta=np.linalg.lstsq(terms,-mix.ravel(),rcond=1e-6)[0]
        final=relative+(terms@delta).reshape((9,11,1))
        def band(a,b):
            return db(shape[:,:,(freq>=a)&(freq<b)]).mean(axis=-1)
        low=band(80,210);mid=band(1500,3000);high=band(4000,6200)
        print('%s levels'%name,np.round(abs(relative).max(axis=(0,1)),2),
              'gain estimate',np.round(delta,3),'possible',np.round(abs(final).max(axis=(0,1)),2))
        print('  cap to edge upper %+.2f /mid %+.2f dB; low near to far %+.2f / 24-bit peak at %s: %.3f' %
           (high[3,-1]-high[3,0],mid[3,-1]-mid[3,0],low[-1,4]-low[0,4],np.unravel_index(abs(fir[i]).argmax(),fir[i].shape)[:2],abs(fir[i]).max()))
if __name__=='__main__':analyse(*map(Path,sys.argv[1:]))
