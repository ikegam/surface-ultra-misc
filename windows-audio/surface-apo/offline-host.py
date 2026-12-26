# /// script
# dependencies = ["numpy","soundfile"]
# ///
"""Offline host: run surface_apo.so over a WAV.  host.py in.wav out.wav volume_db [set]"""
import ctypes as C, numpy as np, soundfile as sf, sys, os
lib=C.CDLL(os.path.join(os.path.dirname(os.path.abspath(__file__)),'surface_apo.so'))
class D(C.Structure): pass
FN=C.CFUNCTYPE
D._fields_=[('UniqueID',C.c_ulong),('Label',C.c_char_p),('Properties',C.c_int),('Name',C.c_char_p),('Maker',C.c_char_p),('Copyright',C.c_char_p),('PortCount',C.c_ulong),('pd',C.c_void_p),('pn',C.c_void_p),('ph',C.c_void_p),('impl',C.c_void_p),
 ('instantiate',FN(C.c_void_p,C.c_void_p,C.c_ulong)),('connect_port',FN(None,C.c_void_p,C.c_ulong,C.c_void_p)),('activate',FN(None,C.c_void_p)),('run',FN(None,C.c_void_p,C.c_ulong)),('ra',C.c_void_p),('rg',C.c_void_p),('deact',C.c_void_p),('cleanup',FN(None,C.c_void_p))]
lib.ladspa_descriptor.restype=C.POINTER(D)
d=lib.ladspa_descriptor(0).contents
x,sr=sf.read(sys.argv[1],dtype='float32'); x=np.atleast_2d(x.T) if x.ndim>1 else np.vstack([x,x])
h=d.instantiate(None,sr)
vol=C.c_float(float(sys.argv[3])); st=C.c_float(float(sys.argv[4]) if len(sys.argv)>4 else -1)
N=480; ib=[np.zeros(N,np.float32) for _ in range(2)]; ob=[np.zeros(N,np.float32) for _ in range(2)]
for p,b in enumerate(ib+ob): d.connect_port(h,p,b.ctypes.data)
d.connect_port(h,4,C.addressof(vol)); d.connect_port(h,5,C.addressof(st)); d.activate(h)
y=np.zeros_like(x)
for i in range(0,x.shape[1]-N+1,N):
    ib[0][:]=x[0,i:i+N]; ib[1][:]=x[1,i:i+N]; d.run(h,N); y[0,i:i+N]=ob[0]; y[1,i:i+N]=ob[1]
sf.write(sys.argv[2],y.T,sr,subtype='FLOAT')
