"""Run isolated UI regression subsets, releasing the desktop on new input."""
import argparse
import os
import subprocess
import time
from pick import root, idle, wait_idle, api


groups={
    'pixels':'ViewPerformance.Round11TurbineMatrix',
    'quick':'EditorLayoutTest.Vulkan*:EditorLayoutTest.RendererChoiceSwitchesAcrossMapsAndRestoresForWalk',
    'compat':('ViewPerformance.DirectTranslucent*:*BrushRendererTest*:*Vulkan*:*OpenGL*:*WalkGpu*:*RendererChoice*:*MainViewport*:*FourViews*:'
              '*PerformancePanelDistance*:*OverlappingGridBrushes*:*TexturedCameraKeeps*:*ClickingVisibleModel*:'
              '*PurplePointCube*:*GridWirePose*:*RestoreModeAndDraw*:*RendererMenuMigrates*:'
              '-ViewPerformance.Vulkan*:*BspRoute*:*EditTiming*:*Benchmark*:AssistantAcceptance.*'),
    'edit':('BrushSelection.*:ComponentTransform.*:EditorWalkControls.*:EditorLayoutTest.Walk*:'
            'EditorLayoutTest.MapModelsProject*:EditorLayoutTest.EnvSpriteRendersTimed*:'
            'EditorLayoutTest.ModelSettingsDraw*:EditorLayoutTest.GoToSourceBrush*:EditorLayoutTest.MagnifierLeaves*:'
            'EditorLayoutTest.TargetLinkToggle*:EditorLayoutTest.TeleportArrow*:MapEditor.ClipVisibilityControls*:'
            'MapEditor.MeasureDistance*:*SelectionDragsUpdateBothWires*:*PerspectiveWireFollowsDrag*:'
            '*StretchShowsTargetWire*:WalkEntities.*'),
}


def run(build,group,scale,tag):
    env={k:v for k,v in os.environ.items() if not k.startswith('GAMS_')}
    env.update(QT_QPA_PLATFORM='windows',QT_SCALE_FACTOR=scale,GAMS_QA_VULKAN_ONLY='1',
               QT_FORCE_STDERR_LOGGING='1')
    if group=='quick':
        env.update(GAMS_QA_CHECK_DESKTOP='1',GAMS_INTERACTION_TRACE='1')
    if group=='pixels':
        env.update(GAMS_QA_DIRECT_PIXELS='1',GAMS_TURBINE=str(root/'turbine'),
                   GAMS_TURBINE_IMAGES=str(root/'images'))
    for i in range(1000):
        name=root/f'{tag}_{group}_{scale}_{i}.log'
        if name.exists():
            continue
        wait_idle()
        last=api.GetLastInputInfo()
        if not idle():
            continue
        with name.open('xb') as log:
            print(name,flush=True)
            with subprocess.Popen([root/build/'gams_ui_tests.exe','--gtest_filter='+groups[group]],
                                  env=env,stdout=log,stderr=subprocess.STDOUT) as child:
                while child.poll() is None:
                    if api.GetLastInputInfo()!=last or (root/'secondary.stop').exists():
                        child.terminate()
                        child.wait()
                        log.write(b'\nInterrupted by new input or stop file\n')
                        break
                    time.sleep(.08)
                else:
                    return child.returncode
    raise RuntimeError('too many interruptions')


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('tag')
    parser.add_argument('group',choices=groups)
    parser.add_argument('--scale',choices=['1','1.25','1.5'],default='1')
    parser.add_argument('--build',choices=['verify','clean'],default='verify')
    args=parser.parse_args()
    if not args.tag.isalnum():
        raise ValueError('invalid tag')
    raise SystemExit(run(args.build,args.group,args.scale,args.tag))
