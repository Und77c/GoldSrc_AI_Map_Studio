extends SceneTree
# Run against an exported synthetic scene only. The GPU readback uses an overhead orthographic camera.
const Scene=preload("res://scene_data.gd")

func _initialize() -> void:
	run.call_deferred()

func check(value: bool, message: String) -> bool:
	if !value:
		printerr(message)
		quit(1)
	return value

func run() -> void:
	var args:=OS.get_cmdline_user_args()
	var scene:=Scene.new()
	var data=JSON.parse_string(FileAccess.get_file_as_string(args[0]))
	if !check(scene.load_scene(data),"scene decoding failed"): return
	root.add_child(scene)
	scene.markers.hide()
	# The fixture's clipnode has front EMPTY and back SOLID. Hull 0 has the reversed leaf contents.
	if !check("SOLID ·" in scene.slice(0,1,-1.0) and scene.section.mesh!=null,"hull 1 below split"): return
	if !check("No SOLID" in scene.slice(0,1,1.0) and scene.section.mesh==null,"hull 1 above split"): return
	if !check("SOLID ·" in scene.slice(0,0,1.0),"hull 0 render-node/leaf mapping"): return
	if !check("Unsupported" in scene.slice(0,4,0),"unknown hull"): return
	scene.section.hide()
	var camera:=Camera3D.new()
	root.add_child(camera)
	camera.projection=Camera3D.PROJECTION_ORTHOGONAL
	camera.size=22.0
	camera.look_at_from_position(Vector3(-8,24,-8),Vector3(-8,0,-8),Vector3(0,0,-1))
	root.size=Vector2i(320,320)
	var images: Array[Image]=[]
	for mode in 3:
		scene.mode(mode)
		await process_frame
		await RenderingServer.frame_post_draw
		images.append(root.get_texture().get_image())
	var sample:=camera.unproject_position(Vector3(-3.5,0,-3.5))
	var xy:=Vector2i(sample)
	var tex:=images[1].get_pixelv(xy)
	var lm:=images[2].get_pixelv(xy)
	var combined:=images[0].get_pixelv(xy)
	if !check(tex.g>tex.r and tex.g>tex.b+0.15,"front-face indexed texture readback: "+str(tex)): return
	if !check(lm.r>0.04 and lm.b>lm.r and lm.g>=lm.r,"static RGB lightmap readback: "+str(lm)): return
	if !check(combined.g<tex.g-0.05 and combined.g>0.005,"combined lightmap readback: "+str(combined)): return
	print("GPU pixel at ",xy," · texture ",tex," · lightmap ",lm," · combined ",combined)
	print("Clip hull and node/leaf hull sections passed")
	quit(0)
