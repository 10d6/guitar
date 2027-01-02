"""
Makes a blind listening test: a real guitar or this one? One HTML page to open in a browser.

  python3 tools/blind.py ../instrument-research META OUT.html "Guitar test 3" "What is in it." steel:6:1 nylon:3:5 ...     guitar:string:fret, medium loud

Nylon is Iowa's guitar, in instrument-research. Steel is the Meta Steel Guitar (CC0): META is a checkout of facebookincubator/Meta-open-sound.
Both sides get the same pitch, start, length, loudness, hiss and, on steel, Ogg compression; rumble under 60 Hz is taken off both. Use odd frets: even
ones were fitted to. A page holds Iowa's recordings, which have no formal licence: send it to the listener, but never commit or publish it.
Needs build/guitar_render, numpy, scipy and soundfile. Notes the owner has heard are in the listening log in docs/PLAN.md; results go there too.
"""
import sys,os,json,subprocess,csv,tempfile
import numpy as np, soundfile as sf
from scipy.signal import resample_poly, medfilt, butter, sosfilt, sosfiltfilt
G=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
if len(sys.argv)<7: sys.exit(__doc__)
R=os.path.abspath(sys.argv[1]); M=os.path.join(os.path.abspath(sys.argv[2]),'systems/instruments/meta-steel-guitar/ogg/'); TMP=tempfile.mkdtemp()+'/'
sys.path[:0]=[R+'/tools/evaluation/blind_test']; import blind_test as B
SR=48000; LEAD=.008; LONG=4.0; OPEN={6:40,5:45,4:50,3:55,2:59,1:64}; N='C Cs D Ds E F Fs G Gs A As B'.split()
def pitch(x,f0):
    n=len(x); X=np.fft.irfft(abs(np.fft.rfft(x*np.hanning(n),2*n))**2)[:n]; k=max(4,int(f0*.04)); c=int(k*SR/f0); r=int(c*.03)+2; i=c-r+np.argmax(X[c-r:c+r]); a,b,d=X[i-1:i+2]; return k*SR/(i+.5*(a-d)/(a-2*b+d))
RUMBLE=butter(4,60,'high',fs=SR,output='sos'); LOW=lambda x: sosfiltfilt(RUMBLE,x)
def onset(x):
    d=abs(np.diff(x,prepend=x[0])); return int(np.argmax(d>.2*d[:int(1.5*SR)].max()))
def cut(x): i=onset(x); x=np.r_[np.zeros(int(.1*SR)),x]; i+=int(.1*SR); a=i-int(LEAD*SR); y=x[a:a+int(LONG*SR)]; return np.pad(y,(0,int(LONG*SR)-len(y)))
def nylon(s,fr):
    m=OPEN[s]+fr
    for r in csv.DictReader(open(R+'/data/pizzicato_measurements/guitar_nylon_iowa_notes.csv')):
        if r['dynamic']=='mf' and int(r['string'])==s and int(r['fret'])==fr:
            f=r['note'].split('#')[0]; p=[q for q in os.listdir(R+'/audio/iowa_mis/guitar') if q.startswith(f+'.') or q==f+'.flac'][0]; x,q=sf.read(R+'/audio/iowa_mis/guitar/'+p,always_2d=True); x=x.mean(1)
            a,b=float(r['start_s']),float(r['end_s']); seg=x[int(max(0,a-.02)*q):int((b-.05)*q)]; return resample_poly(seg,160,147) if q==44100 else seg
def steel(s,fr):
    m=OPEN[s]+fr; nm={6:'LowE',5:'A',4:'D',3:'G',2:'B',1:'HighE'}[s]; x,q=sf.read(M+f'INSGuitarSteel_String{nm}_Vel02_{N[m%12]}{m//12-1}_01.ogg',always_2d=True); assert q==SR; return x.mean(1)
