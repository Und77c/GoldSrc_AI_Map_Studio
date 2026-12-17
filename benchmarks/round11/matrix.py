"""Serial desktop trials. Each label gets a fresh process and output directory."""
import argparse
import os
import sys
import subprocess
from pathlib import Path

root = Path('build_qa/round11')
here = Path(__file__).parent
os.environ['PATH'] = str(Path('.deps/bin').resolve()) + os.pathsep + os.environ['PATH']
os.environ['QT_PLUGIN_PATH'] = str(Path('.deps/plugins').resolve())

def trial(name, scene='Abyss', seconds=30, task='move', hud=False, suffix=''):
    group = name[:2]
    mode = int(name[2])
    tag = f'{name}_{scene}_{task}_{seconds}{suffix}'
    program = 'clean/gams_ui_tests.exe'
    if group == 'bf':
        program = 'prism_ui.exe' if mode == 6 else 'prism_wire.exe'
    for attempt in range(3):
        label = tag + (f'_retry{attempt}' if attempt else '')
        dest = root / label
        if (dest / 'complete').exists():
            return
        if dest.exists():
            continue
        cmd = [sys.executable,'-B',here/'replay.py',root,label,'jack' if group=='ja' else 'gams',
               '--api','opengl' if group=='gl' else 'vulkan','--mode',str(mode),
               '--scene',scene,'--warm','10','--seconds',str(seconds),'--gpu','--snapshots',
               '--direct',str(int(task!='click' and (group=='vk' or (group=='bf' and mode==6)))),
               '--exe',program,'--task',task]
        if hud:
            cmd.append('--hud')
        print(label,flush=True)
        if subprocess.run(cmd).returncode == 0:
            return
    print('incomplete',tag,flush=True)

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('suite',choices=['primary','extend','motion','controls','secondary','picking','fixtures','wiremotion'])
    args=parser.parse_args()
    if args.suite=='primary':
        for name in ['vk6','vk4','gl4','gl6','ja6','ja4','bf6','vk5','vk0','gl0','gl5','ja5','ja0']:
            trial(name+'a',hud=True)
        for name in ['vk4','vk6','ja4','ja6','gl6','gl4','vk0','vk5','gl5','gl0','ja0','ja5']:
            trial(name+'b')
        for name in ['gl6','gl4','ja6','vk6','ja4','vk4','ja5','gl0','vk5','gl5','ja0','vk0']:
            trial(name+'c')
    elif args.suite=='extend':
        for name in ['vk6','vk4']:
            trial(name+'long',seconds=60,hud=True)
    elif args.suite=='motion':
        for task in ['steps','rotate','still']:
            for name in ['vk6','vk4','gl6','gl4']:
                trial(name+'probe',seconds=30,task=task)
    elif args.suite=='wiremotion':
        for name in ['vk4','gl4']:
            trial(name+'probe',task='stillwire')
    elif args.suite=='picking':
        for name in ('bf6','vk6','bf4','vk4','gl4','gl6'):
            trial(name+'pick',seconds=30,task='click')
    elif args.suite=='controls':
        for scene in ['Abyss_static','Abyss_empty','Abyss_mdl','Abyss_spr','Shelf','Drop','Reef','Surge']:
            for name in (['bf6','vk6'] if scene in ('Abyss_static','Reef','Drop','Shelf') else ['vk6']):
                trial(name+'control',scene=scene)
    elif args.suite=='fixtures':
        for scene in ['Reef','Surge','Shelf','Drop','Abyss_static','Abyss_empty','Abyss_mdl','Abyss_spr']:
            trial('ja6fixture',scene,task='fixture')
    elif args.suite=='secondary':
        from secondary import run
        run()
