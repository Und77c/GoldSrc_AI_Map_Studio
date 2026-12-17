"""Write the synthetic endurance array as a temporary editor input."""
from pathlib import Path
import shutil

qa = Path(__file__).resolve().parents[2]/'build_qa'
target = qa/'round15'/'viewport'
target.mkdir(parents=True, exist_ok=False)
for prefix, suffix, count in [('m', 'mdl', 24), ('s', 'spr', 48)]:
    for i in range(count):
        name = f'{prefix}{i}.{suffix}'
        shutil.copyfile(qa/'round14'/'assets'/name, target/name)

with (target/'crowd.map').open('x', encoding='ascii') as out:
    print('{"classname" "worldspawn"}', file=out)
    for i in range(8192+32768):
        sprite = i >= 8192
        j = i-8192 if sprite else i
        x = (1380 if sprite else 1480) + 55*(j//8192)
        y, z = (j%128-63.5)*14, ((j//128)%64-31.5)*15
        fields = dict(classname='env_sprite' if sprite else 'cycler',
                      origin=f'{x} {y:g} {z:g}',
                      model=f's{j%48}.spr' if sprite else f'm{j%24}.mdl',
                      scale='0.18' if sprite else '0.24')
        # Leave blend fields to the test fixture to fit the MAP node limit.
        # Sprite angle/skin and MDL sprite playback rate are unused.
        if sprite:
            fields.update(framerate=12+j%24)
        else:
            fields.update(angle=j%91, skin=(j//24)%2)
        print('{', file=out)
        for key, value in fields.items():
            print(f'"{key}" "{value}"', file=out)
        print('}', file=out)
