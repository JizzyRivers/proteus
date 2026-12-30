"""remote.py [IP] CMD ... : talks to a dev build on a real console (port 7310). shot NAME | press KEYS | free | get PATH FILE | put FILE PATH | run PATH | wait SEC"""
import socket,sys,time
B=dict(a=0,b=1,x=2,y=3,back=4,start=6,ls=7,rs=8,white=9,black=10,up=11,down=12,left=13,right=14)
class Xbox:
    def __init__(s,ip):s.ip=ip
    def ask(s,w,data=b'',t=15):
        c=socket.create_connection((s.ip,7310),t);c.sendall(w.encode('latin1')+b'\n'+data);o=[]
        try:
            while (x:=c.recv(65536)):o.append(x)
        except ConnectionResetError:pass
        c.close();return b''.join(o)
    def up(s,sec=40):
        t=time.time()
        while time.time()-t<sec:
            try:return s.ask('free',t=2).decode(),round(time.time()-t,1)
            except OSError:time.sleep(.5)
        return None
    def shot(s,name):
        from PIL import Image
        d=s.ask('shot');assert len(d)==640*480*4,len(d);Image.frombuffer('RGB',(640,480),d,'raw','BGRX',0,1).save(name)
    def press(s,keys,gap=.25):
        for k in keys.split(','):
            n,_,r=k.partition('*')
            for _ in range(int(r or 1)):assert s.ask('press %d'%B[n])==b'ok';time.sleep(gap)
    def put(s,src,path):d=open(src,'rb').read();r=s.ask('put %d %s'%(len(d),path),d,40);assert r==b'ok',r
if __name__=='__main__':
    a=sys.argv[1:];c=Xbox(a.pop(0))
    while a:
        k=a.pop(0)
        if k=='shot':c.shot(a.pop(0))
        elif k=='press':c.press(a.pop(0))
        elif k=='free':print(c.ask('free').decode())
        elif k=='up':print(c.up())
        elif k=='wait':time.sleep(float(a.pop(0)))
        elif k=='get':p,o=a.pop(0),a.pop(0);open(o,'wb').write(c.ask('get '+p))
        elif k=='put':p,o=a.pop(0),a.pop(0);c.put(p,o);print('put ok')
        elif k=='run':print(c.ask('run '+a.pop(0)))
