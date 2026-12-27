"""Offline native rotation queue and production Java button geometry checks; no device."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def test_native_rotate_button():
    from windows_host import mobile_controls_fixture
    result = mobile_controls_fixture(ROOT, 'tests/mobile_rotate_button_fixture.c', 'rotate-button')
    if result is None:
        command = ['cc', '-std=c11', '-D_GNU_SOURCE', '-O2', '-Inative/runtime64', '-Iandroid/host',
                   'tests/mobile_rotate_button_fixture.c', 'android/host/mobile_controls.c',
                   '-lm', '-o', '/tmp/fp-rotate-button-fixture']
        run = ['/tmp/fp-rotate-button-fixture']
        if os.name == 'nt':
            cwd = '/mnt/' + ROOT.drive[0].lower() + ROOT.as_posix()[2:]
            command = ['wsl', '--cd', cwd] + command
            run = ['wsl'] + run
        subprocess.run(command, cwd=ROOT, check=True, capture_output=True, text=True)
        result = subprocess.run(run, check=True, capture_output=True, text=True)
    assert '"rotate_button_one_per_frame":true' in result.stdout
    messages = [line for line in result.stderr.splitlines() if line.startswith('FP_ROTATE_BUTTON ')]
    assert len(messages) == 9
    assert sum(line.endswith('ok=1') for line in messages) == 3
    assert sum(line.endswith('ok=0') for line in messages) == 6


def test_construction_button_geometry():
    source = (ROOT / 'android/app/TouchControls.java').read_text(encoding='utf-8')
    start = source.index('    private float constructionX()')
    end = source.index('    private void drawLabel(', start)
    methods = source[start:end]
    constants = source[source.index('    private static final int BUILD_ROAD='):]
    constants = constants[:constants.index('\n', constants.index('CONSTRUCTION_LABELS='))]
    fixture = '''public class RotateLayout {
        float density; int painterKind; boolean centerMode; int width,height;
        int getWidth(){return width;} int getHeight(){return height;}
        int dp(float v){return Math.round(v*density);}
        CONSTANTS
        METHODS
        public static void main(String[] args){
            RotateLayout t=new RotateLayout();
            for(float[] screen:new float[][]{{2780,1264,3.43f},{2560,1600,2},{2400,1080,2.75f}}){
                t.width=(int)screen[0];t.height=(int)screen[1];t.density=screen[2];t.centerMode=true;
                for(int painter=0;painter<=5;++painter){
                    t.painterKind=painter;
                    assert t.constructionButtonVisible(ROTATE)==(painter==1);
                    for(int i=0;i<5;++i)if(t.constructionButtonVisible(i))
                        assert t.constructionButtonAt(t.constructionX(),t.constructionY(i))==i;
                    if(painter==1){
                        assert t.constructionRadius()==t.dp(22);
                        assert t.constructionHitRadius()==t.dp(26);
                        assert t.constructionIconScale()==22f/25f;
                        assert t.constructionY(BUILD_ROAD)==t.dp(76);
                        assert t.constructionY(CANCEL)<=t.height-t.dp(95);
                        // dp() rounds the centre and radius independently (up to 1px combined error).
                        assert t.constructionY(BUILD_ROAD)-t.constructionRadius()>=t.dp(54)-1;
                        assert t.constructionY(CANCEL)+t.constructionRadius()<=t.height-t.dp(70);
                        for(int i=1;i<5;++i){
                            float step=t.constructionY(i)-t.constructionY(i-1);
                            assert step>=2*t.constructionRadius()+t.dp(4):"drawn circles overlap";
                            assert step<=t.dp(58);
                            assert step==t.constructionY(REMOVE_ROAD)-t.constructionY(BUILD_ROAD);
                        }
                    } else {
                        // All four original button centres must be exactly unchanged.
                        assert t.constructionRadius()==t.dp(25);
                        assert t.constructionHitRadius()==t.dp(29);
                        assert t.constructionIconScale()==1;
                        float top=Math.max(t.dp(88),t.height*.23f);
                        assert t.constructionY(BUILD_ROAD)==top;
                        assert t.constructionY(REMOVE_ROAD)==top+t.dp(58);
                        assert t.constructionY(CONFIRM)==top+2*t.dp(58)+t.dp(14);
                        assert t.constructionY(CANCEL)==top+3*t.dp(58)+t.dp(14);
                    }
                    if(painter==1||painter==2){
                        System.out.print(t.width+"x"+t.height+" density="+t.density+" painter="+painter
                            +" radius="+t.constructionRadius()+" hitRadius="+t.constructionHitRadius()+" centres=");
                        for(int i=0;i<5;++i)if(t.constructionButtonVisible(i))System.out.print(t.constructionY(i)+" ");
                        System.out.println();
                    }
                }
                t.centerMode=false;t.painterKind=1;
                assert !t.constructionButtonVisible(ROTATE);
                assert t.constructionButtonAt(t.constructionX(),t.constructionY(ROTATE))==-1;
            }
            assert CONSTRUCTION_LABELS[CONFIRM]==7&&CONSTRUCTION_LABELS[CANCEL]==8;
            assert CONSTRUCTION_LABELS[ROTATE]==13;
            System.out.println("rotate layout passed");
        }
    }'''.replace('CONSTANTS', constants).replace('METHODS', methods)
    with tempfile.TemporaryDirectory() as folder:
        path = Path(folder) / 'RotateLayout.java'
        path.write_text(fixture, encoding='utf-8')
        subprocess.run(['javac', str(path)], check=True, capture_output=True, text=True)
        result = subprocess.run(['java', '-ea', '-cp', folder, 'RotateLayout'], capture_output=True, text=True)
        assert result.returncode == 0, result.stdout + result.stderr
        print(result.stdout, end='')
