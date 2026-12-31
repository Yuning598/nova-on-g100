"""python3 build.py <NOVA source root> [131|130]  ->  obj/G100DLDR.BIN (build 1.31, the default) or obj/G100DL30.BIN (1.30)"""
import sys,subprocess as sp,os
H=os.path.dirname(os.path.abspath(__file__));os.chdir(H);[os.makedirs(d,exist_ok=True) for d in('out','obj')]
FW=sys.argv[2] if len(sys.argv)>2 else '131';assert FW in('131','130');os.environ['G100_VER']=FW[0]+'.'+FW[1:]
if sys.argv[3:] and (FW != '131' or sys.argv[3:] != ['--test-ui']):
    sys.exit('Usage: build.py <absolute NOVA source root> [131 [--test-ui] | 130]')
NAME={'131':'G100DLDR.BIN','130':'G100DL30.BIN'}[FW]
D=H+'/../../developer';U=sys.argv[1]+'/developer/src'
sys.path[:0]=[D+'/simulator',D+'/s9_bridge/sim']
from ui_port_sources import generate
generate(U,'out')
m=open('out/menu_g100d_generated.inc',encoding='utf8').read()          # wording for a camera without NOVA touch
for a,c in (('tr("LUT off tile")','"LUT off  ·  "'),('"Tap to load a film"','"Tap or SET to load a film"'),('"Tap to load it into the camera\'s 9x9x9 colour table, tap again to switch it off"','"SET loads it into the camera\'s colour table, SET again switches it off"')):
    assert m.count(a)==1,a
    m=m.replace(a,c)
open('out/menu_g100d_generated.inc','w',encoding='utf8').write(m)
f=open(D+'/simulator/feat_g100d.c',encoding='utf8').read()               # one more saved setting: picture shape for the guides
k='#define EXTRA_ITEMS(X) ';assert f.count(k)==1
open('out/feat_g100.c','w',encoding='utf8').write(f.replace(k,'extern int g100_shape;\n'+k+'X(pic_shape, g100_shape, 0, 3, 0) '))
sp.check_call([sys.executable,'mkplat.py']);sp.check_call([sys.executable,'mkpages.py'])
gen=lambda n:('out/%s_g100d_generated.c'%n) if os.path.exists('out/%s_g100d_generated.c'%n) else U+'/%s.c'%n
cpu=['-mcpu=cortex-a7','-mthumb','-DG100_FW='+FW];cc='arm-none-eabi-gcc'
F=cpu+'-Os -ffreestanding -nostdlib -ffunction-sections -fdata-sections -fno-builtin -fno-exceptions -fstack-usage -DNOVA_NO_S9 -DCUBE_HOST'.split()+['-I'+x for x in('.','out',D+'/simulator',D+'/s9_bridge',U)]
srcs=[gen('gfx'),'out/ui_g100d_generated.c',D+'/simulator/menu_g100d_port.c',gen('can')]+[U+'/%s.c'%n for n in('filmdb','looks')]+['out/assets.c']+[U+'/%s.c'%n for n in('lutc','lut3d','cube')]+['out/feat_g100.c','out/pages_g100.c','i18n_g100.c','stubs_g100.c','out/plat_g100.c',D+'/s9_bridge/livend_g100d.c']
sp.check_call([cc,*cpu,'-I.','-c','entry_g100.S','-o','obj/entry.o']);objs=['obj/entry.o']
for s in srcs:
    o='obj/'+os.path.basename(s)[:-2]+'.o';objs.append(o)
    w=['-Wall','-Wextra','-Wno-unused-function','-Wno-misleading-indentation'] if 'plat_g100' in s else ['-w']
    sp.check_call([cc,*F,*(['-O2'] if 'livend' in s else []),*w,'-c',s,'-o',o])
sp.check_call([cc,*cpu,'-nostdlib','-Wl,--gc-sections','-T','g100.ld','-o','obj/nova.elf',*objs,'-lgcc'])
sp.check_call(['arm-none-eabi-objcopy','-O','binary','obj/nova.elf','obj/nova.bin'])
d=open('obj/nova.bin','rb').read();d+=b'\0'*(-len(d)%512);assert d[:4]==b'G100' and len(d)<0x6B000
open('obj/'+NAME,'wb').write(d)

# Keep render() callable for the emulator without changing the shipping image.
if sys.argv[3:] == ['--test-ui']:
    test_obj = 'obj/plat_ui_test.o'
    sp.check_call([cc, *F, '-fno-inline', '-c', 'out/plat_g100.c', '-o', test_obj])
    test_objs = [test_obj if o == 'obj/plat_g100.o' else o for o in objs]
    sp.check_call([cc, *cpu, '-nostdlib', '-Wl,--gc-sections', '-T', 'g100.ld',
                   '-o', 'obj/ui-test.elf', *test_objs, '-lgcc'])
    sp.check_call([sys.executable, '-I', '../tests/test_ui.py'])