def hiss(r,f0,n,seed):
    """steady noise like the recording's: what lies between the partials late in the clip"""
    t=r[int(1.9*SR):int(3.9*SR)]; w=8192; P=np.mean([abs(np.fft.rfft(t[i:i+w]*np.hanning(w)))**2 for i in range(0,len(t)-w,w//4)],0)/np.sum(np.hanning(w)**2)
    k=max(int(f0/(SR/w)*1.5)|1,15); k=min(k,201); L=10*np.log10(P+1e-20); pad=np.pad(L,k,'reflect'); Q=10**(np.array([np.percentile(pad[a:a+2*k+1],30) for a in range(len(L))])/10)*1.15
    e=np.random.default_rng(seed).standard_normal(n); F=np.fft.rfft(e); return LOW(np.fft.irfft(F*np.sqrt(np.interp(np.fft.rfftfreq(n),np.fft.rfftfreq(w),Q)),n))
def synth(kind,s,fr,hz):
    m=OPEN[s]+fr; cents=0
    for _ in range(4):
        json.dump({"patch":"steel" if kind=='steel' else "init","params":{"left.string":7-s,"touch.vary":60,"mic.on":0,"room.on":0,"sk.pitch":cents/100},"length":LONG+1,"events":[{"t":.2,"on":m,"vel":64}]},open(TMP+'s.json','w'))
        r=subprocess.run([G+'/build/guitar_render',TMP+'s.json','--out',TMP+'s.wav'],capture_output=True,text=True,cwd=G); assert r.returncode==0,r.stdout+r.stderr
        y,q=sf.read(TMP+'s.wav',always_2d=True); y=LOW(y.mean(1)); c=cut(y[int(.1*SR):]); miss=1200*np.log2(hz/pitch(c[int(.3*SR):int(1.3*SR)],hz)); 
        if abs(miss)<.5: break
        cents+=miss
    return c,miss
def main(out,title,picks,seed=1,what=''):
    T=[]
    for kind,s,fr in picks:
        x=(nylon if kind=='nylon' else steel)(s,fr); m=OPEN[s]+fr; f0=440*2**((m-69)/12); x=LOW(x); r=cut(x); hz=pitch(r[int(.3*SR):int(1.3*SR)],f0); y,miss=synth(kind,s,fr,hz)
        g=10**((B.lufs(r,SR)-B.lufs(y,SR))/20); h=hiss(r,f0,len(r),seed+m); db=lambda v:20*np.log10(np.std(v)+1e-12)
        y=y*g+h
        if kind=='steel':                                      # its recordings are Ogg Vorbis at about 70 kb/s
            p=max(1,abs(y).max()/.9); sf.write(TMP+'t.ogg',y/p,SR,format='OGG',subtype='VORBIS',compression_level=.6); y=sf.read(TMP+'t.ogg')[0][:len(r)]*p; print('   ogg kb/s: %.0f'%(os.path.getsize(TMP+'t.ogg')*8/LONG/1e3))
        a,b=B.match([r,y],SR,-19,.005,.7)
        for _ in range(3): a,b=[v*10**((-19.5-B.lufs(v,SR))/20) for v in (a,b)]
        k=min(1,.95/max(abs(a).max(),abs(b).max())); a,b=a*k,b*k
        name=f"{kind.capitalize()}, {N[m%12].replace('s','♯')}{m//12-1}"
        print(f"{name}: string {s} fret {fr}, recording {1200*np.log2(hz/f0):+.0f} cents from standard, synth within {abs(miss):.1f}; hiss {db(h)-db(r):.0f} dB under the note; recording lasts {len(x)/SR:.1f} s; clicks rec {B.clicks(a,SR)[0]:.1f} at {B.clicks(a,SR)[1]:.2f}, synth {B.clicks(b,SR)[0]:.1f} at {B.clicks(b,SR)[1]:.2f}; LUFS {B.lufs(a,SR):.1f} {B.lufs(b,SR):.1f}; peaks {abs(a).max():.2f} {abs(b).max():.2f}")
        T.append((name,a,b,SR))
    B.pairs(out,title,'guitar',T)
    s=open(out,encoding='utf-8').read()
    for a,b in (('"The start","The tone","The fake was too steady","The fake was too unsteady","Something else"','"The pluck itself","The tone","How it rings or fades","The body","The fake was too clean","Something else"'),
      ('Each pair has the same pitch, length and loudness, and neither has any added room or reverb, so both may sound dry.','__WHAT__ Every note is new. Each pair has the same pitch, length, loudness and background hiss. No reverb is added, so both may sound dry.')):
        assert s.count(a)==1,a[:40]; s=s.replace(a,b)
    s=s.replace('__WHAT__',what); open(out,'w',encoding='utf-8').write(s); print(out,os.path.getsize(out)//1000,'kB')
if __name__=='__main__': main(sys.argv[3],sys.argv[4],[(a,int(b),int(c)) for a,b,c in (q.split(':') for q in sys.argv[6:])],what=sys.argv[5])
