extends Node3D
const Shell=preload("res://hull_shell.gd")
const Trace=preload("res://hull_trace.gd")
signal changed(message: String)
signal completed(summary: Dictionary)
var worker: Thread
var builder: Shell
var pending: Array=[]
var key:=""
var running_key:=""
var info:=""
var summary: Dictionary={}
var data: Dictionary
var static_instances: Array=[]
var compiled_instances: Array=[]
var surface:=MeshInstance3D.new()
var wire:=MeshInstance3D.new()
var probe_line:=MeshInstance3D.new()
var tracer:=Trace.new()

func _ready() -> void:
	add_child(surface)
	add_child(wire)
	add_child(probe_line)
	set_process(false)

func configure(scene,entities: Array) -> void:
	data={"planes":scene.planes,"models":scene.models,"nodes":scene.nodes,"clips":scene.clips,"leaves":scene.leaves}
	tracer.planes.clear()
	for row in scene.planes:
		tracer.planes.append(Plane(Vector3(row[0],row[1],row[2]),row[3]).normalized())
	static_instances=[[0,Vector3.ZERO]]
	compiled_instances=static_instances.duplicate()
	var referenced: Dictionary={0:true}
	for e in entities:
		var model_id:=int(e.get("model",-1))
		if model_id<=0 or model_id>=scene.models.size(): continue
		var entry: Array=[model_id,scene.v(e.instance_origin)]
		compiled_instances.append(entry)
		referenced[model_id]=true
		if e.get("static_wall",false): static_instances.append(entry)
	for model_id in scene.models.size():
		if !referenced.has(model_id):
			compiled_instances.append([model_id,scene.v(scene.models[model_id].translation)])

func instances_for(model: int,scope: int) -> Array:
	if scope==2: return compiled_instances
	if scope==1: return static_instances
	var t: Array=data.models[model].translation
	return [[model,Vector3(t[0],t[1],t[2])]]

func probe(start: Vector3,end: Vector3,model: int,hull: int,scope: int) -> Dictionary:
	var best:={"hit":false,"solid":false,"error":"","fraction":1.0,"normal":Vector3.ZERO,"model":-1}
	tracer.clips=data.nodes if hull==0 else data.clips
	var leaves: PackedInt32Array=data.leaves if hull==0 else PackedInt32Array()
	for entry in instances_for(model,scope):
		tracer._scan(int(data.models[entry[0]].heads[hull]),start-entry[1],end-start,entry[0],best,leaves,true)
		if best.error!="" or best.solid: break
	probe_line.mesh=null
	var contact:=start.lerp(end,best.fraction)
	best.point=contact
	best.distance=start.distance_to(contact)
	if best.error=="":
		var lines:=PackedVector3Array([start,end])
		if best.hit and !best.solid:
			lines.append_array(PackedVector3Array([contact,contact+best.normal*16]))
		probe_line.mesh=make_mesh(lines,PackedVector3Array(),true)
	return best

func request(model: int,hull: int,scope: int,wireframe: bool) -> void:
	visible=true
	wire.visible=wireframe
	var next:="%d/%d/%d" % [model if scope==0 else -1,hull,scope]
	if next==key:
		changed.emit(info)
		if !summary.is_empty(): completed.emit(summary)
		return
	key=next
	probe_line.mesh=null
	summary={}
	surface.mesh=null
	wire.mesh=null
	if builder: builder.cancel()
	pending=[hull,instances_for(model,scope)]
	info="Building BSP hull boundaries…"
	changed.emit(info)
	set_process(true)

func hide_shell() -> void:
	visible=false
	if worker or !pending.is_empty():
		key=""
		pending=[]
		if builder: builder.cancel()

func _exit_tree() -> void:
	if worker:
		builder.cancel()
		worker.wait_to_finish()

func _process(_delta: float) -> void:
	if worker and !worker.is_alive():
		var result: Dictionary=worker.wait_to_finish()
		worker=null
		builder=null
		if running_key==key and visible and pending.is_empty(): publish(result)
	if !worker and !pending.is_empty():
		builder=Shell.new()
		worker=Thread.new()
		running_key=key
		var code:=worker.start(builder.build.bind(data,pending[0],pending[1]))
		pending=[]
		if code!=OK:
			worker=null
			builder=null
			publish({"error":"Could not start hull worker"})
	if !worker and pending.is_empty(): set_process(false)

func publish(result: Dictionary) -> void:
	info=result.error
	summary={"error":result.error,"polygons":result.get("polygons",0),"triangles":0,"terminal_roots":result.get("terminals",0)}
	if info=="":
		summary.triangles=int(result.points.size()/3)
		info="%d SOLID boundary patches · %d terminal-only roots" % [result.polygons,result.terminals]
		if result.polygons:
			surface.mesh=make_mesh(result.points,result.normals,false)
			wire.mesh=make_mesh(result.edges,PackedVector3Array(),true)
	changed.emit(info)
	completed.emit(summary)

static func make_mesh(points: PackedVector3Array,n: PackedVector3Array,lines: bool) -> ArrayMesh:
	var arrays: Array=[]
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX]=points
	if !lines: arrays[Mesh.ARRAY_NORMAL]=n
	var mesh:=ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_LINES if lines else Mesh.PRIMITIVE_TRIANGLES,arrays)
	var mat:=StandardMaterial3D.new()
	mat.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.cull_mode=BaseMaterial3D.CULL_DISABLED
	mat.no_depth_test=true
	mat.transparency=BaseMaterial3D.TRANSPARENCY_ALPHA
	mat.albedo_color=Color(0.8,1.0,1.0,0.85) if lines else Color(0.04,0.74,0.65,0.21)
	mat.render_priority=2 if lines else 1
	mesh.surface_set_material(0,mat)
	return mesh
