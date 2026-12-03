extends SceneTree
const Shell=preload("res://hull_shell.gd")
const View=preload("res://collision_view.gd")
const Scene=preload("res://scene_data.gd")
var failures:=0
var checks:=0

func check(ok: bool,label: String) -> void:
	checks+=1
	if !ok:
		failures+=1
		print("FAIL ",label)

func cube() -> Dictionary:
	# The outer side of each successive plane is EMPTY. Leaf zero is SOLID.
	var clips:=PackedInt32Array()
	var nodes:=PackedInt32Array()
	var planes: Array=[]
	for n in [Vector3.RIGHT,Vector3.LEFT,Vector3.UP,Vector3.DOWN,Vector3.BACK,Vector3.FORWARD]:
		var i:=planes.size()
		planes.append([n.x,n.y,n.z,8.0])
		clips.append_array(PackedInt32Array([i,-1,i+1 if i<5 else -2]))
		nodes.append_array(PackedInt32Array([i,-2,i+1 if i<5 else -1]))
	return {"models":[{"bounds_a":[-8,-8,-8],"bounds_b":[8,8,8],"translation":[0,0,0],"heads":[0,0,-1,0]}],
		"planes":planes,"clips":clips,"nodes":nodes,"leaves":PackedInt32Array([-2,-1])}

func _initialize() -> void:
	run.call_deferred()

func run() -> void:
	var d:=cube()
	for h in [0,1,3]:
		var r:=Shell.new().build(d,h,[[0,Vector3.ZERO]])
		check(r.error=="","hull %d decoded" % h)
		if r.error!="": continue
		check(r.polygons==6 and r.points.size()==36 and r.edges.size()==48,"six cube faces without box caps or diagonal edges")
		var area:=0.0
		for i in range(0,r.points.size(),3):
			var a: Vector3=r.points[i]
			var cross: Vector3=(r.points[i+1]-a).cross(r.points[i+2]-a)
			area+=cross.length()*0.5
			check(r.normals[i].dot(a)==8 and cross.dot(r.normals[i])<0,"outward normal / clockwise winding")
		check(is_equal_approx(area,1536.0),"cube area")
	var t:=Shell.new().build(d,2,[[0,Vector3.ZERO]])
	check(t.polygons==0 and t.terminals==1,"terminal-only hull")
	# Split the entire cube by an extra plane. Both inner halves are solid.
	d.planes.append([1,0,0,0])
	d.clips[17]=6
	d.clips.append_array(PackedInt32Array([6,-2,-2]))
	var joined:=Shell.new().build(d,1,[[0,Vector3(22,0,0)]])
	check(joined.error=="","translated solid subdivision")
	for i in range(0,joined.points.size(),3):
		var v: Vector3=joined.points[i]-Vector3(22,0,0)
		check(is_equal_approx(v.dot(joined.normals[i]),8),"no internal solid interface")
	var area:=0.0
	for i in range(0,joined.points.size(),3):
		area+=(joined.points[i+1]-joined.points[i]).cross(joined.points[i+2]-joined.points[i]).length()/2
	check(is_equal_approx(area,1536.0),"adjacent solids preserve exterior area")
	var sloped:=cube()
	sloped.planes=[[1,1,0,0]]
	sloped.clips=PackedInt32Array([0,-1,-2])
	var slope:=Shell.new().build(sloped,1,[[0,Vector3.ZERO]])
	check(slope.polygons==1,"inclined plane")
	for v in slope.points: check(absf(v.x+v.y)<0.001,"inclined coordinates")
	sloped.clips[0]=9
	check(Shell.new().build(sloped,1,[[0,Vector3.ZERO]]).error!="","invalid reference reported")

	var s:=Scene.new()
	s.add_child(s.markers)
	s.add_child(s.section)
	s.models=d.models.duplicate(true)
	s.models.append(s.models[0].duplicate(true))
	s.models.append(s.models[0].duplicate(true))
	s.planes=d.planes
	s.clips=d.clips
	s.nodes=d.nodes
	s.leaves=d.leaves
	var view:=View.new()
	root.add_child(view)
	view.configure(s,[{"model":1,"static_wall":true,"instance_origin":[40,0,0]}])
	check(view.instances_for(0,1).size()==2 and view.instances_for(0,2).size()==3,"static instances and unreferenced compiled models")
	for h in [0,1,3]:
		var hit:=view.probe(Vector3(20,0,0),Vector3.ZERO,0,h,0)
		check(hit.hit and !hit.solid and hit.normal==Vector3.RIGHT and hit.point==Vector3(8,0,0) and is_equal_approx(hit.distance,12),"probe contact point / plane")
		check(view.probe(Vector3.ZERO,Vector3.RIGHT,0,h,0).solid,"start in solid")
		check(!view.probe(Vector3(20,0,0),Vector3(25,0,0),0,h,0).hit,"clear probe")
	check(view.probe(Vector3(20,0,0),Vector3(48,0,0),0,1,1).model==1,"translated wall probe")
	view.request(0,1,2,true)
	await process_frame
	view.request(0,2,0,true)
	for i in 180:
		if !view.summary.is_empty(): break
		await process_frame
	check(view.summary.get("terminal_roots")==1 and view.surface.mesh==null,"superseded worker cannot publish stale geometry")
	view.request(0,0,0,true)
	for i in 180:
		if !view.summary.is_empty(): break
		await process_frame
	check(view.surface.mesh!=null and view.wire.mesh!=null and view.summary.get("triangles")==12,"worker publishes triangle and edge meshes")
	if "--gpu" in OS.get_cmdline_user_args():
		var camera:=Camera3D.new()
		root.add_child(camera)
		camera.position=Vector3(0,0,40)
		camera.current=true
		view.visible=false
		await RenderingServer.frame_post_draw
		var off:=root.get_texture().get_image()
		view.visible=true
		await RenderingServer.frame_post_draw
		var on:=root.get_texture().get_image()
		var pixel:=Vector2i(on.get_width()/2,on.get_height()/2)
		var before:=off.get_pixelv(pixel)
		var after:=on.get_pixelv(pixel)
		print("GPU center pixel ",before," -> ",after)
		check(after.g>before.g+0.02 and after.b>before.b,"3D overlay changes the center pixel")
		camera.queue_free()
	view.hide_shell()
	check(!view.visible,"overlay off")
	view.queue_free()
	s.free()
	await process_frame
	if failures==0: print("HULL_SHELL_PASSED ",checks)
	quit(1 if failures else 0)
