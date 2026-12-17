"""Read RGB captures and publish per-pixel max channel differences."""
import sys
from pathlib import Path
from measure import save, root, here
sys.path.insert(0, str(here.parent/'round11'))
from pixels import compare


def check(frame, old, new):
    return dict(zip(['frame','skip_top','pixels','changed','over1','over5','max'],
                    compare(frame,old,new)))


if __name__ == '__main__':
    out=[]
    interactive=[]
    direct=[]
    for style in range(4):
        name=f'vk-{style}'
        current=root/'images'
        prior=root.parent/'round11'/'images'
        out.append(check(name+'-round11',prior/(name+'.png'),current/(name+'.png')))
        for phase in ('','-still','-625'):
            label=name+phase
            out.append(check(label,current/(label+'-reference.png'),current/(label+'.png')))
            if style!=3:
                ms={'':375,'-still':0,'-625':625}[phase]
                interactive.append(check(label,current/(label+'.png'),current/f'{name}-qt-{ms}.png'))
                direct.append(dict(zip(['frame','skip_top','pixels','changed','over1','over5','max'],
                    compare(label,current/f'{name}-direct-{ms}.png',current/f'{name}-qt-{ms}.png',48))))
    save(here/'pixels.csv',out)
    save(here/'interactive.csv',interactive)
    save(here/'direct.csv',direct)
    print('compared',len(out),'different pixels',sum(x['changed'] for x in out))
    print('interactive',len(interactive),'max channel error',max(x['max'] for x in interactive))
    print('direct',len(direct),'different pixels',sum(x['changed'] for x in direct))
