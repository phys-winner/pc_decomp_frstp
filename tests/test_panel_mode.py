"""The panel mode the Activity asks for: an even multiple of the FPS limit, reached without a black screen."""
import shutil
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

FIXTURE = r'''
public class PanelModeCheck {
    static class Mode {
        final int id,w,h;final float rate;final float[] others;
        Mode(int id,int w,int h,float rate,float... others){this.id=id;this.w=w;this.h=h;this.rate=rate;this.others=others;}
        int getModeId(){return id;} int getPhysicalWidth(){return w;} int getPhysicalHeight(){return h;}
        float getRefreshRate(){return rate;} float[] getAlternativeRefreshRates(){return others;}
    }
    SOURCE
    static void check(int expected,Mode now,Mode[] modes,int limit){
        int mode=panelMode(now,modes,limit);if(mode!=expected)throw new AssertionError("limit "+limit+": mode "+mode+", expected "+expected);
    }
    public static void main(String[] a){
        Mode p60=new Mode(1,1080,2424,60,120.00001f),p120=new Mode(2,1080,2424,120.00001f,60);
        Mode[] pixel={p60,p120};
        for(Mode now:pixel){check(1,now,pixel,60);check(1,now,pixel,30);check(0,now,pixel,40);check(0,now,pixel,120);check(0,now,pixel,47);check(1,now,pixel,20);}
        float[] all={60,90,120,144,165};
        Mode[] rog=new Mode[6];for(int i=0;i<5;++i)rog[i]=new Mode(i+1,1080,2448,all[i],60,90,120,144,165);
        rog[5]=new Mode(9,720,1632,48,60);                       /* another size never counts */
        check(1,rog[4],rog,60);check(1,rog[4],rog,30);check(2,rog[4],rog,45);check(3,rog[4],rog,40);check(4,rog[4],rog,72);check(4,rog[4],rog,48);
        check(0,rog[4],rog,55);check(0,rog[4],rog,165);check(0,rog[4],rog,50);
        Mode black=new Mode(1,1080,2400,60),fast=new Mode(2,1080,2400,120);
        check(0,fast,new Mode[]{black,fast},60);                 /* a switch that is not seamless */
        check(0,p60,new Mode[]{p60},60);                         /* one mode: nothing to ask for */
        System.out.println("PANEL_MODE cases=25 PASS");
    }
}
'''


def method(text, signature):
    start = text.index(signature)
    depth, at = 0, text.index('{', start)
    for i in range(at, len(text)):
        depth += {'{': 1, '}': -1}.get(text[i], 0)
        if not depth:
            return text[start:i + 1]
    raise ValueError(signature)


def test_panel_mode():
    source = (ROOT / 'android/app/MainActivity.java').read_text(encoding='utf-8')
    app = (ROOT / 'android/app/app.c').read_text(encoding='utf-8')
    assert 'public void setPanelRate(int limit)' in source and '"setPanelRate","(I)V"' in app
    body = method(source, 'private static int panelMode(').replace('android.view.Display.Mode', 'Mode')
    out = ROOT / 'build/panel-mode-test'
    out.mkdir(parents=True, exist_ok=True)
    (out / 'PanelModeCheck.java').write_text(FIXTURE.replace('SOURCE', body), encoding='utf-8')
    java = Path(shutil.which('javac')).parent
    built = subprocess.run([str(java / 'javac'), '-encoding', 'UTF-8', 'PanelModeCheck.java'], cwd=out, capture_output=True, text=True, timeout=60)
    assert not built.returncode, built.stdout + built.stderr
    checked = subprocess.run([str(java / 'java'), 'PanelModeCheck'], cwd=out, capture_output=True, text=True, timeout=60)
    assert not checked.returncode, checked.stdout + checked.stderr
    print(checked.stdout.strip())


if __name__ == '__main__':
    test_panel_mode()
